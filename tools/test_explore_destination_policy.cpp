// Standalone test of the explore destination builder rules (ai/playerbot/policy/travel/ExploreDestinationPolicy.h): a
// creature spawn seeds an explore destination only when its point is valid and its area carries an exploration bit, every
// spawn of one area shares that area's single destination, and the first-boot zone-mean step places one hub node per
// destination from the area's dry points (or all of them when the area has no dry point).
//
// Build and run:
//   g++ -std=c++17 -Wall -Wextra tools/test_explore_destination_policy.cpp -o /tmp/test_explore_destination_policy
//   /tmp/test_explore_destination_policy

#include "../ai/playerbot/policy/travel/ExploreDestinationPolicy.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <vector>

using namespace ai;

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
    // A creature spawn as the loader sees it: its area row (with the exploration bit) and its resolved point.
    struct Spawn
    {
        std::uint32_t areaId;
        std::int32_t areaBit;
        bool validPoint;
        bool areaKnown;
        bool underwater;
    };

    // The loader's grouping: TravelMgr::AddDestination keys the explore map by the area id, so every accepted spawn of an
    // area lands in one destination (and the hub step later visits one entry per area).
    struct Destination
    {
        std::uint32_t areaId = 0;
        std::vector<Spawn const*> allPoints;
    };

    std::map<std::uint32_t, Destination> BuildDestinations(std::vector<Spawn> const& spawns)
    {
        std::map<std::uint32_t, Destination> destinations;
        for (Spawn const& spawn : spawns)
        {
            if (!ExploreSpawnEligible(spawn.validPoint, spawn.areaKnown, spawn.areaBit))
                continue;

            Destination& destination = destinations[spawn.areaId];
            destination.areaId = spawn.areaId;
            destination.allPoints.push_back(&spawn);
        }
        return destinations;
    }

    // The hub step's point choice for one destination.
    std::vector<Spawn const*> HubPoints(Destination const& destination)
    {
        std::vector<Spawn const*> dryPoints;
        for (Spawn const* point : destination.allPoints)
            if (!point->underwater)
                dryPoints.push_back(point);

        std::vector<Spawn const*> const& chosen = ExploreHubPointsFor(dryPoints, destination.allPoints);
        return chosen;
    }

    void TestEligibility()
    {
        CHECK(ExploreSpawnEligible(true, true, 5));
        CHECK(ExploreSpawnEligible(true, true, 0));     // bit 0 is a real exploration bit on ForeverCore
        CHECK(ExploreSpawnEligible(true, true, 32767));
        CHECK(!ExploreSpawnEligible(false, true, 5));   // invalid coordinates
        CHECK(!ExploreSpawnEligible(true, false, 5));   // no area row for the point
        CHECK(!ExploreSpawnEligible(true, true, -1));   // the area cannot be explored
    }

    void TestBuilder()
    {
        std::vector<Spawn> const spawns =
        {
            { 12, 5, true, true, false },   // accepted, dry
            { 12, 5, true, true, true },    // accepted, same area, underwater
            { 15, -1, true, true, false },  // rejected: the area carries no exploration bit
            { 12, 5, false, true, false },  // rejected: invalid point
            { 12, 5, true, false, false },  // rejected: no area row
            { 40, 0, true, true, true },    // accepted: bit 0, all points underwater
            { 40, 0, true, true, true },    // accepted, same area
        };

        std::map<std::uint32_t, Destination> const destinations = BuildDestinations(spawns);

        CHECK(destinations.size() == 2);
        CHECK(destinations.count(12) == 1);
        CHECK(destinations.count(40) == 1);
        CHECK(destinations.count(15) == 0);     // no exploration bit, no destination
        CHECK(destinations.at(12).areaId == 12);
        CHECK(destinations.at(40).areaId == 40);

        // Every accepted spawn of an area shares the one destination; rejected spawns are absent from every point list.
        CHECK(destinations.at(12).allPoints.size() == 2);
        CHECK(destinations.at(40).allPoints.size() == 2);
        for (auto const& [areaId, destination] : destinations)
            for (Spawn const* point : destination.allPoints)
                CHECK(point->areaId == areaId);

        CHECK(&spawns[1] == destinations.at(12).allPoints[1]);
        CHECK(&spawns[5] == destinations.at(40).allPoints[0]);
        CHECK(&spawns[6] == destinations.at(40).allPoints[1]);

        // One hub per destination: two areas with two points each still make two hubs, never one per point.
        std::size_t hubs = 0;
        for (auto const& [areaId, destination] : destinations)
        {
            std::vector<Spawn const*> const hubPoints = HubPoints(destination);
            CHECK(!hubPoints.empty());
            for (Spawn const* point : hubPoints)
                CHECK(point->areaId == areaId);
            ++hubs;
        }
        CHECK(hubs == destinations.size());
        CHECK(hubs == 2);
    }

    void TestHubPointChoice()
    {
        Spawn const dry{ 12, 5, true, true, false };
        Spawn const wet{ 12, 5, true, true, true };
        Spawn const wetOnly1{ 40, 0, true, true, true };
        Spawn const wetOnly2{ 40, 0, true, true, true };

        // Some dry points: the hub averages only those, so a lake or a river spawn does not drag the node into the water.
        Destination mixed;
        mixed.allPoints = { &wet, &dry };
        std::vector<Spawn const*> const mixedHub = HubPoints(mixed);
        CHECK(mixedHub.size() == 1);
        CHECK(mixedHub.front() == &dry);

        // No dry point: the hub still uses every point, so the area is not dropped from the graph.
        Destination underwater;
        underwater.allPoints = { &wetOnly1, &wetOnly2 };
        std::vector<Spawn const*> const underwaterHub = HubPoints(underwater);
        CHECK(underwaterHub.size() == 2);
        CHECK(underwaterHub[0] == &wetOnly1);
        CHECK(underwaterHub[1] == &wetOnly2);

        // The helper picks the dry list whenever there is one and the full list otherwise.
        std::vector<Spawn const*> const dryList = { &dry };
        std::vector<Spawn const*> const allList = { &wet, &dry };
        std::vector<Spawn const*> const emptyList;
        CHECK(&ExploreHubPointsFor(dryList, allList) == &dryList);
        CHECK(&ExploreHubPointsFor(emptyList, allList) == &allList);
    }
}

int main()
{
    TestEligibility();
    TestBuilder();
    TestHubPointChoice();

    std::printf("test_explore_destination_policy: %d checks passed\n", checks);
    return 0;
}
