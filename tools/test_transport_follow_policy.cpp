// Standalone test for the follow-time transport decision
// (runtime/policy/movement/TransportFollowPolicy.h): board the master's boat,
// zeppelin, tram or lift, step off with the master, wait for a platform out of
// reach, and drop stale transport state instead of freezing.
//
// Build and run:
//   g++ -std=c++17 -Wall -Wextra tools/test_transport_follow_policy.cpp -o /tmp/test_transport_follow
//   /tmp/test_transport_follow

#include "../runtime/policy/movement/TransportFollowPolicy.h"

#include <cstdio>
#include <cstdlib>

using ai::TransportFollowPolicy::DecideTransportFollow;
using ai::TransportFollowPolicy::TransportFollowInput;
using ai::TransportFollowPolicy::TransportFollowStep;

static int checks = 0;
#define CHECK(cond) do { \
    ++checks; \
    if (!(cond)) { \
        std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        std::exit(1); \
    } \
} while (0)

static TransportFollowInput Base()
{
    TransportFollowInput in;
    in.sameMap = true;
    in.distance2d = 5.0f;
    in.sightDistance = 60.0f;
    in.distance3d = 5.0f;
    in.boardDistance = 15.0f;
    return in;
}

// Both on solid ground, or both on the same platform: following handles it.
static void TestNothingToDo()
{
    CHECK(DecideTransportFollow(Base()) == TransportFollowStep::None);

    TransportFollowInput same = Base();
    same.botAboard = true;
    same.masterAboard = true;
    same.sameTransport = true;
    CHECK(DecideTransportFollow(same) == TransportFollowStep::None);
}

// A master on another map is the host catch-up's job, never a boarding.
static void TestOtherMap()
{
    TransportFollowInput in = Base();
    in.masterAboard = true;
    in.sameTransport = false;
    in.sameMap = false;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::None);
}

// The master steps onto a docked boat beside the bot: board at once.
static void TestBoardNear()
{
    TransportFollowInput in = Base();
    in.masterAboard = true;
    in.sameTransport = false;
    in.distance3d = 4.0f;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Board);
}

// The platform is beside the bot in 2D but high above (or deep below): the
// bot holds at the edge and never snaps across the shaft.
static void TestPlatformOutOfReach()
{
    TransportFollowInput above = Base();
    above.masterAboard = true;
    above.sameTransport = false;
    above.distance2d = 6.0f;
    above.distance3d = 22.0f;
    CHECK(DecideTransportFollow(above) == TransportFollowStep::Wait);

    TransportFollowInput below = above;
    below.distance3d = 40.0f;
    CHECK(DecideTransportFollow(below) == TransportFollowStep::Wait);
}

// The board gate is inclusive: a platform exactly at the limit is still reachable.
static void TestBoardLimit()
{
    TransportFollowInput atLimit = Base();
    atLimit.masterAboard = true;
    atLimit.sameTransport = false;
    atLimit.distance3d = 15.0f;
    CHECK(DecideTransportFollow(atLimit) == TransportFollowStep::Board);

    atLimit.distance3d = 15.1f;
    CHECK(DecideTransportFollow(atLimit) == TransportFollowStep::Wait);
}

// A master beyond sight never pulls the bot after it.
static void TestMasterOutOfSight()
{
    TransportFollowInput in = Base();
    in.masterAboard = true;
    in.sameTransport = false;
    in.distance2d = 65.0f;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::None);

    in.distance2d = 60.0f;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Board);
}

// The master steps off onto solid ground: the bot steps off too.
static void TestLeave()
{
    TransportFollowInput in = Base();
    in.botAboard = true;
    in.sameTransport = false;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Leave);
}

// A bot left riding while its master is out of sight stays aboard; only a
// visible master pulls it off the platform.
static void TestNoLeaveOutOfSight()
{
    TransportFollowInput in = Base();
    in.botAboard = true;
    in.sameTransport = false;
    in.distance2d = 120.0f;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::None);
}

// Both aboard different platforms (a ride that ended somewhere else): board the
// master's when it is in reach, hold otherwise.
static void TestDifferentPlatforms()
{
    TransportFollowInput in = Base();
    in.botAboard = true;
    in.masterAboard = true;
    in.sameTransport = false;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Board);

    in.distance3d = 30.0f;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Wait);
}

// Stale transport state with no transport behind it is cleared, never turned
// into a teleport, whether or not the master is aboard.
static void TestStaleTransport()
{
    TransportFollowInput in = Base();
    in.botStaleTransport = true;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::DetachStale);

    in.masterAboard = true;
    in.sameTransport = false;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::DetachStale);
}

int main()
{
    TestNothingToDo();
    TestOtherMap();
    TestBoardNear();
    TestPlatformOutOfReach();
    TestBoardLimit();
    TestMasterOutOfSight();
    TestLeave();
    TestNoLeaveOutOfSight();
    TestDifferentPlatforms();
    TestStaleTransport();
    std::printf("transport_follow_policy: %d checks passed\n", checks);
    return 0;
}
