#pragma once

// Queued sub-order requests between guild bots: one request per (parent,
// item), drained on the world thread and placed on another guild bot. Pure and
// core-free so the drain, retry and rotation rules are tested on their own
// (forever/tools/test_guild_order_sub_order_queue.cpp); the store owns the
// mutex and never calls two mutating methods at once.
#include "GuildOrderSubOrderPolicy.h"

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <map>
#include <vector>

namespace TortoiseBots
{
namespace GuildOrders
{

// Where one placement scan of a guild roster left off: the resume member, the
// member the scan started at, and the best free candidate and busy verdict
// found in the slices already walked.
struct SubOrderScanState
{
    uint32_t lastMember = 0;   // last roster member the scan looked at (guid)
    uint32_t scanStart = 0;    // member the running scan started at (guid)
    uint32_t bestGuid = 0;     // best free candidate found so far (guid)
    int bestRank = -1;         // its rank, -1 while none was free
    bool bestCanMake = false;  // that candidate crafts the item (else farms it)
    bool sawBusyUsable = false; // a busy bot could still make or farm it
    uint32_t busyScans = 0;    // completed scans that saw only busy bots
};

struct QueuedSubOrder
{
    uint32_t parentBotGuidLow = 0;
    uint32_t itemId = 0;
    uint32_t count = 0;
    uint32_t nextTryMs = 0;  // world uptime ms before this request retries
    uint32_t queuedAtMs = 0; // world uptime ms the request first queued
    SubOrderScanState scan;
};

// Requests keyed by parent and item, with the retry cursor that rotates the
// drain past the request that used the last tick's planner budget.
class SubOrderQueue
{
public:
    // One request per parent and item. A repeat keeps the larger count: a
    // later pass may have sized the same need up, never down.
    bool Queue(uint32_t parentBotGuidLow, uint32_t itemId, uint32_t count, uint32_t nowMs)
    {
        if (!parentBotGuidLow || !itemId || !count)
            return false;
        QueuedSubOrder& queued = m_requests[Key(parentBotGuidLow, itemId)];
        queued.parentBotGuidLow = parentBotGuidLow;
        queued.itemId = itemId;
        if (count > queued.count)
            queued.count = count;
        if (!queued.queuedAtMs)
            queued.queuedAtMs = nowMs;
        return true;
    }

    // Every due request, erased from the queue and ordered by (parent, item),
    // rotated past the one the previous drain finished on.
    std::vector<QueuedSubOrder> TakeDue(uint32_t nowMs)
    {
        std::vector<QueuedSubOrder> out;
        for (auto const& [key, queued] : m_requests)
            if (SubOrderRequestDue(queued.nextTryMs, nowMs))
                out.push_back(queued);
        for (QueuedSubOrder const& due : out)
            m_requests.erase(Key(due.parentBotGuidLow, due.itemId));
        if (out.size() < 2)
            return out;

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
            m_drainedParentBotGuidLow, m_drainedItemId);
        if (begin)
            std::rotate(out.begin(), out.begin() + begin, out.end());
        return out;
    }

    // Put a request back with its next attempt and the scan it carries.
    void Retry(uint32_t parentBotGuidLow, uint32_t itemId, uint32_t count, uint32_t nextTryMs,
        uint32_t queuedAtMs, SubOrderScanState const& scan)
    {
        if (!parentBotGuidLow || !itemId || !count)
            return;
        QueuedSubOrder& queued = m_requests[Key(parentBotGuidLow, itemId)];
        queued.parentBotGuidLow = parentBotGuidLow;
        queued.itemId = itemId;
        if (count > queued.count)
            queued.count = count;
        queued.nextTryMs = nextTryMs;
        queued.queuedAtMs = queuedAtMs ? queuedAtMs : nextTryMs;
        queued.scan = scan;
    }

    void Clear(uint32_t parentBotGuidLow)
    {
        for (auto it = m_requests.begin(); it != m_requests.end();)
            it = it->second.parentBotGuidLow == parentBotGuidLow ? m_requests.erase(it) : std::next(it);
    }

    void ClearAll() { m_requests.clear(); }
    bool Empty() const { return m_requests.empty(); }
    size_t Size() const { return m_requests.size(); }

    // Requests that never became a running row stop covering their item and
    // stop pausing the parent's clocks after the staleness window.
    std::vector<uint32_t> FreshItems(uint32_t parentBotGuidLow, uint32_t nowMs) const
    {
        std::vector<uint32_t> out;
        for (auto const& [key, queued] : m_requests)
            if (queued.parentBotGuidLow == parentBotGuidLow && queued.itemId && Fresh(queued, nowMs))
                out.push_back(queued.itemId);
        return out;
    }

    uint32_t FreshCount(uint32_t parentBotGuidLow, uint32_t nowMs) const
    {
        uint32_t out = 0;
        for (auto const& [key, queued] : m_requests)
            if (queued.parentBotGuidLow == parentBotGuidLow && queued.itemId && Fresh(queued, nowMs))
                ++out;
        return out;
    }

    void NoteDrained(uint32_t parentBotGuidLow, uint32_t itemId)
    {
        m_drainedParentBotGuidLow = parentBotGuidLow;
        m_drainedItemId = itemId;
    }

private:
    static uint64_t Key(uint32_t parentBotGuidLow, uint32_t itemId)
    {
        return (uint64_t(parentBotGuidLow) << 32) | uint64_t(itemId);
    }

    static bool Fresh(QueuedSubOrder const& queued, uint32_t nowMs)
    {
        return uint32_t(nowMs - queued.queuedAtMs) < kQueuedSubOrderStaleMs;
    }

    std::map<uint64_t, QueuedSubOrder> m_requests;
    uint32_t m_drainedParentBotGuidLow = 0;
    uint32_t m_drainedItemId = 0;
};

} // namespace GuildOrders
} // namespace TortoiseBots
