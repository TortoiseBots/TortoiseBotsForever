#include "playerbot/playerbot.h"
#include "GuildManagementActions.h"
#include "playerbot/policy/world/FreeSocialPolicy.h"
#include "playerbot/ServerFacade.h"
#include "../../../../runtime/BotActivityLease.h"
#include "../../../../runtime/ClaimLifecycle.h"
#include "../../../../runtime/PlayerbotAIStorage.h"
#include "host/TbHostGuild.h"
#include "host/TbHostGuildOrderAccess.h"
#include "Guild.h"
#include "GuildMgr.h"
#include "ObjectAccessor.h"

using namespace ai;

namespace
{
void FillGuildFacts(PlayerbotAI* ai, Player* bot, social::GuildInviteFacts& facts)
{
    Guild* guild = bot->GetGuildId() ? sGuildMgr->GetGuildById(bot->GetGuildId()) : nullptr;
    facts.enabled = sPlayerbotAIConfig.randomBotGuildNearby;
    facts.hasGuild = guild != nullptr;
    facts.mayInvite = guild && tbhost::guild::HasAnyRankRight(bot->GetGuildId(), bot->GetGUID(), GR_RIGHT_INVITE);
    facts.guildMembers = guild ? guild->GetMembersCount() : 0;
    facts.guildLimit = sPlayerbotAIConfig.guildMaxBotLimit;
    facts.preferredMembers = ai->GetMaxPreferedGuildSize();
    facts.claimedGuildBot = TortoiseBots::ClaimLifecycle::Instance().IsClaimed(bot->GetGUID().GetCounter());
}
} // namespace

bool GuildManageNearbyAction::isUseful()
{
    if (bot->InBattleground() || bot->InBattlegroundQueue())
        return false;
    if (!bot->GetGuildId() || tbhost::guild_order_access::BotRankBlocksManagement(bot->GetGuildId()))
        return false;
    if (TortoiseBots::ClaimLifecycle::Instance().IsClaimed(bot->GetGUID().GetCounter()))
        return false;
    if (TortoiseBots::BotActivityLeaseManager::Instance().GetActivity(bot->GetGUID().GetCounter()) ==
        TortoiseBots::BotActivity::Dungeon)
        return false;

    social::GuildInviteFacts facts;
    FillGuildFacts(ai, bot, facts);
    return facts.enabled && social::GuildHasInviteRoom(facts);
}

bool GuildManageNearbyAction::Execute(Event& /*event*/)
{
    social::GuildInviteFacts botFacts;
    FillGuildFacts(ai, bot, botFacts);
    if (!botFacts.enabled || botFacts.claimedGuildBot || !social::GuildHasInviteRoom(botFacts))
        return false;
    if (tbhost::guild_order_access::BotRankBlocksManagement(bot->GetGuildId()))
        return false;
    botFacts.reachYd = sPlayerbotAIConfig.spellDistance;

    std::list<ObjectGuid> nearby = AI_VALUE(std::list<ObjectGuid>, "nearest friendly players");
    for (ObjectGuid const& guid : nearby)
    {
        Player* player = ObjectAccessor::FindPlayer(guid);
        if (!player || player == bot)
            continue;
        if (PlayerbotAIStorage::Instance().GetAI(player))
            continue;   // TBF's own bot parties are the host's; this row invites real players

        social::GuildInviteFacts facts = botFacts;
        facts.targetInGuild = player->GetGuildId() != 0;
        facts.targetInvited = player->GetGuildIdInvited() != 0;
        facts.distanceYd = sServerFacade.GetDistance2d(bot, player);
        if (player->isDND() || player->IsBeingTeleported())
            continue;
        if (!social::CanInviteToGuild(facts))
            continue;

        std::string reason;
        if (tbhost::guild::InviteSucceeded(tbhost::guild::InviteByName(bot, player->GetName(), &reason)))
            return true;
    }
    return false;
}
