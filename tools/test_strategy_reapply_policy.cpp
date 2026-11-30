// Standalone test of the timed strategy rotation's rules (runtime/StrategyReapplyPolicy.h):
//   g++ -std=c++17 -O1 -Wall -Wextra -I. tools/test_strategy_reapply_policy.cpp -o /tmp/test_strategy_reapply_policy && /tmp/test_strategy_reapply_policy
//
// Two decisions: whether the rotation must leave a bot's kit alone, and how long the next interval is.
// A wrong "does not hold" swaps a dungeon healer's Holy kit for the pool's "+dps" alias mid-run; a wrong
// "holds" leaves a solo bot on the same set for ever. A wrong interval makes MinRandomBotChangeStrategyTime
// = 0 do nothing, or rotates far outside the configured window.
#include "runtime/StrategyReapplyPolicy.h"

#include <cstdio>

namespace p = TortoiseBots;

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

int main()
{
    // The hold rule: a real player's party always holds; a forced role holds only while grouped (the role is
    // the standing order until the bot leaves the group); a solo bot and an all-bot party take the rotation.
    p::StrategyReapplyInputs in;
    CHECK(!p::StrategyReapplyHoldsKit(in));
    in.forcedRole = 1;
    CHECK(!p::StrategyReapplyHoldsKit(in));          // a solo bot with a forced role is still the pool's
    in.inGroup = true;
    CHECK(p::StrategyReapplyHoldsKit(in));           // ... but the group honours the role
    in.forcedRole = 0;
    CHECK(!p::StrategyReapplyHoldsKit(in));          // all-bot party, no forced role
    in.groupHasRealPlayer = true;
    CHECK(p::StrategyReapplyHoldsKit(in));           // the player's party, even without a forced role

    // Group members. An online character is judged by its transport, an offline one by its account.
    p::StrategyReapplyMember m;
    m.self = true; m.online = true; m.hasClient = true;
    CHECK(!p::StrategyReapplyMemberIsRealPlayer(m)); // the bot itself never counts
    m = p::StrategyReapplyMember{};
    m.online = true; m.hasClient = true;
    CHECK(p::StrategyReapplyMemberIsRealPlayer(m));
    m = p::StrategyReapplyMember{};
    m.online = true; m.hasClient = false;
    CHECK(!p::StrategyReapplyMemberIsRealPlayer(m)); // a headless bot has no network client
    m = p::StrategyReapplyMember{};
    m.hasAccount = true; m.botAccount = false;
    CHECK(p::StrategyReapplyMemberIsRealPlayer(m));  // an offline account the module does not own
    m = p::StrategyReapplyMember{};
    m.hasAccount = true; m.botAccount = true;
    CHECK(!p::StrategyReapplyMemberIsRealPlayer(m));
    m = p::StrategyReapplyMember{};
    CHECK(!p::StrategyReapplyMemberIsRealPlayer(m)); // the cache did not resolve the slot: not counted

    // The interval: 0 seconds minimum switches the rotation off, a max below min means "min only", and a
    // roll stays inside [min, max] at both ends.
    CHECK(p::StrategyReapplyIntervalSeconds(0, 7200, 0) == 0);
    CHECK(p::StrategyReapplyIntervalSeconds(0, 7200, 7200) == 0);
    CHECK(p::StrategyReapplyIntervalSeconds(1800, 1800, 9) == 1800);
    CHECK(p::StrategyReapplyIntervalSeconds(1800, 7200, 0) == 1800);
    CHECK(p::StrategyReapplyIntervalSeconds(1800, 7200, 5400) == 7200);
    CHECK(p::StrategyReapplyIntervalSeconds(1800, 7200, 5401) == 1800); // wraps, never over max
    CHECK(p::StrategyReapplyIntervalSeconds(600, 300, 0) == 600);
    // The configured keys are ints, but the helper never divides by zero or overflows at the type's edge.
    CHECK(p::StrategyReapplyIntervalSeconds(0xFFFFFFF0u, 0xFFFFFFFFu, 0xFFFFFFFFu) == 0xFFFFFFFFu);
    for (std::uint32_t roll = 0; roll < 200; ++roll)
    {
        std::uint32_t const seconds = p::StrategyReapplyIntervalSeconds(1800, 7200, roll * 31);
        CHECK(seconds >= 1800 && seconds <= 7200);
    }

    if (g_fail)
    {
        std::printf("RESULT: FAIL (%d of %d checks)\n", g_fail, g_checks);
        return 1;
    }
    std::printf("RESULT: PASS (%d checks)\n", g_checks);
    return 0;
}
