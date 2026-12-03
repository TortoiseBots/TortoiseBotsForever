#!/usr/bin/env python3
"""Wiring checks for reviving away from the camp that killed the bot.

The corpse-revive safety count uses a hostile creature's aggro radius, not
melee range, so a ghost does not revive inside a pack; and a free pool bot
under resurrection sickness starts no new fight.

Run:
  python3 forever/tools/test_revive_safety_wiring.py
  python3 forever/tools/test_revive_safety_wiring.py --mutate   # must FAIL
"""
import pathlib
import sys
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
MUTATE = False


def read(rel):
    text = (ROOT / rel).read_text(encoding="utf-8")
    if MUTATE:
        text = text.replace("creature->GetAttackDistance(bot)", "creature->GetMeleeRange(bot)")
    return text


class TestReviveSafety(unittest.TestCase):
    def test_aggro_count_uses_aggro_radius(self):
        src = read("ai/playerbot/WorldPosition.cpp")
        body = src[src.index("uint32 WorldPosition::getUnitsAggro"):]
        body = body[:body.index("return count;")]
        self.assertIn("creature->HasReactState(REACT_AGGRESSIVE) && creature->IsHostileTo(bot)", body)
        self.assertIn("creature->GetAttackDistance(bot)", body)

    def test_sick_free_bot_starts_no_fight(self):
        src = read("ai/playerbot/strategy/actions/ChooseTargetActions.cpp")
        revenge = src.index("if (isRevenge)")
        sick = src.index("bot->HasAura(SPELL_ID_PASSIVE_RESURRECTION_SICKNESS) && sRandomBotFacade.IsFreeBot(bot)")
        self.assertLess(revenge, sick)

    def test_healer_revive_takes_sickness_off_a_bot(self):
        for rel in ("ai/playerbot/strategy/actions/ReviveFromCorpseAction.cpp", "forever/src/host/TbPoolHelpers.h"):
            src = read(rel)
            self.assertIn('GetBoolDefault("TortoiseBots.World.BotResurrectionSickness", false)', src)
            self.assertIn("bot->RemoveAurasDueToSpell(SPELL_ID_PASSIVE_RESURRECTION_SICKNESS)", src)


if __name__ == "__main__":
    if "--mutate" in sys.argv:
        MUTATE = True
        sys.argv.remove("--mutate")
    unittest.main()
