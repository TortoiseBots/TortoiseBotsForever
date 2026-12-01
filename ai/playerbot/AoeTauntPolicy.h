#pragma once

// Gate for the tank AoE taunts (Challenging Shout 1161, Challenging Roar 5209): 10-minute cooldowns, so they fire only
// for a real loose-add emergency, never for a pack the tank already holds. Pure rule, no engine types: the callers
// (LooseAddsNearTrigger, both area-taunt cast-time checks) translate game state into plain inputs.

namespace ai
{
    constexpr float kAoeTauntRadiusYd = 10.0f;     // Challenging Shout/Roar radius index 13
    constexpr unsigned kAoeTauntMinLooseAdds = 3;  // one Taunt fixes one or two

    struct LooseAddCandidate
    {
        bool victimIsGroupPlayer = false; // victim is the bot, its master or a group member
        bool victimIsTank = false;        // the tank already holds it: no taunt needed
        float distanceToBot = 0.0f;       // distance from the bot
    };

    // A candidate counts when a group member (never a tank) is hit and the mob is inside the shout radius.
    inline bool CountsAsLooseAdd(LooseAddCandidate const& candidate)
    {
        return candidate.victimIsGroupPlayer && !candidate.victimIsTank &&
            candidate.distanceToBot <= kAoeTauntRadiusYd;
    }

    inline bool ShouldAoeTaunt(unsigned looseInReach) { return looseInReach >= kAoeTauntMinLooseAdds; }
}
