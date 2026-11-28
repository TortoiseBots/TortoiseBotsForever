// The remembered gear mode per bot (runtime/policy/gear/GearRefitPolicy.h): what `.tb gear set`, `.bot autogear` and a
// hire provisioning pass last put on the bot, kept in `tortoise_bots_gear_mode` so a spec change after a restart refits
// the same mode. One small table read at startup, writes only on a gear pass, and one row per character guid.
#pragma once

#include "runtime/policy/gear/GearRefitPolicy.h"

#include <cstdint>

namespace TortoiseBots
{
namespace gear
{

// Loads every row once, at world start (after the characters database is up). A missing table is a valid empty state:
// every bot then keeps the old "no record" behaviour.
void LoadGearModes();

bool HasGearMode(std::uint32_t guidLow);
GearMode GearModeOf(std::uint32_t guidLow);

// Writes the row now in memory and queues the durable write. A pool-mode pass is recorded too (tier 0, cap 0): it is
// the fact that makes a later spec change re-gear instead of keeping the old spec's pieces.
void RememberGearMode(std::uint32_t guidLow, GearMode mode);

// Drops the row with its character. Synchronous: the guid is recycled, and a queued delete could land after a new
// character inherited the old mode.
void ForgetGearMode(std::uint32_t guidLow);

} // namespace gear
} // namespace TortoiseBots
