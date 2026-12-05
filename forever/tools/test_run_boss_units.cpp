// Standalone test of the boss-step group rule (forever/src/host/run/TbRunBossUnitsPure.h, issue #873):
//   g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_run_boss_units.cpp -o /tmp/test_run_boss_units && /tmp/test_run_boss_units
// A plan's boss row kills its `entries` (the "first" unit rows), then its `entry`; the core's encounter state is a second truth that on ForeverCore may
// never move (the Uldaman Lost Dwarves). The rule: the boss's corpse is held back while the step has the group rule, and the step ends by the units once
// the boss and every first unit are confirmed dead.
#include "forever/src/host/run/TbRunBossUnitsPure.h"

#include <cstdio>
#include <cstring>

namespace bu = TortoiseBots::run::bossunits;

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

// The Lost Dwarves' step: the boss (Baelog 6906) and two first units (Eric 6907, Olaf 6908), all three rows matched to spawns.
static bu::Facts LostDwarves(int firstsAlive, int firstsDead, int firstsUnknown = 0, bool bossDead = true)
{
    bu::Facts f;
    f.bossRow = true;
    f.bossDead = bossDead;
    f.hasFirsts = true;
    f.firstsAlive = firstsAlive;
    f.firstsDead = firstsDead;
    f.firstsUnknown = firstsUnknown;
    return f;
}

static void TestGroupRule()
{
    // A boss step without first rows keeps the policy's own evidence: no hold, no end.
    bu::Facts solo;
    solo.bossRow = true;
    solo.bossDead = true;
    CHECK(!bu::GroupRule(solo));
    CHECK(!bu::HoldsEvidence(solo));
    CHECK(!bu::AllDead(solo));

    // The boss row without first rows (a plan export that lists no adds) is not a group either.
    bu::Facts noBoss;
    noBoss.hasFirsts = true;
    noBoss.firstsDead = 2;
    CHECK(!bu::GroupRule(noBoss));
    CHECK(!bu::AllDead(noBoss));
}

static void TestAllDead()
{
    // The reported live case: the encounter state never moves; the three dwarves are dead, so the step is done by the units.
    bu::Facts all = LostDwarves(0, 2);
    CHECK(bu::GroupRule(all));
    CHECK(bu::HoldsEvidence(all));
    CHECK(bu::AllDead(all));

    // One first unit still alive: not done, and the boss's corpse must not end it.
    bu::Facts oneUp = LostDwarves(1, 1);
    CHECK(!bu::AllDead(oneUp));
    CHECK(bu::HoldsEvidence(oneUp));

    // The boss still alive: every first unit down is not the group's kill.
    CHECK(!bu::AllDead(LostDwarves(0, 2, 0, false)));

    // A first unit the map cannot read: not confirmed dead, so the units do not end the step (the policy's patience still applies).
    CHECK(!bu::AllDead(LostDwarves(0, 1, 1)));
    // ... but a readable kill is not held up by another unit's unknown spawn once that one is confirmed dead too.
    CHECK(bu::AllDead(LostDwarves(0, 2, 0)));

    // No first unit confirmed dead at all is no kill, never an empty list read as one.
    CHECK(!bu::AllDead(LostDwarves(0, 0)));
}

static void TestNote()
{
    CHECK(std::strcmp(bu::DoneNote(), "boss down: encounter state not set; units dead") == 0);
}

int main()
{
    TestGroupRule();
    TestAllDead();
    TestNote();
    std::printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
