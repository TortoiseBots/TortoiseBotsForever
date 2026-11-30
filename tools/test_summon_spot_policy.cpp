// Standalone test of the beside-spot walk (behavior/SummonSpotPure.h): the ring of candidate spots a summon lands on,
// using a fake probe so no map is needed.
//
//   g++ -std=c++17 -Wall -Wextra tools/test_summon_spot_policy.cpp -o /tmp/test_summon_spot_policy && /tmp/test_summon_spot_policy
//
// The same walk serves the summon service (a bot lands beside its master) and the legacy `summon` action's
// FindSpotBeside, so one rule governs both.

#include "../behavior/SummonSpotPure.h"

#include <cmath>
#include <cstdlib>
#include <iostream>

#define CHECK(x) do { \
    if (!(x)) { \
        std::cerr << "Assertion failed at line " << __LINE__ << ": " #x "\n"; \
        std::exit(1); \
    } \
} while (0)

using TortoiseBots::SummonSpotBeside;
using TortoiseBots::SummonSpotProbe;

namespace
{
// A flat world at z 0 with a clear view everywhere, unless told otherwise.
struct Probe final : SummonSpotProbe
{
    float ox = 0.0f, oy = 0.0f, oz = 0.0f;
    bool findGround = true;       // false: Map::GetHeight found no floor (z is left alone)
    float groundZ = 0.0f;         // the floor under a ring point, when found
    bool candidateLos = true;     // the summoner sees the ring points
    bool originLos = true;        // the summoner sees its own feet

    float OriginX() const override { return ox; }
    float OriginY() const override { return oy; }
    float OriginZ() const override { return oz; }
    bool Ground(float& /*x*/, float& /*y*/, float& z) const override
    {
        if (!findGround)
            return false;
        z = groundZ;
        return true;
    }
    bool InLineOfSight(float x, float y, float z) const override
    {
        bool const atOrigin = std::fabs(x - ox) < 1e-3f && std::fabs(y - oy) < 1e-3f && std::fabs(z - oz) < 1e-3f;
        return atOrigin ? originLos : candidateLos;
    }
};
} // namespace

int main()
{
    std::cout << "Starting TortoiseBots summon spot tests...\n";

    // Flat ground and a clear view: the first ring point is taken, one follow range from the summoner.
    {
        Probe probe;
        probe.oz = 10.0f;
        probe.groundZ = 10.0f;
        float x = 0, y = 0, z = 0;
        CHECK(SummonSpotBeside(probe, 5.0f, 0.0f, 4.0f, x, y, z));
        CHECK(std::fabs(z - 10.0f) < 1e-3f);
        CHECK(std::fabs(std::sqrt(x * x + y * y) - 5.0f) < 0.01f);
        CHECK(x < 0.0f);   // followAngle - pi is the first step: behind the summoner
        std::cout << "  [PASS] a flat ring point one follow range out is taken\n";
    }

    // No floor under any ring point: the summoner's own spot is the answer.
    {
        Probe probe;
        probe.findGround = false;
        float x = 123, y = 456, z = 789;
        CHECK(SummonSpotBeside(probe, 5.0f, 0.0f, 4.0f, x, y, z));
        CHECK(x == 0.0f && y == 0.0f && z == 0.0f);
        std::cout << "  [PASS] no floor under the ring falls back to the summoner's spot\n";
    }

    // A floor far below the summoner (a drop) is rejected; the summoner's spot is used instead.
    {
        Probe probe;
        probe.groundZ = -6.0f;
        float x = 0, y = 0, z = 0;
        CHECK(SummonSpotBeside(probe, 5.0f, 0.0f, 4.0f, x, y, z));
        CHECK(x == 0.0f && y == 0.0f && z == 0.0f);
        std::cout << "  [PASS] a drop below the limit is a fall, not a spot\n";
    }

    // A step down inside the limit is a spot (the limit is a parameter, inclusive).
    {
        Probe probe;
        probe.groundZ = -4.0f;
        float x = 0, y = 0, z = 0;
        CHECK(SummonSpotBeside(probe, 5.0f, 0.0f, 4.0f, x, y, z));
        CHECK(std::fabs(z + 4.0f) < 1e-3f);
        std::cout << "  [PASS] a step down inside the limit is used\n";
    }

    // The summoner sees its feet but not the ring: the summoner's own spot.
    {
        Probe probe;
        probe.candidateLos = false;
        float x = 0, y = 0, z = 0;
        CHECK(SummonSpotBeside(probe, 5.0f, 1.0f, 4.0f, x, y, z));
        CHECK(x == 0.0f && y == 0.0f && z == 0.0f);
        std::cout << "  [PASS] a ring the summoner cannot see is not used\n";
    }

    // Nothing is visible: no spot at all.
    {
        Probe probe;
        probe.candidateLos = false;
        probe.originLos = false;
        float x = 0, y = 0, z = 0;
        CHECK(!SummonSpotBeside(probe, 5.0f, 0.0f, 4.0f, x, y, z));
        std::cout << "  [PASS] no visible point at all answers false\n";
    }

    std::cout << "All summon spot checks PASSED!\n";
    return 0;
}
