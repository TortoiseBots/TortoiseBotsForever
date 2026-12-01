#pragma once

// The gathering node search (issue #302). The gather need's probe runs it in the background (PurposeNeeded,
// host/TbHostTravelPurposes.cpp); the chooser's request for the two gather purposes (RequestTravelTargetAction::Execute)
// walks from that same collected result (GatherCandidates), so the need is never raised for a search the chooser answers
// differently, and no gather search ever runs on a bot's thread.

#include "playerbot/DeathClusterPolicy.h"
#include "playerbot/GatherSpotPolicy.h"
#include "playerbot/TravelMgr.h"
#include "playerbot/strategy/values/TravelValues.h"

#include <array>
#include <cstdint>
#include <vector>

class Player;

namespace tbhost
{
namespace travel
{

// What one background node search hands back.
struct GatherSearchResult
{
    ai::PartitionedTravelList found;                    // the nearest kGatherSpawnsPerEntry passing spawns of each node
    ai::TravelPointList nearest;                        // the collection's walk: every spawn of `found`, nearest first
                                                        // (prepared here, not on the bot's thread; review of a024157fd)
    std::vector<ai::WorldPosition const*> missingArea;  // spawns not judged for want of a kept area key (TbSpawnAreaKeys.h),
                                                        // the kGatherAreaMissMax nearest
};

// What the bot's thread hands the worker besides its travel info (adversarial review of 718013e82, medium 2): a copy of
// its empty-spot memory with the time it was taken, and its sight, so the search can skip remembered spawns and keep
// spawns beyond sight apart (TbGatherTripPlan.h PickSpawns).
struct GatherSearchMemory
{
    std::array<ai::DeathAvoidSpot, ai::kEmptyGatherSpots> emptySpots{};
    // The bot's errand parks when it asked (review of 8907ec633): a parked node never takes a place in the bounded walk,
    // so parked nodes cannot fill it and hide a usable one farther away. The collection still rechecks the live parks.
    std::array<ai::ErrandPark, ai::kErrandParkSlots> errandParks{};
    // The bot's death-spot memory when it asked (review of 2de4d5ef8): a spawn the pick refuses as a death spot never
    // takes a kept place.
    std::array<ai::DeathAvoidSpot, ai::kDeathAvoidSpots> deathSpots{};
    // Every spawn the pick refused at its route or navmesh gate while the bot stayed here (sorted; spawns are static):
    // skipped before the cut, so each search reaches the next spawns (review of 42152385, TbGatherTripPlan.h
    // RefusalsStillHold). No fixed book: a full one evicted refusals and the same nearest spawns came back.
    std::vector<ai::WorldPosition const*> refused;
    // The pick's hostile-town refusal (review of a024157fd, medium 1), from a snapshot: the bot's team and faction
    // template (the check's answer depends on nothing else) and whether it applies (AvoidHostileTowns, masterless).
    bool avoidHostileTowns = false;
    Team team = TEAM_OTHER;
    uint32_t factionTemplateId = 0;
    // The grids (GridCoord ids, sorted) the bot's map had loaded around the bot when it asked (review of 80aa4eb3b): the
    // spawns handed back for an area read are taken from these only, so a loaded spawn is never crowded out by nearer
    // ones in unloaded grids (TbGatherTripPlan.h MissingOnLoadedGrids).
    std::vector<uint32_t> loadedGrids;
    uint32_t nowMs = 0;     // WorldTimer::getMSTime() when the copy was taken
    float sightYd = 0.0f;
};

// The node destinations (GetDestinations), the node rules once per node, then every spawn gated (the map, the window,
// the node's rules at that spawn and IsLocationLevelValid, both through the spawn's kept area key) and the nearest
// kGatherSpawnsPerEntry of each node kept, each under its own distance partition. Reads a snapshot, TravelMgr's static
// data and the kept area keys only, never the terrain: safe off the world thread.
GatherSearchResult GatherNodeSearch(ai::WorldPosition const& center, ai::PlayerTravelInfo const& info,
    uint32 purpose, float window, GatherSearchMemory const& memory);

// The probe's own collected candidates for this bot and purpose: what the chooser's gather request walks from, instead of
// a second search. Empty unless the gather need's answer is yes and its result still belongs to the bot's map, instance,
// session and position, and is young enough (TbGatherTripPlan.h ResultUsable). World thread (it reads the bot).
ai::PartitionedTravelList GatherCandidates(Player const* bot, uint32 purpose);

// The window both use: kGatherRequestWindowYd for a free bot without a real master, the old 10000 yd otherwise.
float GatherRequestWindow(bool masterless);

} // namespace travel
} // namespace tbhost
