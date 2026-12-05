#pragma once

#include <cstddef>
#include <cstdint>

namespace TortoiseBots { namespace run { namespace tasks { namespace ritual {
constexpr std::uint32_t kGatherMs = 60000;
constexpr std::uint32_t kConfirmMs = 15000;

enum class Phase { Gather, Join, Confirm };
enum class Action { Gather, Use, Wait, Done, Fail };
struct State
{
    Phase phase = Phase::Gather;
    std::uint32_t elapsed = 0;
    std::uint32_t confirmElapsed = 0;
    std::size_t used = 0;
};
struct Observation
{
    bool valid = true;
    bool inCombat = false;
    bool allReady = false;
    bool eventStarted = false;
    bool eventReset = true;
    std::size_t uniqueUsers = 0;
};
struct Decision
{
    Action action;
    char const* reason;
};

// Persistent altars can clear their users during the final use. Only the event
// confirms success; a count threshold or an accepted packet does not.
inline Decision Advance(State& s, Observation const& o, std::size_t required, std::uint32_t dt)
{
    s.elapsed += dt;
    if (!o.valid || required < 2 || required > 5)
        return {Action::Fail, "ritual participants, ownership or target changed"};
    if (o.eventStarted)
        return s.used == required ? Decision{Action::Done, "instance event started"}
                                 : Decision{Action::Fail, "instance event changed before our final use"};
    if (!o.eventReset)
        return {Action::Fail, "instance event is not reset"};
    if (o.inCombat)
        return {Action::Fail, "combat before ritual event confirmation"};
    if (s.elapsed >= kGatherMs + kConfirmMs)
        return {Action::Fail, "ritual task timed out"};
    if (s.phase == Phase::Confirm)
    {
        s.confirmElapsed += dt;
        if (s.confirmElapsed >= kConfirmMs)
            return {Action::Fail, "ritual uses sent but instance event did not start"};
        return {Action::Wait, "waiting for instance event"};
    }
    if (o.uniqueUsers != s.used)
        return {Action::Fail, "altar users changed or a ritual use was refused"};
    if (s.phase == Phase::Gather)
    {
        if (s.elapsed >= kGatherMs)
            return {Action::Fail, "ritual gathering timed out"};
        if (!o.allReady)
            return {Action::Gather, "gathering ritual participants"};
        s.phase = Phase::Join;
    }
    if (!o.allReady)
        return {Action::Fail, "a participant left ritual interaction range"};
    return {Action::Use, "use next participant"};
}

inline void Used(State& s, std::size_t required)
{
    ++s.used;
    if (s.used == required) s.phase = Phase::Confirm;
}
}}}}
