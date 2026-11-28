// The per-player view of a loot the engine's loot values take (strategy/values/LootValues.{h,cpp}).
//
// A corpse's loot is a Loot object. In the open world every tapper has a personal one (Creature::m_personalLoot); a
// grouped kill in a dungeon is one shared Loot. Creature::GetLootForPlayer returns the one a player may see, nullptr
// when this player has none. Player::isAllowedToLoot is the core's own entitlement test, the one CMSG_LOOT applies.
//
// Everything here is a READ: it takes no map lock, writes nothing, and runs on the world thread (the loot handlers are
// PROCESS_THREADUNSAFE).
#pragma once

#include "Creature.h"
#include "Define.h"
#include "GameObject.h"
#include "Loot.h"
#include "Map.h"
#include "ObjectGuid.h"
#include "Player.h"

#include <algorithm>
#include <sstream>
#include <string>
#include <vector>

namespace TortoiseBots
{
namespace loot
{
// The status bits a Loot's per-player view is summarised as (a uint32 bit set, as the legacy value returned it).
enum Status : uint32
{
    StatusContainsGold      = 0x02,
    StatusNotFullyLooted    = 0x04,
    StatusContainsFreeForAll = 0x08,
};

// ---------------------------------------------------------------------------------------------------------------
// Guid as a qualifier. A value is asked by a string ("should loot object <qualifier>"). The guid is 128 bits, so the
// text is the lossless "high/low" form the GuidPosition string already uses. Every caller that builds a qualifier
// must use GuidQualifier, and the reader GuidFromQualifier. A malformed text reads as the empty guid.
// ---------------------------------------------------------------------------------------------------------------
inline std::string GuidQualifier(ObjectGuid const& guid)
{
    std::ostringstream out;
    out << guid.GetRawValue(1) << '/' << guid.GetRawValue(0);
    return out.str();
}

inline ObjectGuid GuidFromQualifier(std::string const& text)
{
    std::istringstream in(text);
    uint64 high = 0, low = 0;
    char slash = 0;
    in >> high >> slash >> low;
    ObjectGuid guid;
    if (in && slash == '/')
        guid.SetRawValue(high, low);
    return guid;
}

// ---------------------------------------------------------------------------------------------------------------
// What a Loot holds, for this player
// ---------------------------------------------------------------------------------------------------------------
// The loot an object carries for this bot (nullptr when it has none: a chest not opened yet, a corpse this player has
// no loot for).
inline Loot* LootOfObject(WorldObject* object, Player* bot)
{
    if (object->IsCreature() || object->IsGameObject())
        return object->GetLootForPlayer(bot);
    return nullptr;
}

// What "no loot object" means for the caller: nothing to take. A creature has no loot for this bot, and a game object
// generates no loot before its first use.
inline bool AbsentLootMeansNothingToTake(WorldObject* /*object*/)
{
    return true;
}

// The loot a guid names, for a player. An empty guid means the loot window the player has open. A creature's or a game
// object's loot for this player; an item or the corpse of a player is not read (nullptr). Needs the player in the world.
inline Loot* LootOfGuid(Player* player, ObjectGuid guid)
{
    if (!player || !player->IsInWorld())
        return nullptr;
    if (guid.IsEmpty())
        guid = player->GetLootGUID();
    if (guid.IsEmpty())
        return nullptr;
    if (guid.IsCreatureOrVehicle())
    {
        Creature* creature = player->GetMap()->GetCreature(guid);
        return creature ? creature->GetLootForPlayer(player) : nullptr;
    }
    if (guid.IsGameObject())
    {
        GameObject* object = player->GetMap()->GetGameObject(guid);
        return object ? object->GetLootForPlayer(player) : nullptr;
    }
    return nullptr;
}

// The items of a loot this player could take now: the items the core's loot window shows this player as takeable
// (LootItem::GetUiTypeForPlayer: ALLOW_LOOT or OWNER). It already folds in looted flags, the allowed-looter list, the
// personal quest / free-for-all copies, the round-robin turn of an item under the threshold and a roll winner's right.
// An item under a roll, locked or for the master looter is not takeable.
inline std::vector<LootItem*> LootContentFor(Loot const* loot, Player* player)
{
    std::vector<LootItem*> content;
    if (!loot || !player)
        return content;
    for (LootItem const& item : loot->items)
    {
        if (item.type != LootItemType::Item)
            continue;
        Optional<LootSlotType> const uiType = item.GetUiTypeForPlayer(player, *loot);
        if (uiType && (*uiType == LOOT_SLOT_TYPE_ALLOW_LOOT || *uiType == LOOT_SLOT_TYPE_OWNER))
            content.push_back(const_cast<LootItem*>(&item));
    }
    return content;
}

// The status bits of a loot for a player: gold, an item the bot could take now, a free-for-all copy. An active roll is
// unfinished loot for everyone. `content` is the player's LootContentFor.
template <class ContentFn>
inline uint32 LootStatusFor(Loot const* loot, Player const* player, ContentFn&& content)
{
    if (!loot || !player)
        return 0;
    uint32 status = 0;
    if (loot->gold != 0)
        status |= StatusContainsGold;
    for (LootItem* item : content(const_cast<Player*>(player)))
    {
        status |= StatusNotFullyLooted;
        if (item->freeforall)
            status |= StatusContainsFreeForAll;
    }
    for (LootItem const& item : loot->items)
    {
        if (item.type != LootItemType::Item)
            continue;
        Optional<LootSlotType> const uiType = item.GetUiTypeForPlayer(player, *loot);
        if (uiType && *uiType == LOOT_SLOT_TYPE_ROLL_ONGOING)
            status |= StatusNotFullyLooted;
    }
    return status;
}
}
}
