#!/usr/bin/env python3
"""Wiring test for the offline auction-house buyer (TBF #358): the buyout journal, the payout evidence that
decides a sale (the auction row plus both mail rows), the offline-parties rule, item disposal through the core
item lifecycle, the bounded in-place-resumable scan with its rotated sweep, the owner-lookup coalescing, the
shared tick budget, the startup recovery, the shipped defaults and the docs.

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
        # The auction delete treated as a completed payout: every settlement counts as if both mails were there.
        service = service.replace(
            "std::optional<TbCharStore::BuyoutEvidence> const evidence = EvidenceFor(settlement.record);",
            "std::optional<TbCharStore::BuyoutEvidence> const evidence = TbCharStore::BuyoutEvidence{ false, true, true };")

    enqueue = function_body(service, "void EnqueueBuyCycle(")
    step = function_body(service, "bool StepBuyOne(")
    settle = function_body(service, "void ProcessSettlements(")
    restore = function_body(service, "void RestoreSettlement(")
    dispose = function_body(service, "void DisposeBoughtItems(")
    drop = function_body(service, "void DropSettlementObjects(")
    facts = function_body(service, "BuyCandidateFacts CandidateFactsFor(")
    owner = function_body(service, "tbhost::ahbot::OwnerKind OwnerKindFor(")
    kind = function_body(service, "tbhost::ahbot::OwnerKind CandidateKind(")
    evidence = function_body(store, "inline std::optional<BuyoutEvidence> BuyoutEvidenceFor(")
    journal_write = function_body(store, "inline bool RecordBuyout(")
    journal_load = function_body(store, "inline std::optional<std::vector<BuyoutRecord>> LoadBuyouts(")
    journal_drop = function_body(store, "inline bool DropBuyout(")
    journal_probe = function_body(store, "inline bool HasBuyoutJournal(")
    journal_create = function_body(store, "inline void CreateBuyoutJournal(")
    recover = function_body(service, "void RecoverBuyouts(")
    sold_mail = function_body(service, "void SendSoldMail(")
    refund_mail = function_body(service, "void SendRefundMail(")
    refund_queue = function_body(service, "void QueueRefundMail(")
    missing_payout = function_body(service, "void SendMissingPayout(")
    finish_listed = function_body(service, "void FinishListedJournalSale(")
    if not enqueue or not step or not settle or not restore or not dispose or not drop or not facts or not owner or not kind:
        raise AssertionError("TbHostAhBot.cpp must have EnqueueBuyCycle, StepBuyOne, ProcessSettlements, "
                             "RestoreSettlement, DisposeBoughtItems, CandidateFactsFor and OwnerKindFor")
    if not evidence or not journal_write or not journal_load or not journal_drop or not journal_probe or not journal_create:
        raise AssertionError("TbCharStore.h must carry the buyout journal: probe, create, write, drop, load and "
                             "the combined settlement-evidence read")
    if not recover or not sold_mail or not refund_mail or not refund_queue or not missing_payout or not finish_listed:
        raise AssertionError("TbHostAhBot.cpp must have RecoverBuyouts, SendSoldMail, SendRefundMail, QueueRefundMail, "
                             "SendMissingPayout and FinishListedJournalSale")

    # --- Finding 1: no gold can be claimed from a settlement that has not landed. ---
    # One transaction holds the refund, the sold mail, the auction delete and the bought items' deletes (no
    # separate cleanup), and both of its mail receivers must be offline, because the core hands mail to a
    # connected player's mailbox before the commit.
    require(step, "StepBuyOne", "if (!state.buyoutsRecovered)", "if (state.buyBlocked)",
            "house->RemoveAuction(trans, posting)",
            "CharacterDatabase.AsyncCommitTransaction(trans)", "settlement.node = std::move(removedNode)",
            "house->SendAuctionSold(", "QueueRefundMail(house, record, trans)")
    if "SendAuctionOutbid(" in step:
        raise AssertionError("the refund mail must carry the delivery delay: a mail claimable at once can be gone "
                             "before the settlement reads its proof back, and the refund would be sent twice")
    if step.count("BeginTransaction(") != 1:
        raise AssertionError("the settlement must be one transaction: the refund, the removal and the sold mail")
    if "item->SaveToDB(" in step or "FSetState(" in step:
        raise AssertionError("the items must not be deleted before the sale is confirmed: SaveToDB destroys them, "
                             "and a rejected settlement puts the listing back with its items")
    if "++state.bought" in step or "state.copperSpent" in step:
        raise AssertionError("StepBuyOne must not count a sale before the database has it")
    if "SendAuctionWon(" in step or "SendAuctionWon(" in settle or "SendAuctionWon(" in dispose:
        raise AssertionError("bought items are deleted with the auction, not mailed to the offline buyer")

    # --- Review s, finding 1, and #469 finding 1: a reconnect must not leave a paid auction live. ---
    # The pinned core retries a statement on a new autocommit connection after a lost connection, so one statement
    # can commit alone. The auction delete is the LAST statement, so a payout mail can land while the delete does
    # not; the settlement never restores such a row (PlanSettlement finishes it instead). The delete stays last
    # because that keeps the window smallest: a split before it never commits a payout together with the delete.
    remove_at = step.find("house->RemoveAuction(trans, posting)")
    sold_at = step.find("house->SendAuctionSold(")
    refund_at = step.find("QueueRefundMail(house, record, trans)")
    commit_at = step.find("CharacterDatabase.AsyncCommitTransaction(trans)")
    if not (0 <= refund_at < sold_at < remove_at < commit_at):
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

    # --- Review round 2 finding 1: the auction delete is not a completed payout. ---
    # Every buyout is journaled in the characters database before its transaction. A split can commit the delete
    # (the transaction's last statement) while the sold mail and the refund roll back, and a restart loses the
    # in-memory settlement; the journal row carries every field a payout mail needs and the bought items' guids, so
    # the missing mail is sent again and the sale is counted only when the auction row and both mails are there.
    require(step, "StepBuyOne", "EnsureBuyoutJournal(state)", "MakeSettlementRecord(", "TbCharStore::RecordBuyout(record)",
            "settlement.record = record")
    journal_at = step.find("TbCharStore::RecordBuyout(record)")
    remove_at = step.find("house->RemoveAuction(trans, posting)")
    if not (0 <= journal_at < remove_at):
        raise AssertionError("the journal row must be durable before the listing is removed and the mails written")
    require(journal_write, "TbCharStore::RecordBuyout", "ON DUPLICATE KEY UPDATE", "BuyoutJournaled(")
    require(journal_probe, "TbCharStore::HasBuyoutJournal", "auction_id", "seller_guid", "item_guids")
    require(journal_create, "TbCharStore::CreateBuyoutJournal", "CREATE TABLE IF NOT EXISTS")
    require(journal_drop, "TbCharStore::DropBuyout", "DELETE FROM")
    require(evidence, "TbCharStore::BuyoutEvidenceFor", "`auctionhouse`", "`mail`", "`subject`", "`receiver`")
    require(settle, "ProcessSettlements", "EvidenceFor(settlement.record)", "PayoutFacts(settlement.record",
            "tbhost::ahbot::PlanSettlement(", "if (step.restore)", "else if (step.deleteRow)",
            "TbCharStore::DeleteAuctionRow(settlement.record.auctionId)", "SendMissingPayout(settlement,",
            "else if (step.payout != tbhost::ahbot::PayoutAction::Done)",
            "DisposeBoughtItems(settlement)", "TbCharStore::DropBuyout(settlement.record.auctionId)",
            "++state.bought", "state.copperSpent += settlement.record.total")
    if "if (evidence->auctionListed)" in settle:
        raise AssertionError("a listed row must not decide the settlement on its own (review: a split can commit a "
                             "payout and leave the delete behind; PlanSettlement also reads the payout mails)")
    if settle.find("++state.bought") < settle.find("DisposeBoughtItems(settlement)"):
        raise AssertionError("the sale counts only once its items are disposed of, after both payouts landed")
    finish_at = settle.find("else if (step.finish)")
    if finish_at < 0 or settle.find("++state.bought") < finish_at:
        raise AssertionError("the sale may be counted only by the finish step")
    if settle.count("++state.bought") != 1:
        raise AssertionError("exactly one place counts a sale")
    if "state.bought" in settle[settle.find("Phase::Waiting"):settle.find("Phase::Verifying")]:
        raise AssertionError("a true commit answer is not proof of the sale: the evidence read decides")
    require(sold_mail, "SendSoldMail", "MailDraft(SoldMailSubject(record)",
            "AuctionHouseMgr::BuildAuctionSoldMailBody(", "CalculateAuctionHouseCut(", "AddMoney(",
            "MailReceiver(nullptr, record.sellerGuid)", "DirectCommitTransaction(")
    require(refund_mail, "SendRefundMail", "QueueRefundMail(house, record, trans)", "DirectCommitTransaction(")
    require(refund_queue, "QueueRefundMail", "MailDraft(RefundMailSubject(record)", "AddMoney(record.refund)",
            "MailReceiver(nullptr, record.bidderGuid)", "CONFIG_MAIL_DELIVERY_DELAY")
    require(service, "std::string SoldMailSubject(", "BuildAuctionMailSubject(", "AuctionMailType::Sold")
    require(service, "std::string RefundMailSubject(", "AuctionMailType::Outbid")
    if "CharacterDatabase.CommitTransaction(trans)" in sold_mail or "CharacterDatabase.CommitTransaction(trans)" in refund_mail:
        raise AssertionError("a payout mail is committed directly: a queued commit could land after the read-back "
                             "and make the settlement send the same mail twice")
    require(pure, "TbHostAhBotBuyerPure.h", "enum class PayoutAction", "inline PayoutAction NextPayoutAction(",
            "struct SettlementFacts", "struct SettlementStep", "inline SettlementStep PlanSettlement(",
            "inline std::vector<std::size_t> RecoveryPass(")
    require(store, "TbCharStore::BuyoutRecord", "struct BuyoutEvidence", "bool RefundDue() const",
            "inline std::optional<BuyoutEvidence> BuyoutEvidenceFor(")
    if "if (!soldMail && soldPayable)" not in function_body(pure, "inline PayoutAction NextPayoutAction("):
        raise AssertionError("a missing sold mail must be sent before the refund is considered, and only to a "
                             "receiver that still exists")
    require(recover, "RecoverBuyouts", "TbCharStore::LoadBuyouts(", "RecoveryPass(", "state.recoveryCursor",
            "EvidenceFor(record)", "tbhost::ahbot::PlanSettlement(", "FinishListedJournalSale(record)",
            "SendSoldMail(record)", "SendRefundMail(record)", "DisposeJournalItems(record)",
            "TbCharStore::DropBuyout(record.auctionId)")
    if "if (evidence->auctionListed)" in recover:
        raise AssertionError("a listed journal row must not be dropped on its own (review: a split can commit a "
                             "payout and leave the delete behind)")
    require(finish_listed, "FinishListedJournalSale", "house->RemoveAuction(trans, auction)", "FSetState(ITEM_REMOVED)",
            "item->SaveToDB(trans)", "TbCharStore::DeleteAuctionRow(record.auctionId)")
    require(journal_load, "TbCharStore::LoadBuyouts", "ORDER BY")
    if "processed >= kJournalRecoveryPerTick" in recover:
        raise AssertionError("the recovery pass must rotate through the journal, not always read the first rows")
    require(restore, "RestoreSettlement", "TbCharStore::DropBuyout(settlement.record.auctionId)")
    require(dispose, "DisposeBoughtItems", "FSetState(ITEM_REMOVED)", "item->SaveToDB(cleanup)",
            "CharacterDatabase.CommitTransaction(cleanup)")
    if "FSetState(" in restore or "SaveToDB(" in restore:
        raise AssertionError("the restore must not touch the listing's items: they are deleted only after a "
                             "confirmed sale, and SaveToDB would have destroyed them")
    require(service, "void DisposeJournalItems(", "Item::DeleteFromDB(")

    # --- Review s, finding 2: a settlement whose read does not answer is never given up. ---
    for forbidden in ("kSettlementReadAttempts", "it is given up", "DropSettlementObjects(", "readFailures >="):
        if forbidden in settle or forbidden in service.replace(drop, "").replace(restore, ""):
            raise AssertionError(f"a settlement must never be given up ({forbidden})")
    if "SettlementAfterCommit(" in settle or "SettlementAfterReadBack(" in settle:
        raise AssertionError("the transaction answer is not a verdict in either direction: the evidence decides")
    require(restore, "RestoreSettlement", "AddAuction(CharacterDatabaseTransaction()")
    require(drop, "DropSettlementObjects", "delete item;", "Items.clear()")
    if "DropSettlementObjects(settlement)" not in restore:
        raise AssertionError("the missing-house restore must free the settlement's Item objects")
    require(settle, "ProcessSettlements", "kSettlementChecksPerTick", "SettlementReadPlan(", "retryAtMs",
            "kSettlementRetryMs", "could not be checked in the characters database",
            "settlement.commit.get()", "Phase::Verifying")
    if "if (verdict" in settle or "== SettlementVerdict" in settle:
        raise AssertionError("the settlement must branch on the evidence read, not on a verdict")
    require(service, "AnyUnconfirmedSettlement", "settlement.readFailures > 0")
    no_evidence_at = settle.find("if (!evidence)")
    if no_evidence_at < 0:
        raise AssertionError("a settlement whose evidence read does not answer must keep its place")
    no_evidence_branch = settle[no_evidence_at:settle.find("continue;", no_evidence_at)]
    for forbidden in ("RestoreSettlement(", "++state.bought", "DisposeBoughtItems(", "DropBuyout("):
        if forbidden in no_evidence_branch:
            raise AssertionError(f"a failed evidence read is never a verdict, but it reaches {forbidden}")
    if "held.push_back(" not in no_evidence_branch:
        raise AssertionError("a settlement whose evidence read does not answer is kept, never dropped")

    # --- Review s, finding 1: one failed read must not hold up the auctions behind it. ---
    require(settle, "ProcessSettlements", "SettlementSlot", "settlements.size()")
    require(pure, "TbHostAhBotBuyerPure.h", "struct SettlementSlot", "inline std::vector<bool> SettlementReadPlan(")
    if "settlements.front()" in settle:
        raise AssertionError("the pass must visit every held settlement, not just the queue front")
    if "break;" in settle:
        raise AssertionError("a held settlement must not stop the pass: the entries behind it are independent")

    # --- Review round 2 finding 3: the settlement work runs inside the slice budget. ---
    require(settle, "ProcessSettlements", "std::chrono::steady_clock::time_point const& started", "std::uint64_t budgetUs")
    budget_at = settle.find("SliceSpent(started, budgetUs)")
    evidence_at = settle.find("EvidenceFor(settlement.record)")
    if budget_at < 0 or evidence_at < 0 or budget_at > evidence_at:
        raise AssertionError("the settlement's evidence read must be checked against the slice budget first")
    if "CommitTransaction(" in settle:
        raise AssertionError("the settlement pass must not run its own transaction: each payout is its own statement")

    for forbidden in ("DELETE FROM", "PExecute", "Query(", "Execute("):
        if forbidden in step or forbidden in settle or forbidden in restore or forbidden in dispose or forbidden in enqueue:
            raise AssertionError(f"the buyer must not use {forbidden}")

    update_body = function_body(service, "void Update(")
    if "ProcessSettlements(" in update_body:
        raise AssertionError("settlement reads must run inside the budgeted slice, not at the top of Update")
    require(update_body, "Update", "JournalReady(state, nowMs)", "RecoverBuyouts(state)")
    recover_at = update_body.find("RecoverBuyouts(state)")
    enabled_at = update_body.find("if (!Enabled())")
    if recover_at < 0 or (enabled_at >= 0 and recover_at > enabled_at):
        raise AssertionError("journal rows a previous run left behind must be finished whatever the service switch")
    # With the buyer off nothing reads or writes the journal, so its information_schema probe must not run at all;
    # the buyer-on path is rate limited by the probe gate while the characters database does not answer.
    journal_ready = function_body(service, "bool JournalReady(")
    require(journal_ready, "JournalReady", "journalGate.Due(sPlayerbotAIConfig.ahBotBuyerEnabled, nowMs)",
            "EnsureBuyoutJournal(state)")
    if "TbCharStore::HasBuyoutJournal" in journal_ready:
        raise AssertionError("JournalReady must not probe the journal table: with the buyer off the check must not "
                             "run at all, and with it on the probe is rate limited in EnsureBuyoutJournal")
    journal_probe = function_body(service, "bool EnsureBuyoutJournal(")
    require(journal_probe, "EnsureBuyoutJournal", "journalGate.Due(sPlayerbotAIConfig.ahBotBuyerEnabled, NowMs())",
            "journalGate.Missed(", "TbCharStore::HasBuyoutJournal(&answered)")
    if "journalAbsent" in service:
        raise AssertionError("an answered 'no table' is not remembered separately: the buyer-off path never asks")
    reload_body = function_body(service, "std::string Reload()")
    require(reload_body, "Reload", "journalGate.Reset()", "journalCreateTried = false")
    if "if (!EnsureBuyoutJournal(state))" not in step:
        raise AssertionError("the buyer must take no listing while its journal is unusable")
    if "if (!EnsureBuyoutJournal(state))" not in enqueue:
        raise AssertionError("the buy cycle must not start while its journal is unusable")
    if "if (!state.buyoutsRecovered)" not in enqueue:
        raise AssertionError("the buy cycle must wait for the journal recovery: a row of this run's in-flight "
                             "buyout must never be read by the recovery")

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
            "StepBuyOne(state)", "maxOps", "budgetUs", "ProcessSettlements(state, started, budgetUs)")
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

    # --- Review 392 finding 2 and round 2 finding 2: the index rebuild is bounded and resumes in place. ---
    # The house's ids are copied a chunk per tick and resumed at the stored position: the next chunk starts at the
    # node it stopped on, never at the beginning of the house. A node that was removed invalidates the stored
    # iterator, so the build starts over (an erased key is found before the iterator is read again).
    require(enqueue, "EnqueueBuyCycle", "kBuyerIndexChunk", "scan.indexing", "scan.indexResume", "scan.indexIt",
            "scan.indexNextKey", "house->GetAuction(scan.indexNextKey)", "it = scan.indexIt")
    if "it->first <= scan.indexAfter" in enqueue:
        raise AssertionError("a resumed index build must not walk the prefix it already copied")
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
    for required in ("Buyer=", "Bought=", "Bids=", "SkippedBid=", "SkippedPrice=", "Spent="):
        if required not in status_body:
            raise AssertionError(f"Status must print {required}")

    # --- TBF #622: the offline buyer bids when the owner's keys allow it. ---
    # A Bid verdict is acted on by a single auction-row statement of its own (the core's own offline buyer writes
    # the same one), journaled first, and the outbid bidder is refunded only after the row proves the bid.
    start_bid = function_body(service, "bool StartBid(")
    bids = function_body(service, "void ProcessBids(")
    apply_bid = function_body(service, "void ApplyBidToPosting(")
    if not start_bid or not bids or not apply_bid:
        raise AssertionError("TbHostAhBot.cpp must have StartBid, ProcessBids and ApplyBidToPosting")
    require(step, "StepBuyOne", "IsBidCandidate(", "MayBidOnListing(", "StartBid(state", "HasPendingBid(")
    require(start_bid, "StartBid", "MakeSettlementRecord(", "TbCharStore::JournalKind::Bid",
            "TbCharStore::RecordBuyout(record)", "state.pendingBids.push_back(")
    if "WriteAuctionBid(" in start_bid or "BeginTransaction(" in start_bid:
        raise AssertionError("StartBid only journals the bid: the row statement is written in the budgeted bid pass")
    require(bids, "ProcessBids", "TbCharStore::WriteAuctionBid(", "PlanBidSettlement(", "SendRefundMail(",
            "ApplyBidToPosting(", "TbCharStore::DropBuyout(", "++state.bids", "kBidChecksPerTick")
    bid_write_at = bids.find("TbCharStore::WriteAuctionBid(")
    refund_at = bids.find("SendRefundMail(")
    evidence_at = bids.find("EvidenceFor(bid.record)")
    if not (0 <= bid_write_at < evidence_at < refund_at):
        raise AssertionError("the bid is written, read back, and only then is the outbid bidder paid")
    for forbidden in ("BeginTransaction(", "Execute(", "PExecute", "Query("):
        if forbidden in bids or forbidden in start_bid or forbidden in apply_bid:
            raise AssertionError(f"a bid must not use {forbidden}: it is one statement and a read-back")
    require(apply_bid, "ApplyBidToPosting", "posting->Bidder = ObjectGuid::Create<HighGuid::Player>(",
            "posting->BidAmount = record.total", "AuctionPostingServerFlag::GmLogBuyer")
    if "++state.bids" in start_bid or "++state.bids" in step:
        raise AssertionError("a bid is counted only once its row and refund are proven, in ProcessBids")
    # The scan queues bid-only listings only when the configuration admits them; a refused one is the counter's.
    bid_candidate_at = enqueue.find("IsBidCandidate(")
    skipped_bid_at = enqueue.find("++state.skippedBid")
    if bid_candidate_at < 0 or skipped_bid_at < 0 or bid_candidate_at > skipped_bid_at:
        raise AssertionError("the scan must queue a bid-capable listing before it counts a configuration refusal")
    require(pure, "TbHostAhBotBuyerPure.h", "inline bool BiddingEnabled(", "inline bool MayBidOnListing(",
            "inline bool IsBidCandidate(", "struct BidSettlementFacts", "struct BidSettlementStep",
            "inline BidSettlementStep PlanBidSettlement(", "bool commodity", "bool hasBid")
    plan_bid = function_body(pure, "inline BidSettlementStep PlanBidSettlement(")
    if plan_bid.find("if (!facts.bidLanded)") < 0 or plan_bid.find("step.sendRefund = true") < 0:
        raise AssertionError("PlanBidSettlement must place the bid before it pays anything")
    if plan_bid.find("if (!facts.bidLanded)") > plan_bid.find("step.sendRefund = true"):
        raise AssertionError("the refund branch must follow the bid-landed check")
    # The journal carries the kind and the auction row's bid state, so a bid row survives a restart.
    require(store, "TbCharStore::BuyoutRecord", "JournalKind kind", "enum class JournalKind")
    require(store, "TbCharStore::CreateBuyoutJournal", "`kind`")
    require(store, "TbCharStore::HasBuyoutJournal", '"kind"')
    require(store, "TbCharStore::RecordBuyout", "record.kind")
    require(store, "TbCharStore::LoadBuyouts", "`kind`", "record.kind")
    require(store, "TbCharStore::EnsureBuyoutJournalSchema", "ALTER TABLE", "ADD COLUMN `kind`")
    require(store, "TbCharStore::WriteAuctionBid", "UPDATE `auctionhouse` SET `bidder`", "`bidAmount`")
    require(evidence, "TbCharStore::BuyoutEvidenceFor", "`bidder`", "`bidAmount`")
    if "Replay the bid" in bids:
        raise AssertionError("bids are settled by the evidence plan, not a replay of the statement")
    recover_at = recover.find("JournalKind::Bid")
    if recover_at < 0:
        raise AssertionError("RecoverBuyouts must hand a bid row to the bid pass, never to the buyout rules")
    # The config key is read by the service, and both keys stay off in the shipped template.
    if "ahBotBuyerBidAgainstPlayers" not in service:
        raise AssertionError("the buyer must read AiPlayerbot.AhBot.Buyer.BidAgainstPlayers")
    if "GetBoolDefault(\"AiPlayerbot.AhBot.Buyer.BidAgainstPlayers\", false)" not in config_cpp:
        raise AssertionError("PlayerbotAIConfig.cpp must read Buyer.BidAgainstPlayers, default false")
    if not re.search(r"^AiPlayerbot\.AhBot\.Buyer\.BidAgainstPlayers = 0$", conf, re.MULTILINE):
        raise AssertionError("the shipped config must set AiPlayerbot.AhBot.Buyer.BidAgainstPlayers = 0")
    if not re.search(r"^AiPlayerbot\.AhBot\.Buyer\.AlwaysBidMaxCalculatedPrice = 0$", conf, re.MULTILINE):
        raise AssertionError("the shipped config must keep AlwaysBidMaxCalculatedPrice = 0")

    # The docs and the migration describe the bid round, not a deferred bid.
    for rel, needles in (
        ("docs/server/settings/economy.md", ("BidAgainstPlayers", "Bids=")),
        ("docs/server/admin-commands.md", ("Bids=",)),
        ("forever/docs/AHBOT-304-NOTES.md", ("Bids=",)),
        ("forever/sql/characters/2026_11_30_00_tb_ahbot_bid.sql", ("ADD COLUMN `kind`", "CREATE TABLE IF NOT EXISTS")),
    ):
        text = read(rel)
        for needle in needles:
            if needle not in text:
                raise AssertionError(f"{rel} must describe {needle}")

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
