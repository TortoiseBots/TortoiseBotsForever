// The offline auction-house seller and buyer (TBF #304, #358). Ported from TB runtime/AhBotService.cpp (itself
// ported from mod-ah-bot-plus AuctionHouseBot.cpp@f6858329); the ForeverCore half is the auction creation
// itself, which TB's 1.12 AuctionHouseMgr calls do not have: an AuctionPosting is built and added to the core's
// house object exactly as the core's own AuctionHouseBot does it, and the TB item pool and prices
// (runtime/policy/ah/AhBotItemPoolPolicy.h, AhBotPricingPolicy.h) choose what it lists and for how much. See
// TbHostAhBot.h for the rules, TbHostAhBotPure.h for the coexistence caps and TbHostAhBotBuyerPure.h for what
// the buyer may take.
#include "host/TbCoreGlue.h"
#include "host/TbHostAhBot.h"


#include "TbBotMgr.h"
#include "host/TbEngineBrain.h"
#include "host/TbHostAhBotBuyerPure.h"
#include "host/TbHostAhBotPool.h"
#include "host/TbHostAhBotPricing.h"
#include "host/TbHostAhBotPure.h"
#include "host/TbHostAhBotSeller.h"
#include "host/TbHostGuild.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "runtime/policy/ah/AhBotServicePolicy.h"

#include "CharacterCache.h"
#include "Config.h"
#include "DatabaseEnv.h"
#include "GameTime.h"
#include "Item.h"
#include "Log.h"
#include "ObjectMgr.h"
#include "StringFormat.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstddef>
#include <deque>
#include <future>
#include <map>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// The prelude's sLog is its printf proxy, which TC_LOG_*'s `Log* logInstance = sLog;` cannot take; put the core's
// logger back for this file's own lines.
#undef sLog
#define sLog Log::instance()

namespace tbhost
{
namespace ahbot
{
namespace
{

constexpr std::uint32_t kExpireSweepIntervalMs = 15000;
constexpr std::int64_t kEarlyExpireBufferSec = 60;
constexpr std::uint32_t kMailPurgeBatchSize = 50;
// A buyout waits for its commit answer before the next one is queued, so its extracted node stays valid and
// memory cannot pile up while the database worker is slow.
constexpr std::size_t kMaxPendingSettlements = 64;

struct ItemState
{
    std::uint32_t seller = 0;
    std::uint32_t foreign = 0;
    std::uint64_t cheapestForeignUnit = 0;
};

struct HouseState
{
    std::uint32_t count = 0;
    std::unordered_map<std::uint32_t, ItemState> items;
};

struct PendingSell
{
    std::uint32_t houseId = 0;
    std::uint32_t remaining = 0;
};

struct PendingBuy
{
    std::uint32_t houseId = 0;
    std::uint32_t remaining = 0;
    std::vector<std::uint32_t> candidateIds;
};

// One bought house listing between its removal and its commit answer. The extracted node is kept so a failed
// commit can put the listing (and its bid state) back exactly as it was; nothing about the sale is published
// until the future answers true.
struct PendingSettlement
{
    std::future<bool> commit;
    std::uint32_t houseId = 0;
    std::uint32_t auctionId = 0;
    std::uint64_t total = 0;
    std::map<std::uint32_t, AuctionPosting>::node_type node;
};

// A house's listing ids, read once and walked kBuyerScanCap at a time. The core exposes no ordered seek into its
// house map, so the index is the cheapest way to bound a cycle without walking from the map's beginning.
struct BuyScan
{
    std::vector<std::uint32_t> ids;
    std::size_t next = 0;
};

struct State
{
    bool coreAhBotWarned = false;

    std::uint32_t sellElapsedMs = 0;
    std::uint32_t sellIntervalMs = 60000;
    std::uint32_t buyElapsedMs = 0;
    std::uint32_t buyIntervalMs = 60000;
    std::uint32_t expireElapsedMs = 0;

    std::deque<std::uint32_t> expireIds;
    std::deque<PendingSell> pendingSell;
    std::deque<PendingBuy> pendingBuy;
    std::deque<PendingSettlement> settlements;
    std::unordered_map<std::uint32_t, BuyScan> buyScan;
    std::unordered_map<std::uint32_t, HouseState> houses;
    bool buyCyclePending = false;

    std::uint64_t lastSliceUs = 0;
    std::uint64_t maxSliceUs = 0;
    std::uint64_t listed = 0;
    std::uint64_t expired = 0;
    std::uint64_t retiredRemoved = 0;
    std::uint64_t mailsPurged = 0;
    std::uint64_t bought = 0;
    std::uint64_t skippedBid = 0;
    std::uint64_t skippedPrice = 0;
    std::uint64_t copperSpent = 0;
};

State& Get()
{
    static State state;
    return state;
}

std::vector<std::uint32_t> EnabledHouseIds()
{
    return EnabledHouses(sWorld->getBoolConfig(CONFIG_ALLOW_TWO_SIDE_INTERACTION_AUCTION));
}

void HouseTargets(std::uint32_t houseId, std::uint32_t& outMin, std::uint32_t& outMax)
{
    switch (FactionOfHouse(houseId))
    {
        case HouseFaction::Alliance:
            outMin = sPlayerbotAIConfig.ahBotAllianceMinItems;
            outMax = sPlayerbotAIConfig.ahBotAllianceMaxItems;
            break;
        case HouseFaction::Horde:
            outMin = sPlayerbotAIConfig.ahBotHordeMinItems;
            outMax = sPlayerbotAIConfig.ahBotHordeMaxItems;
            break;
        default:
            outMin = sPlayerbotAIConfig.ahBotNeutralMinItems;
            outMax = sPlayerbotAIConfig.ahBotNeutralMaxItems;
            break;
    }
}

std::uint32_t RollIntervalMs(std::string const& raw)
{
    ai::AhBotCycleRange const range = ai::ParseAhBotRange(raw, 1, 1, 1440);
    std::uint32_t const minutes = (range.min == range.max) ? range.min : urand(range.min, range.max);
    return minutes * 60000;
}

void RebuildHouseState(State& state, std::uint32_t houseId, AuctionHouseObject* house)
{
    HouseState fresh;
    if (house)
    {
        for (auto it = house->GetAuctionsBegin(); it != house->GetAuctionsEnd(); ++it)
        {
            AuctionPosting const& posting = it->second;
            ++fresh.count;
            if (posting.Items.empty())
                continue;
            std::uint32_t const itemId = posting.Items[0]->GetEntry();
            ItemState& item = fresh.items[itemId];
            if (Seller::Instance().IsSeller(posting.Owner))
            {
                ++item.seller;
                continue;
            }
            ++item.foreign;
            if (posting.BuyoutOrUnitPrice != 0 &&
                (item.cheapestForeignUnit == 0 || posting.BuyoutOrUnitPrice < item.cheapestForeignUnit))
                item.cheapestForeignUnit = posting.BuyoutOrUnitPrice;
        }
    }
    state.houses[houseId] = std::move(fresh);
}

void DropFromSnapshot(State& state, std::uint32_t houseId, std::uint32_t itemId, bool sellerOwned)
{
    auto houseIt = state.houses.find(houseId);
    if (houseIt == state.houses.end())
        return;
    HouseState& house = houseIt->second;
    if (house.count > 0)
        --house.count;
    if (!sellerOwned)
        return;
    auto itemIt = house.items.find(itemId);
    if (itemIt == house.items.end())
        return;
    if (itemIt->second.seller > 0)
        --itemIt->second.seller;
}

AuctionHouseObject* HouseById(std::uint32_t houseId)
{
    return sAuctionMgr->GetAuctionsById(houseId);
}

ObjectGuid SellerAccountGuid()
{
    return ObjectGuid::Create<HighGuid::WowAccount>(Seller::Instance().AccountId());
}

tbhost::ahbot::OwnerKind CandidateKind(ObjectGuid const& owner)
{
    switch (tbhost::guild::ClassifyPoolOwnership(owner))
    {
        case tbhost::guild::PoolOwnership::Player:
            return tbhost::ahbot::OwnerKind::Player;
        case tbhost::guild::PoolOwnership::Pool:
            return tbhost::ahbot::OwnerKind::Pool;
        default:
            return tbhost::ahbot::OwnerKind::Unknown;
    }
}

BuyCandidateFacts CandidateFactsFor(AuctionPosting const& posting, SystemTimePoint now)
{
    BuyCandidateFacts facts;
    facts.ownerEmpty = posting.Owner.IsEmpty();
    facts.ownerIsSeller = Seller::Instance().IsSeller(posting.Owner);
    facts.ownerIsSellerAccount = !posting.OwnerAccount.IsEmpty() && posting.OwnerAccount == SellerAccountGuid();
    facts.bidderIsSeller = !posting.Bidder.IsEmpty() && Seller::Instance().IsSeller(posting.Bidder);
    facts.expired = posting.EndTime <= now;
    facts.ageSeconds = std::chrono::duration_cast<std::chrono::seconds>(now - posting.StartTime).count();
    facts.buyoutOrUnitPrice = posting.BuyoutOrUnitPrice;
    // The account test can make one login-database lookup, so only a listing the cheap rules would admit pays it;
    // a failed lookup stays Unknown and the listing is not bought.
    if (!facts.ownerEmpty && !facts.ownerIsSeller && !facts.ownerIsSellerAccount && !facts.bidderIsSeller &&
        !facts.expired)
        facts.ownerKind = CandidateKind(posting.Owner);
    return facts;
}

bool ListOne(std::uint32_t houseId, AuctionHouseObject* house, ItemTemplate const* proto,
    CharacterDatabaseTransaction trans)
{
    std::uint32_t count = Pricing::Instance().StackSizeFor(proto);
    count = std::max<std::uint32_t>(1, count);
    count = std::min<std::uint32_t>(count, std::max<std::uint32_t>(1, proto->GetMaxStackSize()));

    bool const commodity = proto->GetMaxStackSize() > 1;
    ListingPrice const price = Pricing::Instance().PriceFor(proto, count);
    std::uint64_t const tbUnitPrice = commodity ? UnitPriceFromTotal(price.buyout, count) : std::uint64_t(price.buyout);

    std::uint64_t cheapestForeignUnit = 0;
    {
        State& state = Get();
        auto houseIt = state.houses.find(houseId);
        if (houseIt != state.houses.end())
        {
            auto itemIt = houseIt->second.items.find(proto->GetId());
            if (itemIt != houseIt->second.items.end())
                cheapestForeignUnit = itemIt->second.cheapestForeignUnit;
        }
    }
    std::uint64_t const unitPrice = CoexistUnitPrice(tbUnitPrice, cheapestForeignUnit, proto->GetSellPrice());

    ObjectGuid const owner = Seller::Instance().PickGuid(houseId);
    if (owner.IsEmpty())
        return false;

    AuctionHouseEntry const* entry = sAuctionHouseStore.LookupEntry(houseId);
    if (!entry)
        return false;

    Item* item = Item::CreateItem(proto->GetId(), count, ItemContext::NONE);
    if (!item)
        return false;
    item->SetOwnerGUID(owner);
    item->SetItemRandomBonusList(GenerateItemRandomBonusListId(proto->GetId()));

    std::uint32_t etimeMin = sPlayerbotAIConfig.ahBotListingExpireTimeInSecondsMin;
    std::uint32_t etimeMax = sPlayerbotAIConfig.ahBotListingExpireTimeInSecondsMax;
    if (etimeMin >= etimeMax)
        etimeMax = etimeMin;
    std::uint32_t const etime = (etimeMin == etimeMax) ? etimeMin : urand(etimeMin, etimeMax);
    std::uint32_t const minutes = std::max<std::uint32_t>(1, etime / 60);

    AuctionPosting posting;
    posting.Id = sObjectMgr->GenerateAuctionID();
    posting.Items.push_back(item);
    posting.Owner = owner;
    posting.OwnerAccount = ObjectGuid::Create<HighGuid::WowAccount>(Seller::Instance().AccountId());
    if (commodity)
    {
        posting.MinBid = 0;
        posting.BuyoutOrUnitPrice = std::max<std::uint64_t>(1, unitPrice);
    }
    else
    {
        posting.BuyoutOrUnitPrice = std::max<std::uint64_t>(1, unitPrice);
        posting.MinBid = std::min<std::uint64_t>(price.bid, posting.BuyoutOrUnitPrice);
    }
    posting.StartTime = GameTime::GetSystemTime();
    posting.EndTime = posting.StartTime + Seconds(etime);
    posting.Deposit = AuctionHouseMgr::GetCommodityAuctionDeposit(proto, Minutes(minutes), count, entry->DepositRate);

    item->SaveToDB(trans);
    house->AddAuction(trans, std::move(posting));

    State& state = Get();
    HouseState& houseState = state.houses[houseId];
    ++houseState.count;
    ++houseState.items[proto->GetId()].seller;
    ++state.listed;
    return true;
}

bool StepSellOne(State& state, CharacterDatabaseTransaction trans)
{
    while (!state.pendingSell.empty() && state.pendingSell.front().remaining == 0)
        state.pendingSell.pop_front();
    if (state.pendingSell.empty())
        return false;

    PendingSell& job = state.pendingSell.front();
    AuctionHouseObject* house = HouseById(job.houseId);
    if (!house)
    {
        state.pendingSell.pop_front();
        return true;
    }

    for (std::uint32_t attempt = 0; attempt < kPickAttemptsPerListing; ++attempt)
    {
        std::uint32_t const itemId = ItemPool::Instance().PickItem();
        if (itemId == 0)
        {
            state.pendingSell.clear();
            return false;
        }
        ItemTemplate const* proto = sObjectMgr->GetItemTemplate(itemId);
        if (!proto)
            continue;

        ItemState const item = state.houses[job.houseId].items[itemId];
        if (!SellerMayListItem(item.seller, item.foreign))
            continue;

        if (!ListOne(job.houseId, house, proto, trans))
            continue;

        --job.remaining;
        if (job.remaining == 0)
            state.pendingSell.pop_front();
        return true;
    }

    // The pool has nothing this house may take: end the cycle instead of re-picking to the tick budget.
    state.pendingSell.clear();
    return false;
}

// One candidate from the current house's queue: re-check it on the live posting, price it with the TB rule and,
// when that says buy out, remove the listing and queue one transaction for it. The mails, the item disposal and
// the auction delete are that transaction; the sale is counted only when it commits (ProcessSettlements), so a
// failed commit restores the listing and pays nobody.
bool StepBuyOne(State& state)
{
    while (!state.pendingBuy.empty() &&
           (state.pendingBuy.front().remaining == 0 || state.pendingBuy.front().candidateIds.empty()))
        state.pendingBuy.pop_front();
    if (state.pendingBuy.empty())
        return false;
    if (state.settlements.size() >= kMaxPendingSettlements)
        return false;  // let the database worker answer before queueing more removals

    PendingBuy& job = state.pendingBuy.front();
    std::uint32_t const houseId = job.houseId;
    std::uint32_t const pick = urand(0, static_cast<std::uint32_t>(job.candidateIds.size() - 1));
    std::uint32_t const auctionId = job.candidateIds[pick];
    job.candidateIds[pick] = job.candidateIds.back();
    job.candidateIds.pop_back();
    --job.remaining;
    if (job.remaining == 0 || job.candidateIds.empty())
        state.pendingBuy.pop_front();

    AuctionHouseObject* house = HouseById(houseId);
    if (!house)
        return true;

    AuctionPosting* posting = house->GetAuction(auctionId);
    if (!posting || posting->Items.empty())
        return true;

    SystemTimePoint const now = GameTime::GetSystemTime();
    if (!IsBuyCandidate(CandidateFactsFor(*posting, now), sPlayerbotAIConfig.ahBotBuyerIncludeBotListings,
            sPlayerbotAIConfig.ahBotBuyerMinListingAgeSeconds))
        return true;

    ItemTemplate const* proto = posting->Items[0]->GetTemplate();
    if (!proto)
        return true;

    std::uint32_t const count = posting->GetTotalItemCount();
    bool overflow = false;
    std::uint64_t const total = BuyoutTotal(posting->IsCommodity(), posting->BuyoutOrUnitPrice, count, overflow);
    if (overflow || !BuyerAmountFits(total))
    {
        ++state.skippedPrice;
        return true;
    }

    std::uint64_t const fairPerUnit = Pricing::Instance().BuyerFairValuePerUnit(proto);
    std::uint32_t vendorSellPrice = 0;
    if (sPlayerbotAIConfig.ahBotBuyerPreventOverpayingForVendorItems &&
        ItemPool::Instance().IsVendorItem(proto->GetId()) && proto->GetClass() != ITEM_CLASS_TRADE_GOODS)
        vendorSellPrice = proto->GetSellPrice();

    ai::AhBotBuyEval const eval = ai::EvaluateAhBotBuyerCandidate(
        ClampBuyerCopper(total), ClampBuyerCopper(posting->BidAmount), ClampBuyerCopper(posting->MinBid),
        ClampBuyerCopper(posting->CalculateMinIncrement()), fairPerUnit, count, vendorSellPrice,
        sPlayerbotAIConfig.ahBotBuyerAlwaysBidMaxCalculatedPrice,
        sPlayerbotAIConfig.ahBotBuyerPreventOverpayingForVendorItems);

    if (eval.action == ai::AhBotBuyDecision::Bid)
    {
        ++state.skippedBid;
        return true;
    }
    if (!ActOn(eval))
    {
        ++state.skippedPrice;
        return true;
    }

    ObjectGuid const buyer = Seller::Instance().PickGuid(houseId);
    if (buyer.IsEmpty() || buyer == posting->Owner)
        return true;

    CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
    std::map<std::uint32_t, AuctionPosting>::node_type removedNode = house->RemoveAuction(trans, posting);

    // The removed node keeps the bidder, the bid and the item objects the listing had, so a failed commit can put
    // it back untouched. The items are deleted only once the commit succeeded (Core's SaveToDB deletes the object).
    AuctionPosting settled = removedNode.mapped();
    if (!settled.Bidder.IsEmpty() && !Seller::Instance().IsSeller(settled.Bidder))
        house->SendAuctionOutbid(&settled, buyer, total, trans);
    settled.Bidder = buyer;
    settled.BidAmount = total;

    house->SendAuctionSold(&settled, nullptr, trans);

    PendingSettlement settlement;
    settlement.houseId = houseId;
    settlement.auctionId = auctionId;
    settlement.total = total;
    settlement.node = std::move(removedNode);
    settlement.commit = CharacterDatabase.AsyncCommitTransaction(trans).m_future;
    state.settlements.push_back(std::move(settlement));
    return true;
}

// The bought items leave the world through the core's item lifecycle. The posting is already out of the house and
// its auction row is gone, so a failed cleanup only leaves unreferenced item rows behind; it cannot pay twice.
void DisposeBoughtItems(PendingSettlement& settlement)
{
    if (settlement.node.mapped().Items.empty())
        return;
    CharacterDatabaseTransaction cleanup = CharacterDatabase.BeginTransaction();
    for (Item* item : settlement.node.mapped().Items)
    {
        item->FSetState(ITEM_REMOVED);
        item->SaveToDB(cleanup);  // ITEM_REMOVED: SaveToDB deletes the item itself
    }
    CharacterDatabase.CommitTransaction(cleanup);
}

// The commit answers that arrived since the last tick: a sale is counted only when its transaction committed; a
// failed one put its listing back (the rows rolled back, so the live house was the only thing out of step).
void ProcessSettlements(State& state)
{
    while (!state.settlements.empty())
    {
        PendingSettlement& settlement = state.settlements.front();
        if (settlement.commit.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            break;

        bool const committed = settlement.commit.get();
        if (committed)
        {
            DisposeBoughtItems(settlement);
            ++state.bought;
            state.copperSpent += settlement.total;
        }
        else
        {
            AuctionHouseObject* house = HouseById(settlement.houseId);
            if (house)
                // Null transaction: the auction row is still there after the rollback, so only the live house
                // needs the extracted node back (and its items with the auction manager).
                house->AddAuction(CharacterDatabaseTransaction(), std::move(settlement.node.mapped()));
            TC_LOG_ERROR("tortoisebots",
                "TortoiseBots: AhBot buyout of auction {} in house {} did not commit; the listing was restored and nothing was paid",
                settlement.auctionId, settlement.houseId);
        }
        state.settlements.pop_front();
    }
}

bool StepExpireRemoval(State& state, CharacterDatabaseTransaction trans)
{
    if (state.expireIds.empty())
        return false;

    std::uint32_t const auctionId = state.expireIds.front();
    state.expireIds.pop_front();

    SystemTimePoint const now = GameTime::GetSystemTime();
    for (std::uint32_t houseId : EnabledHouseIds())
    {
        AuctionHouseObject* house = HouseById(houseId);
        if (!house)
            continue;
        AuctionPosting* auction = house->GetAuction(auctionId);
        if (!auction)
            continue;
        if (!Seller::Instance().IsSeller(auction->Owner) || !auction->Bidder.IsEmpty())
            return true;
        if (auction->EndTime > now + Seconds(kEarlyExpireBufferSec))
            return true;

        std::uint32_t const itemId = auction->Items.empty() ? 0 : auction->Items[0]->GetEntry();
        std::map<std::uint32_t, AuctionPosting>::node_type removed = house->RemoveAuction(trans, auction);
        for (Item* item : removed.mapped().Items)
        {
            item->FSetState(ITEM_REMOVED);
            item->SaveToDB(trans);  // ITEM_REMOVED: SaveToDB deletes the item itself
        }
        DropFromSnapshot(state, houseId, itemId, true);
        ++state.expired;
        return true;
    }
    return true;
}

void EnqueueExpiringListings(State& state)
{
    SystemTimePoint const now = GameTime::GetSystemTime();
    for (std::uint32_t houseId : EnabledHouseIds())
    {
        AuctionHouseObject* house = HouseById(houseId);
        if (!house)
            continue;
        for (auto it = house->GetAuctionsBegin(); it != house->GetAuctionsEnd(); ++it)
        {
            AuctionPosting const& posting = it->second;
            if (!Seller::Instance().IsSeller(posting.Owner) || !posting.Bidder.IsEmpty())
                continue;
            if (posting.EndTime <= now + Seconds(kEarlyExpireBufferSec))
                state.expireIds.push_back(posting.Id);
        }
    }
}

void EnqueueSellCycle(State& state)
{
    if (!state.pendingSell.empty())
        return;
    if (!ItemPool::Instance().IsLoaded())
    {
        ItemPool::Instance().Load();
        if (!ItemPool::Instance().IsLoaded())
            return;
    }

    for (std::uint32_t houseId : EnabledHouseIds())
    {
        AuctionHouseObject* house = HouseById(houseId);
        if (!house)
            continue;
        RebuildHouseState(state, houseId, house);

        std::uint32_t minItems = 0;
        std::uint32_t maxItems = 0;
        HouseTargets(houseId, minItems, maxItems);
        std::uint32_t const toAdd = ai::ComputeAhBotSellCount(state.houses[houseId].count, minItems, maxItems,
            sPlayerbotAIConfig.ahBotItemsPerCycle);
        if (toAdd > 0)
            state.pendingSell.push_back(PendingSell{ houseId, toAdd });
    }
}

// Candidate ids only, at most kBuyerScanCap entries of one house's listing index per cycle, resuming where the
// previous cycle stopped and rebuilding the index when the sweep ends. The step re-checks each one on the live
// posting before any money moves. The whole cycle runs inside RunBudgetedSlice, so its cost counts against the tick
// budget; the account lookup that classifies an owner is made only for a listing the cheap rules admit, once per
// account (a failed lookup is not cached).
void EnqueueBuyCycle(State& state)
{
    if (!sPlayerbotAIConfig.ahBotBuyerEnabled || !state.pendingBuy.empty())
        return;

    ai::AhBotCycleRange const range = ai::ParseAhBotRange(
        sPlayerbotAIConfig.ahBotBuyerBuyCandidatesPerBuyCycle, 1, 1, 1000);
    std::uint32_t const target = PickCount(range, range.max > range.min ? urand(0, range.max - range.min) : 0);
    if (target == 0)
        return;

    // The vendor overpay guard reads the seller's pool; an unloaded pool would silently drop that guard.
    if (!ItemPool::Instance().IsLoaded())
    {
        ItemPool::Instance().Load();
        if (!ItemPool::Instance().IsLoaded())
            return;
    }

    SystemTimePoint const now = GameTime::GetSystemTime();
    bool const includeBotListings = sPlayerbotAIConfig.ahBotBuyerIncludeBotListings;
    std::uint32_t const minAge = sPlayerbotAIConfig.ahBotBuyerMinListingAgeSeconds;

    for (std::uint32_t houseId : EnabledHouseIds())
    {
        AuctionHouseObject* house = HouseById(houseId);
        if (!house)
            continue;

        BuyScan& scan = state.buyScan[houseId];
        if (scan.next >= scan.ids.size())
        {
            scan.ids.clear();
            scan.next = 0;
            for (auto it = house->GetAuctionsBegin(); it != house->GetAuctionsEnd(); ++it)
                scan.ids.push_back(it->first);
        }

        PendingBuy job;
        job.houseId = houseId;
        job.remaining = target;

        std::size_t const windowEnd = std::min(scan.ids.size(), scan.next + kBuyerScanCap);
        for (; scan.next < windowEnd; ++scan.next)
        {
            // The rest of the window is still crossed so the sweep keeps its coverage, but nothing is evaluated
            // once this cycle already has the candidates it may act on.
            if (job.candidateIds.size() >= target)
                continue;

            AuctionPosting* posting = house->GetAuction(scan.ids[scan.next]);
            if (!posting)
                continue;  // removed since the index was read
            BuyCandidateFacts const facts = CandidateFactsFor(*posting, now);
            if (IsBuyCandidate(facts, includeBotListings, minAge))
                job.candidateIds.push_back(scan.ids[scan.next]);
            else if (IsBidOnlyListing(facts, includeBotListings, minAge))
                ++state.skippedBid;
        }

        if (!job.candidateIds.empty())
            state.pendingBuy.push_back(std::move(job));
    }
}

bool RemoveRetiredListings(State& state, CharacterDatabaseTransaction trans)
{
    std::vector<std::uint32_t> const retired = Seller::Instance().TakeRetired();
    if (retired.empty())
        return false;

    bool removedAny = false;
    std::unordered_set<std::uint32_t> const wanted(retired.begin(), retired.end());
    for (std::uint32_t houseId : EnabledHouseIds())
    {
        AuctionHouseObject* house = HouseById(houseId);
        if (!house)
            continue;
        std::vector<AuctionPosting*> doomed;
        for (auto it = house->GetAuctionsBegin(); it != house->GetAuctionsEnd(); ++it)
        {
            AuctionPosting* auction = &it->second;
            if (!auction->Owner.IsEmpty() && wanted.count(std::uint32_t(auction->Owner.GetCounter())))
                doomed.push_back(auction);
        }
        for (AuctionPosting* auction : doomed)
        {
            std::uint32_t const itemId = auction->Items.empty() ? 0 : auction->Items[0]->GetEntry();
            std::map<std::uint32_t, AuctionPosting>::node_type removed = house->RemoveAuction(trans, auction);
            for (Item* item : removed.mapped().Items)
            {
                item->FSetState(ITEM_REMOVED);
                item->SaveToDB(trans);  // ITEM_REMOVED: SaveToDB deletes the item itself
            }
            DropFromSnapshot(state, houseId, itemId, true);
            ++state.retiredRemoved;
            removedAny = true;
        }
    }
    TC_LOG_INFO("tortoisebots", "TortoiseBots: AhBot removed the listings of {} deleted seller character(s)", retired.size());
    return removedAny;
}

void RunBudgetedSlice(State& state)
{
    auto const started = std::chrono::steady_clock::now();
    std::uint64_t const budgetUs = sPlayerbotAIConfig.ahBotTickBudgetUs;
    std::uint32_t const maxOps = sPlayerbotAIConfig.ahBotMaxListingsPerTick;
    std::uint32_t ops = 0;

    CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
    bool dirty = RemoveRetiredListings(state, trans);

    // The buy scan is charged to this slice: a full house index rebuild or a slow seller lookup shows up in
    // last-slice-us and spends the budget before any further op runs.
    if (state.buyCyclePending)
    {
        state.buyCyclePending = false;
        EnqueueBuyCycle(state);
    }

    while (ops < maxOps)
    {
        bool didWork = false;
        if (!state.expireIds.empty())
            didWork = StepExpireRemoval(state, trans);
        else if (!state.pendingSell.empty())
            didWork = StepSellOne(state, trans);
        else if (!state.pendingBuy.empty())
            didWork = StepBuyOne(state);

        if (!didWork)
            break;
        ++ops;
        dirty = true;

        auto const elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - started).count();
        if (std::uint64_t(elapsed) >= budgetUs)
            break;
    }

    // A slice that only bought leaves the shared transaction empty (each buyout has its own).
    if (dirty && trans->GetSize() > 0)
        CharacterDatabase.CommitTransaction(trans);

    auto const total = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now() - started).count();
    state.lastSliceUs = std::uint64_t(total);
    state.maxSliceUs = std::max(state.maxSliceUs, state.lastSliceUs);
}

std::uint32_t CountHouseListings(std::uint32_t houseId)
{
    AuctionHouseObject* house = HouseById(houseId);
    if (!house)
        return 0;
    std::uint32_t count = 0;
    for (auto it = house->GetAuctionsBegin(); it != house->GetAuctionsEnd(); ++it)
        ++count;
    return count;
}

} // namespace

bool Enabled()
{
    if (!TortoiseBots::BotMgr::Instance().Enabled())
        return false;
    if (!TortoiseBots::engine::ConfigReady())
        return false;
    return sPlayerbotAIConfig.enabled && sPlayerbotAIConfig.ahBotEnabled;
}

bool CoreAhBotConfigured()
{
    return sConfigMgr->GetBoolDefault("AuctionHouseBot.Seller.Enabled", false) ||
           sConfigMgr->GetBoolDefault("AuctionHouseBot.Buyer.Enabled", false);
}

void Update(std::uint32_t diff)
{
    State& state = Get();
    // In-flight buyouts resolve even while the service is switched off: a failed commit must still put its
    // listing back, or the live house and the database would disagree until a restart.
    ProcessSettlements(state);

    if (!Enabled())
        return;

    if (CoreAhBotConfigured())
    {
        if (!state.coreAhBotWarned)
        {
            state.coreAhBotWarned = true;
            TC_LOG_ERROR("tortoisebots",
                "TortoiseBots: the core AuctionHouseBot is enabled (AuctionHouseBot.Seller.Enabled/AuctionHouseBot.Buyer.Enabled); "
                "the TortoiseBots auction-house seller stays off so the two never stock the same houses");
        }
        return;
    }
    state.coreAhBotWarned = false;

    Seller::Instance().Update(diff);
    if (!Seller::Instance().Ready())
        return;

    if (state.sellIntervalMs == 0)
        state.sellIntervalMs = RollIntervalMs(sPlayerbotAIConfig.ahBotMinutesBetweenSellCycle);

    state.expireElapsedMs += diff;
    if (state.expireElapsedMs >= kExpireSweepIntervalMs && state.expireIds.empty())
    {
        state.expireElapsedMs = 0;
        EnqueueExpiringListings(state);
    }

    state.sellElapsedMs += diff;
    if (state.sellElapsedMs >= state.sellIntervalMs)
    {
        state.sellElapsedMs = 0;
        state.sellIntervalMs = RollIntervalMs(sPlayerbotAIConfig.ahBotMinutesBetweenSellCycle);
        EnqueueSellCycle(state);
        state.mailsPurged += Seller::Instance().PurgeMail(kMailPurgeBatchSize);
    }

    if (state.buyIntervalMs == 0)
        state.buyIntervalMs = RollIntervalMs(sPlayerbotAIConfig.ahBotMinutesBetweenBuyCycle);

    state.buyElapsedMs += diff;
    if (state.buyElapsedMs >= state.buyIntervalMs)
    {
        state.buyElapsedMs = 0;
        state.buyIntervalMs = RollIntervalMs(sPlayerbotAIConfig.ahBotMinutesBetweenBuyCycle);
        state.buyCyclePending = true;  // scanned inside the slice, where its cost is measured
    }

    if (!state.expireIds.empty() || !state.pendingSell.empty() || !state.pendingBuy.empty() ||
        state.buyCyclePending || Seller::Instance().HasRetired())
        RunBudgetedSlice(state);
}

std::string Reload()
{
    if (!TortoiseBots::BotMgr::Instance().Enabled())
        return "TortoiseBots.Enable is 0";
    std::string const configError = TortoiseBots::engine::EnsureConfig();
    if (!configError.empty())
        return configError;
    if (!sPlayerbotAIConfig.ReloadAhBotConfig())
        return "the engine configuration could not be read again";

    ItemPool::Instance().MarkStale();
    Pricing::Instance().Reload();
    Seller::Instance().MarkStale();

    State& state = Get();
    state.pendingSell.clear();
    state.pendingBuy.clear();
    state.buyScan.clear();
    state.buyCyclePending = false;
    state.expireIds.clear();
    state.sellElapsedMs = 0;
    state.buyElapsedMs = 0;
    state.expireElapsedMs = 0;
    state.sellIntervalMs = RollIntervalMs(sPlayerbotAIConfig.ahBotMinutesBetweenSellCycle);
    state.buyIntervalMs = RollIntervalMs(sPlayerbotAIConfig.ahBotMinutesBetweenBuyCycle);
    state.houses.clear();

    if (Enabled())
    {
        ItemPool::Instance().Load();
        return {};
    }
    return {};
}

std::uint32_t Empty()
{
    State& state = Get();
    CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
    std::uint32_t removed = 0;

    for (std::uint32_t houseId : EnabledHouseIds())
    {
        AuctionHouseObject* house = HouseById(houseId);
        if (!house)
            continue;
        std::vector<AuctionPosting*> doomed;
        for (auto it = house->GetAuctionsBegin(); it != house->GetAuctionsEnd(); ++it)
        {
            AuctionPosting* auction = &it->second;
            if (!Seller::Instance().IsSeller(auction->Owner))
                continue;
            if (!auction->Bidder.IsEmpty())
                house->SendAuctionCancelledToBidder(auction, trans);
            doomed.push_back(auction);
        }
        for (AuctionPosting* auction : doomed)
        {
            std::map<std::uint32_t, AuctionPosting>::node_type removedNode = house->RemoveAuction(trans, auction);
            for (Item* item : removedNode.mapped().Items)
            {
                item->FSetState(ITEM_REMOVED);
                item->SaveToDB(trans);  // ITEM_REMOVED: SaveToDB deletes the item itself
            }
            ++removed;
        }
    }
    if (removed > 0)
        CharacterDatabase.CommitTransaction(trans);

    state.pendingSell.clear();
    state.pendingBuy.clear();
    state.expireIds.clear();
    state.houses.clear();
    TC_LOG_INFO("tortoisebots", "TortoiseBots: AhBot removed {} seller listing(s) across the houses", removed);
    return removed;
}

void ForceUpdate()
{
    if (!Enabled())
        return;
    Seller::Instance().Update(0);
    if (!Seller::Instance().Ready())
        return;

    State& state = Get();
    ProcessSettlements(state);
    state.sellElapsedMs = 0;
    state.buyElapsedMs = 0;
    state.expireElapsedMs = 0;
    EnqueueExpiringListings(state);
    EnqueueSellCycle(state);
    state.buyCyclePending = true;
    state.mailsPurged += Seller::Instance().PurgeMail(kMailPurgeBatchSize);
    RunBudgetedSlice(state);
}

std::string Status()
{
    State& state = Get();
    std::ostringstream out;
    out << "seller=" << (Enabled() ? "on" : "off")
        << " core-ahbot=" << (CoreAhBotConfigured() ? "on (TortoiseBots seller refused)" : "off")
        << " account=[" << Seller::Instance().Status() << "]"
        << " item-pool=[" << ItemPool::Instance().Status() << "]";
    for (std::uint32_t houseId : EnabledHouseIds())
    {
        std::uint32_t minItems = 0;
        std::uint32_t maxItems = 0;
        HouseTargets(houseId, minItems, maxItems);
        out << " house" << houseId << "=" << CountHouseListings(houseId) << "/" << minItems << ".." << maxItems;
    }
    std::uint32_t pendingSell = 0;
    for (PendingSell const& job : state.pendingSell)
        pendingSell += job.remaining;
    std::uint32_t pendingBuy = 0;
    for (PendingBuy const& job : state.pendingBuy)
        pendingBuy += job.remaining;
    out << " pending-sell=" << pendingSell
        << " pending-buy=" << pendingBuy
        << " pending-expire=" << state.expireIds.size()
        << " listed=" << state.listed
        << " expired=" << state.expired
        << " retired-removed=" << state.retiredRemoved
        << " mails-purged=" << state.mailsPurged
        << " Buyer=" << (sPlayerbotAIConfig.ahBotBuyerEnabled ? "on" : "off")
        << " Bought=" << state.bought
        << " SkippedBid=" << state.skippedBid
        << " SkippedPrice=" << state.skippedPrice
        << " Spent=" << state.copperSpent
        << " last-slice-us=" << state.lastSliceUs
        << " max-slice-us=" << state.maxSliceUs;
    return out.str();
}

bool HandleCommand(ChatHandler* handler, Trinity::ChatCommands::Tail args)
{
    if (!handler)
        return false;

    std::istringstream words{ std::string(args) };
    std::string action;
    words >> action;
    for (char& c : action)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

    if (action.empty() || action == "help")
    {
        handler->PSendSysMessage("TortoiseBots: .tb ahbot status | reload | empty | update");
        handler->PSendSysMessage("TortoiseBots: the seller stocks the auction houses on its own; AiPlayerbot.AhBot.Enabled turns it off.");
        handler->PSendSysMessage("TortoiseBots: AiPlayerbot.AhBot.Buyer.Enabled (default 0) lets it buy players' listings out at a fair price.");
        return true;
    }

    if (action == "status")
    {
        handler->PSendSysMessage("TortoiseBots: %s", Status().c_str());
        return true;
    }

    if (action == "reload")
    {
        std::string const error = Reload();
        if (!error.empty())
        {
            handler->PSendSysMessage("TortoiseBots: AH bot reload failed: %s", error.c_str());
            handler->SetSentErrorMessage(true);
            return false;
        }
        handler->PSendSysMessage("TortoiseBots: AH bot configuration, item pool and prices reloaded.");
        return true;
    }

    if (action == "empty")
    {
        std::uint32_t const removed = Empty();
        handler->PSendSysMessage("TortoiseBots: AH bot removed %u seller listing(s).", removed);
        return true;
    }

    if (action == "update")
    {
        if (!Enabled())
        {
            handler->PSendSysMessage("TortoiseBots: AH bot is off (AiPlayerbot.AhBot.Enabled = 0 or the engine is not configured).");
            return true;
        }
        ForceUpdate();
        handler->PSendSysMessage("TortoiseBots: AH bot cycle triggered.");
        return true;
    }

    handler->PSendSysMessage("TortoiseBots: unknown AH bot command '%s'. Try .tb ahbot help.", action.c_str());
    return true;
}

} // namespace ahbot
} // namespace tbhost
