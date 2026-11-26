// ForeverCore side of the both-core helpers and names of slice 2, package I2 (loot, add loot and use item actions).
// The loot window, money, bag floor and slot facts are the host's (host/TbLootHelpers.h); the names below forward to
// them for the call sites that still use them.
#pragma once

#include "host/TbGuidKey.h"
#include "host/TbLootHelpers.h"
#include "host/TbQuestHelpers.h"

// Declared here, defined in TbCompat_S9.h (included after this file): LootOpenCompat tells the window memo that it raised
// the event itself.
inline void NoteLootWindowAnnouncedCompat(Player const* bot, ObjectGuid const& owner);

template <class AiType>
inline bool LootOpenCompat(AiType* ai, Player* bot, ObjectGuid const& guid)
{
    return tbhost::loot::OpenWindow(ai, bot, guid);
}

inline void LootReleaseCompat(Player* bot, ObjectGuid const& guid)
{
    tbhost::loot::ReleaseWindow(bot, guid);
}

inline void LootReleaseAllCompat(Player* bot, ObjectGuid const& guid)
{
    tbhost::loot::ReleaseAllWindows(bot, guid);
}

inline bool LootMoneyCompat(Player* bot)
{
    return tbhost::loot::TakeMoney(bot);
}

inline bool LootWindowReadCompat(Player* bot, WorldPacket& p, ObjectGuid& guid, uint8& loot_type, uint32& gold, uint8& items, uint8& lootError)
{
    return tbhost::loot::ReadWindow(bot, p, guid, loot_type, gold, items, lootError);
}

inline Loot* LootOfWindowCompat(Player* bot, ObjectGuid const& guid)
{
    return tbhost::loot::WindowOf(bot, guid);
}

inline void SetLootGuidCompat(Player* /*bot*/, ObjectGuid const& /*guid*/) {}

inline bool LootGatherUnportedCompat(WorldObject* object)
{
    return tbhost::loot::GatherUnported(object);
}

inline uint32 GetRequiredLootSkillCompat(CreatureTemplate const* tpl)
{
    return tbhost::loot::RequiredLootSkill(tpl);
}

inline bool LootSlotFactsCompat(Player* bot, Loot* loot, uint8 itemindex, bool& allowedForPlayer, bool& isQuest, bool& isFfa,
    bool& isBlocked, bool& sharedAllowed)
{
    return tbhost::loot::SlotFacts(bot, loot, itemindex, allowedForPlayer, isQuest, isFfa, isBlocked, sharedAllowed);
}

inline void LootAutostoreCompat(Player* bot, Loot* loot, uint8 itemindex)
{
    tbhost::loot::Autostore(bot, loot, itemindex);
}

// ForeverCore takes items (false = the checks of IsLootAllowed run).
inline bool ItemLootingUnportedCompat() { return false; }

// The quest's required item at an index among its item objectives.
inline bool QuestRequiredItemCompat(Quest const* quest, int index, uint32& itemId, uint32& count)
{
    return tbhost::quest::RequiredItem(quest, index, itemId, count);
}

// How far from a corpse the core lets a player open it (AELootCreatureCheck::LootDistance, 30 yards).
inline float LootDistanceCompat(Player* /*bot*/, Creature* /*creature*/) { return 30.0f; }

inline uint64 GroupIdKeyCompat(Group* group) { return tbhost::GuidKey(group->GetGUID()); }

// The bot-only extra roll of green and blue drops is not ported: no extra rate, the roll never succeeds.
template <class LootStoreType>
inline float DropRateOfQualityCompat(LootStoreType& /*creatureLootStore*/, uint32 /*quality*/) { return 1.0f; }
inline bool RollChanceCompat(float /*chance*/) { return false; }

// Whether a corpse still has loot this bot may take: the core's own right.
inline bool CorpseHasBodyLootForCompat(Player* bot, Creature* creature) { return CorpseAllowedToLootCompat(bot, creature); }

// The personal items (quest, free-for-all) the viewer may see while another member holds the turn.
template <class LootType, class ViewerType, class Body>
inline bool PersonalItemVisibleCompat(LootType const& loot, ViewerType* viewer, Body&&) { return loot.hasItemFor(viewer); }

// The count of a stack the bot has just used from: instant-use items are consumed synchronously, so the player's own count
// is asked by id (every stack of it; the message only says "some left").
inline uint32 ItemCountAfterUseCompat(Player* bot, Item* /*itemUsed*/, uint32 itemId) { return bot->GetItemCount(itemId); }

// CMSG_OPEN_ITEM (open a bag item that holds loot): not ported. Failure value: false (not opened).
inline bool OpenItemCompat(Player* /*bot*/, Item* /*item*/) { return false; }

// A key or a lockpick opened through a hand-built Spell: not ported. Failure value: false.
template <class SpellType>
inline bool BotUseItemOpenLockCheckCompat(SpellType* /*self*/) { return false; }

// The plain use of a game object: not ported. Failure value: false (not used).
inline bool QueueGameObjectUseCompat(Player* /*bot*/, GameObject* /*go*/) { return false; }

inline void RemoveStealthAurasCompat(Player* bot)
{
    if (bot)
        bot->RemoveAurasByType(SPELL_AURA_MOD_STEALTH);
}
inline bool GameObjectUseUnportedCompat() { return true; }
