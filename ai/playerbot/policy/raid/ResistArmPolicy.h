// When the brain puts a resist set on and when it asks for it back (issue #20 round 2): the pure rules, with no core
// include (fully testable on the toolchain alone).
//
// The host (forever/src/host/TbResistGear.cpp) owns the swap, the hold and the characters store; these two answers only
// say whether the brain should ask at all, so the engine's rows do not knock on the host every tick with a question it
// would refuse. The facts come from the caller: `eligible` is the host's own "a host bot on a raid map in a group with a
// real player" (ResistGearEligibleCompat), and `listedBossInRange` is one look at the "nearest npcs" value for a boss of
// the data table inside TortoiseBots.RaidResistGear.Range.
//
// Tests: forever/tools/test_resist_gear_policy.cpp (ArmNeedsAListedBossInRangeAndNoHold, ReleaseWaitsForTheDelayAndTheBoss).
#pragma once

#include <cstdint>

namespace ai
{
// The set goes on before the pull only: out of combat and alive, never on top of a hold, only for a bot the host would
// accept, and only while a listed boss is already inside the arming range (the bot waits for the raid, it does not walk
// to a boss on its own).
inline bool MayArm(bool enabled, bool alive, bool inCombat, bool holding, bool eligible, bool listedBossInRange)
{
    return enabled && alive && !inCombat && !holding && eligible && listedBossInRange;
}

// The set comes off when its reason is gone: the bot stands on another map, or no listed boss has been alive inside the
// range for the release delay (`secondsSinceListedBoss` is 0 while one is in range). A wipe is not a release: the boss is
// still up, so the count never starts, and the raid goes back to the same fight. A dead or fighting bot waits: the hold
// is durable and the host retries when it can move.
inline bool ReleaseDue(bool holding, bool alive, bool inCombat, bool mapChanged,
    std::uint32_t secondsSinceListedBoss, std::uint32_t releaseSeconds)
{
    if (!holding || !alive || inCombat)
        return false;
    if (mapChanged)
        return true;
    return secondsSinceListedBoss >= releaseSeconds;
}
}
