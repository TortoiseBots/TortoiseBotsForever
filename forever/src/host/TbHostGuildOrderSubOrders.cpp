#include "host/TbHostGuildOrderSubOrders.h"

#include "host/TbHostGuildOrderAccess.h"
#include "host/TbHostGuildOrderAccessPure.h"
#include "host/TbHostGuildOrderSubOrderPure.h"
#include "host/TbHostGuildOrderSubOrderStore.h"
#include "host/TbHostGuildOrders.h"
#include "host/TbHostGuild.h"

#include "runtime/GuildOrderContract.h"
#include "runtime/GuildOrderSubOrderPolicy.h"

#include "GameObject.h"
#include "GameTime.h"
#include "Guild.h"
#include "GuildMgr.h"
#include "Item.h"
#include "ItemDefines.h"
#include "Log.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "ObjectGuid.h"
#include "Player.h"
#include "SharedDefines.h"

#include "playerbot/PlayerbotAIConfig.h"

#include <algorithm>
#include <optional>
#include <unordered_map>
#include <vector>

namespace tbhost
{
namespace guild_order_sub
{

namespace
{
using namespace TortoiseBots::GuildOrders;

constexpr float kSubOrderBankerRangeYd = 300.0f;

bool BotBusy(uint32_t botGuidLow)
{
    std::optional<OrderRecord> const row = guild_orders::FindOrder(botGuidLow);
    if (!row)
        return false;
    if (guild_order_access::OrderKeepsBotBusy(true, row->cancelled, IsFinished(row->state),
        row->state == OrderState::Stocked))
        return true;
    // A finished child whose delivery its parent has not collected yet is not
    // free either: placing another order would replace the row and strand the
    // delivered item in the bank with nothing to claim it.
    return row->parentBotGuidLow && row->state == OrderState::Done && !row->handedOver;
}

std::vector<uint32_t> GuildRoster(uint32_t guildId)
{
    std::vector<uint32_t> roster;
    Guild* guild = guildId ? sGuildMgr->GetGuildById(guildId) : nullptr;
    if (!guild)
        return roster;
    for (auto const& [guid, _] : guild->GetMembers())
        roster.push_back(guid.GetCounter());
    std::sort(roster.begin(), roster.end());
    return roster;
}

bool BranchHasItem(uint32_t parentBotGuidLow, uint32_t itemId)
{
    for (uint32_t botGuidLow : BranchBots(parentBotGuidLow))
    {
        std::optional<OrderRecord> const row = guild_orders::FindOrder(botGuidLow);
        if (row && row->itemId == itemId)
            return true;
    }
    return false;
}

} // namespace

void Tick()
{
    // A child that ended without delivering still tells its parent, even when
    // new placements are switched off: the request it came from is over.
    SweepFinishedChildren();

    if (!sPlayerbotAIConfig.guildOrderSubOrders)
        return;

    uint32_t maxDepth = sPlayerbotAIConfig.guildOrderSubOrderDepth;
    if (maxDepth < 1 || maxDepth > 16)
        maxDepth = kSubOrderDefaultDepth;

    uint32_t const nowMs = GameTime::GetGameTimeMS();
    std::vector<QueuedSubOrder> const due = TakeDueQueuedSubOrders(nowMs);
    if (due.empty())
        return;

    std::unordered_map<uint64_t, std::vector<uint32_t>> rosters;
    size_t plannerEvals = 0;
    uint32_t drainedParent = 0;
    uint32_t drainedItem = 0;

    for (QueuedSubOrder request : due)
    {
        if (!request.itemId || !request.count)
            continue;
        std::optional<OrderRecord> const parent = guild_orders::FindOrder(request.parentBotGuidLow);
        if (!parent || parent->cancelled || IsFinished(parent->state))
            continue;
        if (!SubOrderDepthAllows(BranchDepth(parent->botGuidLow), maxDepth) ||
            BranchHasItem(parent->botGuidLow, request.itemId))
        {
            // The branch can no longer take this component: the parent gets
            // it on the need list instead of waiting on a request that can
            // never become a row.
            NoteSubOrderFailed(parent->botGuidLow, request.itemId, request.count);
            continue;
        }

        auto cached = rosters.find(parent->guildId);
        if (cached == rosters.end())
            cached = rosters.emplace(parent->guildId, GuildRoster(parent->guildId)).first;
        std::vector<uint32_t> const& roster = cached->second;
        size_t const rosterSize = roster.size();
        if (!rosterSize)
        {
            NoteSubOrderFailed(parent->botGuidLow, request.itemId, request.count);
            continue;
        }

        SubOrderScanPlan const plan = PlanSubOrderScan(roster.data(), rosterSize,
            request.scan.lastMember, request.scan.scanStart);
        SubOrderScanBest best;
        if (request.scan.scanStart)
        {
            best.guid = request.scan.bestGuid;
            best.rank = request.scan.bestRank;
            best.canMake = request.scan.bestCanMake;
            best.sawBusyUsable = request.scan.sawBusyUsable;
        }

        size_t const evalsBefore = plannerEvals;
        size_t looked = 0;
        while (looked < plan.remaining && plannerEvals < kSubOrderPlannerEvalsPerTick)
        {
            uint32_t const guidLow = roster[(plan.begin + looked) % rosterSize];
            ++looked;
            if (guidLow == parent->botGuidLow)
                continue;
            Player* bot = ObjectAccessor::FindPlayer(ObjectGuid::Create<HighGuid::Player>(guidLow));
            if (!bot || !bot->IsInWorld() || bot->GetGuildId() != parent->guildId)
                continue;
            if (!guild_order_access::IsOrderBot(guidLow))
                continue;

            ++plannerEvals;
            SubOrderCandidate candidate;
            candidate.botGuidLow = guidLow;
            candidate.online = true;
            candidate.hasOrder = BotBusy(guidLow);
            candidate.queuedBusy = candidate.hasOrder;
            if (candidate.hasOrder)
            {
                std::optional<OrderRecord> const existing = guild_orders::FindOrder(guidLow);
                candidate.keepHolder = existing && existing->state == OrderState::Stocked && existing->keep;
            }
            // A bot that can farm the item right here is a gatherer for it:
            // crafting a raw material walks its recipe chain under it.
            candidate.canMake = guild_orders::GatherCraft().CanCraft(guidLow, request.itemId);
            candidate.canFarm = guild_orders::GatherCraft().CanFarm(guidLow, request.itemId);
            candidate.gathers = candidate.canFarm;
            NoteSubOrderCandidate(best, candidate);
        }
        if (plannerEvals > evalsBefore)
        {
            drainedParent = parent->botGuidLow;
            drainedItem = request.itemId;
        }

        SubOrderScanCursor const cursor = AdvanceSubOrderScan(roster.data(), rosterSize, plan,
            request.scan.lastMember, looked);
        if (!cursor.complete)
        {
            request.nextTryMs = nowMs + kSubOrderSliceRetryMs;
            request.scan.lastMember = cursor.lastGuid;
            request.scan.scanStart = cursor.startGuid;
            request.scan.bestGuid = best.guid;
            request.scan.bestRank = best.rank;
            request.scan.bestCanMake = best.canMake;
            request.scan.sawBusyUsable = best.sawBusyUsable;
            RetryQueuedSubOrder(request);
            continue;
        }

        SubOrderPick const pick = ClassifySubOrderScan(best, request.scan.busyScans + 1);
        if (pick == SubOrderPick::Queued)
        {
            uint32_t const busyScans = request.scan.busyScans + 1;
            request.nextTryMs = nowMs + kSubOrderRetryMs;
            request.scan = QueuedSubOrderScan{};
            request.scan.busyScans = busyScans;
            RetryQueuedSubOrder(request);
            continue;
        }
        if (pick != SubOrderPick::Take)
        {
            NoteSubOrderFailed(parent->botGuidLow, request.itemId, request.count);
            continue;
        }

        Player* bestBot = ObjectAccessor::FindPlayer(ObjectGuid::Create<HighGuid::Player>(best.guid));
        SubOrderRecheck recheck;
        recheck.found = bestBot != nullptr;
        recheck.inWorld = bestBot && bestBot->IsInWorld();
        recheck.sameGuild = bestBot && bestBot->GetGuildId() == parent->guildId;
        recheck.durable = guild_order_access::IsOrderBot(best.guid);
        recheck.hasOrder = BotBusy(best.guid);
        if (!SubOrderRecheckPasses(recheck))
        {
            request.nextTryMs = nowMs + kSubOrderSliceRetryMs;
            request.scan = QueuedSubOrderScan{};
            RetryQueuedSubOrder(request);
            continue;
        }

        OrderRecord child = BuildSubOrderRecord(*parent, best.guid, request.itemId, request.count,
            best.canMake);
        if (!guild_orders::GiveOrder(child))
        {
            request.nextTryMs = nowMs + kSubOrderRetryMs;
            request.scan = QueuedSubOrderScan{};
            RetryQueuedSubOrder(request);
            continue;
        }
        guild_orders::SetOrderWorking(best.guid, true);
        TC_LOG_INFO("tortoisebots", "[W9] sub-order placed parent={} bot={} item={} count={} type={}",
            parent->botGuidLow, best.guid, request.itemId, request.count,
            best.canMake ? "craft" : "farm");
    }

    if (drainedParent)
        NoteSubOrderDrained(drainedParent, drainedItem);
}

DeliveryPull CollectDeliveredSubOrderItems(Player* parent, uint32_t parentBotGuidLow)
{
    if (!parent || !parent->IsInWorld() || !parent->FindMap())
        return DeliveryPull::None;
    std::vector<ChildDelivery> const deliveries = CollectableChildDeliveries(parentBotGuidLow);
    if (deliveries.empty())
        return DeliveryPull::None;
    Guild* guild = parent->GetGuild();
    if (!guild)
        return DeliveryPull::None;
    std::optional<OrderRecord> const row = guild_orders::FindOrder(parentBotGuidLow);
    if (!row || row->cancelled || row->guildId != guild->GetId())
        return DeliveryPull::None;

    GameObject* banker = tbhost::guild::FindGuildBanker(parent, kSubOrderBankerRangeYd);
    if (!banker)
        return DeliveryPull::None;
    if (!parent->GetGameObjectIfCanInteractWith(banker->GetGUID(), GAMEOBJECT_TYPE_GUILD_BANK))
    {
        parent->GetMotionMaster()->MovePoint(0, banker->GetPositionX(), banker->GetPositionY(),
            banker->GetPositionZ());
        return DeliveryPull::Walking;
    }

    DeliveryPull result = DeliveryPull::None;
    for (ChildDelivery const& delivery : deliveries)
    {
        if (!delivery.itemId || !delivery.count)
            continue;

        // The bank stack the child deposited: pull only what the parent still
        // lacks of the child's share, so items the player already supplied
        // count and a partial move is finished on the next pass.
        uint32_t have = guild_orders::BotBagItemCount(parent, delivery.itemId);
        if (have >= delivery.count)
        {
            if (MarkChildDelivered(delivery.botGuidLow))
                TC_LOG_INFO("tortoisebots", "[W9] sub-order delivery collected parent={} child={} item={} count={}",
                    parentBotGuidLow, delivery.botGuidLow, delivery.itemId, delivery.count);
            ClearParentSubStep(parentBotGuidLow);
            return DeliveryPull::Collected;
        }
        uint32_t const need = delivery.count - have;
        uint32_t available = 0;
        for (uint8_t tab = 0; tab < GUILD_BANK_MAX_TABS; ++tab)
        {
            auto* bankTab = guild->GetBankTab(tab);
            if (!bankTab)
                continue;
            for (uint8_t slot = 0; slot < GUILD_BANK_MAX_SLOTS; ++slot)
            {
                Item* item = bankTab->GetItem(slot);
                if (item && item->GetEntry() == delivery.itemId)
                    available += item->GetCount();
            }
        }
        if (available < need)
        {
            // The child says it delivered, but the bank does not offer that
            // much (taken, a tab that refuses withdrawal, or a rank without
            // the right): tell the player what to bring and keep trying.
            NoteSubOrderFailed(parentBotGuidLow, delivery.itemId, need);
            result = DeliveryPull::Blocked;
            continue;
        }

        uint32_t remaining = need;
        for (uint8_t tab = 0; tab < GUILD_BANK_MAX_TABS && remaining; ++tab)
        {
            auto* bankTab = guild->GetBankTab(tab);
            if (!bankTab)
                continue;
            for (uint8_t slot = 0; slot < GUILD_BANK_MAX_SLOTS && remaining; ++slot)
            {
                Item* item = bankTab->GetItem(slot);
                if (!item || item->GetEntry() != delivery.itemId)
                    continue;
                uint32_t const take = std::min<uint32_t>(item->GetCount(), remaining);
                guild->SwapItemsWithInventory(parent, true, tab, slot, INVENTORY_SLOT_BAG_0, NULL_SLOT, take);
                uint32_t const after = guild_orders::BotBagItemCount(parent, delivery.itemId);
                uint32_t const moved = after > have ? after - have : 0;
                if (!moved)
                {
                    NoteSubOrderFailed(parentBotGuidLow, delivery.itemId, remaining);
                    result = DeliveryPull::Blocked;
                    remaining = 0;
                    break;
                }
                have = after;
                remaining = moved >= remaining ? 0 : remaining - moved;
            }
        }
        if (guild_orders::BotBagItemCount(parent, delivery.itemId) >= delivery.count)
        {
            if (MarkChildDelivered(delivery.botGuidLow))
                TC_LOG_INFO("tortoisebots", "[W9] sub-order delivery withdrawn parent={} child={} item={} count={}",
                    parentBotGuidLow, delivery.botGuidLow, delivery.itemId, delivery.count);
            ClearParentSubStep(parentBotGuidLow);
            return DeliveryPull::Collected;
        }
        if (remaining)
            NoteSubOrderFailed(parentBotGuidLow, delivery.itemId, remaining);
        result = DeliveryPull::Blocked;
    }
    return result;
}

} // namespace guild_order_sub
} // namespace tbhost
