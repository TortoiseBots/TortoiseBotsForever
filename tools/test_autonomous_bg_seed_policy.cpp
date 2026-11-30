// Standalone test of the bot-only battleground seeder's decision (ai/playerbot/policy/bg/BgQueuePolicy.h, BgPlanAutonomousSeed)
// and the invitation exception it needs (BgHumanEntryInviteAnswer's botOnlySeeded).
//
// Build and run:
//   g++ -std=c++17 -Wall -Wextra -pedantic -I. tools/test_autonomous_bg_seed_policy.cpp -o /tmp/test_autonomous_bg_seed_policy
//   /tmp/test_autonomous_bg_seed_policy
//
// The ticket's cases: no human waiting and the switch on seeds both teams, the switch off seeds nothing, and a commanded bot is
// never a candidate (it is refused before the seeder counts it). Plus the bracket floor, the per-side top-up, the caps and the
// no-human acceptance of a bot-only match.
#include "ai/playerbot/policy/bg/BgJoinLeavePolicy.h"
#include "ai/playerbot/policy/bg/BgQueuePolicy.h"

#include <cstdio>

namespace bg = TortoiseBots::bg;

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static bg::BgAutonomousSeedFacts Wsg()
{
    bg::BgAutonomousSeedFacts facts;
    facts.autonomous = true;
    facts.mapPlayed = true;
    facts.minimum = 5;                  // Bg.MinPlayersPerTeam, before the one-bot margin
    facts.target = 6;                   // HumanBgSideTarget(5, 10)
    return facts;
}

static bg::BgQueueFacts FreeBot()
{
    bg::BgQueueFacts facts;
    facts.pool = true;
    facts.free = true;
    facts.alive = true;
    facts.inBracket = true;
    facts.caps.maxInstances = 2;
    facts.caps.maxBots = 50;
    return facts;
}

int main()
{
    // The switch: off seeds nothing even with a full pool; on seeds the empty bracket on both sides to the target.
    bg::BgAutonomousSeedFacts facts = Wsg();
    facts.available[0] = 6;
    facts.available[1] = 6;
    facts.autonomous = false;
    CHECK(!bg::BgPlanAutonomousSeed(facts).seed);
    facts.autonomous = true;
    bg::BgAutonomousSeedPlan plan = bg::BgPlanAutonomousSeed(facts);
    CHECK(plan.seed);
    CHECK(plan.side[0] == 6 && plan.side[1] == 6);      // one WSG match: six a side at the default minimum

    // A human waiting owns the queue: the human fill runs, not the seeder.
    facts.humanWaiting = true;
    CHECK(!bg::BgPlanAutonomousSeed(facts).seed);
    facts.humanWaiting = false;

    // A map the round does not play (AV not in Bg.Maps, arena, random) is not seeded.
    facts.mapPlayed = false;
    CHECK(!bg::BgPlanAutonomousSeed(facts).seed);
    facts.mapPlayed = true;

    // Both sides must be able to reach the module's own floor: a bracket with four Horde bots would otherwise hold six Alliance
    // bots for a match that cannot start.
    facts.available[0] = 6;
    facts.available[1] = 4;
    CHECK(!bg::BgPlanAutonomousSeed(facts).seed);
    facts.available[1] = 5;
    plan = bg::BgPlanAutonomousSeed(facts);
    CHECK(plan.seed);
    CHECK(plan.side[0] == 6 && plan.side[1] == 5);      // the pool's limit per side is not exceeded

    // A bracket already at its target wants nothing; a running match is topped up when a bot leaves.
    bg::BgAutonomousSeedFacts held = Wsg();
    held.held[0] = 6;
    held.held[1] = 6;
    CHECK(!bg::BgPlanAutonomousSeed(held).seed);
    held.held[0] = 5;
    held.held[1] = 5;
    held.available[0] = 1;
    held.available[1] = 1;
    plan = bg::BgPlanAutonomousSeed(held);
    CHECK(plan.seed);
    CHECK(plan.side[0] == 1 && plan.side[1] == 1);
    // No free bot to replace a lost one: nothing to queue, and no half plan either.
    bg::BgAutonomousSeedFacts dry = held;
    dry.available[0] = 0;
    dry.available[1] = 0;
    CHECK(!bg::BgPlanAutonomousSeed(dry).seed);
    dry.available[0] = 0;
    dry.available[1] = 2;
    plan = bg::BgPlanAutonomousSeed(dry);
    CHECK(plan.seed);
    CHECK(plan.side[0] == 0 && plan.side[1] == 1);      // Horde still has five held, so its floor is met

    // AV's floor is the core's ten a side, and its target eleven: ten available a side seeds ten, not a failed plan. Nine a
    // side cannot start an AV and seeds nothing.
    bg::BgAutonomousSeedFacts av = Wsg();
    av.minimum = 10;
    av.target = 11;
    av.available[0] = 10;
    av.available[1] = 10;
    plan = bg::BgPlanAutonomousSeed(av);
    CHECK(plan.seed);
    CHECK(plan.side[0] == 10 && plan.side[1] == 10);
    av.available[1] = 9;
    CHECK(!bg::BgPlanAutonomousSeed(av).seed);

    // No core template / no template minimum: no bracket to seed.
    facts = Wsg();
    facts.available[0] = 6;
    facts.available[1] = 6;
    facts.minimum = 0;
    CHECK(!bg::BgPlanAutonomousSeed(facts).seed);

    // A commanded bot is never picked: its facts refuse it (Bound), and a queued, inside, run-bound, out-of-bracket or capped bot
    // is refused the same way before the seeder's available count sees it.
    bg::BgQueueFacts bot = FreeBot();
    CHECK(bg::BgQueueEligible(bot));
    bot.free = false;
    CHECK(bg::BgQueueRefusalOf(bot) == bg::BgRefusal::Bound);
    CHECK(!bg::BgQueueEligible(bot));
    bot = FreeBot();
    bot.inQueue = true;
    CHECK(bg::BgQueueRefusalOf(bot) == bg::BgRefusal::InQueue);
    bot = FreeBot();
    bot.inBattleground = true;
    CHECK(bg::BgQueueRefusalOf(bot) == bg::BgRefusal::InBattleground);
    bot = FreeBot();
    bot.inRun = true;
    CHECK(bg::BgQueueRefusalOf(bot) == bg::BgRefusal::InRun);
    bot = FreeBot();
    bot.inBracket = false;
    CHECK(bg::BgQueueRefusalOf(bot) == bg::BgRefusal::OutOfBracket);
    bot = FreeBot();
    bot.deserter = true;
    CHECK(bg::BgQueueRefusalOf(bot) == bg::BgRefusal::Deserter);
    bot = FreeBot();
    bot.caps.instancesWithBots = 2;
    CHECK(bg::BgQueueRefusalOf(bot) == bg::BgRefusal::MaxInstances);
    bot.caps.ownBucketRunning = true;                   // the seeder's running match: a top-up creates no instance
    CHECK(bg::BgQueueEligible(bot));
    bot.caps.botsInBattlegrounds = 51;                  // the shared bot cap still applies
    CHECK(bg::BgQueueRefusalOf(bot) == bg::BgRefusal::MaxBots);

    // A bot the seeder queued accepts its own bot-only match without a human; a human-fill bot still waits for one and declines
    // at the window. An unusable bot declines either way.
    CHECK(bg::BgHumanEntryInviteAnswer(true, false, true, false, true) == bg::BgInviteReply::Accept);
    CHECK(bg::BgHumanEntryInviteAnswer(true, false, true, true, true) == bg::BgInviteReply::Accept);
    CHECK(bg::BgHumanEntryInviteAnswer(true, false, false, false, true) == bg::BgInviteReply::Wait);
    CHECK(bg::BgHumanEntryInviteAnswer(true, false, true, false, false) == bg::BgInviteReply::Wait);
    CHECK(bg::BgHumanEntryInviteAnswer(true, false, true, true, false) == bg::BgInviteReply::Decline);
    CHECK(bg::BgHumanEntryInviteAnswer(false, false, true, false, true) == bg::BgInviteReply::Decline);
    CHECK(bg::BgHumanEntryInviteAnswer(false, true, true, false, true) == bg::BgInviteReply::Decline);

    std::printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail == 0 ? 0 : 1;
}
