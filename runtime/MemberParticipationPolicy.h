#pragma once

// The run leader's participation clock (DungeonRun::MemberParticipates): a member that made actual combat progress
// this recently fights where it stands (runtime/DungeonRunPolicy.h, WedgedOnOtherFloor), whatever the floor under it.
//
// A clock is per player guid, kept by the facts read (forever/src/host/run/TbRunFacts.cpp) and dropped with the run. The
// forgetting and the progress rule are pure here, so both are unit-tested without a Player: tools/test_member_participation.cpp.
//
// What is progress: a non-melee spell being cast or channelled now, a melee swing, or a ranged shot that executed since
// the previous read (runtime/RangedShotLedger.h). The auto-repeat spell pointing at a shot is NOT progress: it stays set
// between shots and while an Auto Shot keeps failing, which is exactly a member standing wedged with the bow drawn.
// A clock is forgotten by when it was last SEEN, never by when it last progressed: a member that has not progressed yet
// still has its clock.

#include "RangedShotLedger.h"

#include <cstddef>
#include <cstdint>

namespace TortoiseBots
{
namespace DungeonRun
{

constexpr std::uint32_t kParticipationNoneMs = 0xFFFFFFFFu;  // MemberFact::actedMs: no progress since the clock saw the player
constexpr std::uint32_t kParticipationForgetMs = 60000;     // unseen this long: forgotten once the map reaches its bound
constexpr std::size_t kParticipationClocksMax = 256;

// One bot's clock: when it last made progress and when it was last read (both the run tick's clock), the shot count at
// that read, and whether a read happened at all (`observed`: the first read has no earlier count to compare with).
struct ParticipationClock
{
    std::uint32_t actMs = 0;
    std::uint32_t seenMs = 0;
    std::uint32_t shots = 0;
    bool observed = false;
    bool acted = false;      // actMs is a real reading (actMs itself may be zero on a server's first seconds)
};

// One read's inputs. `casting` is a real non-melee cast, read with the auto-repeat skipped; `meleeSwinging` is the melee
// attack state; the shot fields are the ledger's count now and at the previous read. `ledgerArmed` false means no host
// hook counts shots, and a player with `autoRepeatOn` is then treated as progressing (fail safe: never rescue a possible
// shooter on missing evidence).
struct ParticipationRead
{
    bool casting = false;
    bool meleeSwinging = false;
    bool ledgerArmed = false;
    bool autoRepeatOn = false;
    bool observed = false;
    std::uint32_t lastShots = 0;
    std::uint32_t shots = 0;
};

// The participation decision: any current cast, swing or fired shot is progress.
inline bool ParticipationProgress(ParticipationRead const& r)
{
    return r.casting || r.meleeSwinging || RangedShotFiredSince(r.observed, r.lastShots, r.shots) ||
        RangedShotEvidenceMissing(r.ledgerArmed, r.autoRepeatOn);
}

// Advances one clock with a read and answers MemberFact::actedMs: milliseconds since the bot last made progress
// (kParticipationNoneMs when it never did). Unsigned subtraction of the tick clock is wrap-safe.
inline std::uint32_t AdvanceParticipation(ParticipationClock& clock, ParticipationRead const& read, std::uint32_t nowMs)
{
    clock.seenMs = nowMs;
    if (ParticipationProgress(read))
    {
        clock.actMs = nowMs;
        clock.acted = true;
    }
    clock.shots = read.shots;
    clock.observed = true;
    return clock.acted ? static_cast<std::uint32_t>(nowMs - clock.actMs) : kParticipationNoneMs;
}

// Forgets the clocks of players unseen for `forgetMs` and, if the map is still at its bound, the least recently seen
// ones: never more than `max` entries, and never one that was seen this minute whatever its progress.
template <typename Map>
inline void PruneParticipationClocks(Map& clocks, std::uint32_t nowMs, std::size_t max = kParticipationClocksMax,
    std::uint32_t forgetMs = kParticipationForgetMs)
{
    for (auto it = clocks.begin(); it != clocks.end();)
        if (static_cast<std::uint32_t>(nowMs - it->second.seenMs) > forgetMs)
            it = clocks.erase(it);
        else
            ++it;
    while (clocks.size() > max && !clocks.empty())
    {
        auto oldest = clocks.begin();
        std::uint32_t oldestMs = static_cast<std::uint32_t>(nowMs - oldest->second.seenMs);
        for (auto it = clocks.begin(); it != clocks.end(); ++it)
        {
            std::uint32_t const since = static_cast<std::uint32_t>(nowMs - it->second.seenMs);
            if (since > oldestMs)
            {
                oldest = it;
                oldestMs = since;
            }
        }
        clocks.erase(oldest);
    }
}

} // namespace DungeonRun
} // namespace TortoiseBots
