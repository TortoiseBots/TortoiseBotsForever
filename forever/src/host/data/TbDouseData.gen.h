// GENERATED FILE: do not edit. Written by forever/tools/gen_data_tables.py from forever/data/raid/douse.csv.
// Regenerate after a CSV change: python3 forever/tools/gen_data_tables.py (--check fails while this is stale).
#pragma once

#include <cstddef>
#include <cstdint>

namespace tbdata
{
// The `raid douse` rows: the item a bot uses on the rune object, in file order (the preference). The module
// drops a row at boot when the item or the object is not in the core's stores, or the item has no on-use
// effect; `range` is how close the bot must already stand.
namespace douse
{
struct DouseRow
{
    std::uint32_t item;      // item_id
    std::uint32_t object;    // object_entry
    float range;             // range_yd
};

inline constexpr DouseRow kDouseRows[] = {
    { 22754u, 176951u, 5.0f },
    { 22754u, 176952u, 5.0f },
    { 22754u, 176953u, 5.0f },
    { 22754u, 176954u, 5.0f },
    { 22754u, 176955u, 5.0f },
    { 22754u, 176956u, 5.0f },
    { 22754u, 176957u, 5.0f },
    { 17333u, 176951u, 5.0f },
    { 17333u, 176952u, 5.0f },
    { 17333u, 176953u, 5.0f },
    { 17333u, 176954u, 5.0f },
    { 17333u, 176955u, 5.0f },
    { 17333u, 176956u, 5.0f },
    { 17333u, 176957u, 5.0f },
};
inline constexpr std::size_t kDouseRowCount = sizeof(kDouseRows) / sizeof(kDouseRows[0]);
}
}
