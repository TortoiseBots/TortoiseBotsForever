"""A crowd sidestep must not cancel a running cast.

Live evidence: a hired mage answered `.bot service <mage> portal <id>` with ok, the 9.9 s portal
cast started (CAST_OK, PREPARE), and 3.6 s later `move out of collision` ran its MoveTo. Every
move interrupts a running non-melee cast (MovementAction::MoveTo2 calls InterruptSpell), so the
spell failed with reason 63 (SPELL_FAILED_INTERRUPTED) and no portal game object ever spawned;
the party bots had nothing to follow.

The decision rule already exists (ai/playerbot/CastKeepsRunningPolicy.h, MoveBlockedByCast);
the missing piece the live run proved is the call site. This test pins that call site and the
wiring that keeps it live in the slice build:
  - MoveOutOfCollisionAction::isUseful asks ai::MoveBlockedByCast for a non-hazard move while
    a non-melee cast is in progress,
  - the collision action is registered in the generated slice context,
  - NonCombatStrategy still schedules it on the collision trigger,
  - MovementAction::MoveTo2 still interrupts an in-progress cast (the reason the guard is
    required, not cosmetic).

Run:
  python3 tools/test_collision_move_waits_for_cast_wiring.py
"""
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
MOVEMENT_ACTIONS = (ROOT / "ai/playerbot/strategy/actions/MovementActions.cpp").read_text()
NON_COMBAT_STRATEGY = (ROOT / "ai/playerbot/strategy/generic/NonCombatStrategy.cpp").read_text()
SLICE_CONTEXT = (ROOT / "forever/src/slice/SliceAiObjectContext.cpp").read_text()

COLLISION_BODY = "bool MoveOutOfCollisionAction::isUseful()"
MOVE_TO_BODY = " bool MovementAction::MoveTo2(const WorldPosition& endPos"


def block(text, name):
    """The braces-matched body of the first definition of `name`."""
    start = text.index(name)
    open_at = text.index("{", start)
    depth = 0
    for i in range(open_at, len(text)):
        if text[i] == "{":
            depth += 1
        elif text[i] == "}":
            depth -= 1
            if depth == 0:
                return text[open_at:i + 1]
    raise AssertionError("unbalanced body of " + name)


class CollisionMoveWaitsForCastTest(unittest.TestCase):
    def setUp(self):
        self.collision = block(MOVEMENT_ACTIONS, COLLISION_BODY)

    def test_the_sidestep_asks_the_cast_rule(self):
        self.assertIn("ai::MoveBlockedByCast(", self.collision)

    def test_the_rule_reads_a_running_non_melee_cast(self):
        # The exact expression the cast gate uses: channeled and auto-repeat casts excluded.
        self.assertIn("bot->IsNonMeleeSpellCast(false, true, true)", self.collision)

    def test_the_sidestep_is_not_a_hazard_escape(self):
        # A hazard still interrupts the cast; a crowd overlap does not.
        match = re.search(r"ai::MoveBlockedByCast\([^;]*,\s*(true|false)\s*\)", self.collision, re.DOTALL)
        self.assertIsNotNone(match, "MoveBlockedByCast call with an explicit hazard flag not found")
        self.assertEqual(match.group(1), "false")

    def test_the_guard_runs_before_the_action_acts(self):
        # isUseful is the engine gate for both reaction passes and explicit runs; the guard must be
        # part of it, not only a comment.
        guard = self.collision.index("ai::MoveBlockedByCast(")
        collision_value = self.collision.index('AI_VALUE2(bool, "collision", "self target")')
        self.assertLess(guard, collision_value)

    def test_a_move_still_interrupts_a_running_cast(self):
        move_to = block(MOVEMENT_ACTIONS, MOVE_TO_BODY)
        self.assertIn("ai->InterruptSpell(", move_to)
        self.assertIn("bot->IsNonMeleeSpellCast(", move_to)

    def test_the_collision_action_is_live_in_the_slice_build(self):
        self.assertIn('creators["move out of collision"]', SLICE_CONTEXT)

    def test_the_non_combat_kit_still_schedules_the_sidestep(self):
        self.assertIn('"collision"', NON_COMBAT_STRATEGY)
        self.assertIn('new NextAction("move out of collision"', NON_COMBAT_STRATEGY)


if __name__ == "__main__":
    unittest.main()
