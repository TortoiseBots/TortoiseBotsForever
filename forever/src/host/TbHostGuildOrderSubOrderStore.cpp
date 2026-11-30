#include "host/TbHostGuildOrderSubOrderStore.h"

#include "host/TbHostGuildOrders.h"

#include "runtime/GuildOrderCancelDepositPolicy.h"
#include "runtime/GuildOrderNeedPolicy.h"
#include "runtime/GuildOrderSubOrderPolicy.h"

#include "Log.h"
#include "ObjectAccessor.h"
#include "ObjectGuid.h"
#include "Player.h"

#include <algorithm>
#include <iterator>
#include <optional>
#include <unordered_map>
#include <vector>

namespace tbhost
{
namespace guild_order_sub
{

using guild_orders::AllOrders;
using guild_orders::BotBagItemCount;
using guild_orders::CancelOrder;
using guild_orders::ChildOrders;
using guild_orders::FindOrder;
using guild_orders::GiveOrder;
using guild_orders::SetOrderWorking;

namespace
{
using namespace TortoiseBots::GuildOrders;

struct QueuedKey
{
    uint32_t parentBotGuidLow = 0;
    uint32_t itemId = 0;
    bool operator==(QueuedKey const& other) const
    {
        return parentBotGuidLow == other.parentBotGuidLow && itemId == other.itemId;
    }
};

struct QueuedKeyHash
{
    size_t operator()(QueuedKey const& key) const
    {
        return size_t(key.parentBotGuidLow) * 31u + key.itemId;
    }
};

std::unordered_map<QueuedKey, QueuedSubOrder, QueuedKeyHash>& Queue()
{
    static std::unordered_map<QueuedKey, QueuedSubOrder, QueuedKeyHash> queue;
    return queue;
}

uint32_t g_drainedParent = 0;
uint32_t g_drainedItem = 0;

std::unordered_map<uint32_t, OrderRecord const*> Index(std::vector<OrderRecord> const& rows)
{
    std::unordered_map<uint32_t, OrderRecord const*> out;
    out.reserve(rows.size());
    for (OrderRecord const& row : rows)
        out.emplace(row.botGuidLow, &row);
    return out;
}

std::vector<uint32_t> BranchItems(std::unordered_map<uint32_t, OrderRecord const*> const& byBot,
    uint32_t parentBotGuidLow)
{
    std::vector<uint32_t> items;
    uint32_t current = parentBotGuidLow;
    for (size_t guard = 0; guard < 64 && current; ++guard)
    {
        auto const found = byBot.find(current);
        if (found == byBot.end())
            break;
        items.push_back(found->second->itemId);
        current = found->second->parentBotGuidLow;
    }
    return items;
}

size_t DepthOf(std::unordered_map<uint32_t, OrderRecord const*> const& byBot, uint32_t botGuidLow)
{
    size_t depth = 0;
    uint32_t current = botGuidLow;
    for (size_t guard = 0; guard < 64 && current; ++guard)
    {
        auto const found = byBot.find(current);
        if (found == byBot.end())
            break;
        ++depth;
        current = found->second->parentBotGuidLow;
    }
    return depth;
}

bool Live(OrderRecord const& row)
{
    return !row.cancelled && !IsFinished(row.state);
}

std::vector<uint32_t> BranchBotsFrom(std::vector<OrderRecord> const& rows, uint32_t parentBotGuidLow)
{
    std::vector<uint32_t> out;
    bool foundParent = false;
    for (OrderRecord const& row : rows)
        if (row.botGuidLow == parentBotGuidLow)
            foundParent = true;
    if (!foundParent)
        return out;
    out.push_back(parentBotGuidLow);
    for (size_t i = 0; i < out.size() && out.size() < 4096; ++i)
    {
        for (OrderRecord const& row : rows)
            if (row.parentBotGuidLow == out[i] &&
                std::find(out.begin(), out.end(), row.botGuidLow) == out.end())
                out.push_back(row.botGuidLow);
    }
    return out;
}

} // namespace

uint32_t BranchDepth(uint32_t botGuidLow)
{
    std::vector<OrderRecord> const rows = AllOrders();
    auto const byBot = Index(rows);
    return uint32_t(DepthOf(byBot, botGuidLow));
}

std::vector<uint32_t> BranchBots(uint32_t parentBotGuidLow)
{
    return BranchBotsFrom(AllOrders(), parentBotGuidLow);
}

RequestResult RequestSubOrder(uint32_t parentBotGuidLow, uint32_t itemId, uint32_t count,
    bool enabled, uint32_t maxDepth, uint32_t nowMs)
{
    if (!enabled)
        return RequestResult::Disabled;
    if (!parentBotGuidLow || !itemId || !count)
        return RequestResult::NoParent;

    std::vector<OrderRecord> const rows = AllOrders();
    auto const byBot = Index(rows);
    auto const parentIt = byBot.find(parentBotGuidLow);
    if (parentIt == byBot.end() || !Live(*parentIt->second))
        return RequestResult::NoParent;

    if (!SubOrderDepthAllows(DepthOf(byBot, parentBotGuidLow), maxDepth))
        return RequestResult::DepthLimit;
    std::vector<uint32_t> const items = BranchItems(byBot, parentBotGuidLow);
    if (!SubOrderLoopFree(itemId, items.data(), items.size()))
        return RequestResult::Loop;

    // A running child row for the item already answers the request: one
    // branch never doubles up on a component. Finished rows do not count,
    // so a later shortage runs the ladder again.
    for (uint32_t botGuidLow : BranchBotsFrom(rows, parentBotGuidLow))
    {
        if (botGuidLow == parentBotGuidLow)
            continue;
        auto const found = byBot.find(botGuidLow);
        if (found == byBot.end() || !Live(*found->second))
            continue;
        if (found->second->itemId == itemId)
            return RequestResult::Covered;
    }

    QueuedKey const key{ parentBotGuidLow, itemId };
    auto const queued = Queue().find(key);
    if (queued != Queue().end())
    {
        if (count > queued->second.count)
            queued->second.count = count;
        return RequestResult::Queued;
    }

    QueuedSubOrder request;
    request.parentBotGuidLow = parentBotGuidLow;
    request.itemId = itemId;
    request.count = count;
    request.queuedAtMs = nowMs;
    Queue().emplace(key, request);
    return RequestResult::Queued;
}

std::vector<QueuedSubOrder> TakeDueQueuedSubOrders(uint32_t nowMs)
{
    std::vector<QueuedSubOrder> out;
    for (auto const& [key, queued] : Queue())
        if (SubOrderRequestDue(queued.nextTryMs, nowMs))
            out.push_back(queued);
    for (QueuedSubOrder const& due : out)
        Queue().erase(QueuedKey{ due.parentBotGuidLow, due.itemId });

    std::sort(out.begin(), out.end(), [](QueuedSubOrder const& left, QueuedSubOrder const& right)
    {
        if (left.parentBotGuidLow != right.parentBotGuidLow)
            return left.parentBotGuidLow < right.parentBotGuidLow;
        return left.itemId < right.itemId;
    });
    if (!out.empty())
    {
        std::vector<uint32_t> parents;
        std::vector<uint32_t> items;
        parents.reserve(out.size());
        items.reserve(out.size());
        for (QueuedSubOrder const& request : out)
        {
            parents.push_back(request.parentBotGuidLow);
            items.push_back(request.itemId);
        }
        size_t const begin = SubOrderDrainOffset(parents.data(), items.data(), out.size(),
            g_drainedParent, g_drainedItem);
        std::rotate(out.begin(), out.begin() + begin, out.end());
    }
    return out;
}

void RetryQueuedSubOrder(QueuedSubOrder const& request)
{
    if (!request.parentBotGuidLow || !request.itemId || !request.count)
        return;
    QueuedSubOrder& queued = Queue()[QueuedKey{ request.parentBotGuidLow, request.itemId }];
    queued.parentBotGuidLow = request.parentBotGuidLow;
    queued.itemId = request.itemId;
    if (request.count > queued.count)
        queued.count = request.count;
    queued.nextTryMs = request.nextTryMs;
    queued.queuedAtMs = request.queuedAtMs;
    queued.scan = request.scan;
}

void NoteSubOrderDrained(uint32_t parentBotGuidLow, uint32_t itemId)
{
    g_drainedParent = parentBotGuidLow;
    g_drainedItem = itemId;
}

void ClearQueuedSubOrders(uint32_t parentBotGuidLow)
{
    for (auto it = Queue().begin(); it != Queue().end();)
        it = it->second.parentBotGuidLow == parentBotGuidLow ? Queue().erase(it) : std::next(it);
}

std::vector<uint32_t> CoveredSubOrderItems(uint32_t parentBotGuidLow, uint32_t nowMs)
{
    std::vector<uint32_t> out;
    for (OrderRecord const& row : ChildOrders())
    {
        if (row.parentBotGuidLow != parentBotGuidLow || row.cancelled || !row.itemId)
            continue;
        if (IsFinished(row.state))
        {
            // A failed child moved its item to the need list; a delivered one
            // blocks a new request only until the parent collects it.
            if (row.state == OrderState::Done && !row.handedOver)
                out.push_back(row.itemId);
            continue;
        }
        out.push_back(row.itemId);
    }
    for (auto const& [key, queued] : Queue())
        if (key.parentBotGuidLow == parentBotGuidLow && key.itemId &&
            nowMs - queued.queuedAtMs < kQueuedSubOrderStaleMs)
            out.push_back(key.itemId);
    return out;
}

std::vector<ChildDelivery> CollectableChildDeliveries(uint32_t parentBotGuidLow)
{
    std::vector<ChildDelivery> out;
    for (OrderRecord const& row : ChildOrders())
    {
        if (row.parentBotGuidLow != parentBotGuidLow || row.cancelled || !row.itemId || row.handedOver)
            continue;
        if (row.state != OrderState::Done || !row.delivered)
            continue;
        out.push_back(ChildDelivery{ row.botGuidLow, row.itemId, row.delivered });
    }
    return out;
}

bool MarkChildDelivered(uint32_t childBotGuidLow)
{
    std::optional<OrderRecord> row = FindOrder(childBotGuidLow);
    if (!row || row->handedOver)
        return false;
    row->handedOver = true;
    return GiveOrder(*row);
}

void SetParentWaitingSub(uint32_t parentBotGuidLow, uint32_t itemId, uint32_t count)
{
    std::optional<OrderRecord> row = FindOrder(parentBotGuidLow);
    if (!row || row->cancelled || IsFinished(row->state) || !itemId)
        return;
    if (row->supplyStep == SupplyStep::Sub && row->supplyItemId == itemId && row->supplyCount == count)
        return;
    row->supplyStep = SupplyStep::Sub;
    row->supplyReturnStep = SupplyStep::None;
    row->supplyItemId = itemId;
    row->supplyCount = count;
    row->supplyGoldCount = 0;
    GiveOrder(*row);
}

void ClearParentSubStep(uint32_t parentBotGuidLow)
{
    std::optional<OrderRecord> row = FindOrder(parentBotGuidLow);
    if (!row || row->supplyStep != SupplyStep::Sub)
        return;
    row->supplyStep = SupplyStep::None;
    row->supplyReturnStep = SupplyStep::None;
    row->supplyItemId = 0;
    row->supplyCount = 0;
    row->supplyGoldCount = 0;
    GiveOrder(*row);
}

void NoteSubOrderFailed(uint32_t parentBotGuidLow, uint32_t itemId, uint32_t count)
{
    std::optional<OrderRecord> row = FindOrder(parentBotGuidLow);
    if (!row || row->cancelled || IsFinished(row->state) || !itemId || !count)
        return;

    bool changed = false;
    auto const existing = std::find_if(row->needItems.begin(), row->needItems.end(),
        [itemId](NeedItem const& need) { return need.itemId == itemId; });
    if (existing == row->needItems.end())
    {
        row->needItems.push_back(NeedItem{ itemId, count });
        changed = true;
    }
    else if (count > existing->count)
    {
        existing->count = count;
        changed = true;
    }
    if (row->supplyStep == SupplyStep::Sub && row->supplyItemId == itemId)
    {
        row->supplyStep = SupplyStep::None;
        row->supplyReturnStep = SupplyStep::None;
        row->supplyItemId = 0;
        row->supplyCount = 0;
        row->supplyGoldCount = 0;
        changed = true;
    }
    if (!changed)
        return;
    // The working row keeps its other legs: only the delegate leg stopped.
    if (row->state == OrderState::Working)
        row->reason = ResetDeadEndReasonOnWorking(row->reason);
    GiveOrder(*row);
}

void ClearNeedItem(uint32_t parentBotGuidLow, uint32_t itemId)
{
    std::optional<OrderRecord> row = FindOrder(parentBotGuidLow);
    if (!row || !itemId)
        return;
    auto const it = std::find_if(row->needItems.begin(), row->needItems.end(),
        [itemId](NeedItem const& need) { return need.itemId == itemId; });
    if (it == row->needItems.end())
        return;
    row->needItems.erase(it);
    GiveOrder(*row);
}

void SweepFinishedChildren()
{
    for (OrderRecord const& row : ChildOrders())
    {
        if (!row.parentBotGuidLow || row.cancelled || row.handedOver)
            continue;
        if (row.state != OrderState::Cant && row.state != OrderState::NoSkill)
            continue;
        uint32_t const remaining = row.amount > row.delivered ? row.amount - row.delivered : 0;
        if (remaining)
            NoteSubOrderFailed(row.parentBotGuidLow, row.itemId, remaining);
        std::optional<OrderRecord> child = FindOrder(row.botGuidLow);
        if (!child)
            continue;
        child->handedOver = true;
        GiveOrder(*child);
    }
}

void CancelBranch(uint32_t parentBotGuidLow)
{
    std::vector<uint32_t> children;
    for (OrderRecord const& row : ChildOrders())
        if (row.parentBotGuidLow == parentBotGuidLow && !row.cancelled)
            children.push_back(row.botGuidLow);

    for (uint32_t child : children)
    {
        std::optional<OrderRecord> row = FindOrder(child);
        if (!row || row->cancelled)
            continue;
        Player* bot = ObjectAccessor::FindPlayer(ObjectGuid::Create<HighGuid::Player>(child));
        uint32_t const bagCount = (bot && bot->IsInWorld()) ? BotBagItemCount(bot, row->itemId) : 0;
        if (CancelledChildDeposits(row->state, row->reason, row->delivered, bagCount, 0, row->amount))
        {
            // The bot already carries its share: detach it into a plain
            // delivery so the guild still gets the finished stack.
            row->parentBotGuidLow = 0;
            row->state = OrderState::Delivering;
            row->reason = OrderReason::None;
            row->supplyStep = SupplyStep::Deliver;
            row->supplyReturnStep = SupplyStep::None;
            row->supplyItemId = row->itemId;
            row->supplyCount = 0;
            row->supplyGoldCount = 0;
            row->reportedHave = 0;
            GiveOrder(*row);
            SetOrderWorking(child, true);
            ClearQueuedSubOrders(child);
            TC_LOG_INFO("tortoisebots", "[W9] sub-order detached bot={} item={} amount={}",
                child, row->itemId, row->amount);
            continue;
        }
        // CancelOrder takes this child's own children with it.
        CancelOrder(child);
        SetOrderWorking(child, false);
        ClearQueuedSubOrders(child);
        TC_LOG_INFO("tortoisebots", "[W9] sub-order cancelled bot={} parent={}", child, parentBotGuidLow);
    }
}

} // namespace guild_order_sub
} // namespace tbhost
