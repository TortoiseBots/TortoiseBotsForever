#!/usr/bin/env python3
"""Wiring test for the offline auction-house buyer (TBF #358): the buyout step's write order around the core's
RemoveAuction, no database work of its own, the shared tick budget, the shipped defaults and the docs.

Run:
  python3 -m unittest forever/tools/test_ahbot_buyer_wiring.py
  python3 forever/tools/test_ahbot_buyer_wiring.py --mutate   # must FAIL (exit non-zero)
"""
import os
import re
import subprocess
import sys
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
MUTATE = False


def read(rel):
    with open(os.path.join(ROOT, rel), "r", encoding="utf-8") as f:
        return f.read()


def function_body(text, signature):
    """The text of the function starting with `signature`, up to its closing brace in column 0."""
    start = text.find(signature)
    if start < 0:
        return ""
    end = text.find("\n}\n", start)
    if end < 0:
        return ""
    return text[start:end + 3]


def check_buyer_wiring(service, pure, pricing_h, pricing_cpp, pool_h, pool_cpp, config_cpp, conf):
    if MUTATE:
        # The mails go out before RemoveAuction (the offline item unload the core's own buyer warns about).
        service = service.replace("house->RemoveAuction(trans, posting)",
                                  "house->SendAuctionSold(posting, nullptr, trans);\n"
                                  "    auto removedNode = house->RemoveAuction(trans, posting)")

    enqueue = function_body(service, "void EnqueueBuyCycle(")
    step = function_body(service, "bool StepBuyOne(")
    if not enqueue or not step:
        raise AssertionError("TbHostAhBot.cpp must have EnqueueBuyCycle and StepBuyOne")

    # The buyout sequence is the core's own BuyEntry: the mails are built on the node RemoveAuction returns
    # (SendAuctionWon unloads items of an offline bidder). Mails before the removal lose the item.
    removed = step.find("house->RemoveAuction(trans, posting)")
    if removed < 0:
        raise AssertionError("StepBuyOne must call house->RemoveAuction(trans, posting)")
    for required in ("house->SendAuctionSold(", "house->SendAuctionWon("):
        at = step.find(required)
        if at < 0:
            raise AssertionError(f"StepBuyOne must call {required}")
        if at < removed:
            raise AssertionError(f"{required} must come after RemoveAuction")
    if "removedNode.mapped()" not in step:
        raise AssertionError("StepBuyOne must mail from the node RemoveAuction returns")

    # Every candidate rule is checked again on the live posting before money moves, and the TB rule decides.
    for required in ("GetAuction(", "IsBuyCandidate(", "EvaluateAhBotBuyerCandidate(",
                     "BuyoutTotal(", "BuyerAmountFits(", "ActOn("):
        if required not in step:
            raise AssertionError(f"StepBuyOne must call {required}")
    if "skippedBid" not in step:
        raise AssertionError("StepBuyOne must count a Bid verdict in skippedBid")

    # The buyer writes through the world's transaction and the core's house object only: no DB access of its own.
    buy = enqueue + step
    for forbidden in ("CharacterDatabase.", "PExecute", "Query("):
        if forbidden in buy:
            raise AssertionError(f"the buyer's own code must not use {forbidden}")

    # The scan is bounded per house per cycle and resumes from a cursor.
    for required in ("kBuyerScanCap", "buyScanCursor", "IsBuyCandidate(", "IsBidOnlyListing(",
                     "ahBotBuyerIncludeBotListings", "ahBotBuyerMinListingAgeSeconds", "PickCount("):
        if required not in enqueue:
            raise AssertionError(f"EnqueueBuyCycle must use {required}")

    # Buy steps run after sell steps under the same per-tick cap and budget.
    slice_body = function_body(service, "void RunBudgetedSlice(")
    if "StepBuyOne(" not in slice_body:
        raise AssertionError("RunBudgetedSlice must run buy steps")
    sell_at = slice_body.find("StepSellOne(")
    buy_at = slice_body.find("StepBuyOne(")
    if sell_at < 0 or buy_at < sell_at:
        raise AssertionError("buy steps must run after sell steps")
    if "!state.pendingBuy.empty()" not in slice_body:
        raise AssertionError("RunBudgetedSlice must wake on pending buy work")
    if "maxOps" not in slice_body or "budgetUs" not in slice_body:
        raise AssertionError("RunBudgetedSlice must keep the shared MaxListingsPerTick/TickBudgetUs")

    # The cycle interval and reload/empty clear the buy queue; status reports the buyer.
    update_body = function_body(service, "void Update(")
    if "ahBotMinutesBetweenBuyCycle" not in update_body or "EnqueueBuyCycle(" not in update_body:
        raise AssertionError("Update must roll the buy interval from AiPlayerbot.AhBot.MinutesBetweenBuyCycle")
    for name in ("std::string Reload()", "std::uint32_t Empty()"):
        body = function_body(service, name)
        if "pendingBuy.clear()" not in body:
            raise AssertionError(f"{name} must clear the pending buy queue")
    status_body = function_body(service, "std::string Status()")
    for required in ("Buyer=", "Bought=", "SkippedBid=", "SkippedPrice=", "Spent="):
        if required not in status_body:
            raise AssertionError(f"Status must print {required}")

    # The pure half is core-free and carries the rules the buyer re-checks.
    if "#include" in pure and "runtime/policy/ah/AhBotServicePolicy.h" not in pure:
        raise AssertionError("TbHostAhBotBuyerPure.h may only include the core-free TB policy")
    if "PlayerbotAIConfig.h" in pure or '"Item.h"' in pure or '"AuctionHouseMgr.h"' in pure:
        raise AssertionError("TbHostAhBotBuyerPure.h must stay core-free")
    for required in ("IsBuyCandidate", "BuyoutTotal", "BuyerAmountFits", "ActOn", "PickCount", "kBuyerScanCap"):
        if required not in pure:
            raise AssertionError(f"TbHostAhBotBuyerPure.h is missing {required}")

    # Fair value per unit and the vendor set are exposed by the existing services (no second query).
    if "BuyerFairValuePerUnit" not in pricing_h or "BuyerFairValuePerUnit" not in pricing_cpp:
        raise AssertionError("Pricing must expose BuyerFairValuePerUnit")
    if "CalculateBuyerFairValuePerUnit" not in pricing_cpp:
        raise AssertionError("Pricing::BuyerFairValuePerUnit must use the TB rule")
    if "IsVendorItem" not in pool_h:
        raise AssertionError("ItemPool must expose IsVendorItem")
    if "m_vendorItems = std::move(vendorItems)" not in pool_cpp:
        raise AssertionError("ItemPool::Load must keep the npc_vendor set for IsVendorItem")

    # The two new keys, and the Forever default of the buyer stays off.
    if 'GetBoolDefault("AiPlayerbot.AhBot.Buyer.IncludeBotListings", false)' not in config_cpp:
        raise AssertionError("PlayerbotAIConfig.cpp must read Buyer.IncludeBotListings, default false")
    if 'GetIntDefault("AiPlayerbot.AhBot.Buyer.MinListingAgeSeconds", 300)' not in config_cpp:
        raise AssertionError("PlayerbotAIConfig.cpp must read Buyer.MinListingAgeSeconds, default 300")
    if 'GetBoolDefault("AiPlayerbot.AhBot.Buyer.Enabled", false)' not in config_cpp:
        raise AssertionError("the Forever default of Buyer.Enabled must stay false")
    if not re.search(r"^AiPlayerbot\.AhBot\.Buyer\.Enabled = 0$", conf, re.MULTILINE):
        raise AssertionError("the shipped config must set AiPlayerbot.AhBot.Buyer.Enabled = 0")

    # The generated files agree with the code.
    generated = subprocess.run([sys.executable, os.path.join(ROOT, "forever", "tools", "gen_aiplayerbot_conf.py"), "--check"],
                               cwd=ROOT, capture_output=True, text=True)
    if generated.returncode != 0:
        raise AssertionError("gen_aiplayerbot_conf.py --check failed:\n" + generated.stdout + generated.stderr)


class TestAhBotBuyerWiring(unittest.TestCase):
    def test_files_exist(self):
        for rel in (
            "forever/src/host/TbHostAhBotBuyerPure.h",
            "forever/tools/test_ahbot_buyer_policy.cpp",
        ):
            self.assertTrue(os.path.exists(os.path.join(ROOT, rel)), rel)

    def test_wiring(self):
        check_buyer_wiring(
            read("forever/src/host/TbHostAhBot.cpp"),
            read("forever/src/host/TbHostAhBotBuyerPure.h"),
            read("forever/src/host/TbHostAhBotPricing.h"),
            read("forever/src/host/TbHostAhBotPricing.cpp"),
            read("forever/src/host/TbHostAhBotPool.h"),
            read("forever/src/host/TbHostAhBotPool.cpp"),
            read("ai/playerbot/PlayerbotAIConfig.cpp"),
            read("forever/conf/aiplayerbot.conf.dist"),
        )


if __name__ == "__main__":
    if "--mutate" in sys.argv:
        MUTATE = True
        try:
            check_buyer_wiring(
                read("forever/src/host/TbHostAhBot.cpp"),
                read("forever/src/host/TbHostAhBotBuyerPure.h"),
                read("forever/src/host/TbHostAhBotPricing.h"),
                read("forever/src/host/TbHostAhBotPricing.cpp"),
                read("forever/src/host/TbHostAhBotPool.h"),
                read("forever/src/host/TbHostAhBotPool.cpp"),
                read("ai/playerbot/PlayerbotAIConfig.cpp"),
                read("forever/conf/aiplayerbot.conf.dist"),
            )
        except AssertionError as error:
            print(f"MUTATION CAUGHT: {error}")
            raise SystemExit(1)
        print("MUTATION NOT CAUGHT")
        raise SystemExit(0)
    unittest.main()
