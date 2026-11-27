// The offline auction-house seller (TBF #304). Ported from TB runtime/AhBotService.cpp (itself ported from
// mod-ah-bot-plus AuctionHouseBot.cpp@f6858329); the ForeverCore half is the auction creation itself, which
// TB's 1.12 AuctionHouseMgr calls do not have: an AuctionPosting is built and added to the core's house object
// exactly as the core's own AuctionHouseBot does it, and the TB item pool and prices
// (runtime/policy/ah/AhBotItemPoolPolicy.h, AhBotPricingPolicy.h) choose what it lists and for how much. See
// TbHostAhBot.h for the rules and TbHostAhBotPure.h for the coexistence caps.
#include "compat/forever-compat-shim.h"
#include "host/TbHostAhBot.h"


#include "TbBotMgr.h"
#include "host/TbEngineBrain.h"
#include "host/TbHostAhBotPool.h"
#include "host/TbHostAhBotPricing.h"
#include "host/TbHostAhBotPure.h"
#include "host/TbHostAhBotSeller.h"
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
#include <deque>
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

struct State
{
    bool coreAhBotWarned = false;

    std::uint32_t sellElapsedMs = 0;
    std::uint32_t sellIntervalMs = 60000;
    std::uint32_t expireElapsedMs = 0;

    std::deque<std::uint32_t> expireIds;
    std::deque<PendingSell> pendingSell;
    std::unordered_map<std::uint32_t, HouseState> houses;

    std::uint64_t lastSliceUs = 0;
    std::uint64_t maxSliceUs = 0;
    std::uint64_t listed = 0;
    std::uint64_t expired = 0;
    std::uint64_t retiredRemoved = 0;
    std::uint64_t mailsPurged = 0;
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

    while (ops < maxOps)
    {
        bool didWork = false;
        if (!state.expireIds.empty())
            didWork = StepExpireRemoval(state, trans);
        else if (!state.pendingSell.empty())
            didWork = StepSellOne(state, trans);

        if (!didWork)
            break;
        ++ops;
        dirty = true;

        auto const elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - started).count();
        if (std::uint64_t(elapsed) >= budgetUs)
            break;
    }

    if (dirty)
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
    if (!Enabled())
        return;

    State& state = Get();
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

    if (!state.expireIds.empty() || !state.pendingSell.empty() || Seller::Instance().HasRetired())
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
    state.expireIds.clear();
    state.sellElapsedMs = 0;
    state.expireElapsedMs = 0;
    state.sellIntervalMs = RollIntervalMs(sPlayerbotAIConfig.ahBotMinutesBetweenSellCycle);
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
    state.sellElapsedMs = 0;
    state.expireElapsedMs = 0;
    EnqueueExpiringListings(state);
    EnqueueSellCycle(state);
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
    out << " pending-sell=" << pendingSell
        << " pending-expire=" << state.expireIds.size()
        << " listed=" << state.listed
        << " expired=" << state.expired
        << " retired-removed=" << state.retiredRemoved
        << " mails-purged=" << state.mailsPurged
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
