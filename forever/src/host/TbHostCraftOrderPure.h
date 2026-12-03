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
    WithdrawBank = 1,
    CraftSub = 2,
    Gather = 3,
    BuyAh = 4,
    MissingReagents = 5,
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
    // This component is already being supplied elsewhere (a running
    // sub-order, a queued request, or the player's need list): the ladder
    // skips it and works the remaining components instead of stopping here.
    bool blocked = false;
};

struct CraftReagentDecision
{
    CraftReagentAction action = CraftReagentAction::MissingReagents;
    uint32_t reagentItemId = 0;
    uint32_t missingCount = 0;
};

// Decide the next step for a craft order given the target recipe's reagents:
// craft target if all reagents are in bags, else acquire the first missing
// reagent from the guild bank, a sub-craft, the auction house or a local node.
// A craft's own farm is its last resort: buying is one trip against a node
// search.
inline CraftReagentDecision DecideCraftReagentStep(std::vector<ReagentRequirement> const& reagents)
{
    bool blockedMissing = false;
    for (ReagentRequirement const& r : reagents)
    {
        if (r.needPerCraft == 0 || r.inBags >= r.needPerCraft)
            continue;
        if (r.blocked)
        {
            // Supplied elsewhere: keep it out of this pass so the other
            // components still get sourced (parallel sub-orders, a need-list
            // item the player will bring).
            blockedMissing = true;
            continue;
        }
        uint32_t const missing = r.needPerCraft - r.inBags;
        if (r.canBank)
            return { CraftReagentAction::WithdrawBank, r.itemId, missing };
        if (r.canCraftSub)
            return { CraftReagentAction::CraftSub, r.itemId, missing };
        if (r.canBuyAh)
            return { CraftReagentAction::BuyAh, r.itemId, missing };
        if (r.canGather)
            return { CraftReagentAction::Gather, r.itemId, missing };
        return { CraftReagentAction::MissingReagents, r.itemId, missing };
    }
    // Nothing sourceable is left and at least one component is supplied
    // elsewhere: wait on it instead of trying the target craft.
    if (blockedMissing)
        return { CraftReagentAction::MissingReagents, 0, 0 };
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
