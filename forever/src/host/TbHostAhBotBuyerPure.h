#pragma once

// Pure rules of the offline auction-house buyer (TBF #358, bids TBF #622), ported from TB runtime/AhBotService.cpp
// (EnqueueBuyCycle, StepBuyOne): which of a house's listings may be bought or bid on, what a whole posting costs,
// and which verdict the buyer acts on. No core includes: forever/tools/test_ahbot_buyer_policy.cpp builds this
// header on its own.
//
// The TB rule answers Buyout, Bid or Skip. A buyout takes the listing off the house; a bid leaves it running with
// the seller as its bidder and the outbid bidder refunded. Bidding is off unless the owner sets
// `Buyer.BidAgainstPlayers` or `Buyer.AlwaysBidMaxCalculatedPrice` (both ship off): a Bid verdict the
// configuration refuses is counted and left alone, as every bid was while the buyer was buyout-only.

#include "runtime/policy/ah/AhBotServicePolicy.h"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <vector>

namespace tbhost
{
namespace ahbot
{

// One house's scan reads at most this many listings per buy cycle; the next cycle resumes where it stopped, so a
// house with more listings is covered over several cycles instead of in one burst.
inline constexpr std::uint32_t kBuyerScanCap = 2000;

// How many listing ids one tick copies into a house's index before it yields. A house of several thousand
// listings is indexed over several ticks under the same tick budget as the rest of the scan.
inline constexpr std::uint32_t kBuyerIndexChunk = 256;

// The buyout journal's table is looked up in information_schema. With the buyer off nothing reads or writes the
// journal, so it is not looked up at all; with the buyer on and the characters database not answering, the probe is
// repeated at most once per interval instead of on every world tick.
struct JournalProbeGate
{
    static constexpr std::uint64_t kRetryMs = 30000;

    std::uint64_t retryAtMs = 0;

    bool Due(bool buyerEnabled, std::uint64_t nowMs) const { return buyerEnabled && nowMs >= retryAtMs; }
    void Missed(std::uint64_t nowMs) { retryAtMs = nowMs + kRetryMs; }
    void Reset() { retryAtMs = 0; }
};

// The journal rows one recovery pass reads, in the order it reads them. `auctionIds` is the store's ordered list
// (ORDER BY auction_id), so the pass starts after the row the last pass ended on and wraps once; a row that has to
// wait for its mail or its database answer cannot keep the rows behind it from ever being read, and no row is
// read twice before every row was read once.
inline std::vector<std::size_t> RecoveryPass(std::vector<std::uint32_t> const& auctionIds, std::uint32_t afterId,
    std::size_t limit)
{
    std::vector<std::size_t> pass;
    if (auctionIds.empty() || limit == 0)
        return pass;
    std::size_t start = 0;
    while (start < auctionIds.size() && auctionIds[start] <= afterId)
        ++start;
    if (start == auctionIds.size())
        start = 0;
    for (std::size_t n = 0; n < auctionIds.size() && pass.size() < limit; ++n)
        pass.push_back((start + n) % auctionIds.size());
    return pass;
}

// The scan's cursor over one house's id index. A sweep starts at a rotated position and wraps once, so every
// listing is examined before the index is read again, and a sweep cut short by the tick budget or by the cap
// resumes at the first listing it did not examine instead of skipping the rest of the window. The caller stops
// at a candidate it did not act on: the cursor only moves over a listing once that listing was examined.
struct BuyScanCursor
{
    std::size_t size = 0;       // ids in the index
    std::size_t start = 0;      // the rotation point of this sweep
    std::size_t next = 0;       // the id to examine now
    std::size_t examined = 0;   // ids examined this cycle
    bool wrapped = false;

    void Begin(std::size_t houseSize, std::size_t rotation)
    {
        size = houseSize;
        start = houseSize != 0 ? rotation % houseSize : 0;
        next = start;
        examined = 0;
        wrapped = false;
    }

    // The sweep examined every id (or the house was empty): the index is read again next cycle.
    bool Complete() const { return size == 0 || (wrapped && next >= start); }

    std::size_t Index() const { return next; }

    void Step()
    {
        if (size == 0)
            return;
        ++examined;
        ++next;
        if (next >= size)
        {
            wrapped = true;
            next = 0;
        }
    }
};

// A house's scan state right after its index was read. An empty house holds no id to examine: it is done for this
// cycle and its index is not marked usable, so the next step can never index an empty vector. A cursor that is
// already complete is done the same way.
struct BuyIndexRead
{
    bool indexed;
    bool doneThisCycle;
};

inline BuyIndexRead AfterIndexRead(BuyScanCursor const& cursor)
{
    bool const usable = cursor.size != 0;
    return BuyIndexRead{ usable, !usable || cursor.Complete() };
}

// What the buy scan does next with one house. A house whose part of the cycle is over is finished (its candidates
// queued, the scan moved to the next house) before anything else: a sweep that completed this cycle marks the
// index stale and the house done together, and reading the index again first would start a second pass over the
// same house in the same cycle - with no candidate in it, a pass that never ends and never reaches the next house.
// So one house gets at most one pass per buy cycle (per configured interval), and the next cycle re-reads it.
enum class BuyScanAction
{
    Finish,   // queue the house's candidates and move to the next house
    Index,    // read the house's listing ids (a new sweep)
    Examine   // examine the listing under the cursor
};

inline BuyScanAction NextBuyScanAction(bool indexed, bool doneThisCycle, std::size_t idCount)
{
    if (doneThisCycle)
        return BuyScanAction::Finish;
    if (!indexed || idCount == 0)
        return BuyScanAction::Index;  // an empty (or stale-empty) index holds no id to examine
    return BuyScanAction::Examine;
}

// What a sold buyout still owes. The buyout is one transaction whose last statement is the auction delete, so a
// committed tail always contains it; the core, though, retries a statement on a new autocommit connection after a
// lost connection, so the delete can land while the refund and the sold mail roll back. The sale is therefore
// finished only when both mails are in the characters database; a missing one is sent again in its own statement
// and checked on the next pass. The order matters only for the log: the seller's payout is repaired first.
enum class PayoutAction
{
    SendSold,    // the seller's sold mail is not in the characters database
    SendRefund,  // an outbid bidder's refund is due and its mail is not there
    Done         // every payout is durable: the sale counts and the bought items go
};

// A payout whose receiver character no longer exists can never be written; the sale is finished without it
// instead of waiting forever, which under-pays (the character is gone) and never pays twice.
inline PayoutAction NextPayoutAction(bool soldMail, bool refundDue, bool refundMail, bool soldPayable = true,
    bool refundPayable = true)
{
    if (!soldMail && soldPayable)
        return PayoutAction::SendSold;
    if (refundDue && !refundMail && refundPayable)
        return PayoutAction::SendRefund;
    return PayoutAction::Done;
}

// What one settlement's evidence read says (the auction row and both payout mails), plus whether each payout's
// receiver still exists so its mail can ever be written.
struct SettlementFacts
{
    bool auctionListed = false;
    bool soldMail = false;
    bool refundDue = false;
    bool refundMail = false;
    bool soldPayable = true;
    bool refundPayable = true;
};

// What one evidence read asks a pass to do. The auction delete is the transaction's last statement, but the core
// retries a statement on a new autocommit connection after a lost connection: a split can commit a payout and
// leave the delete behind. A listed row is therefore only undone when NO payout mail exists; once any mail is
// there the sale is finished (the row is deleted, the missing mail sent) because restoring it would pay the same
// sale twice. `finish` is set only when the row is gone and every payout the sale owes is durable (or can never
// be written), which is the only state that counts the sale and disposes of the bought items.
struct SettlementStep
{
    bool restore = false;
    bool deleteRow = false;
    PayoutAction payout = PayoutAction::Done;
    bool finish = false;
};

inline SettlementStep PlanSettlement(SettlementFacts const& facts)
{
    SettlementStep step;
    step.payout = NextPayoutAction(facts.soldMail, facts.refundDue, facts.refundMail, facts.soldPayable,
        facts.refundPayable);
    if (!facts.auctionListed)
    {
        step.finish = step.payout == PayoutAction::Done;
        return step;
    }
    if (!facts.soldMail && !facts.refundMail)
    {
        // The delete is last, so a split that committed a mail before it always leaves the mail behind: with no
        // mail at all nothing was paid, and the listing goes back exactly as it was.
        step.restore = true;
        step.payout = PayoutAction::Done;
        return step;
    }
    step.deleteRow = true;
    return step;
}

// What one held settlement offers a pass: whether its transaction has answered, and whether its next read is due.
struct SettlementSlot
{
    bool commitReady = false;  // the transaction has answered (a settlement already past it counts as ready)
    bool retryDue = true;      // its next read is due (a read that did not answer waits before the next)
};

// Which held settlements one pass reads back, in queue order. The entries are independent: one the database has
// not answered for, or one still inside its retry delay, is skipped and keeps its place, so an auction behind it
// whose transaction did answer is restored (or counted) in the same pass instead of being stranded outside the
// live house. Only the pass's read budget stops entries behind a due one; they keep their place for the next tick.
inline std::vector<bool> SettlementReadPlan(std::vector<SettlementSlot> const& slots, std::uint32_t readsLeft)
{
    std::vector<bool> plan(slots.size(), false);
    for (std::size_t i = 0; i < slots.size() && readsLeft > 0; ++i)
    {
        if (!slots[i].commitReady || !slots[i].retryDue)
            continue;
        plan[i] = true;
        --readsLeft;
    }
    return plan;
}

// The TB buyer rule is uint32 copper; a posting worth more is not bought.
inline constexpr std::uint64_t kBuyerMaxCopper = 0x7fffffffULL;

// Who owns a listing's character, as far as the account lookup can tell. Unknown is a real state (the character
// cache has no account or the login lookup failed): the buyer must not pay it, because a pool account that the
// lookup missed would otherwise turn conjured buyer gold back into pool gold.
enum class OwnerKind : std::uint8_t
{
    Unknown = 0,
    Player,
    Pool
};

// What the scan and the re-check in StepBuyOne know about one listing.
struct BuyCandidateFacts
{
    bool ownerEmpty = false;
    bool ownerIsSeller = false;
    bool ownerIsSellerAccount = false;
    bool bidderIsSeller = false;
    bool ownerConnected = false;
    bool bidderConnected = false;
    OwnerKind ownerKind = OwnerKind::Unknown;
    bool expired = false;
    std::int64_t ageSeconds = 0;
    std::uint64_t buyoutOrUnitPrice = 0;
    bool commodity = false;  // a unit price for a stack; the core has no bid on a commodity, only a buyout
    bool hasBid = false;     // a bidder or a bid amount is already on the listing
};

// TB's ownership, age and lifetime rules, shared by a buyable listing and one that only takes a bid: the seller
// must not own or have bid on it, ownership must be verified (a player, or a pool account it may include), and a
// pool character's listing is a conjured-gold loop unless the owner asks for it.
//
// The poster and the current bidder must also be offline. The settlement writes their mail (the sold payout, the
// refund of an outbid bidder) inside its transaction, and the core hands mail to a connected player's mailbox the
// moment it is written (MailDraft::SendMailTo), before the commit. A connected party could then claim gold from a
// sale the database rolled back, so their listing waits for them to log off.
inline bool IsMarketListing(BuyCandidateFacts const& facts, bool includeBotListings,
    std::uint32_t minListingAgeSeconds)
{
    if (facts.ownerEmpty || facts.ownerIsSeller || facts.ownerIsSellerAccount || facts.bidderIsSeller)
        return false;
    if (facts.ownerConnected || facts.bidderConnected)
        return false;
    if (facts.expired)
        return false;
    if (facts.ageSeconds < static_cast<std::int64_t>(minListingAgeSeconds))
        return false;
    if (facts.ownerKind == OwnerKind::Unknown)
        return false;
    if (facts.ownerKind == OwnerKind::Pool && !includeBotListings)
        return false;
    return true;
}

// A buy out needs a price; a listing without one can only take a bid (IsBidCandidate).
inline bool IsBuyCandidate(BuyCandidateFacts const& facts, bool includeBotListings,
    std::uint32_t minListingAgeSeconds)
{
    return IsMarketListing(facts, includeBotListings, minListingAgeSeconds) && facts.buyoutOrUnitPrice > 0;
}

// A player's listing with no buyout: it can only take a bid, so the scan queues it when bidding is enabled.
inline bool IsBidOnlyListing(BuyCandidateFacts const& facts, bool includeBotListings,
    std::uint32_t minListingAgeSeconds)
{
    return IsMarketListing(facts, includeBotListings, minListingAgeSeconds) && facts.buyoutOrUnitPrice == 0;
}

// The bid keys. Both ship off; either one turns bidding on: `BidAgainstPlayers` bids over a listing that already
// carries a bid, `AlwaysBidMaxCalculatedPrice` lets the rule bid its whole fair value on a fresh one.
inline bool BiddingEnabled(bool bidAgainstPlayers, bool alwaysBidMaxCalculatedPrice)
{
    return bidAgainstPlayers || alwaysBidMaxCalculatedPrice;
}

// Whether one listing may take a bid. A commodity has no bid on this core (it is priced per unit and bought out
// whole), and a listing that already carries a bid is only outbid when the owner asked for bids against players
// (TB's skip rule); otherwise the same listing is skipped exactly as it was in the buyout-only round.
inline bool MayBidOnListing(BuyCandidateFacts const& facts, bool bidAgainstPlayers,
    bool alwaysBidMaxCalculatedPrice)
{
    if (facts.commodity)
        return false;
    if (!BiddingEnabled(bidAgainstPlayers, alwaysBidMaxCalculatedPrice))
        return false;
    if (!bidAgainstPlayers && facts.hasBid)
        return false;
    return true;
}

// A listing the scan queues for a bid: a market listing with no buyout that the configuration admits.
inline bool IsBidCandidate(BuyCandidateFacts const& facts, bool includeBotListings,
    std::uint32_t minListingAgeSeconds, bool bidAgainstPlayers, bool alwaysBidMaxCalculatedPrice)
{
    return IsBidOnlyListing(facts, includeBotListings, minListingAgeSeconds) &&
        MayBidOnListing(facts, bidAgainstPlayers, alwaysBidMaxCalculatedPrice);
}

// What the whole posting costs. A commodity stores a unit price (the core's IsCommodity) and every item in it
// is bought; anything else stores one price for the posting. `overflow` says the product does not fit uint64.
inline std::uint64_t BuyoutTotal(bool commodity, std::uint64_t unitOrBuyout, std::uint32_t count, bool& overflow)
{
    overflow = false;
    if (!commodity)
        return unitOrBuyout;
    if (count != 0 && unitOrBuyout > std::numeric_limits<std::uint64_t>::max() / count)
    {
        overflow = true;
        return 0;
    }
    return unitOrBuyout * count;
}

// A whole-posting price the uint32 buyer rule can answer for.
inline bool BuyerAmountFits(std::uint64_t total)
{
    return total > 0 && total <= kBuyerMaxCopper;
}

// The rule's copper parameters are uint32; a core value above that is clamped to the cap, never wrapped into a
// different (possibly cheaper) price.
inline std::uint32_t ClampBuyerCopper(std::uint64_t value)
{
    return value > kBuyerMaxCopper ? static_cast<std::uint32_t>(kBuyerMaxCopper) : static_cast<std::uint32_t>(value);
}

// What a vendor would pay for the whole posting. A template's sell price is per item, and the vendor overpay guard
// compares it with the posting's whole price, so a stack of 20 items worth 100 copper each is worth 2000, not 100.
inline std::uint32_t VendorStackValue(std::uint32_t perItemSellPrice, std::uint32_t count)
{
    if (perItemSellPrice == 0 || count == 0)
        return 0;
    return ClampBuyerCopper(std::uint64_t(perItemSellPrice) * count);
}

// The buyout branch: a Bid verdict is taken by PlanBidSettlement, and a Skip changes nothing.
inline bool ActOn(ai::AhBotBuyEval const& eval)
{
    return eval.action == ai::AhBotBuyDecision::Buyout;
}

// What one bid's evidence read says: whether the auction row holds this bid, whether it still holds the state the
// bid was written over, and whether the outbid bidder's refund mail is there.
//
// The bid is one statement of its own, so unlike a buyout it cannot split, but the pinned core retries a lost
// statement on a new autocommit connection: the earlier bidder's refund is therefore written only after the row
// proves the bid, and a row that moved on (sold, expired, or bid by someone else) is never rewritten over.
struct BidSettlementFacts
{
    bool auctionListed = false;
    bool bidLanded = false;     // the row holds this bidder and this amount
    bool atStartState = false;  // the row still holds what it held before the bid statement was written
    bool refundDue = false;
    bool refundMail = false;
    bool refundPayable = true;
};

// What one bid pass does: write the bid again while the row is unchanged, pay the outbid bidder once the bid is
// durable, finish when nothing is owed, or drop the row when the listing moved on before the bid was written.
struct BidSettlementStep
{
    bool placeBid = false;
    bool sendRefund = false;
    bool finish = false;   // the bid is on the row and every payout it owes is durable (or can never be paid)
    bool abandon = false;  // the listing left the house, or moved on, before this bid landed
};

inline BidSettlementStep PlanBidSettlement(BidSettlementFacts const& facts)
{
    BidSettlementStep step;
    if (!facts.bidLanded)
    {
        // Only a row still in the state the bid was written over can take the statement again: a row that moved on
        // belongs to whoever changed it, and a gone row has nothing to bid on.
        if (facts.auctionListed && facts.atStartState)
            step.placeBid = true;
        else
            step.abandon = true;
        return step;
    }
    if (facts.refundDue && !facts.refundMail)
    {
        if (facts.refundPayable)
            step.sendRefund = true;
        else
            step.finish = true;  // a character that no longer exists can never be paid; the bid stands without it
        return step;
    }
    step.finish = true;
    return step;
}

// The `BuyCandidatesPerBuyCycle` "a-b" range as one count, from one roll in [0, max-min].
inline std::uint32_t PickCount(ai::AhBotCycleRange const& range, std::uint32_t roll)
{
    if (range.max <= range.min)
        return range.min;
    return range.min + roll % (range.max - range.min + 1);
}

} // namespace ahbot
} // namespace tbhost
