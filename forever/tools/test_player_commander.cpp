// Standalone test of the player commander rule (forever/src/host/player/TbPlayerCommanderPure.h, TBF #300 rounds R1 and R1b):
//   g++ -std=c++17 -O1 -Wall -Wextra -I forever/src -I . forever/tools/test_player_commander.cpp -o /tmp/test_player_commander
//
// The cases are the spec's R1 list: the refusal table in its order (one block each, plus the pairs where an earlier row must
// win), the two gates, the owner rule over every member, and the failing case the round exists for: a Remote party whose
// LEAD is owned but whose third member is a pool bot answers `not-yours` naming it. R1b adds the hire cases: a companion the
// caller hired passes the owner row (lead or member), but only in the `inparty` shape; the Remote shape refuses it
// `hire-in-party`, a hire whose end is already queued answers `hire-ending` in both shapes, and another player's hire and an
// in-run hire are still refused.
#include "host/player/TbPlayerCommanderPure.h"

#include <cstdio>
#include <utility>
#include <vector>
#include <string>

namespace c = TortoiseBots::player::cmdr;
namespace p = TortoiseBots::player;

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

namespace
{
p::Verdict const Owned = p::Verdict::Allowed;
p::Verdict const Pool = p::Verdict::NotYours;

// A valid Remote bind: the tank leads a party of four, every member the caller's own character, the caller outside it.
c::BindFacts Remote()
{
    c::BindFacts f;
    f.gates.remoteCommander = true;
    f.leadName = "Mtank";
    f.nameCount = 1;
    f.leadFound = true;
    f.leadIsBot = true;
    f.leadGrouped = true;
    f.leadLeadsParty = true;
    f.partySize = 4;
    f.members = {
        { "Mtank", Owned, false, false, false, "" },
        { "Mheal", Owned, false, false, false, "" },
        { "Mdps1", Owned, false, false, false, "" },
        { "Mdps2", Owned, false, false, false, "" },
    };
    return f;
}

// A valid InParty bind: the caller leads a party of five with the tank bot and three named bots in it.
c::BindFacts InParty()
{
    c::BindFacts f = Remote();
    f.inPartyWord = true;
    f.gates.remoteCommander = false;
    f.gates.dungeonSelfClear = true;
    f.nameCount = 4;
    f.partySize = 5;
    f.callerInLeadParty = true;
    f.callerLeadsParty = true;
    return f;
}

bool Refused(c::BindFacts const& f, c::BindRefusal expected, char const* code)
{
    c::BindDecision const decision = c::JudgeBind(f);
    if (decision.refusal != expected || decision.code != code)
    {
        std::printf("FAIL expected %d/%s, got %d/%s (%s)\n", int(expected), code, int(decision.refusal),
            decision.code.c_str(), decision.text.c_str());
        return false;
    }
    return true;
}
}

int main()
{
    // THE FAILING CASE (the round's mutation target): a Remote party where only a NON-LEAD member is another account's bot.
    // The owner rule must walk every member, not stop at the lead.
    // case: bind_refuses_foreign_member_not_lead
    {
        c::BindFacts f = Remote();
        f.members[2].verdict = Pool;                    // a pool bot in the lead's party
        CHECK(!c::OwnerOfAll(f));
        c::BindDecision const decision = c::JudgeBind(f);
        CHECK(decision.refusal == c::BindRefusal::NotOwned);
        CHECK(decision.code == "not-yours");
        CHECK(decision.name == "Mdps1");
        CHECK(decision.text.find("Mdps1") != std::string::npos);
        CHECK(decision.text.find("not one of your characters") != std::string::npos);
    }

    // A valid bind in both shapes is accepted with no code and no text.
    // case: valid_remote_and_inparty_bind
    {
        c::BindDecision const remote = c::JudgeBind(Remote());
        CHECK(remote.refusal == c::BindRefusal::None);
        CHECK(remote.code.empty());
        c::BindDecision const inparty = c::JudgeBind(InParty());
        CHECK(inparty.refusal == c::BindRefusal::None);
    }

    // Row 1: no lead name, and more than five names.
    // case: no_lead_name_usage
    {
        c::BindFacts f = Remote();
        f.nameCount = 0;
        f.leadName.clear();
        CHECK(Refused(f, c::BindRefusal::Usage, "usage"));
    }

    // case: six_names_usage
    {
        c::BindFacts f = Remote();
        f.nameCount = 6;
        CHECK(Refused(f, c::BindRefusal::Usage, "usage"));
        f.nameCount = 5;                                // five is the ceiling
        CHECK(c::DecideBind(f) == c::BindRefusal::None);
    }

    // Row 2: the `raid` word, before any switch and any world fact.
    // case: raid_word_unsupported
    {
        c::BindFacts f = Remote();
        f.raidWord = true;
        f.gates.remoteCommander = false;                // still row 2, not row 3
        CHECK(Refused(f, c::BindRefusal::Unsupported, "unsupported"));
    }

    // Row 3: the shape's own switch.
    // case: remote_off_when_RemoteCommander_0
    {
        c::BindFacts f = Remote();
        f.gates.remoteCommander = false;
        f.gates.dungeonSelfClear = true;
        CHECK(Refused(f, c::BindRefusal::Disabled, "disabled"));
        c::BindDecision const decision = c::JudgeBind(f);
        CHECK(decision.text.find("AiPlayerbot.RemoteCommander = 0") != std::string::npos);
    }

    // case: inparty_on_with_selfclear_only
    {
        c::BindFacts f = InParty();
        f.gates.dungeonSelfClear = true;
        CHECK(c::DecideBind(f) == c::BindRefusal::None);
        f.gates.dungeonSelfClear = false;               // neither key: the in-party shape is off too
        CHECK(Refused(f, c::BindRefusal::Disabled, "disabled"));
    }

    // Row 4: a battleground or arena.
    // case: battleground_refused_for_caller_or_lead
    {
        c::BindFacts f = Remote();
        f.callerInBg = true;
        CHECK(Refused(f, c::BindRefusal::Battleground, "battleground"));
        f = Remote();
        f.leadInBg = true;
        CHECK(Refused(f, c::BindRefusal::Battleground, "battleground"));
    }

    // Row 5: one binding per commander.
    // case: already_bound_refused
    {
        c::BindFacts f = Remote();
        f.callerAlreadyBound = true;
        CHECK(Refused(f, c::BindRefusal::AlreadyBound, "already-bound"));
    }

    // Row 6: the lead must be an online host bot.
    // case: lead_not_found_or_not_a_bot
    {
        c::BindFacts f = Remote();
        f.leadFound = false;
        CHECK(Refused(f, c::BindRefusal::NotFound, "not-found"));
        f = Remote();
        f.leadIsBot = false;
        CHECK(Refused(f, c::BindRefusal::NotABot, "not-a-bot"));
    }

    // Row 7: the lead is in no party (and a Remote party of one has nothing to command).
    // case: lead_not_grouped_refused
    {
        c::BindFacts f = Remote();
        f.leadGrouped = false;
        f.partySize = 0;
        CHECK(Refused(f, c::BindRefusal::NotGrouped, "not-grouped"));
        f = Remote();
        f.partySize = 1;
        CHECK(Refused(f, c::BindRefusal::NotGrouped, "not-grouped"));
    }

    // Row 8: a raid group, or more than five characters.
    // case: raid_group_refused
    {
        c::BindFacts f = Remote();
        f.partyIsRaid = true;
        CHECK(Refused(f, c::BindRefusal::Raid, "raid"));
        f = Remote();
        f.partySize = 6;
        CHECK(Refused(f, c::BindRefusal::Raid, "raid"));
    }

    // Row 9: Remote, but the caller stands in the lead's party.
    // case: caller_in_lead_party_needs_inparty
    {
        c::BindFacts f = Remote();
        f.callerInLeadParty = true;
        CHECK(Refused(f, c::BindRefusal::InParty, "in-party"));
        CHECK(c::JudgeBind(f).text.find("Add inparty") != std::string::npos);
    }

    // Row 10: the caller is not in the party (InParty shape), or a named bot is elsewhere.
    // case: inparty_shape_needs_caller_in_party
    {
        c::BindFacts f = InParty();
        f.callerInLeadParty = false;
        CHECK(Refused(f, c::BindRefusal::NotInParty, "not-in-party"));
    }

    // case: named_bot_not_in_party_refused
    {
        c::BindFacts f = InParty();
        f.namedNotInParty = "Mheal";
        CHECK(Refused(f, c::BindRefusal::NotInParty, "not-in-party"));
        CHECK(c::JudgeBind(f).text.find("Mheal") != std::string::npos);
    }

    // Row 11: the leader of the party is somebody else.
    // case: lead_does_not_lead_its_party
    {
        c::BindFacts f = Remote();
        f.leadLeadsParty = false;
        CHECK(Refused(f, c::BindRefusal::NotLeader, "not-leader"));
    }

    // case: inparty_caller_does_not_lead
    {
        c::BindFacts f = InParty();
        f.callerLeadsParty = false;
        CHECK(Refused(f, c::BindRefusal::NotLeader, "not-leader"));
    }

    // Row 12: a Remote party holding another real player.
    // case: remote_party_with_player_refused
    {
        c::BindFacts f = Remote();
        f.otherPlayerInRemoteParty = true;
        CHECK(Refused(f, c::BindRefusal::PlayerInParty, "player-in-party"));
        // InParty allows other real players: only their bots are refused (row 14).
        c::BindFacts inparty = InParty();
        inparty.otherPlayerInRemoteParty = false;
        CHECK(c::DecideBind(inparty) == c::BindRefusal::None);
    }

    // Row 13: InParty and a bot of the party was not named.
    // case: inparty_unnamed_bot_refused
    {
        c::BindFacts f = InParty();
        f.unnamedBotInParty = true;
        CHECK(Refused(f, c::BindRefusal::UnnamedBot, "unnamed-bot"));
    }

    // Row 14: the owner rule over the lead too; an in-run bot keeps Decide's own code.
    // case: owner_of_all_includes_lead
    {
        c::BindFacts f = Remote();
        f.members[0].verdict = Pool;
        CHECK(!c::OwnerOfAll(f));
        CHECK(Refused(f, c::BindRefusal::NotOwned, "not-yours"));
        CHECK(c::JudgeBind(f).name == "Mtank");
        f.members[0].verdict = p::Verdict::InRun;
        CHECK(Refused(f, c::BindRefusal::NotOwned, "in-run"));
    }

    // A companion the caller HIRED passes the owner rows exactly as an owned character does (owner decision 2026-11-26):
    // the hire ledger's recorded hirer is the caller, so Decide answers not-yours (the hire account is not the caller's
    // Battle.net account) and the hire fact is what the rule accepts. The in-party shape is the one that takes it: there
    // the caller stays in the party the companion lives in. It holds for the lead and for a member.
    // case: bind_accepts_the_callers_hire_inparty
    {
        c::BindFacts f = InParty();
        f.members[1].verdict = Pool;
        f.members[1].hireOfCaller = true;
        CHECK(c::MemberOwned(f.members[1]));
        CHECK(c::OwnerOfAll(f));
        CHECK(c::DecideBind(f) == c::BindRefusal::None);

        c::BindFacts hiredLead = InParty();
        hiredLead.members[0].verdict = Pool;               // the hired tank leads
        hiredLead.members[0].hireOfCaller = true;
        CHECK(c::OwnerOfAll(hiredLead));
        CHECK(c::DecideBind(hiredLead) == c::BindRefusal::None);
    }

    // The Remote shape never takes a hire, the lead included: a Remote party is made by leaving the lead's party, and the
    // hire lifecycle reads that departure as a dismissal (the companion is logged off and its character deleted).
    // case: remote_bind_refuses_the_callers_hire
    {
        c::BindFacts f = Remote();
        f.members[1].verdict = Pool;
        f.members[1].hireOfCaller = true;
        CHECK(c::OwnerOfAll(f));                            // the owner row itself has no objection...
        c::BindDecision const decision = c::JudgeBind(f);
        CHECK(decision.refusal == c::BindRefusal::HireOutOfParty);
        CHECK(decision.code == "hire-in-party");
        CHECK(decision.name == "Mheal");
        CHECK(decision.text.find("Mheal") != std::string::npos);
        CHECK(decision.text.find("companion you hired") != std::string::npos);
        CHECK(decision.text.find("inparty") != std::string::npos);

        c::BindFacts hiredLead = Remote();
        hiredLead.members[0].verdict = Pool;
        hiredLead.members[0].hireOfCaller = true;
        CHECK(Refused(hiredLead, c::BindRefusal::HireOutOfParty, "hire-in-party"));
        CHECK(c::JudgeBind(hiredLead).name == "Mtank");
    }

    // A bind a hire has already left the ledger for is no hire any more: the owner row refuses the companion as another
    // account's character, so a Remote bind is answered not-yours rather than accepted.
    // case: remote_bind_refuses_a_delisted_hire
    {
        c::BindFacts f = Remote();
        f.members[1].verdict = Pool;                        // hireOfCaller false: the ledger no longer names the caller
        CHECK(Refused(f, c::BindRefusal::NotOwned, "not-yours"));
    }

    // The hire fact covers the not-yours row only: a hire inside a running run is refused with Decide's own code, and one
    // hire of another player stays not-yours. Neither reads as the caller's just because some member is a hire.
    // case: hire_does_not_cover_other_rows_or_other_hirers
    {
        c::BindFacts f = Remote();
        f.members[1].verdict = Pool;
        f.members[1].hireOfCaller = true;
        f.members[2].verdict = p::Verdict::InRun;          // a hire of the caller, in a run
        f.members[2].hireOfCaller = true;
        c::BindDecision const decision = c::JudgeBind(f);
        CHECK(decision.refusal == c::BindRefusal::NotOwned);
        CHECK(decision.code == "in-run");
        CHECK(decision.name == "Mdps1");

        c::BindFacts other = Remote();
        other.members[2].verdict = Pool;                   // another player's hire: no hire fact for this caller
        CHECK(!c::OwnerOfAll(other));
        CHECK(Refused(other, c::BindRefusal::NotOwned, "not-yours"));
        CHECK(c::JudgeBind(other).name == "Mdps1");
    }

    // A companion the caller hired whose end is already queued is refused in both shapes, the lead included: it was removed
    // from its group, and the dismissal drain deletes it on a later tick whatever party it stands in by then (the drain reads
    // the hire record, never the group). The bind would be followed by the deletion, so it must not be written.
    // case: bind_refuses_a_hire_that_is_already_ending
    {
        c::BindFacts f = InParty();
        f.members[1].verdict = Pool;
        f.members[1].hireOfCaller = true;
        f.members[1].pendingDismissal = true;
        CHECK(c::MemberOwned(f.members[1]));                // the owner row passes it: the ending hire is its own row
        c::BindDecision const decision = c::JudgeBind(f);
        CHECK(decision.refusal == c::BindRefusal::HireEnding);
        CHECK(decision.code == "hire-ending");
        CHECK(decision.name == "Mheal");
        CHECK(decision.text.find("Mheal") != std::string::npos);
        CHECK(decision.text.find("already ending") != std::string::npos);

        c::BindFacts lead = InParty();
        lead.members[0].verdict = Pool;
        lead.members[0].hireOfCaller = true;
        lead.members[0].pendingDismissal = true;
        CHECK(Refused(lead, c::BindRefusal::HireEnding, "hire-ending"));

        c::BindFacts remote = Remote();
        remote.members[2].verdict = Pool;
        remote.members[2].hireOfCaller = true;
        remote.members[2].pendingDismissal = true;
        CHECK(Refused(remote, c::BindRefusal::HireEnding, "hire-ending"));   // before hire-in-party: it is ending at all

        // The hire fact alone is not the row: a hire queued for dismissal that is NOT the caller's is refused by the owner row,
        // and an ordinary hire of the caller with no queued end binds as before (the case above).
        c::BindFacts other = Remote();
        other.members[1].verdict = Pool;
        other.members[1].pendingDismissal = true;           // hireOfCaller false: another player's hire
        CHECK(Refused(other, c::BindRefusal::NotOwned, "not-yours"));
    }

    // case: gm_owner_rows_pass
    // A GameMaster's rows arrive as Allowed from Decide (its GM pass, test_player_auth.cpp), so the pure rule sees a plain
    // valid bind: no owner refusal of its own.
    {
        c::BindFacts f = Remote();
        CHECK(c::OwnerOfAll(f));
        CHECK(c::DecideBind(f) == c::BindRefusal::None);
    }

    // Row 15: the ownership guard, with its own two codes.
    // case: foreign_member_refused_after_owner_rows
    {
        c::BindFacts f = Remote();
        f.members[1].foreign = true;
        f.members[1].foreignCode = "foreign-bot";
        c::BindDecision const decision = c::JudgeBind(f);
        CHECK(decision.refusal == c::BindRefusal::Foreign);
        CHECK(decision.code == "foreign-bot");
        CHECK(decision.name == "Mheal");
        f.members[1].foreignCode = "foreign-lead";
        CHECK(c::JudgeBind(f).code == "foreign-lead");
        // An owned-but-elsewhere bot passes the owner rule, so the guard is what refuses it.
        CHECK(c::OwnerOfAll(f));
    }

    // ---- the pairs where an earlier row must win ----

    // Row 4 beats row 5: standing in a battleground is said before "you already command".
    // case: battleground_wins_over_already_bound
    {
        c::BindFacts f = Remote();
        f.callerInBg = true;
        f.callerAlreadyBound = true;
        CHECK(Refused(f, c::BindRefusal::Battleground, "battleground"));
    }

    // Row 9 beats row 11: "add inparty" is the useful answer even when the lead is not the leader.
    // case: caller_in_party_wins_over_not_leader
    {
        c::BindFacts f = Remote();
        f.callerInLeadParty = true;
        f.leadLeadsParty = false;
        CHECK(Refused(f, c::BindRefusal::InParty, "in-party"));
    }

    // Row 13 beats row 14: an unnamed party bot is the shape's fault, not the owner's.
    // case: unnamed_bot_wins_over_owner
    {
        c::BindFacts f = InParty();
        f.unnamedBotInParty = true;
        f.members[3].verdict = Pool;
        CHECK(Refused(f, c::BindRefusal::UnnamedBot, "unnamed-bot"));
    }

    // Every refusal answers a non-empty code and player text, and the code is a lower-case dashed word (the stable words
    // the docs and the addon read), never an account.
    // case: every_refusal_has_a_stable_code_and_text
    {
        std::vector<c::BindFacts> const fixtures = [&]
        {
            std::vector<c::BindFacts> out;
            c::BindFacts f = Remote(); f.nameCount = 0; out.push_back(f);
            f = Remote(); f.raidWord = true; out.push_back(f);
            f = Remote(); f.gates.remoteCommander = false; out.push_back(f);
            f = Remote(); f.callerInBg = true; out.push_back(f);
            f = Remote(); f.callerAlreadyBound = true; out.push_back(f);
            f = Remote(); f.leadFound = false; out.push_back(f);
            f = Remote(); f.leadIsBot = false; out.push_back(f);
            f = Remote(); f.leadGrouped = false; out.push_back(f);
            f = Remote(); f.partyIsRaid = true; out.push_back(f);
            f = Remote(); f.callerInLeadParty = true; out.push_back(f);
            f = InParty(); f.callerInLeadParty = false; out.push_back(f);
            f = Remote(); f.leadLeadsParty = false; out.push_back(f);
            f = Remote(); f.otherPlayerInRemoteParty = true; out.push_back(f);
            f = InParty(); f.unnamedBotInParty = true; out.push_back(f);
            f = Remote(); f.members[0].verdict = Pool; out.push_back(f);
            f = Remote(); f.members[0].verdict = Pool; f.members[0].hireOfCaller = true; out.push_back(f);
            f = Remote(); f.members[0].verdict = Pool; f.members[0].hireOfCaller = true; f.members[0].pendingDismissal = true; out.push_back(f);
            f = Remote(); f.members[0].foreign = true; f.members[0].foreignCode = "foreign-lead"; out.push_back(f);
            return out;
        }();
        for (c::BindFacts const& f : fixtures)
        {
            c::BindDecision const decision = c::JudgeBind(f);
            CHECK(decision.refusal != c::BindRefusal::None);
            CHECK(!decision.code.empty());
            CHECK(!decision.text.empty());
            for (char ch : decision.code)
                CHECK((ch >= 'a' && ch <= 'z') || ch == '-');
            CHECK(decision.text.find("account") == std::string::npos);
            CHECK(decision.text.find('@') == std::string::npos);
        }
    }

    // The unbind's answer says what really happened: a hold that was refused is not reported as a group that holds, and the
    // player is given the command that still works (the binding is gone, so a second unbind retries nothing).
    // case: unbind_reports_the_hold_that_really_happened
    {
        c::UnbindFacts f;
        f.leadName = "Mtank";
        f.released = 4;
        std::vector<std::string> const held = c::UnbindLines(f);
        CHECK(held.size() == 1);
        CHECK(held[0].find("ok you no longer command Mtank's group") != std::string::npos);
        CHECK(held[0].find("holds where it stands") != std::string::npos);
        // The lead's engine refused the stay order: the release stands, the hold does not.
        f.stay = c::StayOutcome::Refused;
        f.stayCode = "no-engine";
        f.stayDetail = "the bot has no running engine (`.tb engine <bot> on`)";
        std::vector<std::string> const refused = c::UnbindLines(f);
        CHECK(refused.size() == 1);
        CHECK(refused[0].find("you no longer command Mtank's group") != std::string::npos);
        CHECK(refused[0].find("holds where it stands") == std::string::npos);
        CHECK(refused[0].find("no-engine") != std::string::npos);
        CHECK(refused[0].find("no running engine") != std::string::npos);
        CHECK(refused[0].find(".bot stay Mtank") != std::string::npos);
        // No lead in the world: nothing could be told to hold.
        f.stay = c::StayOutcome::NoLead;
        f.stayCode.clear();
        f.stayDetail.clear();
        std::vector<std::string> const gone = c::UnbindLines(f);
        CHECK(gone.size() == 1);
        CHECK(gone[0].find("not in the world") != std::string::npos);
        CHECK(gone[0].find("holds where it stands") == std::string::npos);
    }

    // A release whose stored row's DELETE is not confirmed (it failed, or the database never answered) is not answered as a success: the
    // human text drops the "ok" and says the release is incomplete, and the caller has the wire text for its ERR. A complete release says neither.
    // case: unbind_says_an_incomplete_release
    {
        c::UnbindFacts f;
        f.leadName = "Mtank";
        f.released = 3;
        f.rowKept = true;
        std::vector<std::string> const lines = c::UnbindLines(f);
        CHECK(lines.size() == 2);
        CHECK(lines[0].find("ok ") == std::string::npos);
        CHECK(lines[0].find("you no longer command Mtank's group") != std::string::npos);
        CHECK(lines[1].find("incomplete") != std::string::npos);
        CHECK(lines[1].find("not confirmed") != std::string::npos);
        CHECK(lines[1].find("restart") != std::string::npos);
        CHECK(c::UnbindKeptText().find("not confirmed") != std::string::npos);
        f.rowKept = false;
        std::vector<std::string> const done = c::UnbindLines(f);
        CHECK(done.size() == 1);
        CHECK(done[0].find("ok you no longer command Mtank's group") != std::string::npos);
        CHECK(done[0].find("incomplete") == std::string::npos);
    }

    // The hold order goes only to a lead the release really took: one another commander holds now is reported as theirs, and no
    // stay is claimed for it. (The host reads the two facts with cmd::life::MayHoldAfterRelease.)
    // case: unbind_holds_only_a_lead_it_released
    {
        c::UnbindFacts f;
        f.leadName = "Mtank";
        f.released = 2;
        f.stay = c::StayOutcome::Elsewhere;
        std::vector<std::string> const lines = c::UnbindLines(f);
        CHECK(lines.size() == 1);
        CHECK(lines[0].find("you no longer command Mtank's group") != std::string::npos);
        CHECK(lines[0].find("not under your command") != std::string::npos);
        CHECK(lines[0].find("no hold order") != std::string::npos);
        CHECK(lines[0].find("holds where it stands") == std::string::npos);
        CHECK(lines[0].find(".bot stay") == std::string::npos);
    }

    std::printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail == 0 ? 0 : 1;
}
