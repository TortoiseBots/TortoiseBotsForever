// The free bot's social kit (ai/playerbot/policy/world/FreeSocialPolicy.h), plus the leave rules it reuses from
// ai/playerbot/policy/rpg/GroupHygienePolicy.h: who may leave a group on its own, the far-away and AFK-leader leaves, the
// two group-invite switches, the nearby guild invite with its rank right, the guild tabard and the overfull-guild leave.
//
//   g++ -std=c++17 -Wall -Wextra -I. tools/test_free_social_policy.cpp -o /tmp/test_free_social_policy
//   /tmp/test_free_social_policy

#include "../ai/playerbot/policy/world/FreeSocialPolicy.h"
#include "../ai/playerbot/policy/rpg/GroupHygienePolicy.h"

#include <cstdio>
#include <cstdlib>

using namespace ai;

static int checks = 0;
#define CHECK(cond) do { \
    ++checks; \
    if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); std::exit(1); } \
} while (0)

// ---- Leaving: the exemptions and the two ways a free bot drops a party on its own. ----

static void TestLeaveExemptions()
{
    CHECK(FarAwayLeaveAllowed(false, false, false));
    CHECK(!FarAwayLeaveAllowed(true, false, false));   // a hire belongs to its hirer
    CHECK(!FarAwayLeaveAllowed(false, true, false));   // a commanded bot belongs to its commander
    CHECK(!FarAwayLeaveAllowed(false, false, true));   // a dungeon crew belongs to its owner

    CHECK(GroupFarAwayLeave(false, 0.0f, 250.0f));          // another map
    CHECK(!GroupFarAwayLeave(true, 499.0f, 250.0f));        // inside twice the roam distance
    CHECK(GroupFarAwayLeave(true, 500.0f, 250.0f));         // exactly twice is already out
}

static void TestLeaderAfkLeave()
{
    CHECK(social::LeaderIsAfkGone(false, true, true));
    CHECK(!social::LeaderIsAfkGone(false, true, false));
    CHECK(!social::LeaderIsAfkGone(false, false, true));    // no leader to read
    CHECK(!social::LeaderIsAfkGone(true, true, true));      // a real player master is never abandoned
}

static void TestLeavesWithMaster()
{
    CHECK(social::LeavesWithMaster(true, true, false, false, false));
    CHECK(!social::LeavesWithMaster(false, true, false, false, false));   // master still there
    CHECK(!social::LeavesWithMaster(true, false, false, false, false));   // the bot is not in a party
    CHECK(!social::LeavesWithMaster(true, true, true, false, false));     // hire
    CHECK(!social::LeavesWithMaster(true, true, false, true, false));     // commanded
    CHECK(!social::LeavesWithMaster(true, true, false, false, true));     // dungeon crew
}

// ---- The group invite rows. ----

static social::GroupInviteFacts GoodTarget()
{
    social::GroupInviteFacts facts;
    facts.enabled = true;
    facts.targetIsBot = false;
    facts.botLeads = true;
    facts.sameMap = true;
    facts.levelGap = 2;
    facts.maxLevelGap = 2;
    facts.distanceYd = 20.0f;
    facts.reachYd = 30.0f;
    return facts;
}

static void TestGroupInviteSwitch()
{
    CHECK(social::CanInviteToGroup(GoodTarget()));

    social::GroupInviteFacts off = GoodTarget();
    off.enabled = false;
    CHECK(!social::CanInviteToGroup(off));
}

static void TestGroupInviteRefusals()
{
    social::GroupInviteFacts botTarget = GoodTarget();
    botTarget.targetIsBot = true;
    CHECK(!social::CanInviteToGroup(botTarget));       // TBF's bot parties are the host's

    social::GroupInviteFacts dungeon = GoodTarget();
    dungeon.dungeonCrew = true;
    CHECK(!social::CanInviteToGroup(dungeon));

    social::GroupInviteFacts claimed = GoodTarget();
    claimed.claimedGuildBot = true;
    CHECK(!social::CanInviteToGroup(claimed));

    social::GroupInviteFacts companion = GoodTarget();
    companion.hasRealPlayerMaster = true;
    CHECK(!social::CanInviteToGroup(companion));

    social::GroupInviteFacts bg = GoodTarget();
    bg.botInBattleground = true;
    CHECK(!social::CanInviteToGroup(bg));
    bg = GoodTarget();
    bg.botQueuedForBattleground = true;
    CHECK(!social::CanInviteToGroup(bg));

    social::GroupInviteFacts member = GoodTarget();
    member.botLeads = false;
    CHECK(!social::CanInviteToGroup(member));

    social::GroupInviteFacts full = GoodTarget();
    full.groupFull = true;
    CHECK(!social::CanInviteToGroup(full));

    social::GroupInviteFacts grouped = GoodTarget();
    grouped.targetGrouped = true;
    CHECK(!social::CanInviteToGroup(grouped));

    social::GroupInviteFacts invited = GoodTarget();
    invited.targetInvited = true;
    CHECK(!social::CanInviteToGroup(invited));

    social::GroupInviteFacts dnd = GoodTarget();
    dnd.targetDnd = true;
    CHECK(!social::CanInviteToGroup(dnd));

    social::GroupInviteFacts teleporting = GoodTarget();
    teleporting.targetTeleporting = true;
    CHECK(!social::CanInviteToGroup(teleporting));

    social::GroupInviteFacts otherMap = GoodTarget();
    otherMap.sameMap = false;
    CHECK(!social::CanInviteToGroup(otherMap));

    social::GroupInviteFacts tooHigh = GoodTarget();
    tooHigh.levelGap = 3;
    CHECK(!social::CanInviteToGroup(tooHigh));

    social::GroupInviteFacts tooFar = GoodTarget();
    tooFar.distanceYd = 30.1f;
    CHECK(!social::CanInviteToGroup(tooFar));

    // The guildmate row allows a wider level band than the nearby row.
    social::GroupInviteFacts guildmate = GoodTarget();
    guildmate.levelGap = 5;
    guildmate.maxLevelGap = 5;
    CHECK(social::CanInviteToGroup(guildmate));
}

// ---- The nearby guild invite. ----

static social::GuildInviteFacts GoodGuildInvite()
{
    social::GuildInviteFacts facts;
    facts.enabled = true;
    facts.hasGuild = true;
    facts.mayInvite = true;
    facts.guildMembers = 10;
    facts.guildLimit = 1000;
    facts.preferredMembers = 70;
    return facts;
}

static void TestGuildInvite()
{
    CHECK(social::CanInviteToGuild(GoodGuildInvite()));

    social::GuildInviteFacts off = GoodGuildInvite();
    off.enabled = false;
    CHECK(!social::CanInviteToGuild(off));

    social::GuildInviteFacts noRight = GoodGuildInvite();
    noRight.mayInvite = false;
    CHECK(!social::CanInviteToGuild(noRight));

    social::GuildInviteFacts noGuild = GoodGuildInvite();
    noGuild.hasGuild = false;
    CHECK(!social::CanInviteToGuild(noGuild));

    social::GuildInviteFacts botTarget = GoodGuildInvite();
    botTarget.targetIsBot = true;
    CHECK(!social::CanInviteToGuild(botTarget));

    social::GuildInviteFacts guilded = GoodGuildInvite();
    guilded.targetInGuild = true;
    CHECK(!social::CanInviteToGuild(guilded));

    social::GuildInviteFacts invited = GoodGuildInvite();
    invited.targetInvited = true;
    CHECK(!social::CanInviteToGuild(invited));

    social::GuildInviteFacts atCap = GoodGuildInvite();
    atCap.guildMembers = 1000;
    CHECK(!social::CanInviteToGuild(atCap));

    // No cap (0) lets the preferred size decide.
    social::GuildInviteFacts noCap = GoodGuildInvite();
    noCap.guildLimit = 0;
    noCap.guildMembers = 69;
    CHECK(social::CanInviteToGuild(noCap));
    noCap.guildMembers = 70;
    CHECK(!social::CanInviteToGuild(noCap));
}

// ---- The tabard and the guild size. ----

static void TestTabard()
{
    social::TabardFacts facts;
    facts.hasGuild = true;
    facts.inCapital = true;
    facts.money = 10000;
    facts.price = 10000;
    CHECK(social::WantsGuildTabard(facts));

    // A tabard in the bags is worn, even with no money left.
    social::TabardFacts owned = facts;
    owned.ownsTabard = true;
    owned.money = 0;
    CHECK(social::WantsGuildTabard(owned));

    social::TabardFacts wearing = owned;
    wearing.wearingTabard = true;
    CHECK(!social::WantsGuildTabard(wearing));

    social::TabardFacts poor = facts;
    poor.money = 9999;
    CHECK(!social::WantsGuildTabard(poor));

    social::TabardFacts elsewhere = facts;
    elsewhere.inCapital = false;
    CHECK(!social::WantsGuildTabard(elsewhere));

    social::TabardFacts traveling = facts;
    traveling.traveling = true;
    CHECK(!social::WantsGuildTabard(traveling));

    social::TabardFacts unguilded = facts;
    unguilded.hasGuild = false;
    CHECK(!social::WantsGuildTabard(unguilded));
}

static void TestGuildTooLarge()
{
    CHECK(!social::GuildTooLarge(999, 1000));
    CHECK(social::GuildTooLarge(1000, 1000));
    CHECK(social::GuildTooLarge(1001, 1000));
    CHECK(!social::GuildTooLarge(5000, 0));   // 0 means no cap
}

int main()
{
    TestLeaveExemptions();
    TestLeaderAfkLeave();
    TestLeavesWithMaster();
    TestGroupInviteSwitch();
    TestGroupInviteRefusals();
    TestGuildInvite();
    TestTabard();
    TestGuildTooLarge();

    std::printf("RESULT: PASS (%d checks)\n", checks);
    return 0;
}
