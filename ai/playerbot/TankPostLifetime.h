#pragma once

#include <cstdint>

namespace ai
{
// Per-holder identity and wave lifetime. The slice owns GUID lookup and locking;
// this state machine never retains a core pointer across updates.
struct TankPostLifetime
{
    std::uint64_t latched = 0, bossGuid = 0;
    std::uint32_t startedMs = 0, readMs = 0, mapId = 0, bossEntry = 0, targetEntry = 0;
    bool initialized = false, done = false;
};

inline bool BeginTankPostRead(TankPostLifetime& s, std::uint32_t now, std::uint32_t liveMs,
    std::uint32_t map, std::uint32_t boss, std::uint32_t target, std::uint64_t bossGuid)
{
    bool const reset = !s.initialized || s.mapId != map || s.bossEntry != boss ||
        s.targetEntry != target || s.bossGuid != bossGuid || now - s.readMs > liveMs;
    if (reset)
    {
        s = TankPostLifetime{};
        s.initialized = true;
        s.startedMs = now;
    }
    s.readMs = now;
    s.mapId = map;
    s.bossEntry = boss;
    s.targetEntry = target;
    s.bossGuid = bossGuid;
    return reset;
}

inline void UpdateTankPostWave(TankPostLifetime& s, std::uint32_t now, std::uint32_t windowMs,
    bool latchAlive, std::uint64_t candidate, bool arrived)
{
    if (s.latched && !latchAlive)
    {
        s.latched = 0;
        s.startedMs = now; // a fresh wait window after a killed/despawned wave
    }
    if (!s.latched)
    {
        if (candidate && (s.done || now - s.startedMs >= windowMs)) s.startedMs = now;
        if (candidate && arrived) s.latched = candidate;
    }
    // A living latch keeps its reservation and healer duty beyond the wait deadline.
    s.done = !s.latched && !candidate && now - s.startedMs >= windowMs;
}
}
