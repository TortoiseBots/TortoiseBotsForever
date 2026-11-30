#pragma once

#include "runtime/GuildOrderContract.h"

#include <algorithm>
#include <cstdint>
#include <unordered_map>
#include <utility>
#include <vector>

namespace tbhost
{
namespace craft_order
{

enum class CraftReagentAction : uint8_t
{
    CraftTarget = 0,
    WithdrawBank = 1,
    CraftSub = 2,
    Gather = 3,
    BuyAh = 4,
    // Only materials the giver ticked on bring= are missing: they are never
    // sourced, so the row parks with them on the need list.
    NeedTicked = 5,
    // Nothing local can supply it: another guild bot makes or farms it.
    Delegate = 6,
    // Every missing material is already delegated or owed by the player.
    WaitForSub = 7,
};

struct ReagentRequirement
{
    uint32_t itemId = 0;
    uint32_t needPerCraft = 0;
    uint32_t inBags = 0;
    bool canCraftSub = false;
    bool canGather = false;
    bool canBuyAh = false;
    // The guild bank holds some of the missing amount and the order's bank
    // lane is open (setting on, not denied; a banker in reach is checked
    // when the withdraw runs).
    bool canBank = false;
    bool ticked = false; // the giver brings this one (bring=): no sourcing leg
    // A running (or queued) sub-order under this parent already asks for the
    // item: the parent waits for it instead of sourcing it again.
    bool coveredBySub = false;
    // A failed child put the item on the parent's need list: the player owes
    // it, and the parent works the rest instead of asking twice.
    bool onNeedList = false;
};

struct TickedReagentNeed
{
    uint32_t itemId = 0;
    uint32_t count = 0;
};

struct CraftReagentDecision
{
    CraftReagentAction action = CraftReagentAction::CraftTarget;
    uint32_t reagentItemId = 0;
    uint32_t missingCount = 0;
    // Materials no leg could source this tick, with the count still missing
    // for the whole order. They go on the need list while the action above
    // works a different material.
    std::vector<TortoiseBots::GuildOrders::NeedItem> blocked;
    // The giver's ticked (bring=) materials still short: never sourced, they
    // park the row on the need list once no other leg is left.
    std::vector<TickedReagentNeed> tickedNeed;
};

inline CraftReagentDecision CraftReagentActionOf(CraftReagentAction action, uint32_t itemId,
    uint32_t missingCount)
{
    CraftReagentDecision out;
    out.action = action;
    out.reagentItemId = itemId;
    out.missingCount = missingCount;
    return out;
}

// Decide the next step for a craft order given the target recipe's reagents:
// craft target if all reagents are in bags, else work the first missing
// reagent the order can supply itself: the guild bank (for the first missing
// reagent only), a sub-craft, the auction house or a local node. A component
// a child already makes, or one the parent's need list waits on, is skipped:
// the parent works the rest of the tree and answers WaitForSub when nothing
// else is left. A material with no leg is delegated to another guild bot
// instead of parking the order, and its whole-order shortfall is reported in
// `blocked` so the fallback need list keeps the count. A ticked (bring=)
// reagent is never sourced; the sourceable ones are still worked first, and
// when only ticked materials are left the row parks with their shortfall. A
// craft's own farm is its last resort: buying is one trip against a node
// search.
inline CraftReagentDecision DecideCraftReagentStep(std::vector<ReagentRequirement> const& reagents,
    uint32_t outputCount = 1)
{
    CraftReagentDecision decision;
    std::vector<TickedReagentNeed> tickedNeed;
    bool firstMissing = true;
    bool haveSourceable = false;
    bool haveDeferred = false;
    bool haveDelegate = false;
    uint64_t const crafts = outputCount ? outputCount : 1u;
    for (ReagentRequirement const& r : reagents)
    {
        if (r.needPerCraft == 0 || r.inBags >= r.needPerCraft)
            continue;
        if (r.coveredBySub || r.onNeedList)
        {
            haveDeferred = true;
            continue;
        }
        uint32_t const missing = r.needPerCraft - r.inBags;
        bool const isFirstMissing = firstMissing;
        firstMissing = false;
        uint64_t const totalNeed = uint64_t(r.needPerCraft) * crafts;
        uint64_t const totalMissing = totalNeed > r.inBags ? totalNeed - r.inBags : 0;
        uint32_t const count = uint32_t(std::min<uint64_t>(totalMissing, UINT32_MAX));
        if (r.ticked)
        {
            tickedNeed.push_back({ r.itemId, count });
            continue;
        }
        if (isFirstMissing && r.canBank)
            return CraftReagentActionOf(CraftReagentAction::WithdrawBank, r.itemId, count);
        if (r.canCraftSub || r.canBuyAh || r.canGather)
        {
            if (haveSourceable)
                continue;
            haveSourceable = true;
            decision.reagentItemId = r.itemId;
            decision.missingCount = missing;
            if (r.canCraftSub)
                decision.action = CraftReagentAction::CraftSub;
            else if (r.canBuyAh)
                decision.action = CraftReagentAction::BuyAh;
            else
                decision.action = CraftReagentAction::Gather;
            continue;
        }
        decision.blocked.push_back({ r.itemId, count });
        if (!haveDelegate)
        {
            haveDelegate = true;
            decision.reagentItemId = r.itemId;
            decision.missingCount = count;
        }
    }
    decision.tickedNeed = std::move(tickedNeed);
    if (haveSourceable)
        return decision;
    if (haveDelegate)
    {
        decision.action = CraftReagentAction::Delegate;
        return decision;
    }
    if (!decision.tickedNeed.empty())
    {
        decision.action = CraftReagentAction::NeedTicked;
        decision.reagentItemId = decision.tickedNeed.front().itemId;
        decision.missingCount = decision.tickedNeed.front().count;
        return decision;
    }
    if (haveDeferred)
    {
        decision.action = CraftReagentAction::WaitForSub;
        decision.reagentItemId = 0;
        decision.missingCount = 0;
        return decision;
    }
    decision.action = CraftReagentAction::CraftTarget;
    decision.reagentItemId = 0;
    decision.missingCount = 0;
    return decision;
}

struct CraftAhBudget
{
    bool canBuy = false;
    uint32_t maxCopper = 0;
};

inline CraftAhBudget ResolveCraftAhBudget(bool hasGoldCap, uint32_t remainingCopper)
{
    if (hasGoldCap && remainingCopper == 0)
        return { false, 0 };
    return { true, hasGoldCap ? remainingCopper : 0 };
}

struct PendingStepOutcome
{
    bool ok = false;
    char const* reason = "";
};

inline PendingStepOutcome EvaluatePendingStep(uint32_t beforeCount, uint32_t afterCount, bool isCraft)
{
    if (afterCount > beforeCount)
        return { true, isCraft ? "crafted" : "gathered" };
    return { false, isCraft ? "craft-no-gain" : "gather-no-item" };
}

struct LootTemplateItems
{
    std::vector<uint32_t> items;
    std::vector<uint32_t> refIds;
};

inline bool RefLootContainsItem(
    std::unordered_map<uint32_t, LootTemplateItems> const& refLoot,
    uint32_t refId,
    uint32_t targetItemId,
    int depth,
    std::vector<uint32_t>& visited)
{
    if (depth <= 0 || !refId || !targetItemId)
        return false;
    if (std::find(visited.begin(), visited.end(), refId) != visited.end())
        return false;
    visited.push_back(refId);

    auto it = refLoot.find(refId);
    if (it == refLoot.end())
        return false;
    if (std::find(it->second.items.begin(), it->second.items.end(), targetItemId) != it->second.items.end())
        return true;
    for (uint32_t subRef : it->second.refIds)
    {
        if (RefLootContainsItem(refLoot, subRef, targetItemId, depth - 1, visited))
            return true;
    }
    return false;
}

inline bool LootContainsItem(
    std::unordered_map<uint32_t, LootTemplateItems> const& goLoot,
    std::unordered_map<uint32_t, LootTemplateItems> const& refLoot,
    uint32_t lootId,
    uint32_t targetItemId)
{
    if (!lootId || !targetItemId)
        return false;
    auto it = goLoot.find(lootId);
    if (it == goLoot.end())
        return false;
    if (std::find(it->second.items.begin(), it->second.items.end(), targetItemId) != it->second.items.end())
        return true;
    std::vector<uint32_t> visited;
    for (uint32_t refId : it->second.refIds)
    {
        if (RefLootContainsItem(refLoot, refId, targetItemId, 4, visited))
            return true;
    }
    return false;
}

} // namespace craft_order
} // namespace tbhost
