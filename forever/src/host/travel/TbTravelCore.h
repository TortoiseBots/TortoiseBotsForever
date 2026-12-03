#pragma once

#include <cstdint>
#include <set>
#include <vector>

#include "DatabaseEnv.h"
#include "playerbot/TravelMgr.h"
#include "playerbot/strategy/values/QuestValues.h"
#include "playerbot/strategy/values/TravelValues.h"
#include "runtime/GuildOrderAuctionTravelPolicy.h"

// The travel destination data ForeverCore builds for itself from the core's stores and the module's own SQL, the module's
// fishing rows, and the travel-graph load. The engine reads them from here; the compat pair of the port days forwards to it.
namespace tbhost
{
namespace travel
{

// entry -> questId -> purpose flag, from creature/gameobject quest starters and enders (classic quests only).
ai::EntryQuestRelationMap const& QuestRelations();

// entry -> every spawn position of that entry (creatures positive, game objects negative), area resolved once at boot.
ai::EntryGuidps const& SpawnIndex();
void ReleaseSpawnIndex();

// entry -> the purposes the template can serve: grind, town, vendor, repair, trainer, auction house, mail, boss, gather,
// spell focus.
ai::EntryTravelPurposeMap const& PurposeMap();

// The maps that hold an auctioneer spawn, built with the purpose map (the AH buyer need reads it instead of rebuilding
// the spawn index after the boot build released it).
std::set<uint32> const& AuctionHouseMaps();

// The auctioneer spawns a guild order's auction leg can travel to, tagged with
// the house each sells in. Built in the same pass as the purpose map, before
// the spawn index is released: a bot with an order and no counter in reach
// flies to the nearest one of its house.
std::vector<TortoiseBots::GuildOrders::AuctioneerSpawn> const& AuctionHouseSpawns();

// The spawn's top level from the classic level table (an entry without a row is unknown, above every level window).
int32 CreatureMaxLevel(uint32 entry);

// Does the creature's gossip offer the guild bank?
bool GuildBankerGossip(CreatureTemplate const* info);

// Loads the shipped node store and the generated path cache, and saves the graph when the generator ran.
void LoadGraph();

// The area's fishing requirement, read like ObjectMgr::GetFishingBaseSkillLevel but without the core's error line for a
// sub-area without its own row (the normal case here, the loader asks for every fish spot).
int32 FishingBaseSkill(uint32 areaId);

// A fish row's stored classic area FLAG as the area id this core's positions carry (WorldPosition::GetAreaFlag).
uint32 AreaIdOfStoredFishFlag(int16 flag, uint32 mapId);
int32 StoredFishAreaKey(int32 storedFlag, uint32 mapId);
uint32 FishingZoneOf(ai::AsyncGuidPosition const& pos);

// A module world-database read through the schema guard: a missing table or column answers no rows, never an abort. The
// flag is set when the guard refused the query because the table or a named column does not exist.
QueryResult WorldQuery(char const* sql, bool* schemaMissing = nullptr);

} // namespace travel
} // namespace tbhost
