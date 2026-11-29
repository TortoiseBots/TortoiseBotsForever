// Standalone check of the run leader's participation clock (runtime/MemberParticipationPolicy.h, runtime/RangedShotLedger.h):
// what counts as a member's real combat progress (DungeonRun::MemberParticipates) and how a ranged member's reading stays
// fresh across ticks while it shoots.
//   g++ -std=c++17 -Wall -Wextra -I. tools/test_member_participation.cpp -o /tmp/test_member_participation && /tmp/test_member_participation
#include "../runtime/MemberParticipationPolicy.h"
#include "../runtime/DungeonRunPolicy.h"

#include <cstdlib>
#include <iostream>
#include <map>

#define CHECK(x) do { \
    if (!(x)) { \
        std::cerr << "Assertion failed at line " << __LINE__ << ": " #x "\n"; \
        std::exit(1); \
    } \
} while (0)

using namespace TortoiseBots::DungeonRun;

namespace
{

// A cast, a swing or a shot each counts; an armed ledger's silence counts nothing.
void TestCastingAndSwinging()
{
    ParticipationClock clock;
    ParticipationRead read;
    read.ledgerArmed = true;
    read.casting = true;
    CHECK(ParticipationProgress(read));
    read.casting = false;
    read.meleeSwinging = true;
    CHECK(ParticipationProgress(read));
    read.meleeSwinging = false;
    CHECK(!ParticipationProgress(read));

    // The clock keeps the reading for kParticipateMs: a 2 s tick gap does not undo a cast.
    CHECK(AdvanceParticipation(clock, read, 9000) == kParticipationNoneMs);
    read.casting = true;
    CHECK(AdvanceParticipation(clock, read, 10000) == 0u);
    read.casting = false;
    CHECK(AdvanceParticipation(clock, read, 12000) == 2000u);
    CHECK(AdvanceParticipation(clock, read, 15001) == 5001u);
}

// The ticket's trap: an auto-repeat spell is on between shots and while every shot fails; it is not progress.
void TestAutoRepeatAloneIsNoProgress()
{
    ParticipationClock clock;
    ParticipationRead read;
    read.ledgerArmed = true;
    read.autoRepeatOn = true;
    CHECK(!ParticipationProgress(read));
    CHECK(AdvanceParticipation(clock, read, 1000) == kParticipationNoneMs);
    CHECK(AdvanceParticipation(clock, read, 30000) == kParticipationNoneMs);
}

// A shot that executed since the previous read is progress; no earlier read means no comparison.
void TestShots()
{
    RangedShotLedger& ledger = RangedShotLedger::Instance();
    ledger.Arm();
    std::uint32_t const guid = 4101;

    ParticipationClock clock;
    ParticipationRead read;
    read.ledgerArmed = true;
    read.autoRepeatOn = true;                // repeating, as a firing hunter or wand user is
    read.shots = ledger.Count(guid);          // a shot happened before the first read: nothing to compare with
    CHECK(!ParticipationProgress(read));
    CHECK(AdvanceParticipation(clock, read, 1000) == kParticipationNoneMs);

    ledger.Record(guid);
    read.observed = clock.observed;
    read.lastShots = clock.shots;
    read.shots = ledger.Count(guid);
    CHECK(ParticipationProgress(read));
    CHECK(AdvanceParticipation(clock, read, 2000) == 0u);

    // No shot this read, and none since: the previous progress ages.
    read.observed = clock.observed;
    read.lastShots = clock.shots;
    read.shots = ledger.Count(guid);
    CHECK(!ParticipationProgress(read));
    CHECK(AdvanceParticipation(clock, read, 3000) == 1000u);

    // A dropped ledger entry restarts the count at zero: reads as a shot (the safe direction), not as silence.
    ParticipationRead reset = read;
    reset.lastShots = 1000;
    reset.shots = 1;
    CHECK(ParticipationProgress(reset));
}

// No host hook ever armed the ledger: a member with auto-repeat on is held out of the rescue, a member without is not.
void TestMissingEvidence()
{
    ParticipationClock clock;
    ParticipationRead read;
    read.autoRepeatOn = true;
    CHECK(ParticipationProgress(read));
    read.autoRepeatOn = false;
    CHECK(!ParticipationProgress(read));
    CHECK(AdvanceParticipation(clock, read, 500) == kParticipationNoneMs);
}

// The facts-level spread of the ticket: a ranged member firing every 2 s on a floor the leader cannot path to, read by a
// 1 Hz run tick, never reads as idle; once it stops firing (and never casts or swings) it is rescued after the window.
void TestFiringMemberStaysFresh()
{
    RangedShotLedger& ledger = RangedShotLedger::Instance();
    ledger.Arm();
    std::uint32_t const guid = 4102;

    ParticipationClock clock;
    auto tick = [&](std::uint32_t nowMs)
    {
        ParticipationRead read;
        read.ledgerArmed = true;
        read.autoRepeatOn = true;            // Auto Shot / wand kept on, whatever the shot result
        read.observed = clock.observed;
        read.lastShots = clock.shots;
        read.shots = ledger.Count(guid);
        std::uint32_t const actedMs = AdvanceParticipation(clock, read, nowMs);
        MemberFact m;
        m.actedMs = actedMs;
        return m;
    };

    std::uint32_t now = 60000;
    // The first read has no earlier count to compare with, and the second sees no shot since it: the clock's warm-up.
    CHECK(!MemberParticipates(tick(now)));
    now += 1000;
    CHECK(!MemberParticipates(tick(now)));
    for (int second = 2; second <= 20; ++second)
    {
        now += 1000;
        if (second % 2 == 0)
            ledger.Record(guid);              // a shot every 2 s
        CHECK(MemberParticipates(tick(now))); // never idle while it keeps firing
    }

    // The member stops shooting: no cast, no swing, no shot. The reading ages past the window.
    now += 1000;
    CHECK(MemberParticipates(tick(now)));     // 1 s since the last shot
    now += 3000;
    CHECK(MemberParticipates(tick(now)));     // 4 s: still inside the window
    now += 1000;
    CHECK(!MemberParticipates(tick(now)));    // 5 s: the window closed, the rescue may run
}

// The clock map is bounded: unseen clocks are forgotten, and a full map drops the least recently seen.
void TestPrune()
{
    {
        std::map<std::uint32_t, ParticipationClock> clocks;
        clocks[1].seenMs = 1000;              // unseen for 99 s: forgotten
        clocks[2].seenMs = 62000;             // unseen for 38 s: kept
        PruneParticipationClocks(clocks, 100000);
        CHECK(clocks.size() == 1);
        CHECK(clocks.count(2) == 1);
    }
    {
        std::map<std::uint32_t, ParticipationClock> clocks;
        for (std::uint32_t guid = 1; guid <= 10; ++guid)
            clocks[guid].seenMs = 1000 + guid * 100;
        clocks[99].seenMs = 1000;             // the least recently seen of all
        PruneParticipationClocks(clocks, 10000, 3);
        CHECK(clocks.size() == 3);
        CHECK(clocks.count(99) == 0);
        CHECK(clocks.count(10) == 1);
        CHECK(clocks.count(9) == 1);
        CHECK(clocks.count(8) == 1);
    }
}

} // namespace

int main()
{
    TestCastingAndSwinging();
    TestAutoRepeatAloneIsNoProgress();
    TestShots();
    TestMissingEvidence();
    TestFiringMemberStaysFresh();
    TestPrune();
    std::cout << "member participation: all checks passed\n";
    return 0;
}
