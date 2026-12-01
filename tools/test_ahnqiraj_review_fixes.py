"""Regression guards for the Ahn'Qiraj review findings.

The Viscidus globs are passive and the boss can be invisible, so the shared
kill_first scan needs a passive-add path while combat lasts. The Viscidus
spread row must also be ranged-only and its seats must not fight it.

Run: python3 -m unittest tools.test_ahnqiraj_review_fixes
"""
import math
import pathlib
import sys
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))

from forever.tools.test_boss_tactics_ahnqiraj import SQL, _commentless, insert_rows  # noqa: E402

POLICY = ROOT / "ai/playerbot/BossTacticsPolicy.h"
TACTICS = ROOT / "forever/src/slice/SliceBossTactics.cpp"


class AhnQirajReviewFixes(unittest.TestCase):
    def test_passive_glob_scan_keeps_encounter_context(self):
        policy = POLICY.read_text()
        tactics = TACTICS.read_text()
        self.assertIn("PassiveKillFirstCandidate(", policy)
        self.assertIn('"possible targets no los"', tactics)
        self.assertIn("PassiveKillFirstCandidate(bot->IsInCombat(),bot->IsValidAttackTarget(unit),unit->IsAlive()", tactics)
        self.assertIn("PassiveKillFirstTarget(ai,bot,pick)", tactics)
        self.assertIn("PassiveKillFirstAdd(row.map,row.bossEntry,row.targetEntry)", tactics)
        self.assertIn("ViscidusEncounterActive(bot)", tactics)
        self.assertIn('"attackers","possible targets no los"', tactics)
        self.assertIn("!ai->IsRanged(member)", tactics)

    def test_viscidus_spread_is_ranged_only_and_uses_one_distance(self):
        tactics = TACTICS.read_text()
        self.assertGreaterEqual(tactics.count("BossSpreadSlotApplies(ai->IsRanged(bot)"), 2)
        self.assertIn("SpreadDestinationCentre(spread,bot->GetCombatReach(),member->GetCombatReach(),2.0f)", tactics)
        self.assertIn("!SpreadSlotClear(yd,BossSpreadYd(ai,bot,0.0f))", tactics)

    def test_viscidus_ranged_and_healer_seats_do_not_fight_the_spread(self):
        rows = insert_rows(_commentless(SQL.read_text()), "ai_boss_stand")
        seats = [(float(row["x"]), float(row["y"])) for row in rows
                 if int(row["boss_entry"]) == 15299 and row["role"] in ("ranged", "healer")]
        self.assertGreaterEqual(len(seats), 7)
        for i in range(len(seats)):
            for j in range(i + 1, len(seats)):
                # The trigger reads GetDistance2d, which subtracts 1.5 yd of reach from each player.
                self.assertGreaterEqual(math.hypot(seats[i][0] - seats[j][0], seats[i][1] - seats[j][1]), 13.0,
                                        "Viscidus spread seats %d and %d are closer than 10 yd measured" % (i, j))


if __name__ == "__main__":
    unittest.main()
