#!/usr/bin/env python3
"""Wiring pins and mutations for `.bot goto <bot>`.

The core calls cannot run without a server, so these tests pin where the handler stands, that it borrows the one teleport path and
the `.bot summon` ownership rule, which keys it reads and what the player is told; the decision order itself is reached through
forever/tools/test_player_goto.cpp. With PLAYER_GOTO_MUTATE=1 (run on the build VM) each mutation of the pure header is compiled with
the real unit test and must turn it red:
  ownership-branch-dropped   a stranger's bot allowed
  in-run-branch-dropped      a bot inside a running dungeon run allowed
  disabled-branch-dropped    the server switch ignored
  hire-branch-dropped        a hire of the caller's refused
  combat-order-dropped       the caller's combat state skipped
  dead-order-dropped         the caller's death skipped
  flight-order-dropped       the caller's taxi skipped
  teleporting-order-dropped  the caller's pending teleport skipped
  trip-pending-ignored       a second request while a trip is in the air allowed
  bot-battleground-ignored   going into a battleground the bot stands in allowed
  cooldown-ignored           the wait ignored
  cost-ignored               a fee the caller cannot pay ignored
  arrival-ignored            a landing on the destination never counted
  travelling-written-off     a trip still in the air written off as refused
  refusal-charged            a refused arrival charged the fee
  refund-on-arrival          an arrival refunding the fee
  admission-ignored          the destination's map admission not counted as the arrival
  mail-fallback-dropped      a purse that cannot take the refund losing it
  mailed-worded-as-returned  the mail refund told as a purse refund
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
TEST = TOOLS / "test_player_goto.cpp"
HANDLER = r"bool HandleGoto\(Player\* player, Caller const& caller, OwnerScope const& scope, std::string_view tail\)\s*\{"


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
        self.cpp = read(PLAYER / "TbPlayerCmd.cpp")
        self.pure = read(PLAYER / "TbPlayerGotoPure.h")
        self.auth = read(PLAYER / "TbPlayerAuthPure.h")
        self.cfg_cpp = read(ROOT / "ai" / "playerbot" / "PlayerbotAIConfig.cpp")
        self.cfg_h = read(ROOT / "ai" / "playerbot" / "PlayerbotAIConfig.h")
        self.conf = read(ROOT / "forever" / "conf" / "aiplayerbot.conf.dist")
        self.unit = read(TEST)

    def test_dispatch_and_help(self):
        dispatch = function_body(self.cpp, r"bool Dispatch\(Player\* player, std::string_view rest\)\s*\{")
        self.assertIn('if (verb == "goto")', dispatch)
        self.assertIn("HandleGoto(player, caller, scope, AfterFirstWord(rest))", dispatch)
        help_body = function_body(self.cpp, r"bool HandleHelp\(Player\* player, Caller const& caller\)")
        self.assertIn(".bot goto <bot>", help_body)

    def test_one_teleport_path_source_is_the_caller(self):
        # The caller travels to the bot through the shared teleport, never Player::TeleportTo: map, instance, group and the
        # core's entry question stay TeleportBotNextTo's (TbH4.cpp), the same copy `.tb tele` and `.bot summon` use.
        handler = function_body(self.cpp, HANDLER)
        self.assertIn("h4::TeleportBotNextTo(player, bot, false, rec)", handler)
        self.assertNotIn("TeleportTo(", strip_comments(handler))
        hdr = read(SRC / "host" / "TbH4.h")
        self.assertIn("bool TeleportBotNextTo(Player* source, Player* dest, bool revive, h3::Rec& rec);", hdr)

    def test_ownership_is_the_summon_rule(self):
        handler = function_body(self.cpp, HANDLER)
        self.assertIn("Decide(caller, facts, Tier::Owner)", handler)
        # A hire's character sits on a module hire account, so it is the caller's when the hire's DURABLE record names the caller.
        # The runtime master binding is not authorization: a stranger's group invite can adopt a bot as its master.
        self.assertIn("HireLifecycle::Instance().GetMaster(bot->GetGUID())", handler)
        self.assertIn("hireMaster.GetCounter() == caller.guid", handler)
        self.assertIn("hiredByCaller", handler)
        self.assertNotIn("facts.master", handler)
        self.assertNotIn("IsHired(bot->GetGUID())", handler)

    def test_player_and_bot_state_are_read(self):
        handler = function_body(self.cpp, HANDLER)
        for needle in ("player->IsInCombat()", "!player->IsAlive()", "player->IsInFlight()", "player->IsBeingTeleported()",
                       "in.tripPending = ", "player->InBattleground()", "bot->InBattleground()"):
            self.assertIn(needle, handler)
        # The teleport happens only after the pure decision said None.
        self.assertIn("DecideGoto(", handler)
        self.assertLess(handler.index("DecideGoto("), handler.index("h4::TeleportBotNextTo("))

    def test_the_fee_is_taken_before_the_teleport_and_the_trip_is_recorded(self):
        # A far teleport answers "started" before the client has loaded the map, and the worldport answer can still refuse the
        # instance and send the caller to its bind. The exact fee is therefore taken before the teleport starts, so no later
        # balance change can make the landing collect less, and the record keeps the destination and that paid fee.
        handler = function_body(self.cpp, HANDLER)
        self.assertIn("SummonCooldownLeft(", handler)          # the same pure wait rule `.bot summon` uses
        self.assertIn("NowMs()", handler)                      # 64-bit monotonic, no getMSTime wrap
        tele = handler.index("h4::TeleportBotNextTo(")
        self.assertLess(handler.index("SummonCooldownLeft("), tele)
        debit = handler.index("player->ModifyMoney(-static_cast<int64>(fee))")
        self.assertLess(debit, tele)                                        # the fee is taken before the trip can start
        self.assertLess(handler.index("if (refusal != GotoRefusal::None)"), debit)   # and never for a refused command
        refused = handler.index("if (!started)")
        self.assertLess(tele, refused)
        self.assertIn("player->ModifyMoney(static_cast<int64>(fee))", handler[refused:])   # a refused start returns it
        record = handler.index("GotoTrips()[")
        self.assertLess(refused, record)
        self.assertIn("in.tripPending = GotoTrips()", handler)
        self.assertIn("player->GetTeleportDest()", handler)    # the core's own destination record
        self.assertIn("pending.paidCopper = fee", handler)
        self.assertNotIn("GotoStamps()[", handler)             # the wait is stamped by the settlement, not the start

    def test_a_save_settles_the_trip_before_the_character_is_written(self):
        # The core completes a pending far transfer and saves the character before it calls OnPlayerLogout, and SaveToDB writes the
        # teleport destination for a same-map trip still waiting for its client answer. Settlement therefore runs in OnSave, ahead of
        # that write; the logout hook only drops a record a save-less logout left behind.
        save = function_body(self.cpp, r"void OnSave\(Player\* player\) override\s*\{")
        self.assertIn("SettleGotoTripFor(player, true, false)", save)
        logout = function_body(self.cpp, r"void OnLogout\(Player\* player\) override\s*\{")
        self.assertIn("ForgetGotoTrip(player->GetGUID())", logout)
        self.assertNotIn("ModifyMoney(", logout)               # money moves before the save, never after it
        tick = function_body(self.cpp, r"void SettleGotoTrips\(\)\s*\{")
        self.assertIn("SettleGotoTripFor(player, false, true)", tick)   # the tick and the save share one settlement
        self.assertIn("SettleGotoTrips();", self.cpp)                   # and the world tick runs it

    def test_settlement_keeps_or_returns_the_paid_fee_once(self):
        settle = function_body(self.cpp, r"bool SettleGotoTripFor\(Player\* player, bool landed, bool announce\)\s*\{")
        self.assertIn("SettleGotoTrip(", settle)
        self.assertIn("TripRefundCopper(", settle)
        self.assertNotIn("ModifyMoney(-", settle)              # never debits at the landing: the fee was taken at the start
        self.assertIn("player->ModifyMoney(static_cast<int64>(refund))", settle)
        self.assertIn("GotoStamps()[guid] = NowMs();", settle)
        self.assertIn("GotoTrips().erase(it)", settle)
        # The stamp sits in the arrival branch, and only a refusal returns money.
        arrived = settle.index("outcome == TripOutcome::Arrived")
        self.assertLess(arrived, settle.index("GotoStamps()["))
        self.assertLess(settle.index("TripRefundCopper("), settle.index("ModifyMoney("))
        self.assertIn('"arrival-refused"', settle)                     # a landing elsewhere is told to the caller
        self.assertNotIn('"trip-timeout"', settle)                     # a trip is never written off on a guess
        self.assertNotIn("Expired", settle)
        tick = function_body(self.cpp, r"void SettleGotoTrips\(\)\s*\{")
        self.assertIn("ObjectAccessor::FindConnectedPlayer(", tick)     # still sees a player whose far teleport is in the air
        self.assertIn("SettleGotoTripFor(player, false, true)", tick)

    def test_config_keys_and_fallbacks(self):
        # The switch and its two companions are engine keys (aiplayerbot.conf): the member receives the read, and the handler
        # consumes each member, so forever/tools/gen_aiplayerbot_conf.py advertises them (docs/server/config-keys.md).
        self.assertIn('GetBoolDefault("AiPlayerbot.PlayerGotoOwnBot", false)', self.cfg_cpp)
        self.assertIn('GetIntDefault("AiPlayerbot.PlayerGotoOwnBotCooldown", 0)', self.cfg_cpp)
        self.assertIn('GetIntDefault("AiPlayerbot.PlayerGotoOwnBotCostCopper", 0)', self.cfg_cpp)
        for member in ("bool playerGotoOwnBot", "uint32 playerGotoOwnBotCooldown", "uint32 playerGotoOwnBotCostCopper"):
            self.assertIn(member, self.cfg_h)
        for member in ("sPlayerbotAIConfig.playerGotoOwnBot", "sPlayerbotAIConfig.playerGotoOwnBotCooldown",
                       "sPlayerbotAIConfig.playerGotoOwnBotCostCopper"):
            self.assertIn(member, self.cpp)
        for key in ("AiPlayerbot.PlayerGotoOwnBot = 0", "AiPlayerbot.PlayerGotoOwnBotCooldown = 0",
                    "AiPlayerbot.PlayerGotoOwnBotCostCopper = 0"):
            self.assertIn(key, self.conf)
        census = read(ROOT / "docs" / "server" / "config-keys.md")
        for key in ("AiPlayerbot.PlayerGotoOwnBot", "AiPlayerbot.PlayerGotoOwnBotCooldown",
                    "AiPlayerbot.PlayerGotoOwnBotCostCopper"):
            self.assertIn(key, census)

    def test_refusal_codes_and_messages(self):
        for code in ("not-a-bot", "not-yours", "in-run", "disabled", "in-combat", "dead", "in-flight", "teleporting",
                     "trip-pending", "battleground", "on-cooldown", "poor"):
            self.assertIn(f'"{code}"', self.pure, f"refusal code {code} missing")
        for function in ("GotoRefusal DecideGoto(", "char const* CodeOf(", "std::string TextOf("):
            self.assertIn(function, self.pure)
        # Every enumerator is answered by both switches (an empty message never reaches the player).
        for enumerator in ("None", "NotABot", "NotYours", "InRun", "Disabled", "InCombat", "Dead", "InFlight",
                           "Teleporting", "TripPending", "Battleground", "OnCooldown", "Poor"):
            self.assertGreaterEqual(self.pure.count(f"GotoRefusal::{enumerator}:"), 2, enumerator)

    def test_the_pure_rule_is_core_free(self):
        for line in self.pure.splitlines():
            if line.strip().startswith("#include"):
                invalid = line.strip().startswith('#include "') and "TbPlayerAuthPure.h" not in line
                self.assertFalse(invalid, f"TbPlayerGotoPure.h includes a core header: {line.strip()}")

    def test_required_cases_are_named(self):
        for case in ("own_bot_allowed", "gm_owner_verdict_allows", "stranger_refused_not_yours", "not_a_bot_refused",
                     "in_run_refused", "disabled_refuses_own_bot", "refusal_order_combat_dead_flight",
                     "battleground_either_side_refused", "cooldown_before_cost", "cost_free_exact_and_short",
                     "hired_by_master_allowed", "hire_stranger_and_run_refused", "every_refusal_has_a_message",
                     "trip_pending_refuses_duplicate", "settle_arrival_settles_once",
                     "settle_refusal_returns_the_exact_fee", "settle_never_writes_off_a_travelling_trip",
                     "near_trip_arrives_without_a_map_change"):
            self.assertIn(f"case: {case}", self.unit, f"missing case {case}")

    def test_player_docs(self):
        manual = read(ROOT / "docs" / "play" / "commands" / "README.md")
        self.assertIn(".bot goto <bot>", manual)
        roster = read(ROOT / "docs" / "play" / "commands" / "roster-and-hiring.md")
        self.assertIn("## Go to", roster)
        self.assertIn(".bot goto <CharacterName>", roster)
        self.assertIn("trip-pending", roster)          # a second trip while one is in the air
        self.assertIn("taken when the trip starts", roster)   # the fee is reserved before the teleport, not at the landing
        self.assertIn("returned", roster)              # a refusal gives the exact fee back
        for key in ("AiPlayerbot.PlayerGotoOwnBot", "AiPlayerbot.PlayerGotoOwnBotCooldown",
                    "AiPlayerbot.PlayerGotoOwnBotCostCopper"):
            self.assertIn(key, roster)
        settings = read(ROOT / "docs" / "server" / "settings" / "party.md")
        for key in ("AiPlayerbot.PlayerGotoOwnBot", "AiPlayerbot.PlayerGotoOwnBotCooldown",
                    "AiPlayerbot.PlayerGotoOwnBotCostCopper"):
            self.assertIn(key, settings)
        commands_doc = read(ROOT / "forever" / "docs" / "TB-COMMANDS.md")
        section = commands_doc.split("## 1a. `.bot` (players)", 1)[1].split("\n## ", 1)[0]
        for needle in (".bot goto", "PlayerGotoOwnBot", "battleground", "on-cooldown", "not-yours", "trip-pending",
                       "arrival-refused"):
            self.assertIn(needle, section)


MUTANTS = [
    ("ownership-branch-dropped",
     "    if (!yours)\n        return GotoRefusal::NotYours;\n", ""),
    ("in-run-branch-dropped",
     "    if (facts.ownership == Verdict::InRun)\n        return GotoRefusal::InRun;\n", ""),
    ("disabled-branch-dropped",
     "    if (!facts.enabled)\n        return GotoRefusal::Disabled;\n", ""),
    ("hire-branch-dropped",
     "bool const yours = facts.ownership == Verdict::Allowed || facts.hiredByCaller;",
     "bool const yours = facts.ownership == Verdict::Allowed;"),
    ("combat-order-dropped",
     "    if (facts.inCombat)\n        return GotoRefusal::InCombat;\n", ""),
    ("dead-order-dropped",
     "    if (facts.dead)\n        return GotoRefusal::Dead;\n", ""),
    ("flight-order-dropped",
     "    if (facts.inFlight)\n        return GotoRefusal::InFlight;\n", ""),
    ("teleporting-order-dropped",
     "    if (facts.teleporting)\n        return GotoRefusal::Teleporting;\n", ""),
    ("trip-pending-ignored",
     "    if (facts.tripPending)\n        return GotoRefusal::TripPending;\n", ""),
    ("bot-battleground-ignored",
     "facts.playerInBattleground || facts.botInBattleground", "facts.playerInBattleground"),
    ("cooldown-ignored",
     "    if (facts.cooldownLeftS != 0)\n        return GotoRefusal::OnCooldown;\n", ""),
    ("cost-ignored",
     "if (facts.costCopper != 0 && facts.money < facts.costCopper)", "if (false)"),
    ("arrival-ignored",
     "    if (mapId == trip.mapId && instanceId == trip.instanceId)\n        return TripOutcome::Arrived;\n", ""),
    ("travelling-written-off",
     "    if (travelling)\n        return TripOutcome::Waiting;\n",
     "    if (travelling)\n        return TripOutcome::Refused;\n"),
    ("refusal-charged",
     "return outcome == TripOutcome::Refused ? paidCopper : 0;", "return paidCopper;"),
    ("refund-on-arrival",
     "return outcome == TripOutcome::Refused ? paidCopper : 0;",
     "return outcome == TripOutcome::Arrived ? paidCopper : 0;"),
]


def run_unit(header_text, auth_text):
    """Compile the real unit test against `header_text`; True when every check passes."""
    with tempfile.TemporaryDirectory() as tmp:
        holder = Path(tmp) / "host" / "player"
        holder.mkdir(parents=True)
        (holder / "TbPlayerAuthPure.h").write_text(auth_text)
        (holder / "TbPlayerGotoPure.h").write_text(header_text)
        exe = Path(tmp) / "test_player_goto"
        built = subprocess.run(["g++", "-std=c++17", "-O0", "-I", tmp, str(TEST), "-o", str(exe)], capture_output=True, text=True)
        if built.returncode != 0:
            return False, built.stderr
        ran = subprocess.run([str(exe)], capture_output=True, text=True)
        return ran.returncode == 0, ran.stdout


if __name__ == "__main__":
    if os.environ.get("PLAYER_GOTO_MUTATE") == "1":
        header = read(PLAYER / "TbPlayerGotoPure.h")
        auth = read(PLAYER / "TbPlayerAuthPure.h")
        ok, out = run_unit(header, auth)
        if not ok:
            print(f"ERROR: the unmutated header fails its own test:\n{out}", file=sys.stderr)
            sys.exit(1)
        survivors = []
        for name, original, mutant in MUTANTS:
            if header.count(original) != 1:
                print(f"ERROR: {name}: anchor found {header.count(original)} times, expected 1", file=sys.stderr)
                sys.exit(1)
            passed, _ = run_unit(header.replace(original, mutant, 1), auth)
            if passed:
                survivors.append(name)
            else:
                print(f"MUTATION CAUGHT: {name}")
        if survivors:
            print(f"ERROR: mutations survived: {survivors}", file=sys.stderr)
            sys.exit(1)
        sys.exit(0)
    unittest.main()
