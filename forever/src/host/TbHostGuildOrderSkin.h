#pragma once

// Skinning sources of guild Farm orders: the boot-time index from skinning_loot_template, the
// farm planner's view of it and the verdict the loot stack and the loot window ask
// (ai::GuildOrderSkinMobFor on ForeverCore).
//
// A skin order's mob must first lose its body loot: the Skinning cast is refused while the corpse
// still holds any (Spell::CheckCast, SPELL_EFFECT_SKINNING). This gate is what lets the bot queue
// and take the grey loot of a Working skin order's mobs, and nothing else.
//
// World thread only: the index is built once at boot, and the verdict is read on a bot tick
// (memory only, no database access there).
#include <cstdint>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class Player;

namespace tbhost
{
namespace guild_order_skin
{

// One creature whose skin loot can yield the order item.
struct SkinSource
{
    std::uint32_t entry = 0;   // creature template entry
    std::uint32_t reqSkill = 0; // Skinning value its level asks for
    std::uint32_t level = 0;   // creature max level
    float chance = 0.0f;       // best chance of the item per skin, percent
};

// One pass over creature_template_difficulty (DifficultyID 0, SkinLootID != 0) and
// skinning_loot_template, references expanded through reference_loot_template. Called from the
// order store at boot and from the farm source index; idempotent, so whichever runs first builds
// it. An unavailable world database or table leaves the index empty, which makes every query
// answer "not a skin source".
void LoadSkinSources();

// A copy of the item's skin sources, empty when no creature's skin yields it. Safe to hold while
// the caller walks spawn data; the live index stays behind its lock.
std::unordered_map<std::uint32_t, std::vector<SkinSource>> SkinSourcesSnapshot();

// The items an excluded-rank creature (elite, rare-elite, boss) can be skinned
// for. A farm plan that finds no usable source reads `elite` for these
// instead of `nosource`; the same boot pass fills it.
std::unordered_set<std::uint32_t> EliteSkinItemsSnapshot();

// True when the creature entry can yield the bot's Working Farm order item by skinning: the item
// is in the entry's skin loot and the bot's Skinning skill covers the mob's level. Also the narrow
// gate the loot stack and the loot window use (ai::GuildOrderSkinMobFor).
bool SkinMobFor(Player* bot, std::uint32_t creatureEntry);

} // namespace guild_order_skin
} // namespace tbhost
