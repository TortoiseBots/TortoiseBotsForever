#include "playerbot/playerbot.h"
#include "GossipHelloAction.h"
#include "GossipDef.h"
#include "NPCPackets.h"
#include "Creature.h"
#include "CreatureAI.h"
#include "host/TbRpgHelpers.h"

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
} // namespace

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
    if (!creature)
    {
        if (event.GetOwner())
            ai->TellPlayer(requester, "I cannot talk to that", PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
        return false;
    }

    if (!event.GetOwner())
    {
        // The rpg step: the bot has no client, so run the creature's own gossip hook and prepare the menu behind it,
        // the way the core's hello handler does after its interact check; nothing is selected.
        if (!CreatureHasGossipMenu(creature))
            return false;
        bot->PlayerTalkClass->ClearMenus();
        CreatureAI* creatureAi = creature->AI();
        if (!creatureAi || !creatureAi->OnGossipHello(bot))
            bot->PrepareGossipMenu(creature, bot->GetGossipMenuForSource(creature));
        bot->TalkedToCreature(creature->GetEntry(), creature->GetGUID());
        return true;
    }

    std::string text = event.GetParam();

    if (text.empty())
    {
        tbhost::rpg::GossipHello(bot, guid);

        std::ostringstream out; out << "--- " << creature->GetName() << " ---";
        ai->TellPlayerNoFacing(requester, out.str());

        TellGossipMenus(requester);
    }
    else if (!bot->PlayerTalkClass)
    {
        ai->TellPlayerNoFacing(requester, "I need to talk first");
        return false;
    }
    else
    {
        int menuToSelect = atoi(text.c_str());
        if (menuToSelect > 0) menuToSelect--;
        if (!ProcessGossip(requester, guid, menuToSelect))
            return false;
    }

    bot->TalkedToCreature(creature->GetEntry(), creature->GetGUID());
    return true;
}

void GossipHelloAction::TellGossipMenus(Player* requester)
{
    if (!bot->PlayerTalkClass)
        return;

    GossipMenu& menu = bot->PlayerTalkClass->GetGossipMenu();

    GossipMenuItemContainer const& items = menu.GetMenuItems();
    for (unsigned int i = 0; i < items.size(); i++)
    {
        std::ostringstream out; out << "[" << (i+1) << "] " << items[i].OptionText;
        ai->TellPlayerNoFacing(requester, out.str());
    }
}

bool GossipHelloAction::ProcessGossip(Player* requester, ObjectGuid creatureGuid, int menuToSelect)
{
    GossipMenu& menu = bot->PlayerTalkClass->GetGossipMenu();

    GossipMenuItemContainer const& items = menu.GetMenuItems();

    if (menuToSelect < 0 || (unsigned int)menuToSelect >= items.size())
    {
        ai->TellError(requester, "Unknown gossip option");
        return false;
    }

    GossipMenuItem const& item = items[menuToSelect];
    WorldPackets::NPC::GossipSelectOption packet{ WorldPacket(CMSG_GOSSIP_SELECT_OPTION) };
    packet.GossipUnit = creatureGuid;
    packet.GossipOptionID = item.GossipOptionID;
    packet.GossipID = int32(menu.GetMenuId());
    bot->GetSession()->HandleGossipSelectOptionOpcode(packet);

    TellGossipMenus(requester);
    return true;
}
