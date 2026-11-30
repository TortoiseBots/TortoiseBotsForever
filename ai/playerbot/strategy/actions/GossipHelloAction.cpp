#include "playerbot/playerbot.h"
#include "GossipHelloAction.h"
#include "GossipDef.h"
#include "NPCPackets.h"
#include "host/TbRpgHelpers.h"

using namespace ai;

bool GossipHelloAction::Execute(Event& event)
{
    Player* requester = event.GetOwner() ? event.GetOwner() : GetMaster();
    ObjectGuid guid = requester ? requester->GetTarget() : ObjectGuid();
    if (!guid)
    {
        ai->TellPlayer(requester, "Select the npc you want me to talk to", PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
        return false;
    }

    Creature* creature = bot->GetNPCIfCanInteractWith(guid, UNIT_NPC_FLAG_NONE, UNIT_NPC_FLAG_2_NONE);
    if (!creature)
    {
        ai->TellPlayer(requester, "I cannot talk to that", PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
        return false;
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
