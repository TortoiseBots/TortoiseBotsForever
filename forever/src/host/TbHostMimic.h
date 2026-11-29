// The master's item use reaches a bot that copies consumables (the "mimic consumables" strategy). A bot session never
// receives the master's use-item packet, and the item-use hook may run on a map thread, so the hook only records the
// entry; the bot's trigger poll (WorldPacketTrigger::Check -> PollPacketEventCompat) resolves the bot's master and
// raises the event on the world thread.
//
// Every bot of the master gets the use independently: the record carries a serial and each bot remembers the last one
// it took, so a shared master does not make one bot consume the use meant for all of them.
#pragma once

#include <cstdint>

#include "ObjectGuid.h"
#include "Player.h"
#include "WorldPacket.h"

class Item;

namespace tbhost
{
namespace mimic
{
// Any thread: the master used this item. Only the guid and the entry are read, no engine state.
void NoteMasterItemUse(Player* master, Item* item);

// World thread: the bot's master (empty when it has none), read through the bot manager.
ObjectGuid MasterOf(ObjectGuid bot);

// World thread: the item entry this bot has not taken yet, false when there is none. Records the take.
bool TakeMasterUse(ObjectGuid bot, uint32& itemEntry);

// The engine's "master use item" trigger poll: raises it with the queued entry, if any.
template <class TriggerType>
inline void Poll(Player* bot, TriggerType& trigger)
{
    if (!bot || !bot->IsInWorld())
        return;

    uint32 itemEntry = 0;
    if (!TakeMasterUse(bot->GetGUID(), itemEntry))
        return;

    WorldPacket event;
    event << itemEntry;
    trigger.ExternalEvent(event, nullptr);
}

void RegisterScripts();
}
}
