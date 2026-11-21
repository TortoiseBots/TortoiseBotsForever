// S3 (throws and falls): the decision half of the host's thrown-flight watcher. Core-free: it sees only the
// movement generator's type, the spline's state and the bot's z, so forever/tools/test_thrown.cpp compiles it
// with a bare g++.
//
// One State per bot. Observe() is called every world tick for every bot in the world: a flight starts when the
// bot's current movement generator is EFFECT_MOTION and its spline is not done, and ends on the first later tick
// where either is no longer true. The landing is reported exactly once; the apex is the highest z seen during the
// flight (the server's own rule, Player::UpdateFallInformationIfNeed).
#pragma once

#include <cstdint>

namespace TortoiseBots
{
namespace kb
{
enum class Kind : uint8_t
{
    None,     // not flying, nothing to do
    Start,    // the flight began this tick
    Flying,   // still in the air: keep the engine's wait out
    Land      // the flight ended this tick: fall damage from apexZ to landZ
};

struct State
{
    bool flying = false;
    bool landed = true;          // a Land is reported once and then the state is quiet until the next Start
    float apexZ = 0.0f;          // highest z of the flight, start included
    uint32_t jumpUntilMs = 0;    // absolute ms the engine's IsJumping must hold; only raised, never lowered
};

struct Step
{
    Kind kind = Kind::None;
    float apexZ = 0.0f;
    float landZ = 0.0f;
    uint32_t jumpUntilMs = 0;
};

// effectMotion: the current movement generator is EFFECT_MOTION_TYPE (a knockback or another core flight).
// splineDone: the movespline is absent or Finalized(). z: the bot's current z. remainingMs: the spline's remaining
// duration (0 when there is none). The engine is held off for the flight plus one second (the legacy knockback
// wait); a refresh may extend that deadline but never shorten it.
inline Step Observe(State& state, bool effectMotion, bool splineDone, float z, uint32_t nowMs, uint32_t remainingMs)
{
    Step step;
    bool const flyingNow = effectMotion && !splineDone;
    if (flyingNow)
    {
        bool const start = !state.flying;
        if (start)
        {
            state.flying = true;
            state.landed = false;
            state.apexZ = z;
            state.jumpUntilMs = nowMs + remainingMs + 1000;
        }
        else
        {
            if (z > state.apexZ)
                state.apexZ = z;
            uint32_t const until = nowMs + remainingMs + 1000;
            if (int32_t(until - state.jumpUntilMs) > 0)
                state.jumpUntilMs = until;
        }
        step.kind = start ? Kind::Start : Kind::Flying;
        step.apexZ = state.apexZ;
        step.landZ = z;
        step.jumpUntilMs = state.jumpUntilMs;
        return step;
    }

    if (state.flying && !state.landed)
    {
        state.flying = false;
        state.landed = true;
        step.kind = Kind::Land;
        step.apexZ = state.apexZ;
        step.landZ = z;
        step.jumpUntilMs = state.jumpUntilMs;
    }
    return step;
}
}
}
