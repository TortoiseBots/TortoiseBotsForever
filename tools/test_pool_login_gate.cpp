// Standalone test of the pool's login-when-players gate (ai/playerbot/policy/world/PoolSchedulePolicy.h):
// AiPlayerbot.RandomBotLoginWithPlayer on means an empty server gets no login and the bots in the world drain;
// off, or with a real session online, the pass plans exactly what it always did.
//
// Build and run:
//   g++ -std=c++17 -Wall -Wextra tools/test_pool_login_gate.cpp -o /tmp/test_pool_login_gate
//   /tmp/test_pool_login_gate
#include "../ai/playerbot/policy/world/PoolSchedulePolicy.h"

#include <cstdio>
#include <cstdlib>
#include <vector>

namespace w = TortoiseBots::world;

static int checks = 0;
#define CHECK(cond) do { \
    ++checks; \
    if (!(cond)) { \
        std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        std::exit(1); \
    } \
} while (0)

namespace
{

w::PoolBotState Offline(std::uint64_t guid, w::PoolFaction faction)
{
    w::PoolBotState bot;
    bot.guid = guid;
    bot.accountId = std::uint32_t(guid);
    bot.faction = faction;
    bot.level = 10;
    bot.phase = w::PoolPhase::Offline;
    return bot;
}

w::PoolBotState Online(std::uint64_t guid, w::PoolFaction faction)
{
    w::PoolBotState bot = Offline(guid, faction);
    bot.phase = w::PoolPhase::Online;
    bot.sessionStartMs = 1000;
    bot.sessionEndsMs = 1000000000;   // still running: only the gate can take it away
    return bot;
}

w::PoolPass Plan(std::vector<w::PoolBotState> const& bots, bool loginWhenPlayers, std::uint32_t humanSessions,
                 bool stopping = false)
{
    w::PoolScheduleSettings settings;
    settings.targetOnline = 3;
    settings.loginsPerMinute = 1800;
    settings.loginsPerPass = 30;
    w::PoolPassInput in;
    in.bots = &bots;
    in.settings = settings;
    in.nowMs = 1000;
    in.stopping = stopping;
    in.loginWhenPlayers = loginWhenPlayers;
    in.humanSessions = humanSessions;
    return w::PlanPoolPass(in);
}

bool Contains(std::vector<std::uint64_t> const& guids, std::uint64_t guid)
{
    for (std::uint64_t const candidate : guids)
        if (candidate == guid)
            return true;
    return false;
}

void TestSwitchOff()
{
    // Off is today's schedule: an empty server fills the target.
    std::vector<w::PoolBotState> const bots{
        Offline(1, w::PoolFaction::Alliance), Offline(2, w::PoolFaction::Horde), Offline(3, w::PoolFaction::Alliance)};
    w::PoolPass const plan = Plan(bots, false, 0);
    CHECK(plan.logins.size() == 3);
    CHECK(plan.logouts.empty());
}

void TestEmptyServer()
{
    // On with no real session: no login is queued even though the pool is short.
    std::vector<w::PoolBotState> const bots{
        Offline(1, w::PoolFaction::Alliance), Offline(2, w::PoolFaction::Horde), Offline(3, w::PoolFaction::Alliance)};
    w::PoolPass const plan = Plan(bots, true, 0);
    CHECK(plan.logins.empty());
    CHECK(plan.logouts.empty());
}

void TestFirstPlayerStartsThePool()
{
    // One real session is enough to plan the ordinary logins again.
    std::vector<w::PoolBotState> const bots{
        Offline(1, w::PoolFaction::Alliance), Offline(2, w::PoolFaction::Horde), Offline(3, w::PoolFaction::Alliance)};
    w::PoolPass const plan = Plan(bots, true, 1);
    CHECK(plan.logins.size() == 3);
}

void TestLastPlayerDrainsThePool()
{
    // A bot whose session would run for hours is still logged out when the last real player leaves.
    std::vector<w::PoolBotState> const bots{
        Online(1, w::PoolFaction::Alliance), Online(2, w::PoolFaction::Horde)};
    w::PoolPass const plan = Plan(bots, true, 0);
    CHECK(plan.logins.empty());
    CHECK(plan.logouts.size() == 2);
    CHECK(Contains(plan.logouts, 1));
    CHECK(Contains(plan.logouts, 2));
}

void TestDrainKeepsItsRateAndItsExceptions()
{
    // Seven online bots drain at five per second, and a bound bot, a battleground match and a claimed guild bot are kept.
    std::vector<w::PoolBotState> bots;
    for (std::uint64_t guid = 1; guid <= 7; ++guid)
        bots.push_back(Online(guid, guid % 2 ? w::PoolFaction::Alliance : w::PoolFaction::Horde));
    bots[4].guild = true;
    bots[5].bound = true;
    bots[6].inBg = true;
    w::PoolPass const plan = Plan(bots, true, 0);
    CHECK(plan.logouts.size() == 4);
    CHECK(!Contains(plan.logouts, 5));   // claimed guild bot
    CHECK(!Contains(plan.logouts, 6));   // bound
    CHECK(!Contains(plan.logouts, 7));   // inside a battleground

    // A stop is unchanged when the switch is off.
    w::PoolPass const stop = Plan(bots, false, 0, true);
    CHECK(stop.logins.empty());
    CHECK(stop.logouts.size() == w::kPoolLogoutsPerSecond);
}

void TestGateDoesNotBypassStop()
{
    // No real session and the operator's stop mean the same drain, never a login.
    std::vector<w::PoolBotState> const bots{
        Online(1, w::PoolFaction::Alliance), Offline(2, w::PoolFaction::Horde)};
    w::PoolPass const plan = Plan(bots, true, 0, true);
    CHECK(plan.logins.empty());
    CHECK(plan.logouts.size() == 1);
}

} // namespace

int main()
{
    TestSwitchOff();
    TestEmptyServer();
    TestFirstPlayerStartsThePool();
    TestLastPlayerDrainsThePool();
    TestDrainKeepsItsRateAndItsExceptions();
    TestGateDoesNotBypassStop();
    std::printf("pool login gate: %d checks passed\n", checks);
    return 0;
}
