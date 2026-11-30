#include "playerbot/playerbot.h"
#include "InviteToGroupAction.h"
#include "playerbot/ServerFacade.h"
#include "playerbot/policy/world/FreeSocialPolicy.h"
#include "playerbot/GroupMembers.h"
#include "../../../../runtime/PlayerbotAIStorage.h"
#include "../../../../runtime/ClaimLifecycle.h"
#include "../../../../runtime/BotActivityLease.h"
#include "Group.h"
#include "Guild.h"
#include "GuildMgr.h"
#include "ObjectAccessor.h"
#include "PartyPackets.h"

#include <cmath>
#include <cstdlib>

using namespace ai;

namespace
{
bool IsDungeonCrew(Player* bot)
{
    return TortoiseBots::BotActivityLeaseManager::Instance().GetActivity(bot->GetGUID().GetCounter()) ==
        TortoiseBots::BotActivity::Dungeon;
}

bool IsClaimedBot(Player* bot)
{
    return TortoiseBots::ClaimLifecycle::Instance().IsClaimed(bot->GetGUID().GetCounter());
}
} // namespace

bool InviteToGroupAction::BotMayInvite()
{
    if (IsClaimedBot(bot) || IsDungeonCrew(bot))
        return false;

    if (bot->InBattleground() || bot->InBattlegroundQueue())
        return false;

    // A companion follows orders; it does not build a party of its own.
    if (ai->HasActivePlayerMaster())
        return false;

    GrouperType grouper = ai->GetGrouperType();
    if (grouper == GrouperType::SOLO || grouper == GrouperType::MEMBER)
        return false;

    Group* group = bot->GetGroup();
    if (group)
    {
        if (group->IsFull())
            return false;
        if (ai->GetGroupMaster() != bot)
            return false;
        if (group->GetMembersCount() >= uint32(grouper))
            return false;
    }

    return true;
}

bool InviteToGroupAction::CandidateFits(Player* player, float reachYd, int maxLevelGap, bool enabled)
{
    if (!player || player == bot)
        return false;

    social::GroupInviteFacts facts;
    facts.enabled = enabled;
    facts.targetIsBot = PlayerbotAIStorage::Instance().GetAI(player) != nullptr;
    facts.botInBattleground = bot->InBattleground();
    facts.botQueuedForBattleground = bot->InBattlegroundQueue();
    facts.dungeonCrew = IsDungeonCrew(bot);
    facts.claimedGuildBot = IsClaimedBot(bot);
    facts.hasRealPlayerMaster = ai->HasActivePlayerMaster();
    facts.botLeads = true;
    facts.groupFull = false;
    facts.targetGrouped = player->GetGroup() != nullptr;
    facts.targetInvited = player->GetGroupInvite() != nullptr;
    facts.targetDnd = player->isDND();
    facts.targetTeleporting = player->IsBeingTeleported();
    facts.sameMap = player->GetMapId() == bot->GetMapId();
    facts.levelGap = std::abs(int(player->GetLevel()) - int(bot->GetLevel()));
    facts.maxLevelGap = maxLevelGap;
    facts.distanceYd = sServerFacade.GetDistance2d(bot, player);
    facts.reachYd = reachYd;
    return social::CanInviteToGroup(facts);
}

bool InviteToGroupAction::isUseful()
{
    return sPlayerbotAIConfig.randomBotInvitePlayer && BotMayInvite();
}

bool InviteToGroupAction::Invite(Player* player)
{
    if (!player || player == bot)
        return false;

    Group* group = bot->GetGroup();
    if (group && !group->IsLeader(bot->GetGUID()) && !group->IsAssistant(bot->GetGUID()))
        return false;

    WorldPacket raw(CMSG_PARTY_INVITE);
    WorldPackets::Party::PartyInviteClient packet(std::move(raw));
    packet.TargetGUID = player->GetGUID();
    packet.TargetName = player->GetName();
    bot->GetSession()->HandlePartyInviteOpcode(packet);
    return true;
}

// The `invite` whisper word: the kit's `Invite` helper only takes a candidate the caller has already chosen, so the
// chat path resolves the named player here first.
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

    if (!Invite(target))
    {
        ai->TellPlayer(requester, "I could not invite " + target->GetName(), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
        return false;
    }

    ai->TellPlayer(requester, "Invited " + target->GetName(), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
    return true;
}

bool InviteNearbyToGroupAction::isUseful()
{
    return sPlayerbotAIConfig.randomBotInvitePlayer && BotMayInvite();
}

bool InviteNearbyToGroupAction::Execute(Event& /*event*/)
{
    std::list<ObjectGuid> nearby = AI_VALUE(std::list<ObjectGuid>, "nearest friendly players");
    for (ObjectGuid const& guid : nearby)
    {
        Player* player = ObjectAccessor::FindPlayer(guid);
        if (!player || !CandidateFits(player, sPlayerbotAIConfig.spellDistance, 2,
                sPlayerbotAIConfig.randomBotInvitePlayer))
            continue;

        return Invite(player);
    }
    return false;
}

bool InviteGuildToGroupAction::isUseful()
{
    return sPlayerbotAIConfig.randomBotGuildNearby && bot->GetGuildId() != 0 && BotMayInvite();
}

bool InviteGuildToGroupAction::Execute(Event& /*event*/)
{
    Guild* guild = sGuildMgr->GetGuildById(bot->GetGuildId());
    if (!guild)
        return false;

    for (auto const& entry : guild->GetMembers())
    {
        Player* player = entry.second.FindConnectedPlayer();
        if (!player || player == bot)
            continue;
        if (!CandidateFits(player, sPlayerbotAIConfig.sightDistance, 5,
                sPlayerbotAIConfig.randomBotGuildNearby))
            continue;

        return Invite(player);
    }
    return false;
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
