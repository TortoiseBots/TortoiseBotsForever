#pragma once

// The pool's day rhythm as pure code: the day curve's percent and goal, the target's ramp, the start stagger, and the
// departure/arrival decisions (he looks at it, so it walks into the inn or out of sight before it logs out). The host
// (forever/src/host/pool/TbPoolDayRhythm.cpp, TbPoolScheduler.cpp) turns world state into these calls.
//
// Core-free: forever/tools/test_pool_day_rhythm_policy.cpp compiles it on its own.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "PoolSchedulePolicy.h"

namespace TortoiseBots
{
namespace world
{

// The shipped curve: percent of the online target per server-local hour, 00..23.
inline constexpr std::array<std::uint8_t, 24> kDayRhythmDefaultCurve = {55,45,35,30,30,30,35,45,55,60,65,70,75,75,75,80,85,90,95,100,100,100,90,70};

// The window after `.tb pool start` in which a session's length is staggered, so the pool does not come down all at once.
inline constexpr std::int64_t kDayRhythmStaggerWindowMs = 10 * kPoolMinuteMs;

struct DayRhythmSettings
{
    bool on = false;
    std::array<std::uint8_t, 24> curve = kDayRhythmDefaultCurve;
    std::uint32_t minOnline = 5;
    std::uint32_t rampPerMinute = 3;
    std::int64_t walkMs = 90000;
    std::uint32_t maxWalking = 10;
    float watchYd = 100.0f;
    float innYd = 200.0f;
};

// Comma separated, exactly 24 integers in 0..100; spaces around a value are allowed, anything else refuses the whole string
// (`out` unchanged). A refused string must leave the caller's previous curve alone: the host then keeps the default.
inline bool ParseDayRhythmCurve(std::string const& text, std::array<std::uint8_t, 24>& out)
{
    std::array<std::uint8_t, 24> parsed{};
    std::size_t count = 0;
    std::size_t i = 0;
    while (i <= text.size())
    {
        while (i < text.size() && (text[i] == ' ' || text[i] == '\t'))
            ++i;
        std::size_t const start = i;
        std::uint32_t value = 0;
        while (i < text.size() && text[i] >= '0' && text[i] <= '9')
        {
            value = value * 10 + std::uint32_t(text[i] - '0');
            if (value > 100)
                return false;
            ++i;
        }
        if (i == start || count == 24)
            return false;
        parsed[count++] = std::uint8_t(value);
        while (i < text.size() && (text[i] == ' ' || text[i] == '\t'))
            ++i;
        if (i == text.size())
            break;
        if (text[i] != ',')
            return false;
        ++i;
        if (i == text.size())
            return false;
    }
    if (count != 24)
        return false;
    out = parsed;
    return true;
}

// Percent for hour h and minute m: linear between curve[h] and the next hour's value, floored.
inline std::uint32_t DayRhythmPercent(std::array<std::uint8_t, 24> const& curve, std::uint32_t hour, std::uint32_t minute)
{
    std::uint32_t const h = hour % 24;
    std::uint32_t const m = std::min<std::uint32_t>(59, minute);
    std::uint32_t const next = (h + 1) % 24;
    std::uint32_t const value = (std::uint32_t(curve[h]) * (60 - m) + std::uint32_t(curve[next]) * m) / 60;
    return value;
}

// The curve is a ceiling below the configured target, never above it; MinOnline is a floor but cannot lift the goal past the
// target itself. A pool with no target logs nobody in.
inline std::uint32_t DayRhythmGoal(std::uint32_t base, std::uint32_t pct, std::uint32_t minOnline)
{
    if (!base)
        return 0;
    std::uint32_t const curveGoal = std::uint32_t(std::uint64_t(base) * pct / 100);
    return std::max(curveGoal, std::min(minOnline, base));
}

// Moves `current` toward `goal` by whole bots: carryMs accumulates elapsed time and every 60000/rampPerMinute ms is one bot.
// The move never overshoots, and the carry is dropped when the goal is reached or when there is nothing to move toward.
inline std::uint32_t DayRhythmRamp(std::uint32_t current, std::uint32_t goal, std::int64_t elapsedMs,
                                   std::uint32_t rampPerMinute, std::int64_t& carryMs)
{
    if (current == goal || elapsedMs <= 0)
    {
        if (current == goal)
            carryMs = 0;
        return current;
    }
    std::int64_t const stepMs = kPoolMinuteMs / std::int64_t(std::max<std::uint32_t>(1, rampPerMinute));
    carryMs += elapsedMs;
    std::int64_t const steps = carryMs / stepMs;
    if (steps <= 0)
        return current;
    std::uint32_t const distance = current > goal ? current - goal : goal - current;
    std::uint32_t const move = std::uint32_t(std::min<std::int64_t>(steps, distance));
    if (move >= distance)
        carryMs = 0;
    else
        carryMs -= std::int64_t(move) * stepMs;
    return current > goal ? current - move : current + move;
}

// A session started soon after `.tb pool start` is shortened to 25..100 percent of its rolled length (never under five
// minutes), so the first sessions do not all end together.
inline std::int64_t DayRhythmStaggeredLengthMs(std::int64_t fullMs, std::uint32_t roll)
{
    std::uint32_t const pct = 25 + roll % 76;
    std::int64_t const scaled = fullMs > 0 ? fullMs * std::int64_t(pct) / 100 : 0;
    return std::max<std::int64_t>(5 * kPoolMinuteMs, scaled);
}

enum class DepartureKind : std::uint8_t { LogoutNow, WalkToInn, WalkOutOfSight };

// Only a living bot that is not mid-teleport walks out: a corpse (its ten-minute grace is over) logs out where it lies, and a
// walking corpse would abort on the next pass and be handed a fresh walk by the plan every pass after that.
inline bool MayStartDeparture(bool alive, bool beingTeleported)
{
    return alive && !beingTeleported;
}

// A walk that started because the pool was above the day's target. Once the target catches up with the bots still in the
// world it is no longer a departure: the bot goes back into the plan instead of logging out and forcing a replacement login.
struct DayRhythmWalker
{
    std::uint64_t guid = 0;
    std::int64_t startedMs = 0;
    bool bound = false;                // a master took it: the binding aborts the walk, it never uses a cancellation slot
};

// The walks to cancel, newest first: a walking bot's slot is already given up, so the target only recovers for it when the
// bots that are not walking fall short of it, and then only by that shortfall. A walker that took a master is no candidate:
// the binding aborts its walk anyway, and letting it use a slot would cancel an unbound walk that still fills the target.
// `active` counts the bots in the world that are not walking. Ties keep their input order.
inline std::vector<std::uint64_t> DayRhythmCancelledDepartures(std::vector<DayRhythmWalker> walkers,
                                                               std::uint32_t active, std::uint32_t target)
{
    std::uint32_t const shortfall = target > active ? target - active : 0;
    std::vector<std::uint64_t> cancelled;
    walkers.erase(std::remove_if(walkers.begin(), walkers.end(), [](DayRhythmWalker const& w) { return w.bound; }),
                  walkers.end());
    if (!shortfall || walkers.empty())
        return cancelled;
    std::stable_sort(walkers.begin(), walkers.end(),
                     [](DayRhythmWalker const& a, DayRhythmWalker const& b) { return a.startedMs < b.startedMs; });
    std::size_t const cancelCount = std::min<std::size_t>(walkers.size(), shortfall);
    cancelled.reserve(cancelCount);
    for (std::size_t i = walkers.size() - cancelCount; i < walkers.size(); ++i)
        cancelled.push_back(walkers[i].guid);
    return cancelled;
}

// The end of a target-driven walk shares the pass's five-per-second logout budget with every other pool logout, and when the
// budget is spent the walk stays ready for the next pass. A session clock that ran out during the walk does not free it: the
// walk began because the pool was above the day's target, so only a session's own end (a walk not started for the target) is
// outside the budget.
inline bool DayRhythmWalkWaitsForBudget(bool fromTarget, std::uint32_t allowance)
{
    return fromTarget && allowance == 0;
}

// Nobody watching: log out where it stands. Someone looking: into a tavern is fine as it is, else walk to an inn if one is
// near enough, else out of sight.
inline DepartureKind ChooseDeparture(bool watcherNear, bool inTavern, bool innFound, float innDistYd, float innYd)
{
    if (!watcherNear || inTavern)
        return DepartureKind::LogoutNow;
    if (innFound && innDistYd <= innYd)
        return DepartureKind::WalkToInn;
    return DepartureKind::WalkOutOfSight;
}

enum class DepartureStep : std::uint8_t { Continue, Arrived, Stuck, Timeout, Abort };

// One walking departure's next step. Checked in this order: an interruption aborts, arrival is done, the walk's time is up,
// the walker has not moved, otherwise keep going.
inline DepartureStep StepDeparture(bool interrupted, float distToDestYd, bool destIsInn, bool inTavern,
                                   std::int64_t now, std::int64_t startedMs, std::int64_t walkMs, float movedLast10sYd)
{
    if (interrupted)
        return DepartureStep::Abort;
    if (distToDestYd <= 4.0f || (destIsInn && inTavern))
        return DepartureStep::Arrived;
    if (now - startedMs >= walkMs)
        return DepartureStep::Timeout;
    if (movedLast10sYd < 2.0f && now - startedMs >= 10000)
        return DepartureStep::Stuck;
    return DepartureStep::Continue;
}

// One walk this pass, as the scheduler resolved it: the step the walk took and the facts the pass's planning needs.
// `cancellable` is set when a recovered target may keep the bot: it is unbound, in the world, and its session clock has not
// run out (a walk past its session's end leaves either way, so it must not use a slot the target has room for). `returns`
// says an aborted walk's bot is back in the plan and holds its slot again; a walker that took a master or left the world
// does not fill the target, so its abort must not spend a cancellation slot.
struct DayRhythmWalk
{
    std::uint64_t guid = 0;
    std::int64_t startedMs = 0;
    bool fromTarget = false;           // the walk began to lower the population
    bool cancellable = false;
    bool returns = true;
    DepartureStep step = DepartureStep::Continue;
};

struct DayRhythmWalkPlan
{
    std::vector<std::uint64_t> aborted;    // interrupted walks: the bot is back in the plan (it holds its slot unless `returns` is false)
    std::vector<std::uint64_t> cancelled;  // walks the recovered target keeps in the world
    std::vector<std::uint64_t> logouts;    // walks that are over and leave now, inside the shared allowance
};

// A pass's walks, resolved in the order the effects need. An interrupted walk returns its bot to the pool before the
// cancellation counts the slots a recovered target has: counting `active` alone would cancel one walk too many, because the
// walker that came back anyway takes its slot from a healthy walk the target had room for. A shutdown ends every walk where
// it stands but keeps the reason it began with, so a walk begun for the target cut still leaves inside the shared allowance
// instead of its session clock freeing it. The walks that are over leave oldest start first; a target-driven walk with no
// allowance left stays ready and the next pass retries it (or cancels it). `active` is the in-world count without the
// walkers, whose slots are already given up.
inline DayRhythmWalkPlan PlanDayRhythmWalks(std::vector<DayRhythmWalk> const& walks, std::uint32_t active,
                                            std::uint32_t target, std::uint32_t allowance, bool shuttingDown)
{
    DayRhythmWalkPlan plan;
    std::uint32_t inWorld = active;
    std::vector<DayRhythmWalker> cancellable;
    std::vector<DayRhythmWalk const*> live;
    for (DayRhythmWalk const& walk : walks)
    {
        if (walk.step == DepartureStep::Abort)
        {
            plan.aborted.push_back(walk.guid);
            if (walk.returns)
                ++inWorld;
            continue;
        }
        live.push_back(&walk);
        if (walk.cancellable)
            cancellable.push_back(DayRhythmWalker{ walk.guid, walk.startedMs, false });
    }
    if (!shuttingDown)
        plan.cancelled = DayRhythmCancelledDepartures(std::move(cancellable), inWorld, target);
    std::vector<DayRhythmWalk const*> ready;
    for (DayRhythmWalk const* walk : live)
    {
        bool const cancelled = std::find(plan.cancelled.begin(), plan.cancelled.end(), walk->guid) != plan.cancelled.end();
        if (cancelled || (walk->step == DepartureStep::Continue && !shuttingDown))
            continue;
        ready.push_back(walk);
    }
    std::stable_sort(ready.begin(), ready.end(),
                     [](DayRhythmWalk const* a, DayRhythmWalk const* b) { return a->startedMs < b->startedMs; });
    for (DayRhythmWalk const* walk : ready)
    {
        if (DayRhythmWalkWaitsForBudget(walk->fromTarget, allowance))
            continue;
        plan.logouts.push_back(walk->guid);
        if (allowance)
            --allowance;
    }
    return plan;
}

// The gate on a login: a bot whose stored logout point is a tavern, or one nobody is near, may come back there. The nearest
// real player's distance is -1 when there is none.
inline bool ArrivalAllowed(bool hasStoredPoint, bool storedInTavern, float nearestRealPlayerYd, float watchYd)
{
    if (!hasStoredPoint || storedInTavern)
        return true;
    if (nearestRealPlayerYd < 0.0f)
        return true;
    return nearestRealPlayerYd > watchYd;
}

// A hide point is never closer than this to any watcher.
inline constexpr float kDayRhythmHideMinYd = 45.0f;
inline constexpr std::uint32_t kDayRhythmHidePoints = 8;

// The first good of eight candidates at 50 yd around the bot, in the caller's angle order (`start + k*45 deg`, `start` the
// angle away from the nearest watcher). `watcherDistYd` and `watcherLos` are row-major candidate*watchers; a candidate is good
// when every watcher is at least 45 yd from it and no watcher sees it (the host records a watcher's LOS answer only for the
// watchers inside WatchYards; a farther watcher is marked 0). -1 when no candidate is good.
inline int PickHidePoint(std::vector<float> const& watcherDistYd, std::vector<std::uint8_t> const& watcherLos,
                         std::size_t watchers)
{
    for (std::uint32_t candidate = 0; candidate < kDayRhythmHidePoints; ++candidate)
    {
        bool good = true;
        for (std::size_t w = 0; w < watchers && good; ++w)
        {
            std::size_t const index = std::size_t(candidate) * watchers + w;
            if (index >= watcherDistYd.size() || index >= watcherLos.size())
                return -1;                       // a short row is a caller bug, not a hiding place
            if (watcherDistYd[index] < kDayRhythmHideMinYd || watcherLos[index])
                good = false;
        }
        if (good)
            return int(candidate);
    }
    return -1;
}

} // namespace world
} // namespace TortoiseBots
