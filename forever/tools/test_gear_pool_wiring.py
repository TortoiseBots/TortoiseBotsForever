#!/usr/bin/env python3
"""Wiring pins for the pool-bot item-level window and pool rules (issue #350, `forever/src/host/gear/TbGearPoolPure.h`).

The pure rules live in `TbGearPoolPure.h` (checked by `forever/tools/test_gear_pool_pure.cpp`); these pins prove the
live half uses them:
  * the spawn kit and the top-up both take the item-level window from `PoolGearWindow`, not `GearItemLevelCap`;
  * a slot with nothing in the band widens with `PoolWindowWidenedMin` down to the bracket floor;
  * every generated-gear path asks `SourceGateAllowsAtLevel`, so a quest-only reward above the bot's level is out;
  * the source index skips seasonal quests and holiday items, and records the quest-only level;
  * `.tb gear show` reads out the bot's average item level.

Run:
  python3 -m unittest forever/tools/test_gear_pool_wiring.py
  python3 forever/tools/test_gear_pool_wiring.py --mutate   # must FAIL (exit non-zero)
"""
import pathlib
import sys
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
GEAR_GEN = (ROOT / "forever/src/host/gear/TbGearGen.cpp").read_text()
GEAR_GEN_H = (ROOT / "forever/src/host/gear/TbGearGen.h").read_text()
SOURCE = (ROOT / "forever/src/host/gear/TbGearSourceTier.cpp").read_text()
SOURCE_H = (ROOT / "forever/src/host/gear/TbGearSourceTier.h").read_text()
POOL_PURE = (ROOT / "forever/src/host/gear/TbGearPoolPure.h").read_text()
AUTOGEAR = (ROOT / "forever/src/host/TbAutogear.cpp").read_text()
PARTY = (ROOT / "forever/src/host/TbPartyState.cpp").read_text()


def body(text, start, end):
    i = text.index(start)
    return text[i:text.index(end, i + len(start))]


def check_window(src):
    seed = body(src, "GearSetOutcome SeedGearForTarget(", "\nGearSetOutcome SetGearForTarget(")
    for needle in (
        "PoolGearWindow(level, sPlayerbotAIConfig.randomGearMaxItemLevelAboveLevel",
        "win.maxIlvl",
        "PoolWindowWidenedMin(curMin, ai::LevelBracketForLevel(level).minItemLevel)",
        "c.itemLevel < minIlvl",
    ):
        if needle not in seed:
            raise AssertionError("SeedGearForTarget missing: %s" % needle)
    if "GearItemLevelCap(level," in seed:
        raise AssertionError("SeedGearForTarget still uses the level + 1 ceiling")

    topup = body(src, "GearSetOutcome TopUpGearForTarget(", "\nGearSetOutcome SeedGearForTarget(")
    for needle in (
        "PoolGearWindow(level, sPlayerbotAIConfig.randomGearMaxItemLevelAboveLevel",
        "win.maxIlvl",
        "PoolWindowWidenedMin(curMin, ai::LevelBracketForLevel(level).minItemLevel)",
        "c.itemLevel < curMin",
    ):
        if needle not in topup:
            raise AssertionError("TopUpGearForTarget missing: %s" % needle)
    if "GearItemLevelCap(level," in topup:
        raise AssertionError("TopUpGearForTarget still uses the level + 1 ceiling")

    # The window itself: item level = required level + 5 below 60, the owner's key at 60.
    for needle in (
        "kPoolIlvlOverLevel = 5;",
        "kPoolIlvlWindow = 8;",
        "kPoolIlvlWidenStep = 4;",
        ": GearItemLevelCap(level, aboveLevel, globalMax)",
    ):
        if needle not in POOL_PURE:
            raise AssertionError("TbGearPoolPure.h missing: %s" % needle)


def check_level_gate(src, autogear_src):
    for name in ("SeedGearForTarget", "TopUpGearForTarget"):
        fn = body(src, "GearSetOutcome %s(" % name, "\nGearSetOutcome " if name == "TopUpGearForTarget" else "\nGearSetOutcome SetGearForTarget(")
        if "SourceGateAllowsAtLevel(c.itemId, level)" not in fn:
            raise AssertionError("%s must ask SourceGateAllowsAtLevel" % name)
    set_fn = body(src, "GearSetOutcome SetGearForTarget(", "\n}\n")
    if set_fn.count("SourceGateAllowsAtLevel(") != 2:
        raise AssertionError("SetGearForTarget must gate the ranked list and the preferred replacements by level")
    if "SourceGateAllowsAtLevel(c.itemId, level)" not in autogear_src:
        raise AssertionError("RunAutogearPass must ask SourceGateAllowsAtLevel")
    if "bool SourceGateAllowsAtLevel(uint32 itemId, uint32 botLevel);" not in SOURCE_H:
        raise AssertionError("TbGearSourceTier.h must declare SourceGateAllowsAtLevel")


def check_source_rules(source):
    for needle in (
        "QuestSortIsSeasonal(quest->GetZoneOrSort())",
        "GetHolidayID()",
        "questOnlyLevel",
        "otherSource",
        "GetClassicQuestLevel()",
        "GetClassicMinLevel()",
        "quest-only",
        "seasonal quests skipped",
        "holiday",
    ):
        if needle not in source:
            raise AssertionError("TbGearSourceTier.cpp missing: %s" % needle)
    if "GetClassicQuestLevel() > 0" not in source:
        raise AssertionError("the quest level rule must prefer GetClassicQuestLevel")


def check_show(party_src):
    show = body(party_src, 'if (verb == "show")', 'if (verb != "upgrade")')
    for needle in (
        'S("verb", "avg")',
        'N("avg_ilvl10"',
        "MeanItemLevelX10(",
        "EQUIPMENT_SLOT_BODY",
        "EQUIPMENT_SLOT_TABARD",
    ):
        if needle not in show:
            raise AssertionError("`.tb gear show` missing: %s" % needle)


class GearPoolWiring(unittest.TestCase):
    def test_seed_and_topup_use_the_window(self):
        check_window(GEAR_GEN)

    def test_level_gate_on_every_generator(self):
        check_level_gate(GEAR_GEN, AUTOGEAR)

    def test_source_index_rules(self):
        check_source_rules(SOURCE)

    def test_show_reads_the_average(self):
        check_show(PARTY)

    def test_seed_signature_is_stable(self):
        self.assertIn("GearSetOutcome SeedGearForTarget(Player* target, uint32 levelArg);", GEAR_GEN_H)


if __name__ == "__main__":
    if "--mutate" in sys.argv:
        try:
            check_window(GEAR_GEN.replace("PoolGearWindow(level,", "GearItemLevelCap(level,"))
        except AssertionError:
            print("MUTATION CAUGHT: pool window")
            sys.exit(0)
        print("ERROR: pool window mutation survived", file=sys.stderr)
        sys.exit(1)
    unittest.main()
