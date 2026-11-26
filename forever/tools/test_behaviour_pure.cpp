// Standalone test of the behaviour baseline maths (forever/src/host/TbBehaviourPure.h):
//   g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_behaviour_pure.cpp -o /tmp/test_behaviour_pure && /tmp/test_behaviour_pure
//
// The three groups the dashboard compares bots against the player pool for (#278): deaths by cause, trips and
// items used. The shares are per mille, the verdict is the far-off rule from the spec, and the store is a fixed
// 3 x 8 tally, never a growing map.

#include "../src/host/TbBehaviourPure.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace bv = TortoiseBots::behaviour;

static int checks = 0;
#define CHECK(cond) do { \
    ++checks; \
    if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); std::exit(1); } \
} while (0)

int main()
{
    // The failing case the issue names: bots that never use a bandage are far below the players' 7%.
    CHECK(bv::Judge(200, 0, 70, true) == bv::Verdict::FarBelow);
    // A kind players use at 5% or more must reach a third of the player share.
    CHECK(bv::Judge(80, 0, 700, true) == bv::Verdict::FarBelow);
    // Every trip a hearth is three times the player share, above the 5% floor.
    CHECK(bv::Judge(100, 1000, 280, true) == bv::Verdict::FarAbove);
    // Within a point of the player share is ok.
    CHECK(bv::Judge(1000, 480, 500, true) == bv::Verdict::Ok);
    // Under the 5% floor and less than 10 points off: ok.
    CHECK(bv::Judge(200, 25, 10, true) == bv::Verdict::Ok);
    // Fewer than 50 events in the group: no verdict yet, whatever the numbers say.
    CHECK(bv::Judge(49, 0, 700, true) == bv::Verdict::TooFew);
    // A kind the engine cannot do on this build is not judged at all.
    CHECK(bv::Judge(100, 0, 9, false) == bv::Verdict::NotWired);
    CHECK(bv::Judge(0, 0, 0, false) == bv::Verdict::NotWired);

    CHECK(std::strcmp(bv::VerdictWord(bv::Verdict::Ok), "ok") == 0);
    CHECK(std::strcmp(bv::VerdictWord(bv::Verdict::FarBelow), "far_below") == 0);
    CHECK(std::strcmp(bv::VerdictWord(bv::Verdict::FarAbove), "far_above") == 0);
    CHECK(std::strcmp(bv::VerdictWord(bv::Verdict::TooFew), "too_few") == 0);
    CHECK(std::strcmp(bv::VerdictWord(bv::Verdict::NotWired), "not_wired") == 0);

    // The use check counts from the switch, not from world uptime: a tally an hour old is due, one a minute old is
    // not, and a key never turned on never is (a server that ran for hours with counting off must not warn at once).
    CHECK(bv::UseCheckDue(1000, 1000 + static_cast<int64_t>(bv::kUseCheckSec)));
    CHECK(bv::UseCheckDue(1000, 1000 + static_cast<int64_t>(bv::kUseCheckSec) + 60));
    CHECK(!bv::UseCheckDue(1000, 1000 + static_cast<int64_t>(bv::kUseCheckSec) - 1));
    CHECK(!bv::UseCheckDue(1000, 1060));
    CHECK(!bv::UseCheckDue(0, 1000000));

    // Deaths: the environment first, a player kill stays "player" inside a dungeon, any creature in an
    // instance is a dungeon/raid death, and a death with no known killer is the unknown bucket.
    {
        bv::DeathKind kind = bv::DMonster;
        CHECK(bv::ClassifyDeath(true, true, true, true, kind) && kind == bv::DEnvironment);
        CHECK(bv::ClassifyDeath(false, true, true, true, kind) && kind == bv::DPlayer);
        CHECK(bv::ClassifyDeath(false, true, false, true, kind) && kind == bv::DDungeonRaid);
        CHECK(bv::ClassifyDeath(false, true, false, false, kind) && kind == bv::DMonster);
        CHECK(!bv::ClassifyDeath(false, false, false, false, kind));
        CHECK(!bv::ClassifyDeath(false, false, true, true, kind));
        // A player killing a bot outside an instance is still "player".
        CHECK(bv::ClassifyDeath(false, true, true, false, kind) && kind == bv::DPlayer);
    }

    // Items: the flags win over the class, the action name over the subclass, and everything else is dropped.
    {
        bv::ItemKind kind = bv::IBandage;
        CHECK(bv::ClassifyItem({0, 0, false, true, ""}, kind) && kind == bv::IDrink);
        CHECK(bv::ClassifyItem({0, 0, true, false, ""}, kind) && kind == bv::IFood);
        CHECK(bv::ClassifyItem({0, 1, false, false, "healing potion"}, kind) && kind == bv::IHealthPotion);
        CHECK(bv::ClassifyItem({0, 1, false, false, "mana potion"}, kind) && kind == bv::IManaPotion);
        CHECK(bv::ClassifyItem({0, 0, false, false, "healthstone"}, kind) && kind == bv::IHealthstone);
        CHECK(bv::ClassifyItem({0, 7, false, false, ""}, kind) && kind == bv::IBandage);
        CHECK(bv::ClassifyItem({0, 2, false, false, ""}, kind) && kind == bv::IElixir);
        // A flask and a protection potion are consumables too, but not a kind the csv counts.
        CHECK(!bv::ClassifyItem({0, 3, false, false, ""}, kind));
        CHECK(!bv::ClassifyItem({0, 1, false, false, "fire protection potion"}, kind));
    }

    // Shares: per mille inside the group, rounded half up; an unwired kind stays out of the denominator.
    {
        bv::Tally t{};
        t.n[(size_t)bv::Group::Deaths][bv::DMonster] = 40;
        t.n[(size_t)bv::Group::Deaths][bv::DDungeonRaid] = 16;
        t.n[(size_t)bv::Group::Deaths][bv::DPlayer] = 5;
        t.n[(size_t)bv::Group::Deaths][bv::DEnvironment] = 3;
        CHECK(bv::GroupTotal(t, bv::Group::Deaths) == 64);
        CHECK(bv::SharePm(t, bv::Group::Deaths, bv::DMonster) == 625);
        CHECK(bv::SharePm(t, bv::Group::Deaths, bv::DDungeonRaid) == 250);
        CHECK(bv::SharePm(t, bv::Group::Deaths, bv::DPlayer) == 78);
        CHECK(bv::SharePm(t, bv::Group::Deaths, bv::DEnvironment) == 47);

        bv::Tally trips{};
        trips.n[(size_t)bv::Group::Trips][bv::TFlight] = 3;
        trips.n[(size_t)bv::Group::Trips][bv::TSummon] = 97; // unwired: not part of the share
        CHECK(bv::GroupTotal(trips, bv::Group::Trips) == 3);
        CHECK(bv::SharePm(trips, bv::Group::Trips, bv::TFlight) == 1000);

        bv::Tally empty{};
        for (size_t k = 0; k < bv::IKinds; ++k)
        {
            CHECK(bv::SharePm(empty, bv::Group::Items, k) == 0);
            CHECK(bv::SharePm(empty, bv::Group::Deaths, k) == 0);
            CHECK(bv::SharePm(empty, bv::Group::Trips, k) == 0);
        }
    }

    // The store is bounded: 3 x 8 counters plus the two scalars, no containers.
    CHECK(sizeof(bv::Tally) == (3 * 8 + 2) * 8);

    // The baseline table is the catalogue of kinds: one group per csv group, wired kinds as the build allows.
    CHECK(bv::CategorySize(bv::Group::Deaths) == 4);
    CHECK(bv::CategorySize(bv::Group::Trips) == 4);
    CHECK(bv::CategorySize(bv::Group::Items) == 7);
    CHECK(bv::CategorySize(bv::Group::Deaths) == bv::DKinds);
    CHECK(bv::CategorySize(bv::Group::Trips) == bv::TKinds);
    CHECK(bv::CategorySize(bv::Group::Items) == bv::IKinds);
    CHECK(std::strcmp(bv::GroupId(bv::Group::Trips), "trips") == 0);
    CHECK(std::strcmp(bv::Kinds(bv::Group::Items)[bv::IBandage].csvName, "Bandages used") == 0);

    std::printf("test_behaviour_pure: %d checks passed\n", checks);
    return 0;
}
