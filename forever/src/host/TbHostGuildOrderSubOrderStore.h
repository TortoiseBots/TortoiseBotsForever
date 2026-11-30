#pragma once

// Sub-order bookkeeping for guild orders: the queued child requests, the
// rows a parent delegates to, the need-list entries a failed child leaves,
// and the branch a parent cancel takes with it. World thread only; the
// world's player, guild and provider work stays in
// TbHostGuildOrderSubOrders.cpp, which this header cannot reach so the
// bookkeeping stays testable with a fake store
// (forever/tools/test_guild_order_sub_orders.cpp).
#include "runtime/GuildOrderContract.h"

#include <cstdint>
#include <vector>

class Player;

namespace tbhost
{
namespace guild_order_sub
{

enum class RequestResult : uint8_t
{
    Covered,    // a running child row already makes the item
    Queued,     // the request waits for the placement drain
    Disabled,   // the feature is off
    DepthLimit, // the branch is already at its depth limit
    Loop,       // the item already appears up the branch
    NoParent,   // no live parent row
};

// The part of a roster scan that survives between attempts: where the walk
// resumes, the best free candidate found so far, and whether a busy bot that
// could still take the item was seen.
struct QueuedSubOrderScan
{
    uint32_t lastMember = 0;
    uint32_t scanStart = 0;
    uint32_t bestGuid = 0;
    int bestRank = -1;
    bool bestCanMake = false;
    bool sawBusyUsable = false;
    uint32_t busyScans = 0;
};

struct QueuedSubOrder
{
    uint32_t parentBotGuidLow = 0;
    uint32_t itemId = 0;
    uint32_t count = 0;
    uint32_t nextTryMs = 0;
    uint32_t queuedAtMs = 0;
    QueuedSubOrderScan scan;
};

// One delivered child row the parent has not collected yet.
struct ChildDelivery
{
    uint32_t botGuidLow = 0;
    uint32_t itemId = 0;
    uint32_t count = 0;
};

// A parent asks for `count` of `itemId`: an already running child row for the
// item answers Covered, otherwise the request joins the queue. Depth and the
// branch loop guard refuse before anything is queued.
RequestResult RequestSubOrder(uint32_t parentBotGuidLow, uint32_t itemId, uint32_t count,
    bool enabled, uint32_t maxDepth, uint32_t nowMs);

// Due requests, key-ordered and rotated past the one the last drain spent its
// planner budget on. They leave the queue; every path that does not place one
// puts it back with RetryQueuedSubOrder.
std::vector<QueuedSubOrder> TakeDueQueuedSubOrders(uint32_t nowMs);
void RetryQueuedSubOrder(QueuedSubOrder const& request);
void NoteSubOrderDrained(uint32_t parentBotGuidLow, uint32_t itemId);
void ClearQueuedSubOrders(uint32_t parentBotGuidLow);

// Items directly delegated to a running child or a still-fresh queued request:
// the parent's reagent walk skips these instead of asking twice.
std::vector<uint32_t> CoveredSubOrderItems(uint32_t parentBotGuidLow, uint32_t nowMs);
// Finished children whose delivery the parent has not collected.
std::vector<ChildDelivery> CollectableChildDeliveries(uint32_t parentBotGuidLow);
// The parent pulled the child's delivery in: one hand-over per row.
bool MarkChildDelivered(uint32_t childBotGuidLow);
// The parent is waiting on this item: the row shows the sub step.
void SetParentWaitingSub(uint32_t parentBotGuidLow, uint32_t itemId, uint32_t count);
void ClearParentSubStep(uint32_t parentBotGuidLow);
// A failed child (or an unplaceable request) leaves its item on the parent's
// need list and the parent keeps working on the rest of the craft.
void NoteSubOrderFailed(uint32_t parentBotGuidLow, uint32_t itemId, uint32_t count);
// The item reached the parent: the need-list entry goes.
void ClearNeedItem(uint32_t parentBotGuidLow, uint32_t itemId);
// Children that ended without delivering tell their parent once, on the next
// world pass.
void SweepFinishedChildren();

uint32_t BranchDepth(uint32_t botGuidLow);
std::vector<uint32_t> BranchBots(uint32_t parentBotGuidLow);
// Cancel every child below `parentBotGuidLow`. A child that already carries
// its share detaches into a live top-level delivery instead of ending with
// the stack in its bags.
void CancelBranch(uint32_t parentBotGuidLow);

} // namespace guild_order_sub
} // namespace tbhost
