// Standalone test for the mixed-guild management gate: the bot-rank decision
// (forever/src/host/TbHostGuildOrderAccessPure.h) and the owner words it refuses
// (forever/src/host/TbHostGuildJoinPure.h).
//   g++ -std=c++17 -Wall -Wextra -I. tools/test_guild_management_gate.cpp -o /tmp/test_guild_management_gate && /tmp/test_guild_management_gate
#include "../forever/src/host/TbHostGuildJoinPure.h"
#include "../forever/src/host/TbHostGuildOrderAccessPure.h"

#include <cassert>

using namespace tbhost::guildjoin;
namespace access = tbhost::guild_order_access;

int main()
{
    // The flag: true exactly when the guild has a real player member and the bots
    // hold a shared rank. A pure-bot guild or a guild with no rank keeps managing
    // itself.
    assert(access::BotRankAppliesInGuild(true, 1));
    assert(access::BotRankAppliesInGuild(true, 4));
    assert(!access::BotRankAppliesInGuild(false, 1));
    assert(!access::BotRankAppliesInGuild(false, 4));
    assert(!access::BotRankAppliesInGuild(true, 0));
    assert(!access::BotRankAppliesInGuild(false, 0));

    // Only invite, promote, demote and remove change the roster; join, leave and
    // leader move the bot itself or hand the guild over.
    assert(IsRosterManagementWord(Command::Invite));
    assert(IsRosterManagementWord(Command::Promote));
    assert(IsRosterManagementWord(Command::Demote));
    assert(IsRosterManagementWord(Command::Remove));
    assert(!IsRosterManagementWord(Command::Join));
    assert(!IsRosterManagementWord(Command::Leave));
    assert(!IsRosterManagementWord(Command::Leader));
    assert(!IsRosterManagementWord(Command::None));

    // The gate: with the flag set, the four roster words are refused and the
    // other three still run; without it nothing is refused (the all-bot guild
    // keeps its old behaviour).
    {
        bool const mixed = access::BotRankAppliesInGuild(true, 1);
        assert(RefuseManagementWord(mixed, Command::Invite));
        assert(RefuseManagementWord(mixed, Command::Promote));
        assert(RefuseManagementWord(mixed, Command::Demote));
        assert(RefuseManagementWord(mixed, Command::Remove));
        assert(!RefuseManagementWord(mixed, Command::Join));
        assert(!RefuseManagementWord(mixed, Command::Leave));
        assert(!RefuseManagementWord(mixed, Command::Leader));
        assert(!RefuseManagementWord(mixed, Command::None));
    }
    {
        bool const allBots = access::BotRankAppliesInGuild(false, 1);
        assert(!RefuseManagementWord(allBots, Command::Invite));
        assert(!RefuseManagementWord(allBots, Command::Promote));
        assert(!RefuseManagementWord(allBots, Command::Demote));
        assert(!RefuseManagementWord(allBots, Command::Remove));
    }
    {
        // The rank rule being off (no shared rank) never blocks management.
        bool const noRank = access::BotRankAppliesInGuild(true, 0);
        assert(!RefuseManagementWord(noRank, Command::Invite));
        assert(!RefuseManagementWord(noRank, Command::Remove));
    }

    return 0;
}
