#!/usr/bin/env python3
"""A pinned bot's item-level cap is real, and the equip audit refuses loot above it.

The pin is the remembered gear mode (host/gear/TbGearMode.cpp) that
`.bot autogear ... ilvl=<n>` writes; BotGearService::PinnedCap answers it and
the guard in EquipAction stops an above-cap weapon or armour piece.

Run: python3 -m unittest forever/tools/test_gear_cap_wiring.py
"""
import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
EQUIP = ROOT / "ai/playerbot/strategy/actions/EquipAction.cpp"
OWNERSHIP = ROOT / "forever/src/host/TbHostOwnership.cpp"
AUTOGEAR = ROOT / "forever/src/host/TbAutogear.cpp"


def read(path):
    return path.read_text(encoding="utf-8")


def body(text, signature):
    i = text.index(signature)
    depth = 0
    for k in range(text.index("{", i), len(text)):
        if text[k] == "{":
            depth += 1
        elif text[k] == "}":
            depth -= 1
            if depth == 0:
                return text[i:k + 1]
    raise AssertionError(signature)


class PinnedCapHolds(unittest.TestCase):
    def test_the_audit_reads_the_cap_for_weapons_and_armour(self):
        text = read(EQUIP)
        start = text.index("BotGearService::Instance().PinnedCap(")
        guard = text[start:start + 400]
        self.assertIn("GetBaseItemLevel() > cap", guard)
        self.assertIn("ITEM_CLASS_WEAPON", guard)
        self.assertIn("ITEM_CLASS_ARMOR", guard)
        self.assertIn("continue", guard)

    def test_the_service_reads_the_remembered_mode(self):
        cap = body(read(OWNERSHIP), "uint32_t BotGearService::PinnedCap(")
        self.assertIn("gear::GearModeOf(guidLow).ilvlCap", cap)
        self.assertNotIn("Unported", cap)
        self.assertNotIn("return 0", cap)

    def test_the_pin_is_written_by_autogear(self):
        autogear = read(AUTOGEAR)
        self.assertIn("gear::RememberGearMode(", autogear)
        self.assertIn("parsed.ilvlCap", autogear)


if __name__ == "__main__":
    unittest.main()
