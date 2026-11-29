// An owned item's on-use spell through the core's own item cast (Player::CastItemUseSpell): self, unit and item targets.
// A game-object target stays unported (the action answers "not cast"). A cast with no owned Item* exists only for an
// on-item use (a mimic stone or oil onto a weapon), which builds the core's Spell with the weapon as its target.
//
// Threading: world thread only (the engine tick); the core's cast is the call a client's use-item packet ends in.
#pragma once

#include "Item.h"
#include "Player.h"
#include "Spell.h"
#include "SpellMgr.h"
#include "SpellHistory.h"

#include "host/ItemUseCastPolicy.h"
#include "TbBotSession.h"

namespace tbhost
{
namespace itemcast
{

struct ItemSpellUse
{
    bool skipped = false;
    bool cast = false;
    uint32 castDuration = 0;
    Unit* unit = nullptr;
    Item* item = nullptr;
    GameObject* gameObject = nullptr;
};

// One on-use spell of an item (the loop of UseAction::UseItemInternal): a second on-use spell is not cast (the first one
// spent the item) and the loop goes on to its end. The core's own validity test of the use effect is made first so that a
// refused item is not an error line per tick; the in-tick refusal slot is cleared before the cast and only a refusal OF
// THIS spell is taken as the item's answer.
template <class AiType>
inline ItemSpellUse CastItemSpell(AiType* ai, Player* bot, uint32 spellId, uint32 itemId, uint8 successCasts,
    Item* itemUsed, Unit* unit, GameObject* gameObject, Item* item, bool foodOrDrink)
{
    ItemSpellUse out;

    if (!itemUsed)
        return out;
    if (gameObject)
        return out;

    if (successCasts > 0)
    {
        out.skipped = true;
        return out;
    }

    ItemTemplate const* tpl = itemUsed->GetTemplate();
    bool onUseEffect = false;
    if (!tpl->HasFlag(ITEM_FLAG_LEGACY))
        for (ItemEffectEntry const* effect : itemUsed->GetEffects())
            if (effect->SpellID == int32(spellId) && effect->TriggerType == ITEM_SPELLTRIGGER_ON_USE)
                onUseEffect = true;
    if (!onUseEffect)
        return out;

    auto* session = dynamic_cast<TortoiseBots::BotSession*>(bot->GetSession());
    if (!session)
        return out;

    SpellInfo const* coreSpell = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
    int32 const castTimeMs = coreSpell ? coreSpell->CalcCastTime() : 0;
    bool const channeled = coreSpell && coreSpell->IsChanneled();
    if (TortoiseBots::ShouldStopMovingForItemCast(foodOrDrink, castTimeMs, channeled))
        ai->StopMoving();

    TortoiseBots::CastResult stale;
    session->TakeInTickRefusal(stale);                  // forget a refusal of an earlier call in this tick

    uint32 const countBefore = bot->GetItemCount(itemId);
    SpellCastTargets targets;
    switch (TortoiseBots::DecideItemCastTargetKind(item != nullptr, unit != nullptr))
    {
        case TortoiseBots::ItemCastTargetKind::Item:
            targets.SetItemTarget(item);
            out.item = item;
            break;
        case TortoiseBots::ItemCastTargetKind::Unit:
            targets.SetUnitTarget(unit);
            out.unit = unit;
            break;
        case TortoiseBots::ItemCastTargetKind::Self:
            break;
    }

    bot->CastItemUseSpell(itemUsed, spellId, targets, ObjectGuid::Empty, { 0, 0, 0 });
    // itemUsed may be gone now (the last of a stack is consumed by the cast): not touched again.

    // Only a refusal OF THIS spell is the item's: the in-tick slot may hold the failure of an earlier, interrupted cast,
    // which is not this item's answer and is left out (the checks below read what the cast really did).
    TortoiseBots::CastResult refusal;
    if (session->TakeInTickRefusal(refusal) && refusal.spellId == spellId)
    {
        ai->NoteCastCheckFail(SpellCastResult(refusal.reason));
        return out;
    }

    bool const started = bot->GetItemCount(itemId) < countBefore || bot->GetCurrentSpell(CURRENT_GENERIC_SPELL) ||
        bot->GetCurrentSpell(CURRENT_CHANNELED_SPELL) || bot->HasAura(spellId) ||
        (bot->GetSpellHistory() && bot->GetSpellHistory()->HasCooldown(spellId));
    if (!started)
        return out;

    out.cast = true;
    out.castDuration = TortoiseBots::ItemCastDurationMs(foodOrDrink, castTimeMs, channeled, coreSpell ? coreSpell->GetDuration() : 0);
    return out;
}

// The item's first on-use spell cast onto a unit target (e.g. a soulstone).
inline bool CastItemOnTarget(Player* bot, Unit* target, Item* item)
{
    if (!item)
        return false;
    if (!bot || !target)
        return false;

    ItemTemplate const* tpl = item->GetTemplate();
    uint32 spellId = 0;
    if (!tpl->HasFlag(ITEM_FLAG_LEGACY))
        for (ItemEffectEntry const* effect : item->GetEffects())
            if (effect->SpellID > 0 && effect->TriggerType == ITEM_SPELLTRIGGER_ON_USE)
            {
                spellId = uint32(effect->SpellID);
                break;
            }
    if (!spellId)
        return false;

    SpellInfo const* coreSpell = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
    if (coreSpell && (coreSpell->CalcCastTime() > 0 || coreSpell->IsChanneled()))
        bot->StopMoving();

    auto* session = dynamic_cast<TortoiseBots::BotSession*>(bot->GetSession());
    if (session)
    {
        TortoiseBots::CastResult stale;
        session->TakeInTickRefusal(stale);
    }

    uint32 const itemId = item->GetEntry();
    uint32 const countBefore = bot->GetItemCount(itemId);
    SpellCastTargets targets;
    targets.SetUnitTarget(target);
    bot->CastItemUseSpell(item, spellId, targets, ObjectGuid::Empty, { 0, 0, 0 });

    if (session)
    {
        TortoiseBots::CastResult refusal;
        if (session->TakeInTickRefusal(refusal) && refusal.spellId == spellId)
            return false;
    }

    return bot->GetItemCount(itemId) < countBefore || bot->GetCurrentSpell(CURRENT_GENERIC_SPELL) ||
        bot->GetCurrentSpell(CURRENT_CHANNELED_SPELL) || target->HasAura(spellId) ||
        (bot->GetSpellHistory() && bot->GetSpellHistory()->HasCooldown(spellId));
}

// An item's on-use spell cast onto a weapon the bot owns, with no cast item: the stone or oil
// exists only in the bot's head, so nothing is consumed. The weapon is the spell's target, not
// its cast item (the core accepts item-target spells without m_CastItem).
inline bool CastUnownedItemOnItem(Player* bot, uint32 spellId, Item* itemTarget)
{
    if (!bot || !itemTarget || !spellId)
        return false;

    SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
    if (!spellInfo)
        return false;

    SpellCastTargets targets;
    targets.SetItemTarget(itemTarget);

    Spell* spell = new Spell(bot, spellInfo, TRIGGERED_NONE);
    return spell->prepare(targets) == SPELL_CAST_OK;
}

}
}
