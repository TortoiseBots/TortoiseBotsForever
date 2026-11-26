// The pool's day rhythm, host side: the world's clock, the real players a bot may not vanish in front of, the busy fact, the
// departures (walk to an inn or out of sight before logging out) and the stored logout points the next login is gated on.
//
// The decisions are ai/playerbot/policy/world/PoolDayRhythmPolicy.h; this file only gathers world state and drives
// MotionMaster. World thread only, no DB access; the inn index is one pass over the core's creature store, built once.
#pragma once

#include <cstdint>

#include "ai/playerbot/policy/world/PoolDayRhythmPolicy.h"

class ObjectGuid;
class Player;

namespace TortoiseBots
{
namespace pool
{
namespace dayrhythm
{

// `TortoiseBots.Pool.DayRhythm*` re-read on `.reload config`; the inn index is never rebuilt by a reload.
void Configure(world::DayRhythmSettings const& settings);
world::DayRhythmSettings const& Settings();

// Server local time, or the GM test pin (`.tb pool rhythm hour <n>`; -1 = no pin, and the pin is in memory only).
void LocalHourMinute(std::uint32_t& hour, std::uint32_t& minute);
void PinHour(int hour);
int PinnedHour();

// Once per scheduler pass, before a login or a departure asks: the snapshot of every real player in the world.
void BeginPass();

// Straight-line distance (three dimensions) to the nearest real player on that map and instance; -1 when there is none.
float NearestRealPlayerYd(std::uint32_t mapId, std::uint32_t instanceId, float x, float y, float z);
bool AnyWatcher(Player* bot);

// Grouped, trading, in an instance, queueing, on a flight, in the dungeon finder, or in an active errand: the pool leaves it.
bool Busy(Player* bot);

// Starts a departure. False = log the bot out where it stands (nobody near, it is in a tavern, or no path is worth it);
// true = a walk began and `TickDeparture` owns it from here.
bool BeginDeparture(Player* bot, std::int64_t nowMs);
world::DepartureStep TickDeparture(Player* bot, std::int64_t nowMs);
void EndDeparture(ObjectGuid guid);
// The walk's destination, for the log line: an inn or cover, and how far the bot still has to go.
bool DepartureDestinationIsInn(Player const* bot);
std::uint32_t DepartureDistanceYd(Player const* bot);
// The engine pause gate: an errand walk and a departure walk both stop the brain's turn.
bool HasActiveDeparture(Player const* bot);
std::uint32_t Walking();

// The point a bot logged out at, in memory only (a restart forgets it, by design: the arrival gate then passes).
void NoteLogoutPoint(Player* bot);
bool ArrivalAllowed(std::uint64_t guid);
void Forget(std::uint64_t guid);

} // namespace dayrhythm
} // namespace pool
} // namespace TortoiseBots
