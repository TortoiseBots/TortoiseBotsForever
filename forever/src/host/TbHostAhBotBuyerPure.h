#pragma once

// Pure rules of the offline auction-house buyer (TBF #358), ported from TB runtime/AhBotService.cpp
// (EnqueueBuyCycle, StepBuyOne): which of a house's listings may be bought, what a whole posting costs, and
// which verdict this round acts on. No core includes: forever/tools/test_ahbot_buyer_policy.cpp builds this
// header on its own.
//
// Round 1 is buyout-only. A posting the TB rule answers `Bid` is counted and left alone until the core has a
// public offline PlaceBid; `ActOn` is the single place that decision lives.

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

// What happens to a bought listing once the database has answered for it. The buyout is one transaction whose
// LAST statement is the auction delete (the outbid refund and the sold mail come first). The pinned core's
// connection retries a statement on a new, autocommit connection after a lost connection, so a transaction can
// split: what ran before the loss rolls back and the rest commits one statement at a time. Because the delete is
// last, any committed part of a split always contains it: an auction row still in the database therefore proves
// that no payout of this buyout committed, and putting the listing back cannot pay anyone twice.
enum class SettlementVerdict
{
    Verify,    // the statements ran; read the auction row back (the core does not report the COMMIT itself)
    Restore,   // nothing of the buyout is in the database: the listing goes back as it was
    Sold,      // the auction row is gone: the sale is durable
    Retry      // the read did not answer: keep the settlement and its listing, stop new buyouts, ask again later
};

// The transaction's answer: false means a statement failed and the transaction was rolled back.
inline SettlementVerdict SettlementAfterCommit(bool statementsRan)
{
    return statementsRan ? SettlementVerdict::Verify : SettlementVerdict::Restore;
}

// The read-back of the auction row. A read that does not answer is never a verdict and never gives up: the
// listing stays held (and recoverable) until the database answers, because giving up would leave the auction in
// the database but gone from the live house, where its seller can neither see nor cancel it.
inline SettlementVerdict SettlementAfterReadBack(std::optional<bool> auctionRowPresent)
{
    if (!auctionRowPresent)
        return SettlementVerdict::Retry;
    return *auctionRowPresent ? SettlementVerdict::Restore : SettlementVerdict::Sold;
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

// Round 1 candidates need a buyout; a listing without one is only counted as skipped-bid (see IsBidOnlyListing).
inline bool IsBuyCandidate(BuyCandidateFacts const& facts, bool includeBotListings,
    std::uint32_t minListingAgeSeconds)
{
    return IsMarketListing(facts, includeBotListings, minListingAgeSeconds) && facts.buyoutOrUnitPrice > 0;
}

// A player's listing the seller would have to bid on: nothing to buy out, so round 1 counts it and leaves it.
inline bool IsBidOnlyListing(BuyCandidateFacts const& facts, bool includeBotListings,
    std::uint32_t minListingAgeSeconds)
{
    return IsMarketListing(facts, includeBotListings, minListingAgeSeconds) && facts.buyoutOrUnitPrice == 0;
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

// Round 1 acts on a buyout only; a Bid verdict (and a Skip) changes nothing.
inline bool ActOn(ai::AhBotBuyEval const& eval)
{
    return eval.action == ai::AhBotBuyDecision::Buyout;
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
