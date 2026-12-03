#pragma once

// When a free bot's ghost may be rescued by the core (spec D2): the ONLY teleport besides the core's own release. The rule is
// time without headway toward the corpse AND toward the spirit healer, measured on the ground the bot covers, not on its motion
// state: a spline that is dispatched and never ridden moves the bot nowhere and must still trip the rescue.
//
// Pure and core-free, so forever/tools/test_ghost_rescue_policy.cpp includes it directly. The host owns the two distances (corpse,
// spirit healer) and the tick length; this struct owns the decision.

#include <cstdint>
#include <ctime>

namespace TortoiseBots
{

inline constexpr std::uint32_t GHOST_RESCUE_STALL_MS = 5 * 60 * 1000;
inline constexpr float GHOST_RESCUE_PROGRESS_YD = 5.0f;

// The hard bound of a free bot's death, whatever the walk is doing. A slow crawl (a yard gained every few seconds) keeps the
// stall clock reset, and many classic graveyards have no spirit healer NPC in the world data, so the walking rules alone can
// leave a ghost standing for hours. Past this the host moves the ghost to the graveyard and revives it through the spirit
// healer's own path, with no healer NPC needed.
inline constexpr std::uint32_t GHOST_REVIVE_DEADLINE_MS = 5 * 60 * 1000;

inline bool GhostReviveDeadlinePassed(std::uint64_t deadSecs)
{
    return deadSecs * 1000ULL >= GHOST_REVIVE_DEADLINE_MS;
}

// A rescue that did not end the death (the bot was raised where it will die again, the graveyard teleport was refused,
// or the host never saw it happen) must not consume the bound: the one-shot per death left bots lying for fifteen to
// twenty minutes at a stretch (2026-12-03). Another attempt is due after a full deadline since the last one, so a death
// that goes on is retried every five minutes instead of staying down for the rest of the session.
inline bool GhostRescueRepeatDue(std::time_t now, std::time_t lastRescueAt)
{
    if (!lastRescueAt)
        return true;
    if (now <= lastRescueAt)
        return false;   // the same second, or the clock moved back: no full deadline has passed
    return GhostReviveDeadlinePassed(static_cast<std::uint64_t>(now - lastRescueAt));
}

class GhostRescueProgress
{
public:
    // One look at the ghost. corpseYd: distance to the corpse (same map only; a ghost without corpse passes its distance to the
    // spirit healer here); healerYd: distance to the graveyard the spirit healer stands at. Returns true when this look made
    // headway toward either target (the stall clock restarts).
    bool Observe(float corpseYd, float healerYd, std::uint32_t diffMs)
    {
        if (!_armed)
        {
            _armed = true;
            _bestCorpse = corpseYd;
            _bestHealer = healerYd;
            _stalledMs = 0;
            return false;
        }

        bool const progress = corpseYd < _bestCorpse - GHOST_RESCUE_PROGRESS_YD ||
                              healerYd < _bestHealer - GHOST_RESCUE_PROGRESS_YD;
        if (progress)
        {
            _bestCorpse = corpseYd < _bestCorpse ? corpseYd : _bestCorpse;
            _bestHealer = healerYd < _bestHealer ? healerYd : _bestHealer;
            _stalledMs = 0;
            return true;
        }

        // A ghost that wanders away is not making progress: the best marks never move back, so the stall keeps counting.
        _stalledMs += diffMs;
        return false;
    }

    bool Due() const { return _armed && _stalledMs >= GHOST_RESCUE_STALL_MS; }

    void Reset()
    {
        _armed = false;
        _bestCorpse = 0.0f;
        _bestHealer = 0.0f;
        _stalledMs = 0;
    }

private:
    bool _armed = false;
    float _bestCorpse = 0.0f;
    float _bestHealer = 0.0f;
    std::uint32_t _stalledMs = 0;
};

} // namespace TortoiseBots
