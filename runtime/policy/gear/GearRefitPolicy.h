#pragma once

// How a bot was last geared, and what an explicit spec or talent change does about it.
//
// A bot geared with a curated hire kit wears that kit; a pool pass under an item-level cap wears what the cap allows.
// Without a record an explicit change keeps the old behaviour: a random-pool bot re-scores its gear, everyone else keeps
// what it wears. The record is what stops a protection bot geared in its kit from coming back out of a respec in pool
// gear (two one-handers and an empty ring).
//
// Pure policy: no core/engine headers, unit-tested standalone by forever/tools/test_gear_refit_policy.cpp.

#include <cstdint>

namespace TortoiseBots
{

// The last gear pass recorded for a bot.
//   tier     0 = random pool, 1.. = curated hire kit at that tier
//   ilvlCap  0 = no cap of its own (the mode's own ceiling applies)
struct GearMode
{
    std::uint8_t tier = 0;
    std::uint32_t ilvlCap = 0;
};

enum class GearRefit : std::uint8_t
{
    None,        // no explicit change, or nothing this module may re-gear
    Pool,        // pool pass, the same rules as a pool seed or top-up
    PoolWithCap, // pool pass under the recorded item-level cap
    Kit,         // curated hire kit at the recorded tier (and cap)
};

// explicitChange  the player asked for a spec or a talent build, not the autonomous level-up convergence
// randomPoolBot   the bot belongs to the random pool (organic gear)
// hasMode         a gear-mode row exists for this bot
inline GearRefit DecideGearRefit(bool explicitChange, bool randomPoolBot, bool hasMode, GearMode const& mode)
{
    if (!explicitChange)
        return GearRefit::None;
    if (hasMode)
    {
        if (mode.tier > 0)
            return GearRefit::Kit;
        if (mode.ilvlCap > 0)
            return GearRefit::PoolWithCap;
        return GearRefit::Pool;
    }
    return randomPoolBot ? GearRefit::Pool : GearRefit::None;
}

} // namespace TortoiseBots
