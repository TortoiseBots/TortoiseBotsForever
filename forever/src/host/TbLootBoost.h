// The bot-only green/blue drop boost of a masterless pool bot's own kill, on ForeverCore's loot.
//
// The core rolls the creature's loot at death and applies the server's Rate.Drop.Item.* then; the XP hook fires
// right after, before the corpse can be opened. The extra roll is another roll of the same creature table in a
// scratch Loot (the template's entries are private, and this keeps the core's own chance, condition and reference
// handling), and only its uncommon/rare items are copied into the bot's personal loot. Expected extra drops are
// therefore (rate - 1) times the server's ordinary chance - the same numbers an administrator sees on the keys.
#pragma once

#include <vector>

#include "Creature.h"
#include "ItemTemplate.h"
#include "Loot.h"
#include "LootMgr.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "Random.h"

#include "host/TbLootBoostPure.h"

namespace tbhost
{
namespace loot
{
inline void ApplyBotLootBonus(Player* bot, Creature* creature, TortoiseBots::BotIdentityFlags const& identity,
    lootboost::Settings const& settings)
{
    if (!bot || !creature)
        return;

    auto const personal = creature->m_personalLoot.find(bot->GetGUID());
    ::Loot* loot = personal != creature->m_personalLoot.end() ? personal->second.get() : nullptr;
    if (!loot)
        return;

    // A group-rolled corpse is kept in the group looter's personal slot on ForeverCore; the round-robin owner marks
    // it. Only a corpse the core rolled for this bot alone (roundRobinPlayer empty) may gain the extra items.
    bool const groupRoll = !loot->roundRobinPlayer.IsEmpty();
    if (!lootboost::Eligible(identity, true, groupRoll, creature->IsAlive(), creature->GetLootId(), settings))
        return;

    if (loot->loot_type != LOOT_CORPSE || loot->GetOwnerGUID() != creature->GetGUID())
        return;

    uint32 const lootId = creature->GetLootId();
    ItemContext const context = loot->GetItemContext();

    std::vector<::LootItem> extras;
    auto rollOnce = [&](uint32 wantedQuality, float keep)
    {
        ::Loot scratch(creature->GetMap(), creature->GetGUID(), LOOT_CORPSE, nullptr);
        if (!scratch.FillLoot(lootId, LootTemplates_Creature, bot, true, true, creature->GetLootMode(), context))
            return;

        for (::LootItem const& item : scratch.items)
        {
            if (item.type != LootItemType::Item)
                continue;

            ItemTemplate const* proto = sObjectMgr->GetItemTemplate(item.itemid);
            if (!proto || proto->GetQuality() != wantedQuality)
                continue;
            if (!item.AllowedForPlayer(bot, &scratch))
                continue;
            if (keep < 1.0f && !roll_chance(keep * 100.0f))
                continue;

            extras.push_back(item);
        }
    };

    auto rollQuality = [&](uint32 quality, float rate)
    {
        lootboost::ExtraRolls const rolls = lootboost::RollsFor(rate);
        for (uint32 i = 0; i < rolls.whole; ++i)
            rollOnce(quality, 1.0f);
        if (rolls.fraction > 0.0f)
            rollOnce(quality, rolls.fraction);
    };
    rollQuality(lootboost::kUncommonQuality, settings.uncommonRate);
    rollQuality(lootboost::kRareQuality, settings.rareRate);

    for (::LootItem const& src : extras)
    {
        if (loot->items.size() >= MAX_NR_LOOT_ITEMS)
            break;

        ItemTemplate const* proto = sObjectMgr->GetItemTemplate(src.itemid);
        if (!proto)
            continue;

        // Items the bot could still take count against a unique limit: its bags and bank, and the corpse's own
        // unlooted copies (the copies added here are already part of the loot).
        uint32 held = bot->GetItemCount(src.itemid, true);
        for (::LootItem const& existing : loot->items)
            if (existing.itemid == src.itemid && !existing.is_looted && existing.HasAllowedLooter(bot->GetGUID()))
                ++held;
        if (!lootboost::ItemEligible(proto->GetQuality(), proto->GetClass() == ITEM_CLASS_QUEST,
                proto->GetStartQuest() != 0, src.needs_quest, proto->GetMaxCount(), held))
            continue;
        if (!src.AllowedForPlayer(bot, loot))
            continue;

        ::LootItem copy(src);
        copy.LootListId = uint32(loot->items.size());
        copy.is_looted = false;
        copy.is_blocked = false;
        copy.is_counted = true;
        // The corpse is this bot's personal loot, so a multi-drop item is an ordinary slot here; a free-for-all
        // slot would need the loot's per-player free-for-all list, which the core owns.
        copy.freeforall = false;
        copy.allowedGUIDs.clear();
        copy.AddAllowedLooter(bot);

        loot->items.push_back(copy);
        ++loot->unlootedCount;
    }
}
}
}
