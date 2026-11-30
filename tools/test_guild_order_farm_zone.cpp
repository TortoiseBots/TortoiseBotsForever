// Standalone test for the guild farm-zone pick and its move-on rules
// (runtime/GuildOrderSourcesPolicy.h and runtime/GuildOrderGiveUpPolicy.h).
// No core, no DB: feeds the policies plain zones and counters.
#include "../runtime/GuildOrderGiveUpPolicy.h"
#include "../runtime/GuildOrderSourcesPolicy.h"

#include <cstdio>

using namespace TortoiseBots::GuildOrders;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { ++failures; std::printf("FAIL line %d: %s\n", __LINE__, #cond); } } while (0)

static FarmZone Zone(uint32_t zoneId, bool onBotMap, double score = 1.0)
{
    FarmZone zone;
    zone.zoneId = zoneId;
    zone.onBotMap = onBotMap;
    zone.score = score;
    return zone;
}

int main()
{
    // ---- the pick ----
    // A listed zone moves to the one after it and wraps at the end.
    CHECK(NextZonePick(true, 0, 0, 3) == 1);
    CHECK(NextZonePick(true, 1, 0, 3) == 2);
    CHECK(NextZonePick(true, 2, 0, 3) == 0);
    // A cleared zone (farm rule moved it, or it ran dry) resumes at the
    // stored index the move left behind.
    CHECK(NextZonePick(false, 0, 1, 3) == 1);
    CHECK(NextZonePick(false, 0, 3, 3) == 0);
    // A one-zone plan keeps the zone; an empty one has nothing to pick.
    CHECK(NextZonePick(true, 0, 0, 1) == 0);
    CHECK(NextZonePick(false, 0, 0, 0) == 0);

    // ---- move-on rules ----
    // A zone is left after three consecutive failed searches there.
    CHECK(!SearchFailsMoveZone(2));
    CHECK(SearchFailsMoveZone(3));

    // Three deaths in the zone, or an hour without a new item, move it.
    CHECK(ClassifyZoneMove(0, 0) == ZoneMoveTrigger::None);
    CHECK(ClassifyZoneMove(kZoneMoveWorkedSeconds - 1, 2) == ZoneMoveTrigger::None);
    CHECK(ClassifyZoneMove(0, kZoneMoveDeaths) == ZoneMoveTrigger::Deaths);
    CHECK(ClassifyZoneMove(kZoneMoveWorkedSeconds, 0) == ZoneMoveTrigger::NoProgress);

    // ---- outgrown zone ----
    CHECK(!FarmZoneOutgrown(0, 60));              // unknown level never moves
    CHECK(!FarmZoneOutgrown(10, 15));             // exactly the margin: still worked
    CHECK(FarmZoneOutgrown(10, 15 + 1));          // past the margin: the bot has outgrown it
    CHECK(!FarmZoneOutgrown(30, 35));
    CHECK(FarmZoneOutgrown(30, 40));

    // ---- cross-sea filter ----
    {
        std::vector<FarmZone> zones{ Zone(1, false), Zone(2, true), Zone(3, false), Zone(4, true) };
        DropCrossSeaFarmZones(zones);
        CHECK(zones.size() == 2);
        CHECK(zones[0].zoneId == 2);
        CHECK(zones[1].zoneId == 4);
    }
    {
        // With no zone on the bot's map the plan is left alone (the caller
        // refuses the trip, it does not silently empty the plan).
        std::vector<FarmZone> zones{ Zone(1, false), Zone(2, false) };
        DropCrossSeaFarmZones(zones);
        CHECK(zones.size() == 2);
    }
    {
        // A same-map plan keeps every zone, order untouched.
        std::vector<FarmZone> zones{ Zone(5, true), Zone(6, true) };
        DropCrossSeaFarmZones(zones);
        CHECK(zones.size() == 2);
        CHECK(zones[0].zoneId == 5);
    }

    if (failures)
        std::printf("%d farm-zone checks failed\n", failures);
    return failures ? 1 : 0;
}
