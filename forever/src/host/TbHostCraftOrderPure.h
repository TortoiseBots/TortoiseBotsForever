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
    MissingReagents = 5,
    // Only materials the giver ticked on bring= are missing: they are never
    // sourced, so the row parks with them on the need list.
    NeedTicked = 6,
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
// craft target if all reagents are in bags, else acquire the first missing
// reagent from the guild bank, a sub-craft, the auction house or a local node.
// A material with no leg is skipped (it joins the need list) instead of
// stopping the other reagents, and only a recipe with no sourceable material
// left answers MissingReagents. A craft's own farm is its last resort: buying
// is one trip against a node search. A ticked reagent is never sourced; the
// sourceable ones are still worked first, and when only ticked materials are
// left the row parks with their shortfall. The bank's stack for a later
// reagent never jumps ahead of the first missing one.
inline CraftReagentDecision DecideCraftReagentStep(std::vector<ReagentRequirement> const& reagents,
    uint32_t outputCount = 1)
{
    CraftReagentDecision decision;
    std::vector<TickedReagentNeed> tickedNeed;
    bool firstMissing = true;
    uint64_t const crafts = outputCount ? outputCount : 1u;
    for (ReagentRequirement const& r : reagents)
    {
        if (r.needPerCraft == 0 || r.inBags >= r.needPerCraft)
            continue;
        uint32_t const missing = r.needPerCraft - r.inBags;
        bool const isFirstMissing = firstMissing;
        firstMissing = false;
        if (r.ticked)
        {
            tickedNeed.push_back({ r.itemId, missing });
            continue;
        }
        if (isFirstMissing && r.canBank)
            return CraftReagentActionOf(CraftReagentAction::WithdrawBank, r.itemId, missing);
        if (r.canCraftSub || r.canBuyAh || r.canGather)
        {
            if (decision.action != CraftReagentAction::MissingReagents)
                continue;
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
        uint64_t const totalNeed = uint64_t(r.needPerCraft) * crafts;
        uint64_t const totalMissing = totalNeed > r.inBags ? totalNeed - r.inBags : 0;
        uint32_t const count = uint32_t(std::min<uint64_t>(totalMissing, UINT32_MAX));
        decision.blocked.push_back({ r.itemId, count });
        if (decision.reagentItemId == 0)
        {
            decision.reagentItemId = r.itemId;
            decision.missingCount = count;
        }
    }
    decision.tickedNeed = std::move(tickedNeed);
    if (decision.action != CraftReagentAction::MissingReagents)
        return decision;
    if (!decision.blocked.empty())
        return decision;
    if (!decision.tickedNeed.empty())
    {
        decision.action = CraftReagentAction::NeedTicked;
        decision.reagentItemId = decision.tickedNeed.front().itemId;
        decision.missingCount = decision.tickedNeed.front().count;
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
