#pragma once

// #24 host side: the table of real players the pool-share rule reads, and the rule itself. The decision is the core-free
// ai/playerbot/policy/world/PoolShareMobsPolicy.h; this layer keeps the table (once a second, from BotMgr::Update, world
// thread only) and fills the rule's facts from the core and from BotMgr.
//
// The engine asks Judge() from GrindTargetValue (the possible-targets loop and the idle fallback) through
// `PoolShareMobsSkipCompat` in forever/src/compat/TbCompat_W1.h, i.e. from the same world-thread pass: no lock is taken.
// Slice OFF: this file is not compiled (CMakeLists.txt globs host/TbHost*.cpp into the slice build only) and the compat
// answers false, so nothing changes.

#include "ai/playerbot/policy/world/PoolShareMobsPolicy.h"

#include <cstdint>
#include <map>
#include <tuple>
#include <vector>

class Player;
class Unit;

namespace ai
{
class TravelDestination;
class WorldPosition;
}

namespace tbhost
{
namespace sharemobs
{

// TravelMgr's PartitionedTravelList (strategy/values/TravelValues.h): range -> (destination, point, distance). Named here from
// forward declarations so the compat that the engine includes needs no engine header; the tuple holds pointers only.
using ShareMobsTravelPoint = std::tuple<ai::TravelDestination*, ai::WorldPosition*, float>;
using ShareMobsTravelPoints = std::map<std::uint32_t, std::vector<ShareMobsTravelPoint>>;

// One pass of BotMgr::Update, every 1000 ms: it rebuilds the sampled row of at most ShareMobsPlayersPerTick online players
// (the pass continues on the next tick and drops the players it never saw at its end), then expires the Grind targets and
// gives up the quest objectives of at most ShareMobsBotsPerTick pool bots (also carried over). Every lookup goes through a
// spatial index of ShareMobsCellYd squares, so a mob or a quest site sees the players around it, never the online population.
// A player only counts as working a camp after ShareMobsWorkMinMs of fighting at one spot (the policy's WorkClock: the grace of
// a drink between pulls and the spot the fight began at are decided there), and a bot that stepped aside waits
// ShareMobsYieldCooldownMs (the policy's YieldLedger) and only leaves when another spawn point is free. The mob rule and the
// spot drop read an index of real players only; the quest-spot cap reads the one that holds the bots too. While the switch is off the tables are cleared at
// once and the default costs one branch a tick. The first pass takes a few ticks to fill; the live test turns the switch on two
// minutes before the player arrives.
void Tick(std::uint32_t diff);

// #24's mob rule for one candidate unit: None when the rule does not apply to this bot or this mob may be started,
// NearPlayer / QuestNearPlayer when it must not be (any reason but self-defence, which the attackers loop answers earlier).
// Proximity is not enough: inside the near ring the player must have the mob tagged, be working the camp, or hold the quest.
TortoiseBots::world::MobVerdict Judge(Player* bot, Unit* unit);

// A fresh Grind pick: the ranges a real player works are dropped, for a pool bot the rule applies to only (`points` is one
// pick's own list, on the bot's map; the instance is the bot's). Called right after TravelMgr::DropCrowdedGrindPoints.
void DropSpots(Player* bot, ShareMobsTravelPoints& points);

// Whether the objective (the quest's storage slot `objectiveIndex`, 0-3) is booked as given up by this bot right now.
// QuestObjectiveTravelDestination::IsActive answers false while it is, so the bot picks something else.
bool GivenUp(Player* bot, std::uint32_t questId, std::uint8_t objectiveIndex);

// The bot left the world: its give-up book goes with it (the guid is `ObjectGuid::GetCounter`).
void ForgetBot(std::uint64_t guidLow);

} // namespace sharemobs
} // namespace tbhost
