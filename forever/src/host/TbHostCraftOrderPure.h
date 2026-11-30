#pragma once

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
    CraftSub = 1,
    Gather = 2,
    BuyAh = 3,
    MissingReagents = 4,
    // Only materials the giver ticked on bring= are missing: they are never
    // sourced, so the row parks with them on the need list.
    NeedTicked = 5,
};

struct ReagentRequirement
{
    uint32_t itemId = 0;
    uint32_t needPerCraft = 0;
    uint32_t inBags = 0;
    bool canCraftSub = false;
    bool canGather = false;
    bool canBuyAh = false;
    bool ticked = false; // the giver brings this one (bring=): no sourcing leg
};

struct TickedReagentNeed
{
    uint32_t itemId = 0;
    uint32_t count = 0;
};

struct CraftReagentDecision
{
    CraftReagentAction action = CraftReagentAction::MissingReagents;
    uint32_t reagentItemId = 0;
    uint32_t missingCount = 0;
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
// craft target if all reagents are in bags, else acquire the first missing
// reagent via sub-craft -> auction house -> local gather. A craft's own farm
// is its last resort: buying is one trip against a node search. A ticked
// reagent is never sourced; the sourceable ones are still worked first, and
// when only ticked materials are left the row parks with their shortfall.
inline CraftReagentDecision DecideCraftReagentStep(std::vector<ReagentRequirement> const& reagents)
{
    std::vector<TickedReagentNeed> tickedNeed;
    for (ReagentRequirement const& r : reagents)
    {
        if (r.needPerCraft == 0 || r.inBags >= r.needPerCraft)
            continue;
        uint32_t const missing = r.needPerCraft - r.inBags;
        if (r.ticked)
        {
            tickedNeed.push_back({ r.itemId, missing });
            continue;
        }
        if (r.canCraftSub)
            return CraftReagentActionOf(CraftReagentAction::CraftSub, r.itemId, missing);
        if (r.canBuyAh)
            return CraftReagentActionOf(CraftReagentAction::BuyAh, r.itemId, missing);
        if (r.canGather)
            return CraftReagentActionOf(CraftReagentAction::Gather, r.itemId, missing);
        return CraftReagentActionOf(CraftReagentAction::MissingReagents, r.itemId, missing);
    }
    if (!tickedNeed.empty())
    {
        CraftReagentDecision out;
        out.action = CraftReagentAction::NeedTicked;
        out.reagentItemId = tickedNeed.front().itemId;
        out.missingCount = tickedNeed.front().count;
        out.tickedNeed = std::move(tickedNeed);
        return out;
    }
    return CraftReagentActionOf(CraftReagentAction::CraftTarget, 0, 0);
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
