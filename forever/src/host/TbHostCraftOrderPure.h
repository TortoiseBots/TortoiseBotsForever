#pragma once

#include <algorithm>
#include <cstdint>
#include <unordered_map>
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
    Delegate = 4,
    WaitForSub = 5,
};

struct ReagentRequirement
{
    uint32_t itemId = 0;
    uint32_t needPerCraft = 0;
    uint32_t inBags = 0;
    bool canCraftSub = false;
    bool canGather = false;
    bool canBuyAh = false;
    // A running (or queued) sub-order under this parent already asks for the
    // item: the parent waits for it instead of sourcing it again.
    bool coveredBySub = false;
    // A failed child put the item on the parent's need list: the player owes
    // it, and the parent works the rest instead of asking twice.
    bool onNeedList = false;
};

struct CraftReagentDecision
{
    CraftReagentAction action = CraftReagentAction::Delegate;
    uint32_t reagentItemId = 0;
    uint32_t missingCount = 0;
};

// Decide the next step for a craft order given the target recipe's reagents:
// craft target if all reagents are in bags, else acquire the first missing
// reagent via sub-craft -> auction house -> local gather, and delegate one the
// bot cannot source to another guild bot instead of giving up. A component a
// child already makes, or one the parent's need list waits on, is skipped: the
// parent works the rest of the tree and returns WaitForSub when nothing else
// is left. A craft's own farm is its last resort: buying is one trip against a
// node search.
inline CraftReagentDecision DecideCraftReagentStep(std::vector<ReagentRequirement> const& reagents)
{
    for (ReagentRequirement const& r : reagents)
    {
        if (r.needPerCraft == 0 || r.inBags >= r.needPerCraft)
            continue;
        if (r.coveredBySub || r.onNeedList)
            continue;
        uint32_t const missing = r.needPerCraft - r.inBags;
        if (r.canCraftSub)
            return { CraftReagentAction::CraftSub, r.itemId, missing };
        if (r.canBuyAh)
            return { CraftReagentAction::BuyAh, r.itemId, missing };
        if (r.canGather)
            return { CraftReagentAction::Gather, r.itemId, missing };
        return { CraftReagentAction::Delegate, r.itemId, missing };
    }
    for (ReagentRequirement const& r : reagents)
    {
        if (r.needPerCraft == 0 || r.inBags >= r.needPerCraft)
            continue;
        // Every missing component is already delegated or owed by the player:
        // the parent has nothing of its own to do until one lands.
        if (r.coveredBySub || r.onNeedList)
            return { CraftReagentAction::WaitForSub, 0, 0 };
    }
    return { CraftReagentAction::CraftTarget, 0, 0 };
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
