#!/usr/bin/env python3
"""The milestone gear table is generated, shipped and fired.

Pins the data file against its generator, the shipped AiPlayerbot.GearProgressionSystem
rows against that data, the action's registration in the slice context, and the
maintenance row that fires it on the equipment audit.

Run: python3 -m unittest forever/tools/test_gear_progression_wiring.py
"""
import pathlib
import sys
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "forever" / "tools"))
import gen_gear_progression as gen  # noqa: E402

CONF = ROOT / "forever/conf/aiplayerbot.conf.dist"
SLICE_CONTEXT = ROOT / "forever/src/slice/SliceAiObjectContext.cpp"
MAINTENANCE = ROOT / "ai/playerbot/strategy/generic/MaintenanceStrategy.cpp"
ACTION = ROOT / "ai/playerbot/strategy/actions/UpdateGearAction.cpp"
EQUIP = ROOT / "ai/playerbot/strategy/actions/EquipAction.cpp"
POLICY = ROOT / "runtime/policy/gear/GearProgressionPolicy.h"


def read(path):
    return path.read_text(encoding="utf-8")


class GearProgressionTableIsShipped(unittest.TestCase):
    def test_the_data_file_matches_its_generator(self):
        table = gen.rows()
        bands, loaded = gen.load(gen.OUT)
        self.assertEqual(bands, {i: band for i, band in enumerate(gen.BANDS)})
        self.assertEqual(loaded, table)
        self.assertEqual(len(table), 6 * 28 * 19)

    def test_every_row_is_in_the_shipped_config(self):
        bands, table = gen.load(gen.OUT)
        conf = read(CONF)
        for phase, (low, high) in bands.items():
            self.assertIn("AiPlayerbot.GearProgressionSystem.%d.MinItemLevel = %d" % (phase, low), conf)
            self.assertIn("AiPlayerbot.GearProgressionSystem.%d.MaxItemLevel = %d" % (phase, high), conf)
        for (phase, class_id, spec, slot), item in table.items():
            self.assertIn("AiPlayerbot.GearProgressionSystem.%d.%d.%d.%d = %d"
                          % (phase, class_id, spec, slot, item), conf)

    def test_no_row_names_an_item_that_is_not_a_forever_id(self):
        # Every id comes through gear-replacements.csv, which is the Forever mapping of TB's sets.
        forever_ids = set()
        for line in (ROOT / "forever/data/waterys/gear-replacements.csv").read_text(encoding="utf-8").splitlines()[1:]:
            cols = line.split(",")
            if len(cols) > 6 and cols[6].isdigit():
                forever_ids.add(int(cols[6]))
        _, table = gen.load(gen.OUT)
        unknown = {item for item in table.values() if item and item not in forever_ids}
        self.assertEqual(unknown, set())

    def test_the_action_and_its_gate_exist(self):
        policy = read(POLICY)
        self.assertIn("bool GearProgressionEligible(", policy)
        self.assertIn("GearProgressionPhase(", policy)
        action = read(ACTION)
        for needle in ("gearProgressionSystemEnabled", "randomGearProgression",
                       "gearProgressionSystemItems", "GearProgressionItemAllowed",
                       "isRealPlayer_Helper", "IsInGroup_Helper", "EquipGearItemForSlot"):
            self.assertIn(needle, action)

    def test_the_slice_context_registers_it(self):
        self.assertIn('creators["update gear"]', read(SLICE_CONTEXT))
        self.assertIn("ai/playerbot/strategy/actions/UpdateGearAction.cpp",
                      read(ROOT / "forever/SLICE-W4.txt"))

    def test_the_maintenance_audit_fires_it(self):
        text = read(MAINTENANCE)
        start = text.index('"equipment audit",')
        row = text[start:text.index("NULL)))", start)]
        self.assertIn('new NextAction("update gear"', row)

    def test_the_loot_audit_leaves_the_set_alone(self):
        # The table pass runs before the loot audit in the same five-minute tick:
        # without this gate a bag upgrade would swap pieces back out of the set.
        equip = read(EQUIP)
        start = equip.index("bool EquipUpgradesAction::Execute(")
        body = equip[start:start + 4000]
        self.assertIn("GearProgressionEligible(", body)
        self.assertIn("ExplicitEquipOrderFlag()", body)
        self.assertIn('#include "../../../../runtime/policy/gear/GearProgressionPolicy.h"', equip)


if __name__ == "__main__":
    unittest.main()
