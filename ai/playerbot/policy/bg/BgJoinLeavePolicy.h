#pragma once

// BG1 (BATTLEGROUNDS-SPEC.md, decisions D5/D6): the timings of an invitation and of leaving a match, as pure decisions. The host
// (forever/src/host/bg/TbBgQueue.cpp) owns the clock, the core status and the calls; this header owns when.
//
// The rules:
//  - an invited bot accepts after a random 2-8 s (never at once: the core's own invitations have a 60 s window), after the host
//    re-checked its eligibility; a bot that became ineligible declines;
//  - a free bot NEVER leaves a match that is running (WAIT_JOIN or IN_PROGRESS) by itself: the pool scheduler holds its session
//    instead. The one exception is Bg.MaxMinutes (45): a bot still inside after it leaves without the Deserter debuff, so a pool
//    stop can finish;
//  - once the match is over (STATUS_WAIT_LEAVE) a free bot leaves after a random 10-30 s (the core casts no Deserter in that
//    state), so the instance can close;
//  - a bound bot is not sent anywhere by the free-bot rule: its human's leave takes it out (the core does that itself). If the
//    human never entered, BgMasterLeave takes the bot out after kBoundMasterGraceMs so it cannot idle in a match alone.

#include <cstdint>

namespace TortoiseBots
{
namespace bg
{

// The core's invite-accept window is 60 s (INVITE_ACCEPT_WAIT_TIME); 2-8 s is the spec's roll.
inline constexpr std::uint32_t kAcceptMinMs = 2000;
inline constexpr std::uint32_t kAcceptMaxMs = 8000;
// STATUS_WAIT_LEAVE: the match is decided, nothing waits on the bots.
inline constexpr std::uint32_t kMatchOverLeaveMinMs = 10000;
inline constexpr std::uint32_t kMatchOverLeaveMaxMs = 30000;
// Bg.MaxMinutes: the longest a free bot stays inside one instance.
inline constexpr std::uint32_t kMaxStayDefaultMinutes = 45;

// A uniform length in [minMs, maxMs] from a 32-bit roll (0 is the lower end, 0xffffffff the upper one).
inline std::uint32_t BgRollDelayMs(std::uint32_t minMs, std::uint32_t maxMs, std::uint32_t roll)
{
    if (maxMs < minMs)
    {
        std::uint32_t const swap = minMs;
        minMs = maxMs;
        maxMs = swap;
    }
    std::uint64_t const span = std::uint64_t(maxMs - minMs) + 1;
    std::uint64_t const offset = (std::uint64_t(roll) * span) >> 32;
    return minMs + std::uint32_t(offset < span ? offset : span - 1);
}

inline std::uint32_t BgAcceptDelayMs(std::uint32_t roll)
{
    return BgRollDelayMs(kAcceptMinMs, kAcceptMaxMs, roll);
}

inline std::uint32_t BgMatchOverLeaveDelayMs(std::uint32_t roll)
{
    return BgRollDelayMs(kMatchOverLeaveMinMs, kMatchOverLeaveMaxMs, roll);
}

enum class BgPortAction : std::uint8_t
{
    None,       // nothing to answer yet
    Accept,     // HandleBattleFieldPortOpcode, AcceptedInvite = true
    Decline,    // HandleBattleFieldPortOpcode, AcceptedInvite = false: the queue leaves with it
};

// The answer to an invitation, once its delay has run out. An invited bot that is no longer eligible declines instead of taking a
// place it cannot use.
inline BgPortAction BgInviteAnswer(bool stillEligible)
{
    return stillEligible ? BgPortAction::Accept : BgPortAction::Decline;
}

enum class BgLeaveAction : std::uint8_t
{
    Stay,
    LeaveNoDeserter,   // Bg.MaxMinutes: LeaveBattleground(true, true)
    LeaveMatchOver,    // STATUS_WAIT_LEAVE: LeaveBattleground(), the core casts no Deserter in that state
};

// `status` is the core's BattlegroundStatus as an integer (0 none, 1 wait queue, 2 wait join, 3 in progress, 4 wait leave).
// `insideMs` is how long the bot has been in this instance; `maxStayMs` is Bg.MaxMinutes.
inline BgLeaveAction BgLeaveDecision(bool freeBot, std::int32_t status, bool matchOverDelayDone, std::uint32_t insideMs,
                                     std::uint32_t maxStayMs)
{
    if (!freeBot)
        return BgLeaveAction::Stay;              // a bound bot goes only when its human's leave takes it (or BgMasterLeave)
    // BattlegroundStatus, Battleground.h:167-171: NONE 0, WAIT_QUEUE 1, WAIT_JOIN 2, IN_PROGRESS 3, WAIT_LEAVE 4. The pure header
    // mirrors the numbers instead of including the core; the wiring test compares them with the core enum.
    constexpr std::int32_t statusWaitLeave = 4;
    constexpr std::int32_t statusInProgress = 3;
    constexpr std::int32_t statusWaitJoin = 2;
    if (status == statusWaitLeave)
        return matchOverDelayDone ? BgLeaveAction::LeaveMatchOver : BgLeaveAction::Stay;
    if (status == statusInProgress || status == statusWaitJoin)
        return insideMs >= maxStayMs ? BgLeaveAction::LeaveNoDeserter : BgLeaveAction::Stay;
    return BgLeaveAction::Stay;
}

// A bound bot follows its human, and only the core's leave of the human takes it out. When the human never entered (an AFK accept
// that lapsed, a logout, a cancel after the bot accepted) that leave never comes, so a bot whose master has not been in its
// instance for this long leaves without the Deserter debuff.
inline constexpr std::uint32_t kBoundMasterGraceMs = 60000;

inline bool BgMasterLeave(bool freeBot, bool masterHere, std::uint32_t masterAwayMs)
{
    return !freeBot && !masterHere && masterAwayMs >= kBoundMasterGraceMs;
}

} // namespace bg
} // namespace TortoiseBots
