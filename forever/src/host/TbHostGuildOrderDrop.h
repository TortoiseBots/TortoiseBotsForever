#pragma once

// Creature-drop sources of guild Farm orders: the boot-time index from
// creature_loot_template, the farm planner's view of it and the verdict the
// zone dwell asks (ai::GuildOrderDropMobFor on ForeverCore).
//
// A drop order has no profession gate: the bot kills the creatures of a
// planned zone and loots their bodies. The item must be a trade good at a
// real chance, the creature must be a solo-farmable rank, and its classic
// level must not sit more than two levels above the bot.
//
// World thread only: the index is built once at boot, and the verdict is read
// on a bot tick (memory only, no database access there).
#include <cstdint>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class Player;

namespace tbhost
{
namespace guild_order_drop
{

// One creature whose body loot can yield the order item.
struct DropSource
{
    std::uint32_t entry = 0;   // creature template entry
    std::uint32_t level = 0;   // creature max level
    float chance = 0.0f;       // best chance of the item per kill, percent
};

// One pass over creature_template_difficulty (DifficultyID 0, LootID != 0)
// and creature_loot_template, references expanded through
// reference_loot_template. Quest-required rows, elite/rare-elite ranks and
// items that are not trade goods are left out, as are chances below the
// creature-drop floor. Called from the farm source index; idempotent, so
// whichever caller runs first builds it. An unavailable world database or
// table leaves the index empty, which makes every query answer "not a drop
// source".
void LoadDropSources();

// A copy of the item's drop sources, empty when no creature's body yields it.
// Safe to hold while the caller walks spawn data; the live index stays behind
// its lock.
std::unordered_map<std::uint32_t, std::vector<DropSource>> DropSourcesSnapshot();

// The items an excluded-rank creature (elite, rare-elite, boss) can drop. A
// farm plan that finds no usable source reads `elite` for these instead of
// `nosource`; the same boot pass fills it.
std::unordered_set<std::uint32_t> EliteDropItemsSnapshot();

// True when the creature entry can yield the bot's Working Farm order item by
// killing and looting it: the item is in the entry's body loot and the mob is
// within the bot's level gate. Also the narrow gate the farm zone dwell asks
// (ai::GuildOrderDropMobFor).
bool DropMobFor(Player* bot, std::uint32_t creatureEntry);

} // namespace guild_order_drop
} // namespace tbhost
