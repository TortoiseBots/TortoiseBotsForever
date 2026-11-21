// Standalone test of the thrown-flight decision (forever/src/host/TbThrownPure.h):
//   g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_thrown.cpp -o /tmp/test_thrown && /tmp/test_thrown
// Failing case first: a knockback off a ledge reports one Land with the apex and the landing z, and nothing more.
#include "forever/src/host/TbThrownPure.h"

#include <cstdio>

namespace kb = TortoiseBots::kb;

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static void knockback_off_ledge_lands_once_with_apex()
{
    kb::State state;
    // z 10, 13.5, 9, then -12 with the spline done.
    kb::Step s = kb::Observe(state, true, false, 10.0f, 1000, 700);
    CHECK(s.kind == kb::Kind::Start);
    CHECK(s.apexZ == 10.0f);
    s = kb::Observe(state, true, false, 13.5f, 1050, 650);
    CHECK(s.kind == kb::Kind::Flying);
    s = kb::Observe(state, true, false, 9.0f, 1100, 500);
    CHECK(s.kind == kb::Kind::Flying);
    s = kb::Observe(state, false, true, -12.0f, 1500, 0);
    CHECK(s.kind == kb::Kind::Land);
    CHECK(s.apexZ == 13.5f);
    CHECK(s.landZ == -12.0f);
    // exactly once
    s = kb::Observe(state, false, true, -12.0f, 1550, 0);
    CHECK(s.kind == kb::Kind::None);
}

static void TestNoLandWithoutStart()
{
    kb::State state;
    CHECK(kb::Observe(state, false, true, 5.0f, 1000, 0).kind == kb::Kind::None);
    CHECK(kb::Observe(state, false, false, 5.0f, 1050, 0).kind == kb::Kind::None);
}

static void TestRefreshNeverLowers()
{
    kb::State state;
    kb::Step s = kb::Observe(state, true, false, 10.0f, 1000, 500);
    CHECK(s.kind == kb::Kind::Start);
    CHECK(s.jumpUntilMs == 2500);
    s = kb::Observe(state, true, false, 11.0f, 1100, 100);
    CHECK(s.kind == kb::Kind::Flying);
    CHECK(s.jumpUntilMs == 2500);           // 1100 + 100 + 1000 is lower: the old deadline stays
    s = kb::Observe(state, true, false, 12.0f, 1200, 2000);
    CHECK(s.jumpUntilMs == 4200);           // a longer flight raises it
    s = kb::Observe(state, false, true, -1.0f, 1300, 0);
    CHECK(s.kind == kb::Kind::Land);
}

// A thrown flight that ends because the spline is done while the generator is still EFFECT_MOTION.
static void TestSplineDoneEnds()
{
    kb::State state;
    CHECK(kb::Observe(state, true, false, 3.0f, 10, 1000).kind == kb::Kind::Start);
    kb::Step s = kb::Observe(state, true, true, 2.0f, 20, 0);
    CHECK(s.kind == kb::Kind::Land);
    CHECK(s.apexZ == 3.0f && s.landZ == 2.0f);
}

// A second throw after a landing starts over, apex from the new start.
static void TestSecondThrow()
{
    kb::State state;
    CHECK(kb::Observe(state, true, false, 4.0f, 10, 100).kind == kb::Kind::Start);
    CHECK(kb::Observe(state, false, true, 4.0f, 20, 0).kind == kb::Kind::Land);
    kb::Step s = kb::Observe(state, true, false, 8.0f, 30, 100);
    CHECK(s.kind == kb::Kind::Start);
    CHECK(s.apexZ == 8.0f);
}

int main()
{
    knockback_off_ledge_lands_once_with_apex();
    TestNoLandWithoutStart();
    TestRefreshNeverLowers();
    TestSplineDoneEnds();
    TestSecondThrow();
    std::printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
