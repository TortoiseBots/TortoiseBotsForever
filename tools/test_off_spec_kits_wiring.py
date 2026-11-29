"""Default combat kit: every hybrid spec gets its off-spec strategy.

The kit builder calls ai::DefaultOffSpecStrategy (OffSpecPolicy.h) from the
spec branch it just built, and the helper reads
AiPlayerbot.EnableOffSpecStrategies, so a spec or role change (both re-run the
default kit) switches the off-spec kit with the spec. A feral druid gets the
cat kit's offheal only: the bear branch returns before the call, and the
under-10 leveling branch gets none.

Run: python3 -m unittest tools/test_off_spec_kits_wiring.py
"""
import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
SOURCE = (ROOT / "forever/src/slice/SliceAiFactory.cpp").read_text()


def combat_kit():
    start = SOURCE.index("void AiFactory::AddDefaultCombatStrategies")
    end = SOURCE.index("void AiFactory::AddDefaultNonCombatStrategies")
    return SOURCE[start:end]


def helper():
    start = SOURCE.index("void AddDefaultOffSpecStrategy(")
    return SOURCE[start:SOURCE.index("\n}\n", start)]


def class_block(name):
    text = combat_kit()
    start = text.index("case CLASS_%s:" % name)
    # The next class case, or the tail of the switch for the last one.
    ends = [text.find("case CLASS_", start + 1)]
    tail = text.find("\n    }\n", start)
    if tail >= 0:
        ends.append(tail)
    end = min(i for i in ends if i >= 0)
    return text[start:end]


CALL = "AddDefaultOffSpecStrategy(player, facade, combatEngine, tab)"


class OffSpecKitsWiringTest(unittest.TestCase):
    def test_helper_reads_the_config_key(self):
        body = helper()
        self.assertIn("sPlayerbotAIConfig.enableOffSpecStrategies", body)
        self.assertIn("ai::DefaultOffSpecStrategy(", body)
        self.assertIn("EffectiveRole(player, facade)", body)

    def test_kit_never_names_a_strategy_directly(self):
        body = combat_kit()
        self.assertNotIn('"offdps"', body)
        self.assertNotIn('"offheal"', body)

    def test_priest_healer_specs_and_shadow(self):
        self.assertEqual(class_block("PRIEST").count(CALL), 2)

    def test_shaman_every_spec(self):
        self.assertEqual(class_block("SHAMAN").count(CALL), 3)

    def test_paladin_holy_and_retribution_only(self):
        block = class_block("PALADIN")
        self.assertEqual(block.count(CALL), 2)
        protection = block[block.index("if (tab == 1)"):block.index("if (tab == 2)")]
        self.assertIn("return;", protection)
        self.assertNotIn(CALL, protection)

    def test_druid_cat_balance_restoration_only(self):
        block = class_block("DRUID")
        self.assertEqual(block.count(CALL), 3)
        leveling = block[block.index("if (player->GetLevel() < 10)"):block.index("if (tab == 1)")]
        self.assertNotIn(CALL, leveling)
        bear = block[block.index("if (EffectiveRole(player, facade) == static_cast<uint8>(BOT_ROLE_TANK))"):
                      block.index("dps feral")]
        self.assertIn("return;", bear)
        self.assertNotIn(CALL, bear)

    def test_warrior_tank_has_no_off_spec_case(self):
        warrior = class_block("WARRIOR")
        self.assertNotIn(CALL, warrior)

    def test_non_hybrid_classes_get_no_call(self):
        for name in ("MAGE", "ROGUE", "HUNTER", "WARLOCK"):
            self.assertNotIn(CALL, class_block(name), name)


if __name__ == "__main__":
    unittest.main()
