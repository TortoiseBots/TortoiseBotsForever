#!/usr/bin/env python3
"""Wiring pins for `.bot commander bind party` and a bot-led run its player keeps leading.

The bind's lead pick and leader rule run in forever/tools/test_player_commander.cpp; these tests pin where the host reads the party
for the pick, and that every bot-led run check of the party's leader asks the one rule (LeadsRunParty), so a player who binds his own
party never has to hand the lead to the tank.
"""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
COMMANDER = ROOT / "forever" / "src" / "host" / "player" / "TbPlayerCommander.cpp"
RUN = ROOT / "forever" / "src" / "host" / "run" / "TbRun.cpp"
RUN_ORDERS = ROOT / "forever" / "src" / "host" / "run" / "TbRunOrders.cpp"
RUN_CMD = ROOT / "forever" / "src" / "host" / "player" / "TbPlayerCmdRun.cpp"


def code(path):
    source = Path(path).read_text()
    source = re.sub(r"/\*.*?\*/", "", source, flags=re.S)
    return re.sub(r"//[^\n]*", "", source)


def body(source, signature):
    match = re.search(signature, source)
    if not match:
        raise AssertionError("not found: " + signature)
    start = source.index("{", match.end() - 1)
    depth = 0
    for i in range(start, len(source)):
        if source[i] == "{":
            depth += 1
        elif source[i] == "}":
            depth -= 1
            if depth == 0:
                return source[start:i + 1]
    raise AssertionError("unbalanced: " + signature)


class PartyBind(unittest.TestCase):
    def setUp(self):
        self.src = code(COMMANDER)

    def test_candidates_are_the_callers_own_party_bots(self):
        names = body(self.src, r"bool PartyBindNames\(")
        self.assertIn("player->GetGroup()", names)
        self.assertIn("BotMgr::Instance().IsBot(slot.guid)", names)
        self.assertIn("slot.guid == player->GetGUID()", names)
        # The run start's own tank read, so the bind's lead is the bot the run will give the tank role.
        self.assertIn("slice::hybrid::CanLeadRun(unsigned(bot->GetClass())) && run::IsTankMember(bot)", names)
        self.assertIn("PickPartyLead(bots, named)", names)

    def test_party_word_feeds_the_inparty_judge(self):
        bind = body(self.src, r"Outcome Bind\(Player\* player, Caller const& caller")
        self.assertRegex(bind, r'LowerWord\(words\.front\(\)\) == "party"')
        self.assertRegex(bind, r"words = std::move\(names\);\s*inPartyWord = true;")
        self.assertIn("ReadBindAttempt(player, caller, scope, words, inPartyWord, raidWord, partyWord)", bind)
        self.assertLess(bind.index("PartyBindNames("), bind.index("JudgeBind("))


class StartBindsTheParty(unittest.TestCase):
    """The start's sequence itself (bind only when the start could run, release once after every refusal) is DriveStart, driven
    through each path by forever/tools/test_player_commander.cpp (drive_start_paths). These pins hold the host to that sequence."""

    def setUp(self):
        self.src = code(RUN_CMD)
        self.handler = body(self.src, r"bool HandleRunCommand\(Player\* player, std::string_view tail\)")

    def test_every_start_runs_the_tested_sequence(self):
        self.assertRegex(self.handler, r'if \(verb == "start"\)\s*\{')
        start = self.handler[self.handler.index('if (verb == "start")'):]
        self.assertIn("DriveStart(facts, player->GetGroup() != nullptr, ops)", start)
        self.assertRegex(start, r"DriveStart\(facts, player->GetGroup\(\) != nullptr, ops\);\s*return true;")
        # The host's steps: the bind, the read back, the run's own start and the quiet release.
        self.assertIn("BindOwnParty(player, tankName)", start)
        self.assertIn("cmd::ResolveBinding(player->GetGUID(), lead, members) && cmd::BindingKindOf(player->GetGUID(), facts.kind)", start)
        self.assertIn("return StartRun(player, lead, words, autoBound);", start)
        self.assertIn("ReleaseAutoBind(player)", start)
        # The start's words are checked before a bind, so a typo binds nothing.
        self.assertIn("bool CheckWords() { return CheckStartWords(player, words); }", start)
        self.assertNotIn("Unbind(player)", start)

    def test_the_release_queues_no_order(self):
        commander = code(COMMANDER)
        release = body(commander, r"std::string ReleaseAutoBind\(Player\* player\)")
        self.assertIn("cmd::ReleasePlayerBinding(player->GetGUID(), binding)", release)
        self.assertIn("h3::QueueRekit(bot, code)", release)
        for order in ("QueueOrder", '"stay"', "Unbind("):
            self.assertNotIn(order, release)

    def test_start_run_answers_true_only_for_a_started_run(self):
        start_run = body(self.src, r"bool StartRun\(Player\* player, ObjectGuid leadGuid, std::vector<std::string> const& words, bool autoBound\)")
        returns = re.findall(r"return (true|false);", start_run)
        self.assertEqual(returns.count("true"), 1)
        self.assertTrue(start_run.rstrip().rstrip("}").rstrip().endswith("return true;"))

    def test_word_check_refuses_what_the_start_would(self):
        check = body(self.src, r"bool CheckStartWords\(Player\* player, std::vector<std::string> const& words\)")
        self.assertIn("ReadStartWords(words, true)", check)
        self.assertIn("ResolvePlan(table, start.plan,", check)
        self.assertIn("ReadFromWords(*plan, start.fromWords, from, fromValue)", check)
        start_run = body(self.src, r"bool StartRun\(Player\* player, ObjectGuid leadGuid, std::vector<std::string> const& words, bool autoBound\)")
        self.assertIn("ReadFromWords(*plan, start.fromWords, from, fromValue)", start_run)

    def test_tank_names_the_lead_only_on_a_start_that_bound(self):
        words = body(self.src, r"StartWords ReadStartWords\(std::vector<std::string> const& words, bool autoBound = false\)")
        self.assertIn("!out.playerLed && !out.tankName.empty() && !autoBound", words)


class RunLeaderRule(unittest.TestCase):
    """The rule itself (a loading screen keeps the player the party's leader) runs in forever/tools/test_run_binding.cpp
    (run_party_leader); these pins hold the host to it."""

    def test_rule_takes_the_lead_bot_or_its_binding_player(self):
        orders = code(RUN_ORDERS)
        rule = body(orders, r"bool LeadsRunParty\(Group\* group, ObjectGuid leader\)")
        self.assertIn("group->IsLeader(leader)", rule)
        self.assertIn("PartyCommanderOf(leader, commander)", rule)
        self.assertIn("LeadsRunPartyRule(true, false, facts.set && group->IsLeader(commander), facts)", rule)
        player = body(orders, r"ObjectGuid RunPartyPlayerLeader\(ObjectGuid leader\)")
        self.assertIn("PlayerMayLeadRunParty(PartyCommanderOf(leader, commander))", player)
        facts = body(orders, r"RunPartyCommander PartyCommanderOf\(ObjectGuid leader, ObjectGuid& commander\)")
        # Only an InParty binding whose lead is this bot: a Remote binding's player and a GameMaster's `.tb master` never count.
        self.assertIn("kind == RemoteCommander::BindingKind::InParty", facts)
        self.assertIn("boundLead == leader", facts)
        # The binding decides, never whether the player is in the world: a spirit release or a hearthstone must not end the run.
        for in_world in ("IsInWorld", "RealPlayersMayJoin", "FindPlayer", "InWorld("):
            self.assertNotIn(in_world, facts)
            self.assertNotIn(in_world, player)
            self.assertNotIn(in_world, rule)
        self.assertIn("!LeadsRunParty(group, lead->GetGUID())", body(orders, r"bool StartCheck\(ObjectGuid leader"))

    def test_every_bot_led_leader_check_asks_the_rule(self):
        run = code(RUN)
        start = body(run, r"StartOutcome StartRun\(Player\* leader, ai::DungeonPlan const\* plan")
        self.assertIn("!LeadsRunParty(group, leader->GetGUID())", start)
        self.assertNotIn("GetLeaderGUID() != leader->GetGUID()", start)
        tick = body(run, r"void TickRun\(RunRec& rec, uint32 nowMs\)")
        self.assertIn("!LeadsRunParty(group, rec.leader)", tick)
        self.assertNotIn("(playerLed ? rec.commander : rec.leader)", tick)
        find = body(run, r"RunRec\* RunOfGroupLeader\(ObjectGuid groupLeader\)")
        self.assertRegex(find, r"!IsPlayerLed\(\*rec\) && !Ended\(\*rec\) && RunPartyPlayerLeader\(rec->leader\) == groupLeader")
        # A bot leading the group skips that scan (the per-bot lookups ask it every tick).
        self.assertLess(find.index("BotMgr::Instance().IsBot(groupLeader)"), find.index("RunPartyPlayerLeader("))


if __name__ == "__main__":
    unittest.main()
