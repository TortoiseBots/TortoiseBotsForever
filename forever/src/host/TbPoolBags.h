#pragma once

// The four bag slots of pool bots and hired companions.
//
// Baseline (owner's contract): every bag slot is filled, a plain bag holds
// sixteen slots or more, a hunter's one ammo slot holds the quiver/ammo pouch
// that matches its ranged weapon, and a bag is upgraded when the bot's level
// unlocks a bigger one. The pure picker is runtime/PoolBagPolicy.h; this is the
// live half. Only pool bots and hired companions are touched: never a real
// player's bags and never an owned alt's.

#include <cstdint>

class Player;

namespace TortoiseBots
{
namespace poolbags
{

// The item cache (plain bags and ammo bags from the loaded item store). Built
// once at world start; Sync builds it lazily if the store was not ready then.
void BuildCatalog();

// Fills and upgrades the bot's bag slots. Returns how many items were
// equipped. `why` labels the log line ("login", "level", "audit").
std::uint32_t Sync(Player* bot, char const* why);

} // namespace poolbags
} // namespace TortoiseBots
