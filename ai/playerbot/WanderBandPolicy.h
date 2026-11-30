#pragma once

// The band a wandering bot keeps around its follow centre. The two radii are
// AiPlayerbot.WanderMinDistance and AiPlayerbot.WanderMaxDistance, read
// through the `can free move` value: past the far radius the bot walks back
// to its centre, between the radii it drifts, and within the near radius it
// stands still.
//
// Pure decision, no core includes, so tools/test_wander_band_policy.cpp can
// test it standalone; the triggers translate the two `can free move` answers
// into the arguments.

namespace ai
{
    enum class WanderBand
    {
        Near,
        Medium,
        Far
    };

    // Far is decided first so a radius pair written the wrong way round
    // (minimum above maximum) still puts a bot past the outer radius back on
    // its leash, and only one band is ever reported.
    inline WanderBand WanderBandFromFreeMove(bool canReachNear, bool canReachFar)
    {
        if (!canReachFar)
            return WanderBand::Far;
        return canReachNear ? WanderBand::Near : WanderBand::Medium;
    }
}
