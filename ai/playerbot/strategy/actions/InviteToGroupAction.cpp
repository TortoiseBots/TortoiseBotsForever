#include "playerbot/playerbot.h"
#include "InviteToGroupAction.h"
#include "Group.h"
#include "ObjectAccessor.h"
#include "PartyPackets.h"

using namespace ai;

bool InviteToGroupAction::Execute(Event& event)
{
    Player* requester = event.GetOwner() ? event.GetOwner() : GetMaster();
    std::string param = event.GetParam();

    Player* target = param.empty() ? requester : ObjectAccessor::FindPlayerByName(param);
    if (!target || target == bot)
    {
        ai->TellPlayer(requester, "Whom should I invite?", PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
        return false;
    }

    Group* group = bot->GetGroup();
    if (group && !group->IsLeader(bot->GetGUID()) && !group->IsAssistant(bot->GetGUID()))
    {
        ai->TellPlayer(requester, "I am not the leader of my group", PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
        return false;
    }

    if (target->GetGroup())
    {
        ai->TellPlayer(requester, target->GetName() + " is already in a group", PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
        return false;
    }

    WorldPackets::Party::PartyInviteClient packet{ WorldPacket(CMSG_PARTY_INVITE) };
    packet.TargetGUID = target->GetGUID();
    packet.TargetName = target->GetName();
    bot->GetSession()->HandlePartyInviteOpcode(packet);

    ai->TellPlayer(requester, "Invited " + target->GetName(), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
    return true;
}

bool JoinGroupAction::Execute(Event& event)
{
    Player* requester = event.GetOwner() ? event.GetOwner() : GetMaster();

    if (!bot->GetGroupInvite())
    {
        ai->TellPlayer(requester, "I have no party invitation", PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
        return false;
    }

    WorldPackets::Party::PartyInviteResponse packet{ WorldPacket(CMSG_PARTY_INVITE_RESPONSE) };
    packet.Accept = true;
    bot->GetSession()->HandlePartyInviteResponseOpcode(packet);

    if (!bot->GetGroup())
    {
        ai->TellPlayer(requester, "I could not join: the invitation is no longer valid", PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
        return false;
    }

    ai->TellPlayer(requester, "I joined the party", PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
    return true;
}
