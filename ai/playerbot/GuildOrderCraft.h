#pragma once

#include "playerbot/playerbot.h"
#include "host/TbSpellHelpers.h"
#include "runtime/policy/provision/CraftOrderPolicy.h"

class Player;

namespace ai
{

// Shared craft-order spell helpers: one spell scan and one cast count for
// the values and the actions, so shortfalls never disagree on the yield.
inline uint32 FindCraftSpellFor(Player* bot, uint32 itemId)
{
    for (auto& [spellId, spellState] : bot->GetSpellMap())
    {
        if (spellState.state == PLAYERSPELL_REMOVED || spellState.disabled)
            continue;

        SpellInfo const* pSpellInfo = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
        if (!pSpellInfo || pSpellInfo->IsPassive())
            continue;

        for (SpellEffectInfo const& eff : pSpellInfo->GetEffects())
        {
            if (eff.Effect == SPELL_EFFECT_CREATE_ITEM && eff.ItemType == itemId)
                return spellId;
        }
    }

    return 0;
}

inline uint32 FindCraftEffectFor(uint32 spellId, uint32 itemId)
{
    SpellInfo const* pSpellInfo = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
    if (!pSpellInfo)
        return 0;

    for (size_t i = 0; i < pSpellInfo->GetEffects().size(); ++i)
    {
        SpellEffectInfo const& eff = pSpellInfo->GetEffects()[i];
        if (eff.Effect == SPELL_EFFECT_CREATE_ITEM && eff.ItemType == itemId)
            return uint32(i);
    }

    return 0;
}

// Casts needed for `remaining` more items at the spell's guaranteed yield.
inline uint32 CraftCastsForRemaining(uint32 spellId, uint32 itemId, uint32 remaining)
{
    SpellInfo const* pSpellInfo = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
    if (!pSpellInfo)
        return remaining;

    uint32 effect = FindCraftEffectFor(spellId, itemId);
    uint32 yield = TortoiseBots::CraftOrderPolicy::MinYieldPerCast(
        TbSpellHelpers::EffectBasePoints(pSpellInfo, effect), 1,
        TbSpellHelpers::EffectDieSides(pSpellInfo, effect));
    return TortoiseBots::CraftOrderPolicy::CastsForRemaining(remaining, yield);
}

// Casts affordable with what the bags hold: the minimum over reagents.
template <typename HasItem>
inline uint32 CraftAffordableCasts(SpellInfo const* pSpellInfo, uint32 casts, HasItem hasItem)
{
    if (!pSpellInfo)
        return 0;
    uint32 affordable = casts;
    for (uint8 i = 0; i < MAX_SPELL_REAGENTS; ++i)
    {
        if (pSpellInfo->ReagentCount[i] <= 0 || pSpellInfo->Reagent[i] <= 0)
            continue;
        affordable = std::min(affordable, TortoiseBots::CraftOrderPolicy::CastsAffordable(
            hasItem(pSpellInfo->Reagent[i]), uint32(pSpellInfo->ReagentCount[i])));
    }
    return affordable;
}
// Reagents of an enchant spell for the order keep set: an enchant order's
// record holds the spell id, so the protected walk below reaches the
// materials through this instead of a create-item recipe. Empty for anything
// that is not an enchant spell.
inline std::vector<uint32> EnchantReagentsFor(uint32 spellId)
{
    std::vector<uint32> reagents;
    SpellInfo const* pSpellInfo = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
    if (!pSpellInfo || pSpellInfo->GetEffects().empty() || pSpellInfo->GetEffects()[0].Effect != SPELL_EFFECT_ENCHANT_ITEM)
        return reagents;
    for (uint8 i = 0; i < MAX_SPELL_REAGENTS; ++i)
    {
        if (pSpellInfo->ReagentCount[i] <= 0 || pSpellInfo->Reagent[i] <= 0)
            continue;
        reagents.push_back(uint32(pSpellInfo->Reagent[i]));
    }
    return reagents;
}

// Direct reagents of an item through recipes the bot knows, for the order
// keep set: one spell-map scan per item. An enchant spell id resolves to its
// own reagents when the bot knows it, so the protected walk covers enchant
// materials through the same callback. Callers cache per order (the set
// below), never per item tick.
inline std::vector<uint32> KnownReagentsFor(Player* bot, uint32 itemId)
{
    std::vector<uint32> reagents;
    if (!bot || !itemId)
        return reagents;
    for (auto& [spellId, spellState] : bot->GetSpellMap())
    {
        if (spellState.state == PLAYERSPELL_REMOVED || spellState.disabled)
            continue;
        SpellInfo const* pSpellInfo = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
        if (!pSpellInfo || pSpellInfo->IsPassive())
            continue;
        bool makesItem = false;
        for (SpellEffectInfo const& eff : pSpellInfo->GetEffects())
            if (eff.Effect == SPELL_EFFECT_CREATE_ITEM && eff.ItemType == itemId)
                makesItem = true;
        if (!makesItem)
            continue;
        for (uint8 i = 0; i < MAX_SPELL_REAGENTS; ++i)
        {
            if (pSpellInfo->ReagentCount[i] <= 0 || pSpellInfo->Reagent[i] <= 0)
                continue;
            reagents.push_back(uint32(pSpellInfo->Reagent[i]));
        }
        return reagents;
    }
    // No create-item recipe makes this: it may be an enchant spell the bot
    // knows, whose reagents the order reserves the same way.
    if (bot->HasSpell(itemId))
        return EnchantReagentsFor(itemId);
    return reagents;
}

// First missing farmable reagent for a craft order: short of the casts
// needed, not sold unlimited by a vendor, and the planner can source it.
// Callbacks are injected so values, actions and order mode share the pick
// without duplicating the loop or dragging AI headers in here.
template <typename HasItem, typename StackSpace, typename VendorUnlimited, typename Sourcable>
inline uint32 FirstFarmableReagentFor(SpellInfo const* pSpellInfo, uint32 casts, uint32 affordable,
    HasItem hasItem, StackSpace stackSpace, VendorUnlimited vendorUnlimited, Sourcable sourcable)
{
    if (!pSpellInfo)
        return 0;
    for (uint8 i = 0; i < MAX_SPELL_REAGENTS; ++i)
    {
        if (pSpellInfo->ReagentCount[i] <= 0 || pSpellInfo->Reagent[i] <= 0)
            continue;

        uint32 reagentId = uint32(pSpellInfo->Reagent[i]);
        if (vendorUnlimited(reagentId))
            continue;

        uint32 have = hasItem(reagentId);
        if (!TortoiseBots::CraftOrderPolicy::ReagentShortfall(uint32(pSpellInfo->ReagentCount[i]), casts, have))
            continue;

        if (affordable >= 1 && stackSpace(reagentId) == 0)
            return 0;

        if (!sourcable(reagentId))
            continue;

        return reagentId;
    }
    return 0;
}

} // namespace ai
