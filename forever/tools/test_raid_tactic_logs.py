"""The raid moves that log nothing on a live check, and the stacked-spread heading (#664/#666 live checks of 0331b6fc8).

The live reruns could not judge most raid rows because the moves wrote no line: the Magmadar spread step, the BWL
step-outs, the Living Bomb run-out (flee_on_aura 20475 and the raid bomb runout), and the boss position. Each now writes
one FiveMan tactic line through the throttled helper (TacticNoteDue, tested in tools/test_boss_tactics_policy.cpp), so
the log shows them without one line per bot per tick.

The same rerun saw four ranged bots at 0.0 yd from each other with DungeonRunBossSpread on: both spread paths took a
fixed heading for bots on one point. Both now ask SpreadAwayAngle (tested in tools/test_combat_spread_policy.cpp).

hypeer's rerun of e7028972 (#664/#666 comments): Garr's hold_kill and one_at_a_time rows (the Firesworn) wrote no line
either; they now write throttled `hold-kill` / `one-at-a-time` lines. The raid knobs are read only from aiplayerbot.conf,
never worldserver.conf.d: the config docs say so.

Run: python3 -m unittest forever/tools/test_raid_tactic_logs.py
"""
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
SLICE = (ROOT / "forever/src/slice/SliceBossTactics.cpp").read_text(encoding="utf-8")
BWL = (ROOT / "forever/src/slice/SliceBlackwingLair.cpp").read_text(encoding="utf-8")
HOST = (ROOT / "forever/src/host/TbRaidReactions.cpp").read_text(encoding="utf-8")
STAND_H = (ROOT / "ai/playerbot/BossTacticsStand.h").read_text(encoding="utf-8")
DPS = (ROOT / "ai/playerbot/strategy/values/DpsTargetValue.cpp").read_text(encoding="utf-8")
CONF_DOCS = [(ROOT / p).read_text(encoding="utf-8") for p in ("docs/play/boss-tactics.md", "docs/server/configuration.md",
             "docs/server/config-keys.md", "forever/conf/aiplayerbot.conf.dist")]


def body(text, signature):
    start = text.index(signature)
    brace = text.index("{", start)
    depth = 0
    for i in range(brace, len(text)):
        if text[i] == "{":
            depth += 1
        elif text[i] == "}":
            depth -= 1
            if depth == 0:
                return text[brace:i + 1]
    raise AssertionError("no body for " + signature)


class RaidTacticLogs(unittest.TestCase):
    def test_throttled_line_keeps_the_five_man_prefix(self):
        helper = body(SLICE, "void NoteEvery(")
        self.assertIn('"FiveMan tactic bot=%s map=%u rule=%s target=%u %s"', helper)
        self.assertIn("TacticNoteDue(", helper)
        self.assertIn("std::lock_guard<std::mutex>", helper)
        self.assertIn("void NoteBossTacticEvery(Player* bot, char const* rule, Unit* target, std::string const& detail);",
                      STAND_H)

    def test_spread_step_logs_after_the_move(self):
        execute = body(SLICE, "bool BossTacticsSpreadSlotAction::Execute(")
        self.assertLess(execute.index("move.Run(x,y,z)"), execute.index('NoteEvery(bot,"spread"'))

    def test_bwl_step_outs_log_after_the_move(self):
        for action in ("bool RazorgoreBackOffAction::Execute(", "bool BroodlordMoveAwayAction::Execute("):
            execute = body(BWL, action)
            self.assertLess(execute.index('"bwl_step_out"'), execute.index("NoteStepOut("), action)
        self.assertIn('NoteBossTacticEvery(bot, "step-out", boss, buf);', body(BWL, "void NoteStepOut("))

    def test_living_bomb_runouts_log(self):
        flee = body(SLICE, "bool BossTacticsFleeAction::Execute(")
        self.assertLess(flee.index("RunOutFromGroup(*this,ai,bot,radius,true)"), flee.index('NoteEvery(bot,"flee-on-aura"'))
        self.assertIn('"bomb-runout"', HOST)
        self.assertIn('optIn ? "spread-optin" : "raid-spread"', HOST)

    def test_boss_position_logs_once_per_boss(self):
        scan = body(SLICE, "BossTacticsFight ScanBossTactics(")
        self.assertIn('NoteEvery(bot,"boss-pos",boss,buf,TortoiseBots::guid::Key(boss->GetGUID()))', scan)
        # Computed only on a fresh scan: the cached return comes first.
        self.assertLess(scan.index("return cache.fight;"), scan.index('"boss-pos"'))

    def test_no_raid_move_logs_unthrottled(self):
        for rule in ("spread", "step-out", "flee-on-aura", "bomb-runout", "raid-spread", "boss-pos"):
            for text in (SLICE, BWL, HOST):
                self.assertNotRegex(text, r'\bNote\(bot,"%s"' % re.escape(rule))


class GarrRowLogs(unittest.TestCase):
    """hypeer's rerun of e7028972 (#664/#666): Garr's hold_kill and one_at_a_time rows wrote no line."""

    def test_hold_kill_action_logs_each_outcome(self):
        execute = body(SLICE, "bool BossTacticsHoldKillAction::Execute(")
        self.assertEqual(execute.count('NoteEvery(bot,"hold-kill",held,'), 3)
        self.assertLess(execute.index('"drop"'), execute.index("DropTarget(ai,bot);"))

    def test_free_dps_skip_of_the_held_boss_logs(self):
        held = body(DPS, "bool HeldDpsTarget(")
        self.assertIn('NoteBossTacticEvery(bot, holdRow ? "hold-kill" : "gate-hold", unit, "skip");', held)
        self.assertLess(held.index("bool const leave = DpsLeavesAlone("), held.index('"skip"'))

    def test_one_at_a_time_hold_logs_the_pick(self):
        held = body(DPS, "bool HeldDpsTarget(")
        paced = held[held.index("if (pacedRow)"):held.index("if (ordered)")]
        self.assertIn('NoteBossTacticEvery(bot, "one-at-a-time", unit, buf);', paced)
        self.assertLess(paced.index("OneAtATimeHolds(pick,"), paced.index('"one-at-a-time"'))

    def test_garr_lines_are_throttled(self):
        for text in (SLICE, DPS):
            for rule in ("hold-kill", "one-at-a-time", "gate-hold"):
                self.assertNotRegex(text, r'\bNote\(bot,\s*"%s"' % re.escape(rule))


class RaidKnobsLiveInAiplayerbotConf(unittest.TestCase):
    def test_docs_say_conf_d_sets_nothing(self):
        for text in CONF_DOCS:
            self.assertIn("worldserver.conf.d", text)
            self.assertIn("RaidReactions", text)

class StackedSpreadHeading(unittest.TestCase):
    def test_boss_spread_has_no_fixed_heading(self):
        dest = body(SLICE, "bool SpreadDestination(")
        self.assertIn("SpreadAwayAngle(", dest)
        self.assertNotIn("dx=1.0f;dy=0.0f;", dest)

    def test_raid_spread_has_no_atan2_zero_heading(self):
        self.assertIn("ai::SpreadAwayAngle(bot->GetPositionX() - nearest->GetPositionX(),", HOST)
        self.assertNotIn("nearPos.GetAngleTo(botPos)", HOST)


if __name__ == "__main__":
    unittest.main()
