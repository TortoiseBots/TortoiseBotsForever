// Standalone test for runtime/GuildOrderAuctionTravelPolicy.h: the counter a
// guild order's auction leg travels to when no auctioneer stands in reach.
// No core, no DB: feeds the rule plain spawn rows.
#include "runtime/GuildOrderAuctionTravelPolicy.h"

#include <cstdio>

using namespace TortoiseBots::GuildOrders;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { ++failures; std::printf("FAIL line %d: %s\n", __LINE__, #cond); } } while (0)

// The core's FactionTemplateEntry::FactionGroup bits.
static constexpr uint32_t kAlliance = 2;
static constexpr uint32_t kHorde = 4;

int main()
{
    std::vector<AuctioneerSpawn> const spawns =
    {
        { 0, 2, -8824.0f, 666.0f, 97.0f, 0.0f, kAlliance },   // Stormwind, Alliance house
        { 0, 2, -4968.0f, -918.0f, 505.0f, 0.0f, kAlliance },  // Ironforge, Alliance house
        { 1, 2, 9857.0f, 2343.0f, 1322.0f, 0.0f, kAlliance },  // Darnassus, Alliance house
        { 1, 6, 1668.0f, -4464.0f, 20.0f, 0.0f, kHorde },      // Orgrimmar, Horde house
        { 0, 7, -14446.0f, 448.0f, 4.0f, 0.0f, 0 },            // Booty Bay, goblin house
    };

    // No spawn of the bot's house at all: the leg does not travel.
    CHECK(!NearestAuctioneerSpawn({}, 0, 2, kAlliance, 0.0f, 0.0f));
    // The Horde house has no spawn on the Eastern Kingdoms: the leg crosses.
    {
        auto const pick = NearestAuctioneerSpawn(spawns, 0, 6, kHorde, -8800.0f, 600.0f);
        CHECK(pick && spawns[*pick].mapId == 1);
        CHECK(pick && spawns[*pick].x == 1668.0f);
    }

    // A counter on the bot's own map wins over a nearer one across the sea.
    {
        auto const pick = NearestAuctioneerSpawn(spawns, 1, 2, kAlliance, 9000.0f, 2300.0f);
        CHECK(pick && spawns[*pick].mapId == 1);
        CHECK(pick && spawns[*pick].x == 9857.0f);
    }

    // Within the map, the nearest of the bot's house wins (a goblin house in
    // between is never picked for a faction bot).
    {
        auto const pick = NearestAuctioneerSpawn(spawns, 0, 2, kAlliance, -8800.0f, 600.0f);
        CHECK(pick && spawns[*pick].x == -8824.0f);
        auto const other = NearestAuctioneerSpawn(spawns, 0, 2, kAlliance, -4900.0f, -900.0f);
        CHECK(other && spawns[*other].x == -4968.0f);
    }

    // No spawn on the bot's map: the nearest of the house anywhere is used.
    {
        auto const pick = NearestAuctioneerSpawn(spawns, 1, 2, kAlliance, -8800.0f, 600.0f);
        CHECK(pick && spawns[*pick].mapId == 1);
    }

    // A shared (cross-faction) house does not fly a bot into a hostile city:
    // the enemy faction's counters are skipped, a neutral one stays open.
    {
        auto const pick = NearestAuctioneerSpawn(spawns, 0, 7, kAlliance, -14400.0f, 400.0f);
        CHECK(pick && spawns[*pick].x == -14446.0f); // goblin: neutral, open to both
        // The Alliance house holds no spawn a Horde bot may stand in.
        CHECK(!NearestAuctioneerSpawn(spawns, 1, 2, kHorde, 9000.0f, 2300.0f));
    }

    // A house id nothing carries (the caller could not resolve the market
    // house) answers none instead of walking a bot to a stranger's counter.
    CHECK(!NearestAuctioneerSpawn(spawns, 0, 0, kAlliance, 0.0f, 0.0f));

    if (failures)
    {
        std::printf("%d check(s) failed\n", failures);
        return 1;
    }
    std::printf("PASS: test_guild_order_auction_travel\n");
    return 0;
}
