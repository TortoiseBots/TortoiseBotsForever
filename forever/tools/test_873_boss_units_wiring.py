#!/usr/bin/env python3
"""Wiring pins for the #873 boss-step group rule. The host tick needs a live server, so the seam is pinned in the source; the rule itself is
behaviour-tested in forever/tools/test_run_boss_units.cpp.

  1 the tick reads the step's unit rows before the policy tick and holds the boss's death evidence, so the policy cannot end a group boss step on the
    boss's corpse while a first unit is up
  2 the tick ends the step by the units after the policy tick, and the run event says the encounter state did not move
  3 the host read uses the plan's own unit rows (`boss` / `first`) against the map's spawns, and clears every boss-death proof the policy reads
"""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
SRC = ROOT / "forever" / "src" / "host"


def text(rel):
    return (SRC / rel).read_text()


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


class BossStepIsDecidedByItsUnits(unittest.TestCase):
    def test_the_tick_holds_the_evidence_before_the_policy_and_finishes_after_it(self):
        run = text("run/TbRun.cpp")
        tick = function_body(run, r"void TickRun\(RunRec& rec, uint32 nowMs\)\s*\{")
        self.assertIn("bossunitshost::ReadStepUnits(rec)", tick)
        self.assertIn("bossunitshost::HoldEvidence(facts, bossUnits)", tick)
        self.assertIn("bossunitshost::FinishStepByUnits(rec, bossStepBefore, bossUnits)", tick)
        # the rule's read and mask come before the policy decides on those facts
        self.assertLess(tick.index("bossunitshost::ReadStepUnits(rec)"), tick.index("DungeonRun::Tick(run, facts, dt)"))
        self.assertLess(tick.index("bossunitshost::HoldEvidence(facts, bossUnits)"), tick.index("DungeonRun::Tick(run, facts, dt)"))
        # and its own end comes after it
        self.assertLess(tick.index("DungeonRun::Tick(run, facts, dt)"), tick.index("bossunitshost::FinishStepByUnits"))
        self.assertIn('Note(rec, nowMs, "boss", int32(bossStepBefore), bossunits::DoneNote())', tick)

    def test_the_host_read_uses_the_plan_unit_rows_and_the_map_spawns(self):
        host = text("run/TbRunBossUnits.cpp")
        self.assertIn("CheckPlanOnMap(plan->name, map, false)", host)
        self.assertIn('unit.role == "boss"', host)
        self.assertIn('unit.role == "first"', host)
        self.assertIn("map->GetCreatureBySpawnId(spawnId)", host)
        self.assertIn("map->GetCreatureRespawnTime(spawnId) > GameTime::GetGameTime()", host)
        # the group rule applies to a boss step only
        self.assertIn("step.kind != ai::PlanStepKind::Boss", host)

    def test_every_boss_death_proof_is_held_back_for_a_group(self):
        host = text("run/TbRunBossUnits.cpp")
        body = function_body(host, r"void HoldEvidence\(DungeonRun::Facts& facts, bossunits::Facts const& units\)\s*\{")
        for field in ("bossOwnDead", "bossOwnDeadEntry", "bossDeadNearSpot", "bossDeadNearLead", "bossSearchOwnDead",
                      "bossSearchDead", "bossCorpseGuid"):
            self.assertIn(f"facts.{field}", body)
        self.assertIn("bossunits::HoldsEvidence(units)", body)

    def test_the_rule_is_slice_only(self):
        host = text("run/TbRunBossUnits.cpp")
        self.assertIn("#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1", host)
        self.assertIn("namespace bossunitshost", host)


if __name__ == "__main__":
    unittest.main()
