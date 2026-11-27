#!/usr/bin/env python3
"""Wiring test for the offline auction-house buyer (TBF #358): the buyout settlement (one transaction, offline
parties, the read-back that confirms the commit), item disposal through the core item lifecycle, the bounded
resumable scan with its rotated sweep, the owner-lookup coalescing, the shared tick budget, the shipped defaults
and the docs.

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


def check_buyer_wiring(service, guild, pure, store, pricing_h, pricing_cpp, pool_h, pool_cpp, config_cpp, conf):
    if MUTATE:
        # The commit answer treated as proof of the sale, without reading the settled row back.
        service = service.replace(
            "std::optional<bool> const listed = TbCharStore::AuctionListed(settlement.auctionId);",
            "std::optional<bool> const listed = false;")

    enqueue = function_body(service, "void EnqueueBuyCycle(")
    step = function_body(service, "bool StepBuyOne(")
    settle = function_body(service, "void ProcessSettlements(")
    restore = function_body(service, "void RestoreSettlement(")
    dispose = function_body(service, "void DisposeBoughtItems(")
    drop = function_body(service, "void DropSettlementObjects(")
    facts = function_body(service, "BuyCandidateFacts CandidateFactsFor(")
    owner = function_body(service, "tbhost::ahbot::OwnerKind OwnerKindFor(")
    kind = function_body(service, "tbhost::ahbot::OwnerKind CandidateKind(")
    read_back = function_body(store, "inline std::optional<bool> AuctionListed(")
    if not enqueue or not step or not settle or not restore or not dispose or not drop or not facts or not owner or not kind or not read_back:
        raise AssertionError("TbHostAhBot.cpp must have EnqueueBuyCycle, StepBuyOne, ProcessSettlements, "
                             "RestoreSettlement, DisposeBoughtItems, CandidateFactsFor and OwnerKindFor, and "
                             "TbCharStore.h AuctionListed")

    # --- Finding 1: no gold can be claimed from a settlement that has not landed. ---
    # One transaction holds the refund, the sold mail, the auction delete and the bought items' deletes (no
    # separate cleanup), and both of its mail receivers must be offline, because the core hands mail to a
    # connected player's mailbox before the commit.
    require(step, "StepBuyOne", "if (state.buyBlocked)", "house->RemoveAuction(trans, posting)",
            "CharacterDatabase.AsyncCommitTransaction(trans)", "settlement.node = std::move(removedNode)",
            "house->SendAuctionSold(", "house->SendAuctionOutbid(")
    if step.count("BeginTransaction(") != 1:
        raise AssertionError("the settlement must be one transaction: the refund, the removal and the sold mail")
    if "item->SaveToDB(" in step or "FSetState(" in step:
        raise AssertionError("the items must not be deleted before the sale is confirmed: SaveToDB destroys them, "
                             "and a rejected settlement puts the listing back with its items")
    if "++state.bought" in step or "state.copperSpent" in step:
        raise AssertionError("StepBuyOne must not count a sale before the database has it")
    if "SendAuctionWon(" in step or "SendAuctionWon(" in settle or "SendAuctionWon(" in dispose:
        raise AssertionError("bought items are deleted with the auction, not mailed to the offline buyer")

    # --- Review s, finding 1: a reconnect must not leave a paid auction live. ---
    # The pinned core retries a statement on a new autocommit connection after a lost connection, so a
    # transaction can split into a rolled-back head and a committed tail. The auction delete is the LAST statement:
    # every committed tail then contains it, and a row still present proves nothing was paid.
    remove_at = step.find("house->RemoveAuction(trans, posting)")
    sold_at = step.find("house->SendAuctionSold(")
    outbid_at = step.find("house->SendAuctionOutbid(")
    commit_at = step.find("CharacterDatabase.AsyncCommitTransaction(trans)")
    if not (0 <= outbid_at < sold_at < remove_at < commit_at):
        raise AssertionError("the buyout must append the refund, then the sold mail, then the auction delete LAST, "
                             "then commit: a split transaction must never commit a payout without the delete")
    tail = step[remove_at + len("house->RemoveAuction(trans, posting)"):commit_at]
    if "trans" in tail.replace("// Last statement of the transaction", ""):
        raise AssertionError("nothing may be appended to the buyout transaction after the auction delete")
    if "removedNode.mapped()" in step[:remove_at]:
        raise AssertionError("the mails must be built from the live posting, before it is removed")

    require(facts, "CandidateFactsFor", "ObjectAccessor::FindConnectedPlayer(", "OwnerKindFor(")
    require(pure, "TbHostAhBotBuyerPure.h", "ownerConnected", "bidderConnected")
    market_rule = function_body(pure, "inline bool IsMarketListing(")
    require(market_rule, "IsMarketListing", "facts.ownerConnected || facts.bidderConnected")

    # --- Finding 2: the commit answer is not proof of a sale. ---
    # The future only moves the settlement to verification; the auction row is read back, the sale is counted only
    # when it is gone, a row still there restores the listing with its items' state, and a read that does not
    # answer keeps the settlement unresolved and stops new buyouts.
    require(settle, "ProcessSettlements", "wait_for(", "TbCharStore::AuctionListed(",
            "SettlementAfterCommit(settlement.commit.get())", "verdict == SettlementVerdict::Restore", "DisposeBoughtItems(settlement)", "++state.bought",
            "state.copperSpent += settlement.total", "state.buyBlocked = AnyUnconfirmedSettlement(")
    require(dispose, "DisposeBoughtItems", "FSetState(ITEM_REMOVED)", "item->SaveToDB(cleanup)",
            "CharacterDatabase.CommitTransaction(cleanup)", "the objects die in SaveToDB")
    if "DisposeBoughtItems(" in settle[settle.find("Phase::Waiting"):settle.find("Phase::Verifying")]:
        raise AssertionError("the items must not be deleted before the read-back confirms the sale")
    waiting_at = settle.find("Phase::Waiting")
    verifying_at = settle.find("Phase::Verifying", waiting_at)
    if waiting_at < 0 or verifying_at < 0:
        raise AssertionError("ProcessSettlements must wait for the future and then verify the settlement")
    if "state.bought" in settle[waiting_at:verifying_at]:
        raise AssertionError("a true commit answer is not proof of the sale: the row must be read back first")
    listed_at = settle.find("std::optional<bool> const listed")
    count_at = settle.find("++state.bought", listed_at)
    restore_at = settle.find('RestoreSettlement(settlement, "the commit did not reach the database")', listed_at)
    if listed_at < 0 or count_at < 0 or restore_at < 0:
        raise AssertionError("a settlement must be counted only when the read-back says its row is gone")
    count_branch = settle.find("if (verdict == SettlementVerdict::Restore)", listed_at)
    if count_branch < 0 or count_branch > count_at:
        raise AssertionError("the count must sit in the branch where the auction row is gone")
    require(settle, "ProcessSettlements", "retryAtMs", "kSettlementRetryMs",
            "could not be checked in the characters database", "SettlementAfterCommit(",
            "SettlementAfterReadBack(listed)", "SettlementVerdict::Retry")

    # --- Review s, finding 2: a settlement whose read does not answer is never given up. ---
    # Giving up would leave the auction in the database but out of the live house, where its seller cannot cancel
    # it: the settlement and its listing are held and the read is asked again until the database answers.
    for forbidden in ("kSettlementReadAttempts", "it is given up", "DropSettlementObjects(", "readFailures >="):
        if forbidden in settle or forbidden in service.replace(drop, "").replace(restore, ""):
            raise AssertionError(f"a settlement must never be given up ({forbidden})")
    require(pure, "TbHostAhBotBuyerPure.h", "inline SettlementVerdict SettlementAfterReadBack(",
            "inline SettlementVerdict SettlementAfterCommit(")
    require(restore, "RestoreSettlement", "AddAuction(CharacterDatabaseTransaction()")
    if "FSetState(" in restore or "SaveToDB(" in restore:
        raise AssertionError("the restore must not touch the listing's items: they are deleted only after a "
                             "confirmed sale, and SaveToDB would have destroyed them")

    # A settlement that is never restored frees the Item objects (RemoveAuction untracked them) but leaves their
    # rows alone, because the database may still hold the auction row; read-backs are capped per world tick.
    require(drop, "DropSettlementObjects", "delete item;", "Items.clear()")
    if "DropSettlementObjects(settlement)" not in restore:
        raise AssertionError("the missing-house restore must free the settlement's Item objects")
    require(settle, "ProcessSettlements", "kSettlementChecksPerTick", "SettlementReadPlan(")

    # --- One failed read-back must not hold up the auctions behind it. ---
    # Every held auction is resolved on its own: an entry the database has not answered for, or one inside its
    # retry delay, is skipped and keeps its place, and an entry behind it is still restored or counted this tick.
    require(settle, "ProcessSettlements", "SettlementSlot", "SettlementReadPlan(", "settlements.size()")
    require(pure, "TbHostAhBotBuyerPure.h", "struct SettlementSlot", "inline std::vector<bool> SettlementReadPlan(")
    if "settlements.front()" in settle:
        raise AssertionError("the pass must visit every held settlement, not just the queue front")
    if "break;" in settle:
        raise AssertionError("a held settlement must not stop the pass: the entries behind it are independent")
    require(service, "AnyUnconfirmedSettlement", "settlement.readFailures > 0")
    require(read_back, "TbCharStore::AuctionListed", "`auctionhouse`", "COUNT(*)", "std::uint32_t auctionId")
    if "std::optional" not in read_back:
        raise AssertionError("the read-back must tell a failed read from a present row")

    for forbidden in ("DELETE FROM", "PExecute", "Query(", "Execute("):
        if forbidden in step or forbidden in settle or forbidden in restore or forbidden in dispose or forbidden in enqueue:
            raise AssertionError(f"the buyer must not use {forbidden}")

    update_body = function_body(service, "void Update(")
    if "ProcessSettlements(" not in update_body:
        raise AssertionError("Update must resolve pending buyout settlements")
    process_at = update_body.find("ProcessSettlements(")
    enabled_at = update_body.find("if (!Enabled())")
    if enabled_at >= 0 and process_at > enabled_at:
        raise AssertionError("pending settlements must resolve even while the service is switched off")

    # --- Finding 2b: unknown ownership is not a player. ---
    require(kind, "CandidateKind", "ClassifyPoolOwnership(", "OwnerKind::Unknown")
    require(guild, "ClassifyPoolOwnership",
            "PoolOwnership ClassifyPoolOwnership(ObjectGuid const& guid)",
            "return PoolOwnership::Unknown;  // a failed lookup is not a verdict")
    if "Store(accountId, verdict)" in guild.replace("PoolVerdicts().Store(accountId, pool)", ""):
        raise AssertionError("a failed account lookup must not be cached as a verdict")

    # --- Finding 3: the scan checks its budget before work and resumes; owner lookups are coalesced. ---
    require(enqueue, "EnqueueBuyCycle", "SliceSpent(started, budgetUs)", "state.buyCycleActive",
            "buyHouseIndex", "cursor.Begin(", "cursor.Step()", "kBuyerScanCap", "urand(", "IsBuyCandidate(",
            "IsBidOnlyListing(", "GetAuction(")
    if enqueue.count("GetAuctionsBegin()") != 1:
        raise AssertionError("EnqueueBuyCycle must walk the house once (the index rebuild), never wrap-scan it")
    budget_at = enqueue.find("SliceSpent(started, budgetUs)")
    house_at = enqueue.find("house->GetAuction(")
    if budget_at < 0 or house_at < 0 or budget_at > house_at:
        raise AssertionError("the budget must be checked before a listing is examined, not after it")
    require(owner, "OwnerKindFor", "state.scanKind", "state.ownerRetryMs", "kOwnerLookupsPerTick",
            "kOwnerLookupRetryMs", "CandidateKind(owner)")
    if "AccountMgr::GetName(" in enqueue or "ClassifyPoolOwnership(" in enqueue:
        raise AssertionError("the scan must not look an account up per listing: OwnerKindFor coalesces it")
    slice_body = function_body(service, "void RunBudgetedSlice(")
    require(slice_body, "RunBudgetedSlice", "EnqueueBuyCycle(state, started)", "state.ownerLookups = 0",
            "StepBuyOne(state)", "maxOps", "budgetUs")
    loop_at = slice_body.find("while (ops < maxOps)")
    check_at = slice_body.find("SliceSpent(started, budgetUs)", loop_at)
    work_at = slice_body.find("StepExpireRemoval(", loop_at)
    if loop_at < 0 or check_at < 0 or work_at < 0 or not (loop_at < check_at < work_at):
        raise AssertionError("the slice must check its budget before the next op, not after the last one")
    if "dirty = true;\n\n        auto const elapsed" in slice_body:
        raise AssertionError("the budget must not be measured after the op it was meant to bound")
    if "buyCyclePending = true" not in update_body:
        raise AssertionError("Update must schedule the buy scan for the budgeted slice")
    if "state.buyCycleActive" not in update_body:
        raise AssertionError("Update must wake the slice while a buy cycle is still being walked")

    # --- Review s, finding 3: a completed sweep is finished before the index is read again. ---
    # One pass per house per cycle: the Finish branch comes before the Index branch, so a house whose sweep just
    # completed moves the scan to the next house instead of starting a second pass.
    require(enqueue, "EnqueueBuyCycle", "NextBuyScanAction(scan.indexed, scan.doneThisCycle, scan.ids.size())",
            "action == BuyScanAction::Finish", "action == BuyScanAction::Index")
    finish_at = enqueue.find("action == BuyScanAction::Finish")
    index_at = enqueue.find("action == BuyScanAction::Index")
    advance_at = enqueue.find("++state.buyHouseIndex;", finish_at)
    if not (0 <= finish_at < advance_at < index_at):
        raise AssertionError("a finished house must move the scan to the next house before any index read")
    if "if (!scan.indexed)" in enqueue or "if (scan.doneThisCycle)" in enqueue:
        raise AssertionError("the scan's next step must come from NextBuyScanAction")
    next_rule = function_body(pure, "inline BuyScanAction NextBuyScanAction(")
    if next_rule.find("if (doneThisCycle)") < 0 or next_rule.find("if (doneThisCycle)") > next_rule.find("if (!indexed"):
        raise AssertionError("NextBuyScanAction must finish a done house before reading its index again")
    if "idCount == 0" not in next_rule:
        raise AssertionError("NextBuyScanAction must never examine an index that holds no id")

    # --- Review 392 finding 1: an empty house leaves no index to examine. ---
    # Reading an empty house's index marks the house done but not indexed, and the Examine step is guarded, so the
    # next cycle cannot reach scan.ids[...] on an empty vector.
    require(enqueue, "EnqueueBuyCycle", "AfterIndexRead(scan.cursor)", "if (scan.ids.empty())",
            "scan.doneThisCycle = true;")
    require(pure, "TbHostAhBotBuyerPure.h", "struct BuyIndexRead", "inline BuyIndexRead AfterIndexRead(")
    empty_index_at = enqueue.find("if (scan.ids.empty())")
    read_at = enqueue.find("scan.ids[scan.cursor.Index()]")
    if empty_index_at < 0 or read_at < 0 or empty_index_at > read_at:
        raise AssertionError("the scan must refuse to index an empty ids vector")

    # --- Review 392 finding 2: the index rebuild is bounded too. ---
    # The house's ids are copied a chunk per tick and resumed from the last id copied, so a large house cannot hold
    # a world tick in the copy; the loop's budget check stops the build at a tick boundary.
    require(enqueue, "EnqueueBuyCycle", "kBuyerIndexChunk", "scan.indexing", "scan.indexAfter",
            "scan.indexAfter = it->first")
    if re.search(r"for \(auto it = house->GetAuctionsBegin\(\); it != house->GetAuctionsEnd\(\); \+\+it\)\s*\n\s*scan\.ids\.push_back", enqueue):
        raise AssertionError("the index rebuild must not copy every id in one loop")
    chunk_at = enqueue.find("kBuyerIndexChunk")
    chunk_loop = enqueue[chunk_at:enqueue.find("std::uint32_t const auctionId = scan.ids[", chunk_at)]
    if "continue;" not in chunk_loop:
        raise AssertionError("a partial index build must yield the tick and resume")
    require(pure, "TbHostAhBotBuyerPure.h", "inline constexpr std::uint32_t kBuyerIndexChunk")

    # --- Finding 4: a full candidate queue leaves the cursor on the first unexamined listing. ---
    full_at = enqueue.find("scan.candidates.size() >= state.buyTarget")
    if full_at < 0:
        raise AssertionError("the scan must stop when its candidate queue is full")
    full_branch = enqueue[full_at:enqueue.find("continue;", full_at) + len("continue;")]
    if "doneThisCycle = true" not in full_branch:
        raise AssertionError("a full candidate queue must end this house's cycle")
    if "cursor.Step()" in full_branch:
        raise AssertionError("a full candidate queue must not move the cursor past unexamined listings")
    if "windowEnd" in enqueue:
        raise AssertionError("the scan must not skip the rest of a window: it stops on the unexamined id")
    require(pure, "TbHostAhBotBuyerPure.h", "struct BuyScanCursor", "rotation", "wrapped")

    # Every candidate rule is checked again on the live posting before money moves, and the TB rule decides.
    require(step, "StepBuyOne", "GetAuction(", "IsBuyCandidate(", "EvaluateAhBotBuyerCandidate(",
            "BuyoutTotal(", "BuyerAmountFits(", "ClampBuyerCopper(", "ActOn(", "++state.skippedBid")
    # Review 392 finding 3: the vendor cap compares the whole posting with the whole stack's vendor value.
    require(step, "StepBuyOne", "VendorStackValue(proto->GetSellPrice(), count)")
    require(pure, "TbHostAhBotBuyerPure.h", "inline std::uint32_t VendorStackValue(")

    # Buy steps run after sell steps under the same per-tick cap and budget.
    sell_at = slice_body.find("StepSellOne(")
    buy_at = slice_body.find("StepBuyOne(")
    if sell_at < 0 or buy_at < 0 or buy_at < sell_at:
        raise AssertionError("buy steps must run after sell steps")
    if "!state.pendingBuy.empty()" not in slice_body:
        raise AssertionError("RunBudgetedSlice must wake on pending buy work")

    # The cycle interval and reload/empty clear the buy queue and the scan; status reports the buyer.
    if "ahBotMinutesBetweenBuyCycle" not in update_body:
        raise AssertionError("Update must roll the buy interval from AiPlayerbot.AhBot.MinutesBetweenBuyCycle")
    for name in ("std::string Reload()", "std::uint32_t Empty()"):
        body = function_body(service, name)
        if "pendingBuy.clear()" not in body:
            raise AssertionError(f"{name} must clear the pending buy queue")
        if "buyCycleActive = false" not in body:
            raise AssertionError(f"{name} must stop walking a buy cycle")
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
                     "OwnerKind", "OwnerKind::Unknown", "ClampBuyerCopper", "BuyScanCursor", "ownerConnected",
                     "bidderConnected"):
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
        read("forever/src/host/TbCharStore.h"),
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
