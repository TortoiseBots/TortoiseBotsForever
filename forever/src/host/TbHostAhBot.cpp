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

#include "host/TbCharStore.h"

#include "CharacterCache.h"
#include "Config.h"
#include "DatabaseEnv.h"
#include "GameTime.h"
#include "Item.h"
#include "Log.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "StringFormat.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstddef>
#include <deque>
#include <future>
#include <map>
#include <optional>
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
// New owner classifications per tick: each one can make one synchronous login-database lookup, so a slow login
// database sees a few a tick instead of one per listing.
constexpr std::uint32_t kOwnerLookupsPerTick = 4;
// A common login-database query fails repeatedly while the database is down; the account is not asked again for
// this long, so a scan cannot turn one failure into a query per listing per cycle.
constexpr std::uint64_t kOwnerLookupRetryMs = 60000;
// A settlement whose read-back did not answer is retried this often, for as long as it takes: it is never given
// up, because its listing is out of the live house until the database answers. Its log line repeats this rarely.
constexpr std::uint64_t kSettlementRetryMs = 30000;
constexpr std::uint32_t kSettlementLogEveryFailures = 20;
// Read-backs are synchronous round trips on the world thread: a burst of resolved commits is checked a few a
// tick, and the rest wait for the next one.
constexpr std::uint32_t kSettlementChecksPerTick = 4;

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

// One bought house listing between its removal and its answer from the database. The extracted node is kept so a
// settlement the database rejected can put the listing (and its bid state) back exactly as it was. The future
// only says every statement ran: the core's transaction API does not report the COMMIT itself
// (MySQLConnection::ExecuteTransaction ignores its result), so a committed settlement is confirmed by reading its
// auction row back before anything is counted.
struct PendingSettlement
{
    enum class Phase
    {
        Waiting,    // the transaction is with the database worker
        Verifying   // the statements ran; the row is read back to see whether the COMMIT reached the database
    };

    std::future<bool> commit;
    Phase phase = Phase::Waiting;
    std::uint32_t readFailures = 0;
    std::uint64_t retryAtMs = 0;
    std::uint32_t houseId = 0;
    std::uint32_t auctionId = 0;
    std::uint64_t total = 0;
    std::map<std::uint32_t, AuctionPosting>::node_type node;
};

// A house's listing ids, read once per sweep and walked a bounded step at a time. The core exposes no ordered
// seek into its house map, so the index is the cheapest way to bound a cycle without walking from the map's
// beginning. The index itself is built a chunk per tick and resumed from the last id copied, so a large house
// cannot hold a tick in the copy either.
struct BuyScan
{
    std::vector<std::uint32_t> ids;
    tbhost::ahbot::BuyScanCursor cursor;
    std::vector<std::uint32_t> candidates;
    std::uint32_t indexAfter = 0;  // the last id copied into a partial index (resume point)
    bool indexing = false;         // ids is being built across ticks
    bool indexed = false;          // ids holds the house's listings, the sweep is unfinished
    bool doneThisCycle = false;    // this house's part of the current cycle is over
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

    // The buy cycle in progress: its target, the houses it walks and where it is. A cycle that runs out of tick
    // budget continues on the next tick.
    bool buyCyclePending = false;
    bool buyCycleActive = false;
    std::uint32_t buyTarget = 0;
    std::vector<std::uint32_t> buyHouses;
    std::size_t buyHouseIndex = 0;
    // Owner verdicts of the current cycle by account id, and accounts whose lookup failed, with the time to ask
    // again. No per-listing account lookup and none per cycle.
    std::unordered_map<std::uint32_t, tbhost::ahbot::OwnerKind> scanKind;
    std::unordered_map<std::uint32_t, std::uint64_t> ownerRetryMs;
    std::uint32_t ownerLookups = 0;   // this tick
    // A settlement the database did not answer for: the buyer starts no new buyout until it is resolved.
    bool buyBlocked = false;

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

std::uint64_t NowMs()
{
    return std::uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
}

bool SliceSpent(std::chrono::steady_clock::time_point const& started, std::uint64_t budgetUs)
{
    std::uint64_t const elapsed = std::uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now() - started).count());
    return elapsed >= budgetUs;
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

// The owner's kind without a listing-by-listing login lookup: one verdict per account per scan cycle, at most
// kOwnerLookupsPerTick new lookups a tick, and an account whose lookup failed is not asked again for
// kOwnerLookupRetryMs (a failed lookup is not a verdict, but repeating it for every listing of the account while
// the login database is down is how one failure becomes a stall).
tbhost::ahbot::OwnerKind OwnerKindFor(State& state, ObjectGuid const& owner)
{
    if (owner.IsEmpty())
        return tbhost::ahbot::OwnerKind::Unknown;
    std::uint32_t const accountId = sCharacterCache->GetCharacterAccountIdByGuid(owner);
    if (accountId == 0)
        return tbhost::ahbot::OwnerKind::Unknown;

    auto const known = state.scanKind.find(accountId);
    if (known != state.scanKind.end())
        return known->second;

    std::uint64_t const nowMs = NowMs();
    auto const retry = state.ownerRetryMs.find(accountId);
    if (retry != state.ownerRetryMs.end() && nowMs < retry->second)
        return tbhost::ahbot::OwnerKind::Unknown;
    if (state.ownerLookups >= kOwnerLookupsPerTick)
        return tbhost::ahbot::OwnerKind::Unknown;

    ++state.ownerLookups;
    tbhost::ahbot::OwnerKind const kind = CandidateKind(owner);
    if (kind == tbhost::ahbot::OwnerKind::Unknown)
        state.ownerRetryMs[accountId] = nowMs + kOwnerLookupRetryMs;
    else
        state.scanKind[accountId] = kind;
    return kind;
}

BuyCandidateFacts CandidateFactsFor(State& state, AuctionPosting const& posting, SystemTimePoint now)
{
    BuyCandidateFacts facts;
    facts.ownerEmpty = posting.Owner.IsEmpty();
    facts.ownerIsSeller = Seller::Instance().IsSeller(posting.Owner);
    facts.ownerIsSellerAccount = !posting.OwnerAccount.IsEmpty() && posting.OwnerAccount == SellerAccountGuid();
    facts.bidderIsSeller = !posting.Bidder.IsEmpty() && Seller::Instance().IsSeller(posting.Bidder);
    facts.ownerConnected = !posting.Owner.IsEmpty() && ObjectAccessor::FindConnectedPlayer(posting.Owner) != nullptr;
    facts.bidderConnected = !posting.Bidder.IsEmpty() && ObjectAccessor::FindConnectedPlayer(posting.Bidder) != nullptr;
    facts.expired = posting.EndTime <= now;
    facts.ageSeconds = std::chrono::duration_cast<std::chrono::seconds>(now - posting.StartTime).count();
    facts.buyoutOrUnitPrice = posting.BuyoutOrUnitPrice;
    // The account test can make one login-database lookup, so only a listing the cheap rules would admit pays it;
    // a failed lookup stays Unknown and the listing is not bought.
    if (!facts.ownerEmpty && !facts.ownerIsSeller && !facts.ownerIsSellerAccount && !facts.bidderIsSeller &&
        !facts.ownerConnected && !facts.bidderConnected && !facts.expired)
        facts.ownerKind = OwnerKindFor(state, posting.Owner);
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
// when that says buy out, remove the listing and queue one transaction for it. That transaction is the whole
// settlement - the outbid bidder's refund, the poster's sold mail and, last, the auction delete - and both parties
// are offline (IsMarketListing), so nothing it writes can be claimed before the database has it.
bool StepBuyOne(State& state)
{
    if (state.buyBlocked)
        return false;  // a settlement the database has not answered for: buy nothing until it is resolved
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
    if (!IsBuyCandidate(CandidateFactsFor(state, *posting, now), sPlayerbotAIConfig.ahBotBuyerIncludeBotListings,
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
        vendorSellPrice = VendorStackValue(proto->GetSellPrice(), count);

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

    // The core's own buyout (AuctionBotBuyer::BuyEntry, WorldSession::HandleAuctionPlaceBid): the outbid bidder's
    // refund, the poster's sold mail and the removal go into ONE transaction through the core's own calls, so the
    // characters database has the whole sale or none of it. The removal is appended LAST: the pinned core retries a
    // statement on a new autocommit connection after a lost connection, which can split a transaction into a
    // rolled-back head and a committed tail, and with the delete last every committed tail contains it - so an
    // auction row still present after the answer proves nothing was paid (SettlementAfterReadBack), and a restore
    // can never pay twice. The bought items are deleted only after the sale is confirmed: Item::SaveToDB with
    // ITEM_REMOVED destroys the Item (delete this), so it cannot run while the listing might still be put back.
    CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();

    // The refund reads the listing's own bidder and bid; the sold mail names the buyer and the price it paid. The
    // posting itself is not changed, so the extracted node keeps the listing exactly as it was for a restore.
    if (!posting->Bidder.IsEmpty() && !Seller::Instance().IsSeller(posting->Bidder))
        house->SendAuctionOutbid(posting, buyer, total, trans);
    AuctionPosting settled = *posting;
    settled.Bidder = buyer;
    settled.BidAmount = total;
    house->SendAuctionSold(&settled, nullptr, trans);

    // Last statement of the transaction: the auction delete. Nothing may be appended to trans after it.
    std::map<std::uint32_t, AuctionPosting>::node_type removedNode = house->RemoveAuction(trans, posting);

    PendingSettlement settlement;
    settlement.houseId = houseId;
    settlement.auctionId = auctionId;
    settlement.total = total;
    settlement.node = std::move(removedNode);
    settlement.commit = CharacterDatabase.AsyncCommitTransaction(trans).m_future;
    state.settlements.push_back(std::move(settlement));
    return true;
}

// A settlement that will never be restored gives up its Item objects. RemoveAuction already untracked them and
// nothing else owns them, while their rows stay as the database has them (the settlement may or may not have
// landed): deleting the rows could leave a live auction row with no items, so only the objects go.
void DropSettlementObjects(PendingSettlement& settlement)
{
    for (Item* item : settlement.node.mapped().Items)
        delete item;
    settlement.node.mapped().Items.clear();
}

// A settlement the database rejected puts its listing back untouched: its auction row never went, its items were
// never deleted (they are deleted only after a confirmed sale), and the extracted node returns to the house with a
// null transaction. Nobody was paid: both parties were offline, so the mails only existed inside the transaction
// that rolled back.
void RestoreSettlement(PendingSettlement& settlement, char const* reason)
{
    AuctionHouseObject* house = HouseById(settlement.houseId);
    if (!house)
    {
        TC_LOG_ERROR("tortoisebots",
            "TortoiseBots: AhBot buyout of auction {} was not committed ({}); its house {} is gone, so it stays out of the world",
            settlement.auctionId, reason, settlement.houseId);
        DropSettlementObjects(settlement);
        return;
    }
    house->AddAuction(CharacterDatabaseTransaction(), std::move(settlement.node.mapped()));
    TC_LOG_ERROR("tortoisebots",
        "TortoiseBots: AhBot buyout of auction {} in house {} was not committed ({}); the listing was restored and nothing was paid",
        settlement.auctionId, settlement.houseId, reason);
}

// The bought items leave the world through the core's item lifecycle, and only once the sale is durable: SaveToDB
// with ITEM_REMOVED deletes the Item object itself, so it cannot run while the listing may still come back. The row
// deletes are one transaction of their own; a cleanup that fails leaves item rows no auction names (the auction row
// is already gone), never a second payout.
void DisposeBoughtItems(PendingSettlement& settlement)
{
    std::vector<Item*> const items = settlement.node.mapped().Items;  // the objects die in SaveToDB
    if (items.empty())
        return;
    CharacterDatabaseTransaction cleanup = CharacterDatabase.BeginTransaction();
    for (Item* item : items)
    {
        item->FSetState(ITEM_REMOVED);
        item->SaveToDB(cleanup);  // ITEM_REMOVED: SaveToDB deletes the item itself
    }
    CharacterDatabase.CommitTransaction(cleanup);
}

// A settlement whose read-back failed. One still waiting for its first check does not stop the buyer: the next
// tick checks it.
bool AnyUnconfirmedSettlement(State const& state)
{
    for (PendingSettlement const& settlement : state.settlements)
        if (settlement.phase == PendingSettlement::Phase::Verifying && settlement.readFailures > 0)
            return true;
    return false;
}

// The answers that arrived since the last tick. A true future only says every statement ran - the core's
// transaction API does not report its COMMIT (MySQLConnection::ExecuteTransaction ignores it) - so the sale is
// counted only when the auction row is gone from the characters database. A row still there means nothing of the
// buyout landed (the delete is the transaction's last statement, see StepBuyOne), and the listing goes back. When
// the read itself does not answer, the settlement is kept with its listing, the buyer starts no new buyout and the
// read is asked again every kSettlementRetryMs for as long as it takes: a settlement is never given up, because
// that would leave the auction in the database but out of the live house, where its seller cannot cancel it.
// Every held auction is resolved on its own: the ones the database has not answered for, or that are inside their
// retry delay, are skipped in place, so one unanswered read cannot hold up the rest of the queue.
void ProcessSettlements(State& state)
{
    std::uint64_t const nowMs = NowMs();

    std::vector<tbhost::ahbot::SettlementSlot> slots;
    slots.reserve(state.settlements.size());
    for (PendingSettlement const& settlement : state.settlements)
    {
        bool const commitReady = settlement.phase == PendingSettlement::Phase::Verifying ||
            settlement.commit.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
        slots.push_back({ commitReady, nowMs >= settlement.retryAtMs });
    }
    std::vector<bool> const readPlan = tbhost::ahbot::SettlementReadPlan(slots, kSettlementChecksPerTick);

    std::deque<PendingSettlement> held;
    for (std::size_t i = 0; i < state.settlements.size(); ++i)
    {
        PendingSettlement settlement = std::move(state.settlements[i]);
        bool resolved = false;
        if (settlement.phase == PendingSettlement::Phase::Waiting)
        {
            if (!slots[i].commitReady)
            {
                held.push_back(std::move(settlement));
                continue;  // its answer is still with the database worker; the queue behind it does not wait
            }
            if (SettlementAfterCommit(settlement.commit.get()) == SettlementVerdict::Restore)
            {
                RestoreSettlement(settlement, "the database rejected a statement");
                resolved = true;
            }
            else
                settlement.phase = PendingSettlement::Phase::Verifying;
        }

        if (!resolved && readPlan[i])
        {
            std::optional<bool> const listed = TbCharStore::AuctionListed(settlement.auctionId);
            SettlementVerdict const verdict = SettlementAfterReadBack(listed);
            if (verdict == SettlementVerdict::Retry)
            {
                ++settlement.readFailures;
                settlement.retryAtMs = nowMs + kSettlementRetryMs;
                if (settlement.readFailures == 1 || settlement.readFailures % kSettlementLogEveryFailures == 0)
                    TC_LOG_ERROR("tortoisebots",
                        "TortoiseBots: AhBot buyout of auction {} in house {} could not be checked in the characters database ({} attempt(s)); the listing is held, no further buyout starts, and it is checked again until the database answers",
                        settlement.auctionId, settlement.houseId, settlement.readFailures);
            }
            else
            {
                if (verdict == SettlementVerdict::Restore)
                    RestoreSettlement(settlement, "the commit did not reach the database");
                else
                {
                    DisposeBoughtItems(settlement);
                    ++state.bought;
                    state.copperSpent += settlement.total;
                }
                resolved = true;
            }
        }

        if (!resolved)
            held.push_back(std::move(settlement));
    }
    state.settlements = std::move(held);
    state.buyBlocked = AnyUnconfirmedSettlement(state);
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

// Candidate ids only. The scan is a bounded step through the enabled houses' listing indexes: the tick budget is
// checked before every unit of work (a house's index rebuild, one listing) and the step resumes on the next tick
// where it stopped, so a large house or a slow owner lookup cannot hold the world thread for a scan. Each cycle
// examines at most kBuyerScanCap entries per house and stops at the first listing it did not examine once it has
// the candidates it may act on, so a later affordable listing is reached by the next cycle instead of waiting for
// a sweep to wrap. A house's index starts at a rotating position, so the listings after it are reached first; the
// sweep wraps once, so every listing is examined before the index is read again. Owner verdicts are memoised per
// account for the cycle, and a failed lookup is not repeated for a while.
void EnqueueBuyCycle(State& state, std::chrono::steady_clock::time_point const& started)
{
    std::uint64_t const budgetUs = sPlayerbotAIConfig.ahBotTickBudgetUs;

    if (!state.buyCycleActive)
    {
        if (!state.buyCyclePending)
            return;
        state.buyCyclePending = false;
        if (!sPlayerbotAIConfig.ahBotBuyerEnabled)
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

        state.buyTarget = target;
        state.buyHouses = EnabledHouseIds();
        state.buyHouseIndex = 0;
        state.scanKind.clear();
        for (std::uint32_t houseId : state.buyHouses)
        {
            BuyScan& scan = state.buyScan[houseId];
            scan.candidates.clear();
            scan.cursor.examined = 0;
            scan.doneThisCycle = false;
            // A house that disappears while its index is being built leaves the partial build behind; it must
            // never be walked as if it were complete, so the next cycle starts that build over.
            if (scan.indexing)
            {
                scan.indexing = false;
                scan.indexed = false;
                scan.ids.clear();
            }
        }
        state.buyCycleActive = true;
    }

    SystemTimePoint const now = GameTime::GetSystemTime();
    bool const includeBotListings = sPlayerbotAIConfig.ahBotBuyerIncludeBotListings;
    std::uint32_t const minAge = sPlayerbotAIConfig.ahBotBuyerMinListingAgeSeconds;
    std::size_t const cap = std::size_t(kBuyerScanCap);

    while (state.buyCycleActive)
    {
        if (SliceSpent(started, budgetUs))
            return;  // the rest of the cycle runs on the next tick
        if (state.buyHouseIndex >= state.buyHouses.size())
        {
            state.buyCycleActive = false;
            return;
        }
        if (!state.pendingBuy.empty())
            return;  // one house's candidates are acted on before the next house is scanned

        std::uint32_t const houseId = state.buyHouses[state.buyHouseIndex];
        AuctionHouseObject* house = HouseById(houseId);
        if (!house)
        {
            ++state.buyHouseIndex;
            continue;
        }

        BuyScan& scan = state.buyScan[houseId];
        BuyScanAction const action = NextBuyScanAction(scan.indexed, scan.doneThisCycle, scan.ids.size());
        if (action == BuyScanAction::Finish)
        {
            // Before any re-index: a sweep that completed this cycle left the index stale and the house done, and
            // this house's pass is over until the next cycle.
            if (!scan.candidates.empty())
                state.pendingBuy.push_back(PendingBuy{ houseId, state.buyTarget, std::move(scan.candidates) });
            scan.candidates.clear();
            scan.doneThisCycle = false;
            ++state.buyHouseIndex;
            continue;
        }

        if (action == BuyScanAction::Index)
        {
            // One budgeted chunk of the house's ids, resumed from the last id copied; the loop's budget check above
            // stops the build at a tick boundary, so a house of any size is indexed over several ticks. The core
            // exposes no ordered seek into its house map, so a resumed build finds its place by walking keys, which
            // only compares them.
            if (!scan.indexing)
            {
                scan.ids.clear();
                scan.indexAfter = 0;
                scan.indexing = true;
            }

            auto it = house->GetAuctionsBegin();
            while (it != house->GetAuctionsEnd() && it->first <= scan.indexAfter)
                ++it;

            std::uint32_t copied = 0;
            while (it != house->GetAuctionsEnd())
            {
                scan.ids.push_back(it->first);
                scan.indexAfter = it->first;
                ++it;
                if (++copied >= kBuyerIndexChunk)
                    break;
            }

            if (it != house->GetAuctionsEnd())
                continue;  // more ids to copy: the next iteration checks the budget and copies the rest

            scan.indexing = false;
            scan.cursor.Begin(scan.ids.size(),
                scan.ids.empty() ? 0 : urand(0, static_cast<std::uint32_t>(scan.ids.size() - 1)));
            BuyIndexRead const indexRead = AfterIndexRead(scan.cursor);
            scan.indexed = indexRead.indexed;
            scan.doneThisCycle = indexRead.doneThisCycle;
            continue;
        }

        if (scan.candidates.size() >= state.buyTarget || scan.cursor.examined >= cap)
        {
            scan.doneThisCycle = true;  // the cursor stays on the first listing this cycle did not examine
            continue;
        }

        if (scan.ids.empty())
        {
            // An index with no id has nothing to examine and must never be indexed into.
            scan.indexed = false;
            scan.doneThisCycle = true;
            continue;
        }

        std::uint32_t const auctionId = scan.ids[scan.cursor.Index()];
        scan.cursor.Step();
        if (scan.cursor.Complete())
        {
            scan.indexed = false;  // the sweep is over: the next cycle reads the house again, from a new position
            scan.doneThisCycle = true;
        }

        AuctionPosting* posting = house->GetAuction(auctionId);
        if (!posting)
            continue;  // removed since the index was read
        BuyCandidateFacts const facts = CandidateFactsFor(state, *posting, now);
        if (IsBuyCandidate(facts, includeBotListings, minAge))
            scan.candidates.push_back(auctionId);
        else if (IsBidOnlyListing(facts, includeBotListings, minAge))
            ++state.skippedBid;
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

    state.ownerLookups = 0;  // this tick's new owner classifications

    CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
    bool dirty = RemoveRetiredListings(state, trans);

    // The buy scan is a bounded step of this slice, and it checks the budget before every unit of its own work.
    if (state.buyCyclePending || state.buyCycleActive)
        EnqueueBuyCycle(state, started);

    while (ops < maxOps)
    {
        // Checked before the work, never after: the slice cannot end over budget and call that its measurement.
        if (SliceSpent(started, budgetUs))
            break;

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
        state.buyCyclePending || state.buyCycleActive || Seller::Instance().HasRetired())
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
    state.buyCycleActive = false;
    state.buyHouses.clear();
    state.buyHouseIndex = 0;
    state.scanKind.clear();
    state.ownerRetryMs.clear();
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
    state.buyScan.clear();
    state.buyCyclePending = false;
    state.buyCycleActive = false;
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
