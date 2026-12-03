#pragma once

// Guild Farm orders on an item that only fishing can yield: the boot-time fish
// source index and the verdict for a farm step that cannot gather or craft the
// item. The host fishing errand (TbHostFishing.cpp) works these orders.
//
// World thread only: the index is built once at order-store load, and the
// verdict is read on a bot tick (memory only, no database access there).
#include "runtime/GuildOrderContract.h"

#include <cstdint>
#include <optional>

class Player;

namespace tbhost
{
namespace guild_order_fish
{

// One pass over fishing_loot_template (open water) and the fishing-hole game
// object loot, references expanded through reference_loot_template. Called
// from guild_orders::LoadOrders at boot; an unavailable world database or
// table leaves the index empty, which makes every query answer "not fish".
void LoadFishingSources();

// True when fishing loot can yield the item in any zone. False before the
// index is built.
bool IsFishingSource(std::uint32_t itemId);

// True when a plain open-water cast (fishing_loot_template, rolled by the
// bobber's area) can yield the item at a useful chance. A fishing-hole-only
// item is not, and neither is a pool leftover a herb turns up in at 0.3 %:
// the host errand only fishes where the item really drops.
bool IsOpenWaterFishingSource(std::uint32_t itemId);

// Whether fishing in `areaId` can yield the item: its own loot row or an
// ancestor area's row sits at a useful chance, the chain the core rolls.
bool OpenWaterSourceArea(std::uint32_t itemId, std::uint32_t areaId);

// Lowest positive skill_fishing_base_level among the open-water zones that
// yield the item at a useful chance. 0 when no zone has a positive
// requirement (always reachable) or no open-water zone yields the item.
std::uint32_t MinFishingZoneSkill(std::uint32_t itemId);

// Whether this build can execute a fishing order at all: the host fishing
// errand walks to a fish location, casts, uses the bobber and takes the catch.
bool HostFishingAvailable();

// The reason a Farm order that can neither craft nor gather the item must end
// with, when the item is a fishing source. nullopt for anything else, so the
// caller keeps its normal no-source path.
std::optional<TortoiseBots::GuildOrders::OrderReason> ResolveFarmRefusal(Player* bot, std::uint32_t itemId);

} // namespace guild_order_fish
} // namespace tbhost
