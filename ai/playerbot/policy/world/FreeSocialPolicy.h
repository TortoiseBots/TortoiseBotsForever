#pragma once

// The free bot's social kit, as pure decisions: whether it may leave the group it stands in, invite a nearby player or a
// guildmate to it, invite an unguilded player into its guild, buy the guild tabard, and leave a guild that grew too large.
//
// TortoiseBots runs this kit from the `group` and `guild` strategies of every free bot. The slice registers those strategies
// again (SliceAiFactory.cpp, GroupStrategy.cpp, GuildStrategy.cpp), but the facts the rows weigh are gathered here so the
// rules are testable without a server (tools/test_free_social_policy.cpp) and the host's master-left release uses the same
// answer. The far-away and hire/commander/dungeon exemptions are already pure in policy/rpg/GroupHygienePolicy.h; this header
// adds the rest and never includes a core header.

#include <cstdint>

namespace ai
{
namespace social
{

// A bot-owned party has lost its head: the leader stood still long enough for the engine to toggle its AFK flag, so the
// members can leave on their own. A real player master is never abandoned this way.
inline bool LeaderIsAfkGone(bool hasRealPlayerMaster, bool leaderFound, bool leaderAfk)
{
    return !hasRealPlayerMaster && leaderFound && leaderAfk;
}

// A player's own master left the party: the bots he owned leave with him (TortoiseBots's "party command" row) unless an
// owner already holds them (a hire, a commanded group, a dungeon crew).
inline bool LeavesWithMaster(bool masterLeftParty, bool inGroup, bool hired, bool inCommandedGroup, bool dungeonCrew)
{
    return masterLeftParty && inGroup && !hired && !inCommandedGroup && !dungeonCrew;
}

// A group invite candidate. The switches answer separately: RandomBotInvitePlayer owns the nearby-player row and
// RandomBotGuildNearby the guildmate row.
struct GroupInviteFacts
{
    bool enabled = false;             // the row's own switch
    bool targetIsBot = false;         // TBF forms its own bot parties; this kit invites real players
    bool botInBattleground = false;
    bool botQueuedForBattleground = false;
    bool dungeonCrew = false;
    bool claimedGuildBot = false;
    bool hasRealPlayerMaster = false;
    bool botLeads = true;             // no group, or the group's leader is this bot
    bool groupFull = false;
    bool targetGrouped = false;
    bool targetInvited = false;
    bool targetDnd = false;
    bool targetTeleporting = false;
    bool sameMap = true;
    int levelGap = 0;
    int maxLevelGap = 2;
    float distanceYd = 0.0f;
    float reachYd = 0.0f;
};

inline bool CanInviteToGroup(GroupInviteFacts const& facts)
{
    if (!facts.enabled || facts.targetIsBot || facts.dungeonCrew || facts.claimedGuildBot || facts.hasRealPlayerMaster)
        return false;
    if (facts.botInBattleground || facts.botQueuedForBattleground)
        return false;
    if (!facts.botLeads || facts.groupFull)
        return false;
    if (facts.targetGrouped || facts.targetInvited || facts.targetDnd || facts.targetTeleporting)
        return false;
    if (!facts.sameMap || facts.levelGap > facts.maxLevelGap || facts.distanceYd > facts.reachYd)
        return false;
    return true;
}

// An invite of a nearby unguilded player into the bot's guild (the guild rank right is the caller's answer).
struct GuildInviteFacts
{
    bool enabled = false;             // RandomBotGuildNearby
    bool hasGuild = false;
    bool mayInvite = false;           // the bot's rank holds GR_RIGHT_INVITE
    bool targetIsBot = false;
    bool targetInGuild = false;
    bool targetInvited = false;
    std::uint32_t guildMembers = 0;
    std::uint32_t guildLimit = 0;     // AiPlayerbot.GuildMaxBotLimit, 0 means no cap
    std::uint32_t preferredMembers = 0;
};

inline bool GuildHasInviteRoom(GuildInviteFacts const& facts)
{
    if (!facts.hasGuild || !facts.mayInvite)
        return false;
    if (facts.guildLimit && facts.guildMembers >= facts.guildLimit)
        return false;
    return facts.preferredMembers == 0 || facts.guildMembers < facts.preferredMembers;
}

inline bool CanInviteToGuild(GuildInviteFacts const& facts)
{
    if (!facts.enabled || !GuildHasInviteRoom(facts))
        return false;
    return !facts.targetIsBot && !facts.targetInGuild && !facts.targetInvited;
}

// The guild tabard: a guilded bot in a capital with the price in its purse, not already holding one and not on a trip.
struct TabardFacts
{
    bool hasGuild = false;
    bool inCapital = false;
    bool wearingTabard = false;
    bool ownsTabard = false;          // worn or in the bags
    bool traveling = false;
    std::uint64_t money = 0;
    std::uint64_t price = 0;
};

// A tabard in the bags is worn; a bot without one buys it when it can pay.
inline bool WantsGuildTabard(TabardFacts const& facts)
{
    if (!facts.hasGuild || !facts.inCapital || facts.wearingTabard || facts.traveling)
        return false;
    return facts.ownsTabard || facts.money >= facts.price;
}

// The stay rule for a guild that outgrew its configured size (AiPlayerbot.GuildMaxBotLimit).
inline bool GuildTooLarge(std::uint32_t members, std::uint32_t limit)
{
    return limit != 0 && members >= limit;
}

} // namespace social
} // namespace ai
