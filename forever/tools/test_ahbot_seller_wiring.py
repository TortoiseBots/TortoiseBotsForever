#!/usr/bin/env python3
"""Wiring test for the offline auction-house seller (TBF #304): the host tick, the command, the core-AHBot guard
and the ForeverCore house ids.

Run:
  python3 -m unittest forever/tools/test_ahbot_seller_wiring.py
  python3 forever/tools/test_ahbot_seller_wiring.py --mutate   # must FAIL (exit non-zero)
"""
import os
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
MUTATE = False


def read(rel):
    with open(os.path.join(ROOT, rel), "r", encoding="utf-8") as f:
        return f.read()


def check_seller_wiring(pure, service, scripts, config, sql, player_cmd=""):
    # ForeverCore's house ids, not TB's 1.12 ids: 1 neutral, 2 alliance, 6 horde.
    if MUTATE:
        pure = pure.replace("kHouseAlliance = 2", "kHouseAlliance = 1")
    for required in ("kHouseNeutral = 1", "kHouseAlliance = 2", "kHouseHorde = 6",
                     "SellerMayListItem", "CoexistUnitPrice", "CoreAhBotRuns"):
        if required not in pure:
            raise AssertionError(f"TbHostAhBotPure.h missing {required}")

    # The guard reads the core's own keys and refuses; the seller is a real auction writer, not a bot action.
    for required in ('"AuctionHouseBot.Seller.Enabled"', '"AuctionHouseBot.Buyer.Enabled"',
                     "CoreAhBotConfigured()", "sAuctionMgr->", "AddAuction(", "RemoveAuction(",
                     "SellerMayListItem(", "CoexistUnitPrice(", "TbHostAhBotPool.h",
                     "TbHostAhBotSeller.h", "ahBotEnabled"):
        if required not in service:
            raise AssertionError(f"TbHostAhBot.cpp missing {required}")
    if "RunAction(" in service:
        raise AssertionError("the seller must write auctions itself, not drive a bot action")

    # The world tick and the command are wired under the slice guard, next to the battleground service.
    if '#include "host/TbHostAhBot.h"' not in scripts:
        raise AssertionError("TbScripts.cpp must include host/TbHostAhBot.h")
    if "tbhost::ahbot::Update(diff);" not in scripts:
        raise AssertionError("TbScripts.cpp must tick the seller on the world tick")
    if '{ "ahbot", HandleAhBot' not in scripts:
        raise AssertionError("TbScripts.cpp must register .tb ahbot")
    if "return tbhost::ahbot::HandleCommand(handler, args);" not in scripts:
        raise AssertionError("TbScripts.cpp must route .tb ahbot to the seller")

    # On by default on ForeverCore, off on Turtle: the shared call takes the guarded constant, and the
    # generator ships 1 for the Forever config. The house targets are a few hundred on ForeverCore.
    if "kAhBotEnabledDefault" not in config:
        raise AssertionError("PlayerbotAIConfig.cpp must guard the seller's default")
    if "constexpr bool kAhBotEnabledDefault = true;" not in config:
        raise AssertionError("the ForeverCore default of AiPlayerbot.AhBot.Enabled must be true")
    if "constexpr uint32 kAhBotHouseMinItemsDefault = 300;" not in config:
        raise AssertionError("the ForeverCore house target must be a few hundred, not TB's 3000")

    # The registry the seller repairs from and the dashboard reads.
    if "tortoise_bots_ahbot_seller" not in sql or "CREATE TABLE IF NOT EXISTS" not in sql:
        raise AssertionError("the seller registry SQL must create tortoise_bots_ahbot_seller")

    # TB's player-facing form: `.bot ah` (alias `ahbot`) with TB's GameMaster gate.
    for required in ('verb == "ah" || verb == "ahbot"', "tbhost::ahbot::Status()",
                     "tbhost::ahbot::Reload()", "tbhost::ahbot::Empty()", "tbhost::ahbot::ForceUpdate()",
                     "caller.gm", "not-admin"):
        if required not in player_cmd:
            raise AssertionError(f"TbPlayerCmd.cpp missing {required}")


class TestAhBotSellerWiring(unittest.TestCase):
    def test_files_exist(self):
        for rel in (
            "forever/src/host/TbHostAhBot.h",
            "forever/src/host/TbHostAhBot.cpp",
            "forever/src/host/TbHostAhBotPure.h",
            "forever/src/host/TbHostAhBotPool.h",
            "forever/src/host/TbHostAhBotPool.cpp",
            "forever/src/host/TbHostAhBotPricing.h",
            "forever/src/host/TbHostAhBotPricing.cpp",
            "forever/src/host/TbHostAhBotSeller.h",
            "forever/src/host/TbHostAhBotSeller.cpp",
            "forever/sql/characters/2026_11_26_00_tb_ahbot_seller.sql",
        ):
            self.assertTrue(os.path.exists(os.path.join(ROOT, rel)), rel)

    def test_wiring(self):
        check_seller_wiring(
            read("forever/src/host/TbHostAhBotPure.h"),
            read("forever/src/host/TbHostAhBot.cpp"),
            read("forever/src/TbScripts.cpp"),
            read("ai/playerbot/PlayerbotAIConfig.cpp"),
            read("forever/sql/characters/2026_11_26_00_tb_ahbot_seller.sql"),
            read("forever/src/host/player/TbPlayerCmd.cpp"),
        )


if __name__ == "__main__":
    if "--mutate" in os.sys.argv:
        MUTATE = True
        try:
            check_seller_wiring(
                read("forever/src/host/TbHostAhBotPure.h"),
                read("forever/src/host/TbHostAhBot.cpp"),
                read("forever/src/TbScripts.cpp"),
                read("ai/playerbot/PlayerbotAIConfig.cpp"),
                read("forever/sql/characters/2026_11_26_00_tb_ahbot_seller.sql"),
                read("forever/src/host/player/TbPlayerCmd.cpp"),
            )
        except AssertionError as error:
            print(f"MUTATION CAUGHT: {error}")
            raise SystemExit(1)
        print("MUTATION NOT CAUGHT")
        raise SystemExit(0)
    unittest.main()
