#!/usr/bin/env python3
"""Wiring pins and mutations for the player commander (TBF #300 round R1: `.bot commander bind|unbind|status`).

The core calls cannot run without a server, so these tests pin where the handler stands, what it shares with `.tb master`
and which files it may not touch; the decision table itself runs through forever/tools/test_player_commander.cpp.
With PLAYER_CMDR_MUTATE=1 (run on the build VM) each mutation of the pure header is compiled with the real unit test and
must turn it red:
  owner-check-lead-only     the owner rule stops at the lead, so a pool bot in the party binds
  bg-check-dropped          a bind in a battleground or arena is accepted
  remote-gate-uses-inparty  the Remote shape reads the InParty switch
  unnamed-bot-skipped       InParty takes a party bot the bind did not name
  already-bound-dropped     a second binding is accepted
"""
import os
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
SRC = ROOT / "forever" / "src"
PLAYER = SRC / "host" / "player"
TOOLS = ROOT / "forever" / "tools"
TEST = TOOLS / "test_player_commander.cpp"
PURE = PLAYER / "TbPlayerCommanderPure.h"
HANDLER = PLAYER / "TbPlayerCommander.cpp"
ADDON = PLAYER / "TbPlayerCommanderAddon.cpp"


def read(path):
    return Path(path).read_text()


def strip_comments(source):
    source = re.sub(r"/\*.*?\*/", "", source, flags=re.S)
    return re.sub(r"//[^\n]*", "", source)


def function_body(source, signature_regex):
    m = re.search(signature_regex, source)
    assert m, f"function not found: {signature_regex}"
    start = source.index("{", m.end() - 1 if source[m.end() - 1] == "{" else m.end())
    depth = 0
    for i in range(start, len(source)):
        if source[i] == "{":
            depth += 1
        elif source[i] == "}":
            depth -= 1
            if depth == 0:
                return source[start:i + 1]
    raise AssertionError("unbalanced braces")


class Wiring(unittest.TestCase):
    def setUp(self):
        self.cmd = read(PLAYER / "TbPlayerCmd.cpp")
        self.handler = read(HANDLER)
        self.addon = read(ADDON)
        self.hdr = read(PLAYER / "TbPlayerCommander.h")
        self.pure = read(PURE)
        self.orders = read(SRC / "host" / "TbOrders.cpp")
        self.orders_hdr = read(SRC / "host" / "TbH3.h")
        self.scripts = read(SRC / "TbScripts.cpp")
        self.binding = read(SRC / "host" / "cmd" / "TbCmdBinding.cpp")
        self.binding_hdr = read(SRC / "host" / "cmd" / "TbCmdBinding.h")
        self.life = read(SRC / "host" / "cmd" / "TbCmdBindingLifePure.h")
        self.unit = read(TEST)

    def test_dispatch_routes_commander(self):
        dispatch = function_body(self.cmd, r"bool Dispatch\(Player\* player, std::string_view rest\)\s*\{")
        self.assertIn('if (verb == "commander")', dispatch)
        self.assertIn("cmdr::HandleCommander(player, caller, scope, AfterFirstWord(rest))", dispatch)
        # Before the unknown-verb refusal: an unknown `.bot` word still answers with the help hint.
        self.assertLess(dispatch.index('if (verb == "commander")'), dispatch.index('"unknown-verb"'))
        self.assertIn('#include "host/player/TbPlayerCommander.h"', self.cmd)

    def test_help_rows_are_gated_by_the_gates(self):
        help_body = function_body(self.cmd, r"bool HandleHelp\(Player\* player, Caller const& caller\)\s*\{")
        self.assertIn("cmdr::SurfaceOn()", help_body)
        for row in (".bot commander bind <LeadBot>", ".bot commander unbind", ".bot commander status"):
            self.assertIn(row, help_body)
        surface = function_body(self.handler, r"bool SurfaceOn\(\)\s*\{")
        self.assertIn("CommanderSurfaceOn(Gates())", surface)
        # The three switches are read once, in the host file that already reads the bot configuration (TbOrders.cpp), so the
        # new player file needs no compat pre-include of its own. The read is the singleton the engine's Initialize fills;
        # PlayerbotAIConfig::instance() is a separate function-static object nobody initializes, so it always reads defaults.
        gates = function_body(self.orders, r"RemoteCommander::FeatureGates Gates\(\)\s*\{")
        self.assertIn("sPlayerbotAIConfig", gates)
        self.assertNotIn("PlayerbotAIConfig::instance()", gates)
        for key in ("remoteCommander", "dungeonSelfClear", "botLfgGroups"):
            self.assertIn(f"config.{key}", gates)
        self.assertNotIn("PlayerbotAIConfig.h", self.handler)

    def test_master_and_player_bind_share_one_body(self):
        master = function_body(self.orders, r"bool HandleMaster\(ChatHandler\* handler, Trinity::ChatCommands::Tail tail\)\s*\{")
        self.assertIn("ApplyMaster(commander, who.bots, who.leader, rows)", master)
        bind = function_body(self.handler, r"Outcome Bind\(Player\* player, Caller const& caller, OwnerScope const& scope, std::string_view tail\)\s*\{")
        self.assertIn("h3::ApplyMaster(player, attempt.bots, lead, rows)", bind)
        # The shared body is the only place the host writes a binding, notes the card or rebuilds a kit.
        apply_body = function_body(self.orders, r"void ApplyMaster\(Player\* commander, std::vector<Player\*> const& bots, Player\* leader, std::vector<MasterRow>& rows\)\s*\{")
        for needle in ("BindBotMaster", "ClearBotMaster", "SetCommander(", "IsBgBind", "cmd::NoteMaster(", "QueueRekit("):
            self.assertIn(needle, apply_body)
        self.assertNotIn("BindBotMaster", master)
        self.assertNotIn("SetCommander(", master)
        self.assertNotIn("cmd::NoteMaster(", master)
        self.assertIn("void ApplyMaster(Player* commander, std::vector<Player*> const& bots, Player* leader, std::vector<MasterRow>& rows);", self.orders_hdr)
        self.assertIn("struct MasterRow", self.orders_hdr)

    def test_bind_is_all_or_nothing(self):
        bind = function_body(self.handler, r"Outcome Bind\(Player\* player, Caller const& caller, OwnerScope const& scope, std::string_view tail\)\s*\{")
        # Every bound row is released when one row failed, before the refusal answers, and the release keeps the caller's
        # master (the bots are its own characters).
        self.assertIn("ReleaseBinding(boundBots)", bind)
        self.assertNotIn("h3::ApplyMaster(nullptr", bind)
        self.assertIn('"bind-failed"', bind)
        failure_answer = bind.index('return Refused("commander bind", "bind-failed", failure->detail')
        self.assertLess(bind.index("ReleaseBinding(boundBots)"), failure_answer)

    def test_unbind_releases_the_whole_saved_binding(self):
        unbind = function_body(self.handler, r"Outcome Unbind\(Player\* player\)\s*\{")
        # The saved record is the truth, not ResolveBinding's live-party filter: a member that left the party or is offline goes too.
        self.assertIn("cmd::ReleasePlayerBinding(player->GetGUID(), binding)", unbind)
        self.assertIn("cmd::ReleaseResult::NotBound", unbind)
        self.assertNotIn("ResolveBinding", unbind)
        self.assertNotIn("ClearBotMaster", unbind)                      # the caller owns the bots: the master stays
        release = function_body(self.binding,
            r"ReleaseResult ReleasePlayerBinding\(ObjectGuid commander, ReleasedBinding& out\)\s*\{")
        self.assertIn("it->second.members", release)                    # the record's members as saved
        self.assertIn("NormalBoundTo(commander)", release)              # and h3's live pairs
        self.assertIn("L::ReleaseSet(", release)
        self.assertIn("h3::SetCommander(", release)
        self.assertIn("store::Erase(", release)                         # the row goes, so a restart cannot restore it
        self.assertIn("RestoreFollower(", release)
        self.assertIn("DropPending(commander)", release)
        self.assertNotIn("ClearBotMaster", release)
        self.assertNotIn("ApplyPartyAction", release)                   # the player bind never made a party to clean up
        self.assertIn("ReleaseResult ReleasePlayerBinding(ObjectGuid commander, ReleasedBinding& out);",
            self.binding_hdr)
        self.assertIn("enum class ReleaseResult", self.binding_hdr)
        self.assertIn("struct ReleasedBinding", self.binding_hdr)

    def test_unbind_ends_the_entry_of_an_offline_member(self):
        # The failing case of the re-check: a saved member is offline, so h3's filtered read answers unbound for it while its entry is still
        # there. The release must clear the entry the binding wrote, or the pair reads valid again on a re-login under the same master and the
        # player's unbind is undone ("already-bound" for a fresh bind, the bot on the caller's card).
        release = function_body(self.binding,
            r"ReleaseResult ReleasePlayerBinding\(ObjectGuid commander, ReleasedBinding& out\)\s*\{")
        self.assertIn("L::ReleaseClearsEntry(h3::StoredCommander(guid).GetCounter(), commander.GetCounter())", release)
        self.assertNotIn("CommanderGuid", release)                      # the live pair alone is not the release's source of truth
        # The same entry rule ends a binding a group hook released, and one battleground bind.
        lifecycle = function_body(self.binding,
            r"void ReleaseCommander\(ObjectGuid commander, L::End end(?:, Group\* partyGroup = nullptr, bool partyKnown = false)?\)\s*\{")
        self.assertIn("L::ReleaseClearsEntry(h3::StoredCommander(member).GetCounter(), commander.GetCounter())", lifecycle)
        bg = self.binding[self.binding.index("void ReleaseBgMember("):self.binding.index("void RunBgCheck(")]
        self.assertIn("h3::StoredCommander(botGuid) == commanderGuid", bg)

    def test_unbind_says_an_incomplete_release_and_holds_only_a_lead_it_took(self):
        # HIGH 2: the row's DELETE is confirmed before the answer claims the binding is over; an unconfirmed (or kept) row is an ERR with the
        # incomplete text.
        release = function_body(self.binding,
            r"ReleaseResult ReleasePlayerBinding\(ObjectGuid commander, ReleasedBinding& out\)\s*\{")
        self.assertIn("store::EraseResult const erased = store::Erase(commander.GetCounter())", release)
        self.assertIn("erased == store::EraseResult::Pending", release)   # a delete the database did not confirm is an incomplete release
        self.assertIn("ReleaseResult::RowKept", release)
        self.assertIn("L::MayHoldAfterRelease(", release)
        self.assertIn("out.hold = out.lead", release)
        unbind = function_body(self.handler, r"Outcome Unbind\(Player\* player\)\s*\{")
        self.assertIn("cmd::ReleaseResult::RowKept", unbind)
        self.assertIn("facts.rowKept =", unbind)
        self.assertIn('"release-incomplete"', unbind)
        self.assertIn("UnbindKeptText()", unbind)
        self.assertIn("binding.hold", unbind)                           # the stay goes to the released lead, never to the saved one blindly
        self.assertIn("binding.leadReleased", unbind)                   # an offline released lead is still reported as offline
        self.assertIn("StayOutcome::Elsewhere", unbind)
        self.assertIn("facts.released = binding.bots.size()", unbind)   # the count is the bots really released
        pure = self.pure
        self.assertIn("bool rowKept = false;", pure)
        self.assertIn("Elsewhere,", pure)
        self.assertIn("UnbindKeptText()", pure)

    def test_a_bind_waits_for_a_pending_release(self):
        # The already-bound fact must include a release a group hook recorded and the tick has not run: ResolveBinding
        # answers false there, and a bind taken in that window would drop the pending cleanup in NoteMaster.
        attempt = function_body(self.handler, r"BindAttempt ReadBindAttempt\([^)]*\)\s*\{")
        self.assertIn("cmd::BindingBusy(player->GetGUID())", attempt)
        self.assertNotIn("ResolveBinding", attempt)
        busy = function_body(self.binding, r"bool BindingBusy\(ObjectGuid commander\)\s*\{")
        self.assertIn("HasPending(commander)", busy)
        self.assertIn("BoundTo(commander)", busy)
        self.assertIn("it->second.members", busy)
        self.assertIn("L::BindingPresent(", busy)
        self.assertIn("PresentFacts", busy)
        self.assertIn("bool BindingBusy(ObjectGuid commander);", self.binding_hdr)

    def test_unbind_reports_the_hold_that_really_happened(self):
        unbind = function_body(self.handler, r"Outcome Unbind\(Player\* player\)\s*\{")
        # The stay order's answer is read: a refused hold is reported as one, with the recovery command, never as a hold.
        self.assertIn("h3::QueueOrder(lead, stay, code, detail, seq)", unbind)
        self.assertIn("StayOutcome::Refused", unbind)
        self.assertIn("StayOutcome::NoLead", unbind)
        self.assertIn("UnbindLines(facts)", unbind)
        self.assertNotIn("holds where it stands", unbind)              # the line is built once, in the pure header
        lines = function_body(self.pure, r"inline std::vector<std::string> UnbindLines\(UnbindFacts const& facts\)\s*\{")
        self.assertIn("StayOutcome::Refused", lines)
        self.assertIn("StayOutcome::NoLead", lines)
        self.assertIn("holds where it stands", lines)
        self.assertIn(".bot stay ", lines)
        self.assertIn('"not-bound"', unbind)

    def test_status_lists_the_lead_first_and_marks_the_dead(self):
        status = function_body(self.handler, r"Outcome Status\(Player\* player\)\s*\{")
        self.assertIn("ordered.push_back(leadGuid)", status)
        self.assertIn("(dead)", status)
        self.assertIn('commander status: you command ', status)        # the human line; the ACK is Emit's
        self.assertIn('"not-bound"', status)

    def test_the_owner_rule_covers_every_member(self):
        # The lead is members[0]; FirstNotOwned walks all of them, so the failing case (only a non-lead member foreign)
        # is caught before any write.
        bind = function_body(self.handler, r"Outcome Bind\(Player\* player, Caller const& caller, OwnerScope const& scope, std::string_view tail\)\s*\{")
        self.assertLess(bind.index("JudgeBind(attempt.facts)"), bind.index("h3::ApplyMaster(player"))
        self.assertIn("Tier::Owner", self.handler)
        first = function_body(self.pure, r"inline Member const\* FirstNotOwned\(BindFacts const& facts\)\s*\{")
        self.assertIn("for (std::size_t i = 0; i < facts.members.size(); ++i)", first)
        self.assertIn("if (!MemberOwned(facts.members[i]))", first)
        owner = function_body(self.pure, r"inline bool OwnerOfAll\(BindFacts const& facts\)\s*\{")
        self.assertIn("FirstNotOwned(facts) == nullptr", owner)

    def test_a_hire_of_the_caller_counts_as_owned(self):
        # A hired companion is not on the caller's Battle.net account, so Decide answers not-yours for it; the recorded
        # hirer is what makes it the caller's for the bind. The host reads it from the hire ledger, and the pure rule
        # covers only the not-yours row.
        member = function_body(self.pure, r"inline bool MemberOwned\(Member const& member\)\s*\{")
        self.assertIn("member.verdict == Verdict::Allowed", member)
        self.assertIn("member.hireOfCaller && member.verdict == Verdict::NotYours", member)
        self.assertIn("bool hireOfCaller = false;", self.pure)
        attempt = function_body(self.handler, r"BindAttempt ReadBindAttempt\([^)]*\)\s*\{")
        self.assertIn("entry.hireOfCaller = HiredBy(player, member);", attempt)
        hired = function_body(self.handler, r"bool HiredBy\(Player const\* hirer, Player const\* bot\)\s*\{")
        self.assertIn("HireLifecycle::Instance().GetMaster(bot->GetGUID())", hired)
        self.assertIn("recorded == hirer->GetGUID()", hired)
        self.assertIn('#include "runtime/HireLifecycle.h"', self.handler)

    def test_a_hire_whose_end_is_queued_is_refused(self):
        # A companion removed from its group is queued for dismissal and deleted on a later tick whatever party it stands in
        # by then (the drain reads the hire record, not the group). The host asks the lifecycle, and the pure rule refuses
        # before any write, in both shapes.
        self.assertIn("bool pendingDismissal = false;", self.pure)
        ending = function_body(self.pure, r"inline Member const\* FirstEndingHire\(BindFacts const& facts\)\s*\{")
        self.assertIn("facts.members[i].hireOfCaller && facts.members[i].pendingDismissal", ending)
        attempt = function_body(self.handler, r"BindAttempt ReadBindAttempt\([^)]*\)\s*\{")
        self.assertIn("entry.pendingDismissal = HireLifecycle::Instance().IsDismissalPending(member->GetGUID());", attempt)
        self.assertLess(attempt.index("entry.hireOfCaller = HiredBy(player, member);"),
                        attempt.index("IsDismissalPending(member->GetGUID())"))
        judge = function_body(self.pure, r"inline BindDecision JudgeBind\(BindFacts const& facts\)\s*\{")
        self.assertLess(judge.index("FirstEndingHire(facts)"), judge.index("FirstHireOutOfParty(facts)"))
        self.assertIn('"hire-ending"', self.pure)

    def test_the_binding_end_spares_the_commanders_hire(self):
        # The end of an in-party binding takes the party's bots out of the group and clears their master. A companion the commander
        # hired is neither: the hire lifecycle reads a removed hire as a dismissal (the character is deleted), and the hirer is the
        # master the hire follows.
        party = function_body(self.binding, r"void ApplyPartyAction\(ObjectGuid commander, Meta const& m, L::End end, Group\* group\)\s*\{")
        self.assertIn("L::ReleaseTakes(BotMgr::Instance().IsBot(slot.guid), HiredByCommander(slot.guid, commander))", party)
        release = function_body(self.binding,
            r"void ReleaseCommander\(ObjectGuid commander, L::End end(?:, Group\* partyGroup = nullptr, bool partyKnown = false)?\)\s*\{")
        self.assertIn("if (L::ReleaseTakes(BotMgr::Instance().IsBot(bot), HiredByCommander(bot, commander)))", release)
        self.assertIn("h3::SetCommander(bot, ObjectGuid::Empty)", release)
        hired = function_body(self.binding, r"bool HiredByCommander\(ObjectGuid bot, ObjectGuid commander\)\s*\{")
        self.assertIn("HireLifecycle::Instance().GetMaster(bot) == commander", hired)
        self.assertIn('#include "runtime/HireLifecycle.h"', self.binding)
        self.assertIn("return isHostBot && !hiredByCommander;", self.life)

    def test_the_refusal_order_is_the_table(self):
        judge = function_body(self.pure, r"inline BindDecision JudgeBind\(BindFacts const& facts\)\s*\{")
        order = [
            "facts.nameCount == 0 || facts.nameCount > kMaxParty",
            "facts.raidWord",
            "RC::BindingKindEnabled(kind, facts.gates)",
            "facts.callerInBg || facts.leadInBg",
            "facts.callerAlreadyBound",
            "!facts.leadFound",
            "!facts.leadIsBot",
            "!facts.leadGrouped",
            "facts.partyIsRaid || facts.partySize > kMaxParty",
            "facts.callerInLeadParty",
            "!facts.callerInLeadParty",
            "!facts.namedNotInParty.empty()",
            "!facts.callerLeadsParty : !facts.leadLeadsParty",
            "facts.otherPlayerInRemoteParty",
            "facts.unnamedBotInParty",
            "FirstNotOwned(facts)",
            "FirstEndingHire(facts)",
            "FirstHireOutOfParty(facts)",
            "FirstForeign(facts)",
        ]
        positions = []
        for needle in order:
            self.assertIn(needle, judge, f"refusal row missing: {needle}")
            positions.append(judge.index(needle))
        self.assertEqual(positions, sorted(positions), "the refusal rows are out of order")
        # The pure rule names every code of the table.
        for code in ("usage", "unsupported", "disabled", "battleground", "already-bound", "not-found", "not-a-bot",
                     "not-grouped", "raid", "in-party", "not-in-party", "not-leader", "player-in-party", "unnamed-bot",
                     "hire-ending", "hire-in-party"):
            self.assertIn(f'"{code}"', self.pure, f"refusal code {code} missing")

    def test_battleground_and_tokens_come_first(self):
        commander = function_body(self.handler, r"bool HandleCommander\(Player\* player, Caller const& caller, OwnerScope const& scope, std::string_view tail\)\s*\{")
        self.assertIn("HasToken(words)", commander)
        self.assertIn('"tokens are for .tb"', commander)
        self.assertLess(commander.index("HasToken(words)"), commander.index('verb == "bind"'))
        self.assertIn('verb == "view"', commander)
        self.assertIn('"unsupported"', commander)                       # view arrives in R4
        bg = function_body(self.handler, r"bool InBattleground\(Player const\* player\)\s*\{")
        self.assertIn("GetBattlegroundId() != 0", bg)
        self.assertIn("IsBattlegroundOrArena()", bg)

    def test_no_group_surgery_and_no_new_sources_of_truth(self):
        code = strip_comments(self.handler)
        for forbidden in ("Group::AddMember", "->AddMember(", "AddGroup(", "RemoveMember", "ChangeLeader", "SetLeader",
                          "Invite", "AddMember("):
            self.assertNotIn(forbidden, code, f"the bind changed the group: {forbidden}")
        for forbidden in ("CharacterDatabase", "WorldDatabase", "PQuery", "PExecute", "->Execute(", "Query("):
            self.assertNotIn(forbidden, code, f"a raw database call in the bind: {forbidden}")

    def test_new_files_are_native_host_code(self):
        for path, text in ((HANDLER, self.handler), (ADDON, self.addon), (PURE, self.pure)):
            self.assertNotIn("compat/", text, f"{path.name} includes the translation layer")
            for line in strip_comments(text).splitlines():
                if "TbCompat_" in line:
                    self.fail(f"{path.name} names a compat helper: {line.strip()}")
        for text in (self.handler, self.addon):
            self.assertIn("#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1", text)
        # The pure header is core-free: it includes the shared gates and the player rule only.
        for line in self.pure.splitlines():
            if line.strip().startswith("#include") and '"' in line:
                self.assertRegex(line, r'"(runtime/RemoteCommanderPolicy\.h|host/player/TbPlayerAuthPure\.h)"')
        self.assertIn("#include <cstdint>", self.pure)

    def test_the_off_build_still_links(self):
        off = self.handler.split("#else", 1)[1]
        self.assertIn("bool HandleCommander(Player*, Caller const&, OwnerScope const&, std::string_view) { return false; }", off)
        self.assertIn("RemoteCommander::FeatureGates Gates()", off)
        off_addon = self.addon.split("#else", 1)[1]
        self.assertIn("void RegisterAddonVerbsCommander() { }", off_addon)

    def test_addon_verb_and_tokens(self):
        self.assertIn("addon::RegisterVerb(\"commander\", &HandleCommanderVerb)", self.addon)
        for token in ("commander:bind", "commander:unbind", "commander:status"):
            self.assertIn(f'addon::Advertise("{token}")', self.addon)
        run = function_body(self.addon, r"void HandleCommanderVerb\(Player\* requester, std::string_view args\)\s*\{")
        self.assertIn("SetReplySink(&lines)", run)
        self.assertIn("Dispatch(requester, rest)", run)
        self.assertIn("SetReplySink(nullptr)", run)
        self.assertLess(run.index("SetReplySink(nullptr)"), run.index("addon::Send(requester, line)"))
        self.assertIn("TortoiseBots::player::cmdr::RegisterAddonVerbsCommander();", self.scripts)

    def test_one_builder_two_transports(self):
        emit = function_body(self.handler, r"void Emit\(Player\* player, Outcome const& outcome\)\s*\{")
        self.assertIn("Say(player, line)", emit)
        self.assertIn("addon::pure::AckLine(outcome.intent, outcome.scope, outcome.count, outcome.detail)", emit)
        self.assertIn("addon::pure::ErrLine(outcome.intent, outcome.code, outcome.message)", emit)
        # One wire line per answer: the ACK/ERR is built once, in Emit.
        self.assertEqual(self.handler.count("AckLine("), 1)
        self.assertEqual(self.handler.count("ErrLine("), 1)
        self.assertIn("struct Outcome", self.handler)

    def test_the_required_unit_cases_are_named(self):
        for case in (
            "bind_refuses_foreign_member_not_lead", "valid_remote_and_inparty_bind", "no_lead_name_usage",
            "six_names_usage", "raid_word_unsupported", "remote_off_when_RemoteCommander_0",
            "inparty_on_with_selfclear_only", "battleground_refused_for_caller_or_lead", "already_bound_refused",
            "lead_not_found_or_not_a_bot", "lead_not_grouped_refused", "raid_group_refused",
            "caller_in_lead_party_needs_inparty", "inparty_shape_needs_caller_in_party",
            "named_bot_not_in_party_refused", "lead_does_not_lead_its_party", "inparty_caller_does_not_lead",
            "remote_party_with_player_refused", "inparty_unnamed_bot_refused", "owner_of_all_includes_lead",
            "bind_accepts_the_callers_hire_inparty", "remote_bind_refuses_the_callers_hire",
            "remote_bind_refuses_a_delisted_hire", "hire_does_not_cover_other_rows_or_other_hirers",
            "bind_refuses_a_hire_that_is_already_ending",
            "gm_owner_rows_pass", "foreign_member_refused_after_owner_rows",
            "battleground_wins_over_already_bound", "caller_in_party_wins_over_not_leader",
            "unnamed_bot_wins_over_owner", "every_refusal_has_a_stable_code_and_text",
            "unbind_reports_the_hold_that_really_happened", "unbind_says_an_incomplete_release",
            "unbind_holds_only_a_lead_it_released",
        ):
            self.assertIn(f"case: {case}", self.unit, f"missing case {case}")
        # The failing case comes first, before any other block.
        self.assertLess(self.unit.index("case: bind_refuses_foreign_member_not_lead"),
                        self.unit.index("case: valid_remote_and_inparty_bind"))

    def test_docs_list_the_round(self):
        doc = read(ROOT / "docs" / "play" / "commands" / "commander.md")
        self.assertIn("## Player Commander", doc)
        for needle in (".bot commander bind", ".bot commander unbind", ".bot commander status", "not-yours",
                       "already-bound", "unnamed-bot", "hire-ending", "hire-in-party", "AiPlayerbot.RemoteCommander"):
            self.assertIn(needle, doc)
        commands = read(ROOT / "forever" / "docs" / "TB-COMMANDS.md")
        section = commands.split("## 1a. `.bot` (players)", 1)[1].split("\n## ", 1)[0]
        for needle in (".bot commander bind", ".bot commander unbind", ".bot commander status"):
            self.assertIn(needle, section)
        addon = read(ROOT / "docs" / "play" / "commands" / "addon.md")
        self.assertIn("`commander", addon)


MUTANTS = [
    ("hire-fact-dropped",
     "return member.hireOfCaller && member.verdict == Verdict::NotYours;",
     "return false;"),
    # a hire whose end is already queued taken in anyway: the drain deletes it on a later tick, after the bind was written
    ("ending-hire-bound",
     "if (facts.members[i].hireOfCaller && facts.members[i].pendingDismissal)",
     "if (false)"),
    ("remote-hire-accepted",
     "    if (facts.inPartyWord)\n        return nullptr;\n    for (std::size_t i = 0; i < facts.members.size(); ++i)\n        if (facts.members[i].hireOfCaller)",
     "    for (std::size_t i = 0; i < facts.members.size(); ++i)\n        if (facts.members[i].hireOfCaller)"),
    ("owner-check-lead-only",
     "for (std::size_t i = 0; i < facts.members.size(); ++i)\n        if (!MemberOwned(facts.members[i]))",
     "for (std::size_t i = 1; i < facts.members.size(); ++i)\n        if (!MemberOwned(facts.members[i]))"),
    ("bg-check-dropped", "if (facts.callerInBg || facts.leadInBg)", "if (false)"),
    ("remote-gate-uses-inparty",
     "RC::BindingKind const kind = facts.inPartyWord ? RC::BindingKind::InParty : RC::BindingKind::Remote;",
     "RC::BindingKind const kind = facts.inPartyWord ? RC::BindingKind::InParty : RC::BindingKind::InParty;"),
    ("unnamed-bot-skipped", "if (facts.inPartyWord && facts.unnamedBotInParty)", "if (false)"),
    ("already-bound-dropped", "if (facts.callerAlreadyBound)", "if (false)"),
    ("unbind-claims-a-refused-hold", "switch (facts.stay)", "switch (StayOutcome::Queued)"),
    ("unbind-acks-a-kept-row", "    if (facts.rowKept)\n        lines.push_back", "    if (false)\n        lines.push_back"),
    ("unbind-holds-a-reassigned-lead", "case StayOutcome::Elsewhere:", "case StayOutcome::Queued:"),
]


def run_unit(header_text):
    """Compile the real unit test against `header_text`; True when every check passes."""
    with tempfile.TemporaryDirectory() as tmp:
        holder = Path(tmp) / "host" / "player"
        holder.mkdir(parents=True)
        (holder / "TbPlayerCommanderPure.h").write_text(header_text)
        exe = Path(tmp) / "test_player_commander"
        built = subprocess.run(["g++", "-std=c++17", "-O0", "-I", tmp, "-I", str(SRC), "-I", str(ROOT), str(TEST), "-o", str(exe)],
                               capture_output=True, text=True)
        if built.returncode != 0:
            return False, built.stderr
        ran = subprocess.run([str(exe)], capture_output=True, text=True)
        return ran.returncode == 0, ran.stdout


if __name__ == "__main__":
    if os.environ.get("PLAYER_CMDR_MUTATE") == "1":
        header = read(PURE)
        ok, out = run_unit(header)
        if not ok:
            print(f"ERROR: the unmutated header fails its own test:\n{out}", file=sys.stderr)
            sys.exit(1)
        survivors = []
        for name, original, mutant in MUTANTS:
            if header.count(original) != 1:
                print(f"ERROR: {name}: anchor found {header.count(original)} times, expected 1", file=sys.stderr)
                sys.exit(1)
            passed, _ = run_unit(header.replace(original, mutant, 1))
            if passed:
                survivors.append(name)
            else:
                print(f"MUTATION CAUGHT: {name}")
        if survivors:
            print(f"ERROR: mutations survived: {survivors}", file=sys.stderr)
            sys.exit(1)
        sys.exit(0)
    unittest.main()
