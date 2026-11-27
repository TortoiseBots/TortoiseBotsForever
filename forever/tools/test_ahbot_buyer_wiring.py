#!/usr/bin/env python3
"""Wiring test for the offline auction-house buyer (TBF #358): the buyout settlement (remove, mail, commit answer,
restore), item disposal through the core item lifecycle, the bounded scan, the shared tick budget, the shipped
defaults and the docs.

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


def require(body, what, *needles):
    for needle in needles:
        if needle not in body:
            raise AssertionError(f"{what} must use {needle}")


def check_buyer_wiring(service, guild, pure, pricing_h, pricing_cpp, pool_h, pool_cpp, config_cpp, conf):
    if MUTATE:
        # A sale counted without waiting for the database would publish a payout that may have rolled back.
        service = service.replace("if (committed)", "if (true)")

    enqueue = function_body(service, "void EnqueueBuyCycle(")
    step = function_body(service, "bool StepBuyOne(")
    settle = function_body(service, "void ProcessSettlements(")
    dispose = function_body(service, "void DisposeBoughtItems(")
    facts = function_body(service, "BuyCandidateFacts CandidateFactsFor(")
    kind = function_body(service, "tbhost::ahbot::OwnerKind CandidateKind(")
    if not enqueue or not step or not settle or not dispose or not facts or not kind:
        raise AssertionError("TbHostAhBot.cpp must have EnqueueBuyCycle, StepBuyOne, ProcessSettlements, "
                             "DisposeBoughtItems and CandidateFactsFor")

    # --- Finding 1: a failed commit must change nothing. ---
    # The buyout is one transaction whose future is kept; the listing is removed first and its node kept, and the
    # sale is published only when the commit answered true.
    require(step, "StepBuyOne", "house->RemoveAuction(trans, posting)",
            "CharacterDatabase.AsyncCommitTransaction(trans)",
            "settlement.node = std::move(removedNode)", "state.settlements.push_back(", "house->SendAuctionSold(")
    if "++state.bought" in step or "state.copperSpent" in step:
        raise AssertionError("StepBuyOne must not count a sale before its transaction committed")
    if "SendAuctionWon(" in step:
        raise AssertionError("the buyer must not mail the bought items to the seller character")

    require(settle, "ProcessSettlements", "wait_for(", "if (committed)", "++state.bought",
            "state.copperSpent += settlement.total", "house->AddAuction(CharacterDatabaseTransaction()")
    if_at = settle.find("if (committed)")
    else_at = settle.find("else", if_at)
    if else_at < 0:
        raise AssertionError("ProcessSettlements must split the commit answer into success and failure")
    success_branch = settle[if_at:else_at]
    failure_branch = settle[else_at:]
    if "++state.bought" not in success_branch or "state.copperSpent" not in success_branch:
        raise AssertionError("only a committed buyout may be counted")
    if "++state.bought" in failure_branch or "state.copperSpent" in failure_branch:
        raise AssertionError("a failed buyout must not be counted")
    if "house->AddAuction(" not in failure_branch:
        raise AssertionError("a failed buyout must restore the listing into the live house")

    update_body = function_body(service, "void Update(")
    if "ProcessSettlements(" not in update_body:
        raise AssertionError("Update must resolve pending buyout commits")
    process_at = update_body.find("ProcessSettlements(")
    enabled_at = update_body.find("if (!Enabled())")
    if enabled_at >= 0 and process_at > enabled_at:
        raise AssertionError("pending buyouts must resolve even while the service is switched off")

    # --- Finding 4: no raw database deletes; items go through the core item lifecycle. ---
    require(dispose, "DisposeBoughtItems", "FSetState(ITEM_REMOVED)", "item->SaveToDB(")
    for forbidden in ("DELETE FROM", "PExecute", "Query(", "Execute("):
        if forbidden in step or forbidden in settle or forbidden in dispose or forbidden in enqueue:
            raise AssertionError(f"the buyer must not use {forbidden}")
    if "SendAuctionWon(" in settle or "SendAuctionWon(" in dispose:
        raise AssertionError("bought items must be disposed of, not mailed to the offline buyer")

    # --- Finding 2: unknown ownership is not a player. ---
    require(facts, "CandidateFactsFor", "CandidateKind(")
    require(kind, "CandidateKind", "ClassifyPoolOwnership(", "OwnerKind::Unknown")
    require(guild, "ClassifyPoolOwnership",
            "PoolOwnership ClassifyPoolOwnership(ObjectGuid const& guid)",
            "return PoolOwnership::Unknown;  // a failed lookup is not a verdict")
    if "Store(accountId, verdict)" in guild.replace("PoolVerdicts().Store(accountId, pool)", ""):
        raise AssertionError("a failed account lookup must not be cached as a verdict")

    # --- Finding 3: the scan is bounded and its cost is in the measured slice. ---
    require(enqueue, "EnqueueBuyCycle", "kBuyerScanCap", "state.buyScan", "BuyScan& scan",
            "windowEnd", "IsBuyCandidate(", "IsBidOnlyListing(", "ahBotBuyerIncludeBotListings",
            "ahBotBuyerMinListingAgeSeconds", "PickCount(", "GetAuction(")
    if enqueue.count("GetAuctionsBegin()") != 1:
        raise AssertionError("EnqueueBuyCycle must walk the house once (the index rebuild), never wrap-scan it")
    if "buyScanCursor" in service:
        raise AssertionError("the wrap cursor is gone: the scan uses the bounded index sweep")
    if "buyCyclePending = true" not in update_body:
        raise AssertionError("Update must schedule the buy scan for the budgeted slice")
    slice_body = function_body(service, "void RunBudgetedSlice(")
    require(slice_body, "RunBudgetedSlice", "buyCyclePending", "EnqueueBuyCycle(",
            "StepBuyOne(state)", "maxOps", "budgetUs")
    pending_at = slice_body.find("state.buyCyclePending")
    op_at = slice_body.find("while (ops < maxOps)")
    if pending_at < 0 or op_at < 0 or pending_at > op_at:
        raise AssertionError("the scan must run inside the measured slice, before the per-op loop")

    # Every candidate rule is checked again on the live posting before money moves, and the TB rule decides.
    require(step, "StepBuyOne", "GetAuction(", "IsBuyCandidate(", "EvaluateAhBotBuyerCandidate(",
            "BuyoutTotal(", "BuyerAmountFits(", "ClampBuyerCopper(", "ActOn(", "++state.skippedBid")

    # Buy steps run after sell steps under the same per-tick cap and budget.
    sell_at = slice_body.find("StepSellOne(")
    buy_at = slice_body.find("StepBuyOne(")
    if sell_at < 0 or buy_at < 0 or buy_at < sell_at:
        raise AssertionError("buy steps must run after sell steps")
    if "!state.pendingBuy.empty()" not in slice_body:
        raise AssertionError("RunBudgetedSlice must wake on pending buy work")

    # The cycle interval and reload/empty clear the buy queue; status reports the buyer.
    if "ahBotMinutesBetweenBuyCycle" not in update_body:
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
    for required in ("IsBuyCandidate", "BuyoutTotal", "BuyerAmountFits", "ActOn", "PickCount", "kBuyerScanCap",
                     "OwnerKind", "OwnerKind::Unknown", "ClampBuyerCopper"):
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


def run_check():
    check_buyer_wiring(
        read("forever/src/host/TbHostAhBot.cpp"),
        read("forever/src/host/TbHostGuild.cpp"),
        read("forever/src/host/TbHostAhBotBuyerPure.h"),
        read("forever/src/host/TbHostAhBotPricing.h"),
        read("forever/src/host/TbHostAhBotPricing.cpp"),
        read("forever/src/host/TbHostAhBotPool.h"),
        read("forever/src/host/TbHostAhBotPool.cpp"),
        read("ai/playerbot/PlayerbotAIConfig.cpp"),
        read("forever/conf/aiplayerbot.conf.dist"),
    )


class TestAhBotBuyerWiring(unittest.TestCase):
    def test_files_exist(self):
        for rel in (
            "forever/src/host/TbHostAhBotBuyerPure.h",
            "forever/tools/test_ahbot_buyer_policy.cpp",
        ):
            self.assertTrue(os.path.exists(os.path.join(ROOT, rel)), rel)

    def test_wiring(self):
        run_check()


if __name__ == "__main__":
    if "--mutate" in sys.argv:
        MUTATE = True
        try:
            run_check()
        except AssertionError as error:
            print(f"MUTATION CAUGHT: {error}")
            raise SystemExit(1)
        print("MUTATION NOT CAUGHT")
        raise SystemExit(0)
    unittest.main()
