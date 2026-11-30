#include "playerbot/playerbot.h"
#include "GossipHelloAction.h"

#include "Creature.h"
#include "CreatureAI.h"

using namespace ai;

namespace
{
    bool GossipMenuIdHasItems(uint32 menuId)
    {
        auto const bounds = sObjectMgr->GetGossipMenuItemsMapBounds(menuId);
        return bounds.begin() != bounds.end();
    }

    // The template keeps a list of menu ids on this core; the client-facing one is resolved per player, so every
    // listed id is asked (the same check RpgGossipTalkTrigger makes before it offers the row).
    bool CreatureHasGossipMenu(Creature* creature)
    {
        if (!creature)
            return false;

        if (uint32 const menuId = creature->GetGossipMenuId())
            return GossipMenuIdHasItems(menuId);

        CreatureTemplate const* info = creature->GetCreatureTemplate();
        if (!info)
            return false;

        for (uint32 const menuId : info->GossipMenuIds)
            if (GossipMenuIdHasItems(menuId))
                return true;

        return false;
    }
}

// The rpg gossip step. The bot has no client, so the action runs the creature's own gossip hook and prepares the menu
// behind it, the way the core's hello handler does after its interact check; nothing is selected from the menu, so the
// step can never accept a quest or start a service the bot did not walk there for. Quests, taxis and vendor lines are
// their own rpg actions.
bool GossipHelloAction::Execute(Event& event)
{
    ObjectGuid guid;
    Player* requester = event.GetOwner() ? event.GetOwner() : GetMaster();

    WorldPacket& packet = event.GetPacket();
    if (!packet.empty())
    {
        packet.rpos(0);
        packet >> guid;
    }
    else if (requester)
        guid = requester->GetTarget();

    if (!guid || !bot || !bot->IsInWorld() || !bot->IsAlive())
        return false;

    Creature* creature = bot->GetNPCIfCanInteractWith(guid, UNIT_NPC_FLAG_NONE, UNIT_NPC_FLAG_2_NONE);
    if (!creature || !CreatureHasGossipMenu(creature))
        return false;

    bot->PlayerTalkClass->ClearMenus();

    CreatureAI* creatureAi = creature->AI();
    if (!creatureAi || !creatureAi->OnGossipHello(bot))
        bot->PrepareGossipMenu(creature, bot->GetGossipMenuForSource(creature));

    bot->TalkedToCreature(creature->GetEntry(), creature->GetGUID());
    return true;
}
