#!/usr/bin/env python3
"""Wiring: a farm plan holds its zone until a farm verdict moves it.

Walking time is not a verdict. Six r4 farm orders rotated the whole plan every
few minutes (and marked each zone unreachable for half an hour) while the bot
was still on its way, so none of them ever worked a spot. The zone changes only
on the farm rules: its searches run dry, three deaths in it, an hour worked
there without a new item, or a plan that no longer lists it.

Run: python3 -m unittest forever/tools/test_guild_order_zone_hold_wiring.py
"""
import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
FARM = (ROOT / "forever/src/host/TbHostGuildOrderFarm.cpp").read_text()
ORDERS = (ROOT / "forever/src/host/TbHostGuildOrders.cpp").read_text()
GIVEUP = (ROOT / "runtime/GuildOrderGiveUpPolicy.h").read_text()
SOURCES = (ROOT / "runtime/GuildOrderSourcesPolicy.h").read_text()


class ZoneHoldWiring(unittest.TestCase):
    def test_travel_time_never_rotates_the_plan(self):
        for gone in ("travelExpired", "NoteFarmZoneUnreachable", "FarmTripStalled",
                     "FarmTripBudgetMs", "travelBudgetMs", "travelStallSinceMs"):
            self.assertNotIn(gone, FARM)
        for gone in ("kFarmTripBudgetMinMs", "kFarmTripBudgetMaxMs", "kFarmTripStallMs",
                     "FarmTripBudgetMs", "FarmTripStalled"):
            self.assertNotIn(gone, GIVEUP)
        self.assertNotIn("FarmStoreNoteZoneUnreachable", ORDERS)
        self.assertNotIn("void NoteFarmZoneUnreachable(", ORDERS)
        self.assertNotIn("RecordFarmZoneStall", SOURCES)
        self.assertNotIn("FarmZoneStalled", SOURCES)

    def test_the_zone_switch_uses_only_farm_verdicts(self):
        start = FARM.index("bool StepTravel(")
        body = FARM[start:FARM.index("\n}\n", start)]
        self.assertIn(
            "if (zoneId == 0 || acrossSea || trigger != ZoneMoveTrigger::None || planDropped)", body)
        self.assertIn("ClassifyZoneMove(workedSec, row->deathsInZone)", body)
        self.assertIn("SearchZoneMovesExhaustPlan(row->searchZoneMoves, plan.zones.size())", body)
        self.assertIn("GiveUpFarmLeg(bot, botGuidLow, itemId)", body)

    def test_a_dry_zone_is_the_only_zone_level_skip(self):
        self.assertIn("return FarmZoneFailedTargets(failures, nowMs) >= kFarmZoneFailedTargets;", SOURCES)
        # The dry count still rotates: three failed searches in one zone.
        self.assertIn("NoteSearchFailed(botGuidLow, zoneId)", FARM)
        self.assertIn("SearchFailsMoveZone(record.searchFailsInZone, gathered)", ORDERS)


if __name__ == "__main__":
    unittest.main()
