#!/usr/bin/env python3
"""Wiring test for the living auction house (TBF #599): the living loop ships on and matches tortoisebots.conf,
the organic seller lift is wired to its pure policies and keeps the engine off a lifted bot, and the offline
seller keeps the owner's recorded on/300 defaults.

Run:
  python3 -m unittest forever/tools/test_ah_living_market_wiring.py
"""
import os
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))


def read(rel):
    with open(os.path.join(ROOT, rel), "r", encoding="utf-8") as f:
        return f.read()


class TestLivingAuctionHouseWiring(unittest.TestCase):
    def setUp(self):
        self.auction_cpp = read("forever/src/host/TbHostAuction.cpp")
        self.market_cpp = read("forever/src/host/TbHostAhMarket.cpp")
        self.engine_cpp = read("forever/src/host/TbEngineBrain.cpp")
        self.addon_info = read("forever/src/host/TbAddonInfo.cpp")
        self.config_cpp = read("ai/playerbot/PlayerbotAIConfig.cpp")
        self.tortoise_conf = read("forever/conf/tortoisebots.conf.dist")
        self.ai_conf = read("forever/conf/aiplayerbot.conf.dist")
        self.features = read("docs/play/features.md")
        self.economy = read("docs/world/economy.md")
        self.economy_settings = read("docs/server/settings/economy.md")
        self.configuration = read("docs/server/configuration.md")
        self.world_population = read("docs/server/settings/world-population.md")
        self.living_world = read("docs/world/living-world.md")
        self.adr_index = read("docs/adr/README.md")

    def test_world_auction_defaults_agree(self):
        self.assertIn('GetBoolDefault("TortoiseBots.World.Auction", true)', self.auction_cpp)
        self.assertIn("TortoiseBots.World.Auction = 1", self.tortoise_conf)
        self.assertNotIn("TortoiseBots.World.Auction = 0", self.tortoise_conf)
        self.assertIn('{ "world-auction", "TortoiseBots.World.Auction", true, 1,', self.addon_info)
        self.assertIn("| `TortoiseBots.World.Auction` | `1` |", self.configuration)
        self.assertIn("| `TortoiseBots.World.Auction` | `1` |", self.world_population)

    def test_organic_sides_are_on(self):
        self.assertIn('GetBoolDefault("AiPlayerbot.AhMarketEnabled", true)', self.config_cpp)
        self.assertIn('GetBoolDefault("AiPlayerbot.AhMarketBuyer", true)', self.config_cpp)
        self.assertIn("AiPlayerbot.AhMarketEnabled = 1", self.ai_conf)
        self.assertIn("AiPlayerbot.AhMarketBuyer = 1", self.ai_conf)
        self.assertIn("| Free bots post their own loot at a nearby auctioneer | Yes |", self.features)
        self.assertIn("| Free bots buy upgrades on the auction house | Yes |", self.features)

    def test_offline_seller_keeps_owner_defaults(self):
        self.assertIn("constexpr bool kAhBotEnabledDefault = true;", self.config_cpp)
        self.assertIn("constexpr uint32 kAhBotHouseMinItemsDefault = 300;", self.config_cpp)
        self.assertIn("AiPlayerbot.AhBot.Enabled = 1", self.ai_conf)
        for house in ("Alliance", "Horde", "Neutral"):
            self.assertIn(f"AiPlayerbot.AhBot.{house}.MinItems = 300", self.ai_conf)
            self.assertIn(f"AiPlayerbot.AhBot.{house}.MaxItems = 300", self.ai_conf)
        self.assertIn("deliberate ForeverCore choice", self.economy_settings)

    def test_seller_lift_is_wired(self):
        self.assertIn('#include "runtime/policy/ah/AhSellerTeleportPolicy.h"', self.market_cpp)
        self.assertIn('#include "runtime/policy/ah/TradingLeasePolicy.h"', self.market_cpp)
        self.assertIn("ai::AhSellerTeleportAllowed(", self.market_cpp)
        self.assertIn("ai::TradingTripLeaseMs(", self.market_cpp)
        self.assertIn("TortoiseBots::engine::ReadAuctionHouseTrip(bot)", self.market_cpp)
        self.assertIn("state.leaseUntilMs = nowMs +", self.market_cpp)
        self.assertIn("void ContinueLift(", self.market_cpp)
        self.assertIn("if (nowMs < state.nextTryMs)", self.market_cpp)
        self.assertIn("itr->second.walking || itr->second.leaseUntilMs != 0", self.market_cpp)
        self.assertIn("AuctionHouseTrip ReadAuctionHouseTrip(Player* bot)", self.engine_cpp)
        self.assertIn("TravelDestinationPurpose::AH", self.engine_cpp)
        self.assertIn("bot->TeleportTo(trip.mapId, trip.x, trip.y, trip.z, trip.orientation)", self.market_cpp)
        self.assertIn("| A bot already heading to or standing near an auctioneer is lifted onto it and posts | Yes |",
                      self.features)
        self.assertIn("is lifted onto the nearest one", self.economy)
        self.assertNotIn("Nobody is teleported", self.economy)
        self.assertIn("trading lease", self.economy_settings)
        self.assertIn("Living auction house", self.living_world)

    def test_decision_record(self):
        self.assertIn("[0008 The living auction house ships on", self.adr_index)
        self.assertTrue(os.path.exists(
            os.path.join(ROOT, "docs/adr/0008-living-auction-house-defaults.md")))


if __name__ == "__main__":
    unittest.main()
