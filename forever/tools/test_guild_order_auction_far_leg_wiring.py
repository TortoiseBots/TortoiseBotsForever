#!/usr/bin/env python3
"""Wiring test: a guild order's auction leg is offered and travelled to from anywhere.

A craft order's reagent leg used to be offered only when an auctioneer already
stood within 300 yards: a bot out in the world fell through to a sub-order or
the need list without the auction house ever being tried. The leg must price
the market through the bot's own house before the trip, and fly the bot to a
counter when none stands in reach.

Run:
  python3 -m unittest forever/tools/test_guild_order_auction_far_leg_wiring.py
  python3 forever/tools/test_guild_order_auction_far_leg_wiring.py --mutate   # must FAIL
"""
import os
import sys
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
MUTATE = False
MUTATED_ORDERS = None
ORDERS = "forever/src/host/TbHostGuildOrders.cpp"
AUCTION = "forever/src/host/TbHostAuction.cpp"
TRAVEL = "forever/src/host/travel/TbTravelCore.cpp"


def read(rel):
    if rel == ORDERS and MUTATED_ORDERS is not None:
        return MUTATED_ORDERS
    with open(os.path.join(ROOT, rel), "r", encoding="utf-8") as f:
        return f.read()


def member_body(text, signature):
    start = text.index(signature)
    end = text.index("\n    }", start)
    return text[start:end]


def function_body(text, signature):
    start = text.index(signature)
    end = text.index("\n}", start)
    return text[start:end]


class TestGuildOrderAuctionFarLeg(unittest.TestCase):
    def test_probe_prices_the_market_without_a_counter_in_reach(self):
        orders = read(ORDERS)
        check = member_body(orders, "bool CanBuyOnAuction(")
        # A far bot is priced through its own house, and only a bot that can
        # neither walk nor fly to a counter refuses the leg.
        self.assertIn("if (!auctioneer && !MayFlyToAuctioneer(bot))", check)
        self.assertIn("QueryMarketByItemId(bot, auctioneer, itemId)", check)
        self.assertNotIn("if (!auctioneer)\n            return false;", check)

    def test_counter_trip_flies_before_the_walk_cap(self):
        orders = read(ORDERS)
        reach = member_body(orders, "static CounterResult ReachCounter(")
        self.assertIn("TeleportToAuctioneer(bot)", reach)
        self.assertLess(reach.index("TeleportToAuctioneer(bot)"),
                        reach.index("AuctionLegTravelCapped"))
        # One flight per visit, and the rule only moves a bot that may move.
        self.assertIn("mem.visit.teleported", reach)
        fly = function_body(orders, "bool MayFlyToAuctioneer(")
        for gate in ("CanTeleportNow(", "GroupedWithRealPlayer(bot)", "OrderBotMayFly(bot)",
                     "NearestAuctioneerSpawn(",
                     "BotFactionGroupMask(bot)"):
            self.assertIn(gate, fly)
        trip = function_body(orders, "bool TeleportToAuctioneer(")
        self.assertIn("TeleportTo(spawn.mapId, spawn.x, spawn.y, spawn.z, spawn.o)", trip)

    def test_market_query_falls_back_to_the_bot_house(self):
        auction = read(AUCTION)
        query = function_body(auction, "std::vector<AhListingView> QueryMarketByItemId(")
        self.assertIn("sAuctionMgr->GetAuctionsMap(bot->GetFaction())", query)

    def test_auctioneer_spawns_are_cached_with_their_house(self):
        travel = read(TRAVEL)
        self.assertIn("AuctionHouseSpawnData().push_back", travel)
        self.assertIn("GetAuctionHouseEntry(info.faction, &houseId)", travel)


if __name__ == "__main__":
    if "--mutate" in sys.argv:
        MUTATE = True
        sys.argv.remove("--mutate")
        # The mutation the check exists for: the leg keeps waiting out the
        # walk budget instead of flying to a counter it never reaches.
        text = open(os.path.join(ROOT, ORDERS), encoding="utf-8").read()
        MUTATED_ORDERS = text.replace(
            "if (!mem.visit.teleported && TeleportToAuctioneer(bot))", "if (false)")
    unittest.main()
