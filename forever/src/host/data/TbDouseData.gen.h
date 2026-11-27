// GENERATED FILE: do not edit. Written by forever/tools/gen_data_tables.py from forever/data/raid/douse.csv.
// Regenerate after a CSV change: python3 forever/tools/gen_data_tables.py (--check fails while this is stale).
#pragma once

#include <cstddef>
#include <cstdint>

namespace tbdata
{
// The `raid douse` rows: the item a bot uses on the rune object, in file order (the preference). The module
// drops a row at boot when the item or the object is not in the core's stores, or the item has no on-use
// effect; `range` is how close the bot must already stand, and `runeData` is the owning instance script's
// own completion record for the rune.
namespace douse
{
struct DouseRow
{
    std::uint32_t item;      // item_id
    std::uint32_t object;    // object_entry
    float range;             // range_yd
    std::uint32_t runeData;  // rune_data
};

// The instance script (InstanceScript::GetHeader) that owns the runeData ids. In another instance's script the
// same ids are that script's data, so no rune is read or doused there.
inline constexpr char const* kDouseInstanceHeader = "CMC";

inline constexpr DouseRow kDouseRows[] = {
    { 22754u, 176951u, 5.0f, 16u },
    { 22754u, 176952u, 5.0f, 17u },
    { 22754u, 176953u, 5.0f, 18u },
    { 22754u, 176954u, 5.0f, 19u },
    { 22754u, 176955u, 5.0f, 20u },
    { 22754u, 176956u, 5.0f, 21u },
    { 22754u, 176957u, 5.0f, 22u },
    { 17333u, 176951u, 5.0f, 16u },
    { 17333u, 176952u, 5.0f, 17u },
    { 17333u, 176953u, 5.0f, 18u },
    { 17333u, 176954u, 5.0f, 19u },
    { 17333u, 176955u, 5.0f, 20u },
    { 17333u, 176956u, 5.0f, 21u },
    { 17333u, 176957u, 5.0f, 22u },
};
inline constexpr std::size_t kDouseRowCount = sizeof(kDouseRows) / sizeof(kDouseRows[0]);
}
}
