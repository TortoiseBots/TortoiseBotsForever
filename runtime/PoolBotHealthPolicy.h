#pragma once

// Pool bot health: the experience-stall watchdog and the fresh-bot gear gate. Both are pure so
// tools/test_pool_bot_health_policy.cpp can exercise the rules on their own; the host half
// (forever/src/host/pool/TbPoolScheduler.cpp and TbPoolSpawn.cpp) supplies the live facts.
//
// Stall watchdog: a free pool bot below level 60 that neither levels nor earns experience for
// AiPlayerbot.RandomBotStallRelogMinutes is logged out and requeued. A battleground, a master, a
// player's guild bot and an unfinished guild order are busy, not stalled: their clock resets.
//
// Gear gate: initial gear is for freshly created pool bots only. Facade values live in memory only,
// so freshness is the pair: zero played time (persisted in the characters table) and no "seeded"
// mark (the current process). A bot whose gear was earned by playing has played time above zero
// and is never touched.

#include <cstdint>

namespace TortoiseBots
{

// The stall watchdog never relogs a bot at the level cap: it has no experience left to earn.
inline constexpr std::uint32_t kPoolStallLevelCap = 60;

// Truth table:
//   played == 0, unseeded -> seed (fresh pool bot)
//   played == 0, seeded   -> skip (already seeded this process)
//   played >  0, unseeded -> skip (veteran after a restart; gear is earned)
//   played >  0, seeded   -> skip (established bot)
inline bool NeedsInitialGearSeeding(std::uint32_t playedTimeSeconds, std::uint32_t seededMark)
{
    return playedTimeSeconds == 0 && seededMark == 0;
}

// One bot's stall clock. `level` 0 is the unarmed start: the first step always resets it.
struct PoolStallWatch
{
    std::uint32_t level = 0;
    std::uint32_t xp = 0;
    std::int64_t stallMs = 0;
};

// One scheduler pass for one bot. Experience or a level gained, or any busy fact, clears the clock;
// otherwise the pass's elapsed time is added.
inline PoolStallWatch PoolStallWatchStep(PoolStallWatch watch, std::uint32_t level, std::uint32_t xp,
    std::int64_t elapsedMs, bool busy)
{
    if (busy || watch.level != level || watch.xp != xp)
        return PoolStallWatch{ level, xp, 0 };
    if (elapsedMs > 0)
        watch.stallMs += elapsedMs;
    return watch;
}

// The configured minutes must be positive (0 = the watchdog is off).
inline bool PoolStallRelogDue(PoolStallWatch const& watch, std::uint32_t minutes)
{
    return minutes != 0 && watch.level < kPoolStallLevelCap
        && watch.stallMs >= std::int64_t(minutes) * 60 * 1000;
}

} // namespace TortoiseBots
