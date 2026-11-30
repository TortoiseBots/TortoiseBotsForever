#pragma once

// Craft-for-hire and pool-bot trade-chatter decisions.
//
// Core-free (the C++ standard library only), so tools/test_craft_hire_policy.cpp
// compiles it with a bare g++ and proves exactly what the whisper actions and
// the host trade service run. The caller fills the facts from the core: item
// names, recipes, the bot's bags and its guild-order protection live outside.

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace ai
{
namespace crafthire
{

enum class PlanRefusal : std::uint8_t
{
    None = 0,
    NoRecipe,
    NoReagents,
    ToolMissing,
    SkillTooLow,
    FocusMissing,
    UntradeableReagent,
    ProtectedReagent,
    FullBags,
};

struct ReagentNeed
{
    std::uint32_t itemId = 0;
    std::uint32_t count = 0;
    bool tradeable = true;          // the player can put it in a trade window
    bool protectedByOrder = false;  // a live guild order reserved this item
};

struct RecipeFacts
{
    std::uint32_t itemId = 0;
    std::uint32_t spellId = 0;
    std::uint32_t fee = 0;          // copper the player pays on collection
    bool knownRecipe = false;
    bool hasTool = true;
    bool hasSkill = true;
    bool requiresFocus = false;     // a forge, anvil or other station
    bool hasFocus = true;
    std::uint32_t freeBagSlots = 0;
    std::vector<ReagentNeed> reagents;
};

struct CraftPlan
{
    std::uint32_t itemId = 0;
    std::uint32_t spellId = 0;
    std::uint32_t fee = 0;
    std::vector<ReagentNeed> reagents;
};

// All reagents come from the player, so the bot's own bags and guild-order
// stock only grow by the hand-over and shrink by the cast; they never pay for
// the craft. A recipe that needs a reagent the player cannot trade, or one a
// guild order reserved, is refused instead of quietly eating the bot's stock.
inline PlanRefusal DecidePlan(RecipeFacts const& facts, CraftPlan& plan)
{
    plan = CraftPlan{};
    if (!facts.knownRecipe || facts.itemId == 0 || facts.spellId == 0)
        return PlanRefusal::NoRecipe;
    if (facts.reagents.empty())
        return PlanRefusal::NoReagents;
    if (!facts.hasTool)
        return PlanRefusal::ToolMissing;
    if (!facts.hasSkill)
        return PlanRefusal::SkillTooLow;
    if (facts.requiresFocus && !facts.hasFocus)
        return PlanRefusal::FocusMissing;
    for (ReagentNeed const& reagent : facts.reagents)
        if (!reagent.tradeable)
            return PlanRefusal::UntradeableReagent;
    for (ReagentNeed const& reagent : facts.reagents)
        if (reagent.protectedByOrder)
            return PlanRefusal::ProtectedReagent;
    // One free slot per distinct reagent the player hands over, plus the
    // crafted item itself. The player trades whole stacks, so this is the
    // worst case; a bot with fewer free slots refuses before taking anything.
    if (facts.freeBagSlots < facts.reagents.size() + 1)
        return PlanRefusal::FullBags;

    plan.itemId = facts.itemId;
    plan.spellId = facts.spellId;
    plan.fee = facts.fee;
    plan.reagents = facts.reagents;
    return PlanRefusal::None;
}

inline char const* PlanRefusalCode(PlanRefusal refusal)
{
    switch (refusal)
    {
        case PlanRefusal::None:               return "ok";
        case PlanRefusal::NoRecipe:           return "no-recipe";
        case PlanRefusal::NoReagents:         return "no-reagents";
        case PlanRefusal::ToolMissing:        return "tool";
        case PlanRefusal::SkillTooLow:         return "skill";
        case PlanRefusal::FocusMissing:       return "station";
        case PlanRefusal::UntradeableReagent: return "untradeable";
        case PlanRefusal::ProtectedReagent:   return "protected";
        case PlanRefusal::FullBags:           return "bags";
    }
    return "no-recipe";
}

inline char const* PlanRefusalText(PlanRefusal refusal)
{
    switch (refusal)
    {
        case PlanRefusal::None:               return "";
        case PlanRefusal::NoRecipe:           return "I cannot craft this.";
        case PlanRefusal::NoReagents:         return "I cannot craft this.";
        case PlanRefusal::ToolMissing:        return "I cannot craft this: I am missing the tool it needs.";
        case PlanRefusal::SkillTooLow:         return "I cannot craft this yet: my skill is too low for the recipe.";
        case PlanRefusal::FocusMissing:       return "I cannot craft this here: I need the crafting station it uses nearby.";
        case PlanRefusal::UntradeableReagent: return "I cannot craft this: one of its reagents cannot be traded.";
        case PlanRefusal::ProtectedReagent:   return "I cannot craft this: a guild order is holding one of its reagents.";
        case PlanRefusal::FullBags:           return "I cannot craft this: my bags have no room for the reagents and the result.";
    }
    return "I cannot craft this.";
}

struct OfferCheck
{
    bool complete = false;
    std::uint32_t missingItemId = 0;
    std::uint32_t missingCount = 0;
};

// The player's side of the reagent trade. Whole stacks are normal (a trade
// window cannot split one), so only a shortfall refuses; extras belong to the
// player's side of the bargain and are left alone.
inline OfferCheck CheckReagentOffer(std::vector<ReagentNeed> const& required,
    std::vector<std::pair<std::uint32_t, std::uint32_t>> const& offered)
{
    OfferCheck result;
    for (ReagentNeed const& need : required)
    {
        std::uint32_t have = 0;
        for (std::pair<std::uint32_t, std::uint32_t> const& stack : offered)
            if (stack.first == need.itemId)
                have += stack.second;
        if (have < need.count)
        {
            result.complete = false;
            result.missingItemId = need.itemId;
            result.missingCount = need.count - have;
            return result;
        }
    }
    result.complete = true;
    return result;
}

// `craft ?`: the item links of the recipes the bot knows, in discovery order,
// one link per item and capped so the whisper stays readable.
inline std::vector<std::uint32_t> UniqueCraftItems(std::vector<std::uint32_t> const& recipeItems,
    std::size_t cap)
{
    std::vector<std::uint32_t> items;
    for (std::uint32_t itemId : recipeItems)
    {
        if (itemId == 0)
            continue;
        bool seen = false;
        for (std::uint32_t known : items)
            if (known == itemId)
            {
                seen = true;
                break;
            }
        if (seen)
            continue;
        items.push_back(itemId);
        if (items.size() >= cap)
            break;
    }
    return items;
}

// A pool bot answers roughly one ask in five. The caller rolls 0..15 and
// passes whether the item has a use for the bot and what it would pay.
inline bool ShouldOfferBuy(std::uint32_t roll, bool hasUse, std::uint32_t buyPrice)
{
    return hasUse && buyPrice != 0 && roll <= 2;
}

} // namespace crafthire
} // namespace ai
