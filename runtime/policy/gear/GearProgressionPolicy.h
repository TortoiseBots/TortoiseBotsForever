#pragma once

// Milestone gear for a level-60 pool bot that plays with a real player
// (`AiPlayerbot.GearProgressionSystem.Enable`, off by default; the action is
// `update gear`). The table lives in `forever/data/gear/progression.csv` and is
// shipped as `AiPlayerbot.GearProgressionSystem.<phase>.<class>.<spec>.<slot>`
// keys; each phase is one item-level band of the master's gear.
//
// Pure and core-free, so tools/test_gear_progression_policy.cpp includes it
// directly.

#include <array>
#include <cstdint>

namespace TortoiseBots
{
namespace gear
{

inline constexpr std::uint32_t kGearProgressionPhases = 6;
inline constexpr std::uint32_t kGearProgressionLevel = 60;

struct GearProgressionBand
{
    std::uint32_t minItemLevel = 0;
    std::uint32_t maxItemLevel = 0;
};

using GearProgressionBands = std::array<GearProgressionBand, kGearProgressionPhases>;

// The band an item level belongs to. An item level below the first band or at
// or above the last one's ceiling stays in the first or last phase, so a very
// well geared master still gets the top set instead of phase 0.
inline std::uint8_t GearProgressionPhase(std::uint32_t itemLevel, GearProgressionBands const& bands)
{
    for (std::uint8_t phase = 0; phase < kGearProgressionPhases; ++phase)
        if (itemLevel >= bands[phase].minItemLevel && itemLevel < bands[phase].maxItemLevel)
            return phase;
    if (itemLevel < bands.front().minItemLevel)
        return 0;
    return static_cast<std::uint8_t>(kGearProgressionPhases - 1);
}

// Who the milestone table may dress: a pool bot, not a hire and not a bot a
// player claimed, with a live real-player master it is grouped with, at the
// level the table is built for. `enabled` is GearProgressionSystem.Enable and
// `progressive` is RandomGearProgression.
inline bool GearProgressionEligible(bool enabled, bool progressive, bool poolBot, bool hired, bool claimed,
    bool realPlayerMaster, bool groupedWithMaster, std::uint32_t level)
{
    return enabled && progressive && poolBot && !hired && !claimed
        && realPlayerMaster && groupedWithMaster && level >= kGearProgressionLevel;
}

// A recorded `.bot autogear ... ilvl=<n>` pin holds: the milestone pass never
// puts an item above the cap on the bot.
inline bool GearProgressionItemAllowed(std::uint32_t itemLevel, std::uint32_t ilvlCap)
{
    return ilvlCap == 0 || itemLevel <= ilvlCap;
}

} // namespace gear
} // namespace TortoiseBots
