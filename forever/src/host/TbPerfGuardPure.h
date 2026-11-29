// The current-work marker and the two stall rules, without the core. A long world-thread
// window is one stall inside the module pass; BOTPERF has no name for it. This header holds the mark a
// bot step publishes, the seqlock cell the watchdog reads it through, and the rules that decide when a
// BOTSLOW or BOTHANG line is written. No allocation, no lock: the world thread publishes relaxed atomic
// stores, the watchdog reads them.
#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

namespace TortoiseBots
{
namespace perfguard
{
inline constexpr std::size_t kBotLen = 32;     // a character name
inline constexpr std::size_t kPhaseLen = 24;   // session, login, entry, think, engine, pass
inline constexpr std::size_t kStepLen = 32;    // ai, values, triggers, action, pathfind, travel, movement
inline constexpr std::size_t kDetailLen = 72;  // the action/trigger name, or the subsystem's own name

// Set when either key is on. The world thread reads it before it builds a name or formats anything, so
// with both keys off a step costs one relaxed load and a return.
inline std::atomic<bool> g_record{true};

inline bool Recording()
{
    return g_record.load(std::memory_order_relaxed);
}

// One point in the module's work: whose step, where and what it was doing.
struct Mark
{
    std::uint32_t guid = 0;
    std::uint32_t mapId = 0;
    char bot[kBotLen] = {};
    char phase[kPhaseLen] = {};
    char step[kStepLen] = {};
    char detail[kDetailLen] = {};

    bool Empty() const { return bot[0] == 0 && phase[0] == 0 && step[0] == 0; }
};

// Copy `text` into `out` (NUL terminated, truncated): whitespace and '=' become '_' so a line stays
// `key=value` in every field whatever name the engine hands in ("reach melee").
inline void CopyField(char* out, std::size_t len, char const* text)
{
    if (!len)
        return;
    std::size_t i = 0;
    for (; text && text[i] && i + 1 < len; ++i)
        out[i] = (static_cast<unsigned char>(text[i]) <= ' ' || text[i] == '=') ? '_' : text[i];
    out[i] = 0;
}

// The mark's bytes, copied 8 at a time as atomic words: the watchdog reads the cell while the world
// thread writes it, and a plain struct copy of the same bytes would be a data race. Relaxed stores and
// loads are what a copy costs on x86; the sequence counter only rejects a copy the writer overlapped.
inline constexpr std::size_t kCellWords = (sizeof(Mark) + 7) / 8;

struct Cell
{
    std::atomic<std::uint32_t> seq{0};
    std::atomic<std::uint64_t> words[kCellWords];

    Cell()
    {
        for (auto& word : words)
            word.store(0, std::memory_order_relaxed);
    }
};

inline void Publish(Cell& cell, Mark const& mark)
{
    unsigned char buffer[kCellWords * 8] = {};
    std::memcpy(buffer, &mark, sizeof(Mark));
    std::uint32_t const even = cell.seq.load(std::memory_order_relaxed);
    cell.seq.store(even + 1, std::memory_order_relaxed);   // odd: a write is in progress
    std::atomic_thread_fence(std::memory_order_release);
    for (std::size_t i = 0; i < kCellWords; ++i)
    {
        std::uint64_t word;
        std::memcpy(&word, buffer + i * 8, sizeof(word));
        cell.words[i].store(word, std::memory_order_relaxed);
    }
    std::atomic_thread_fence(std::memory_order_release);
    cell.seq.store(even + 2, std::memory_order_relaxed);   // even again: the copy is complete
}

// A torn read (the writer moved on) is retried; after a few tries the caller gets an empty mark and
// the line claims no step rather than a wrong one.
inline Mark Snapshot(Cell const& cell)
{
    for (int attempt = 0; attempt < 8; ++attempt)
    {
        std::uint32_t const before = cell.seq.load(std::memory_order_acquire);
        if (before & 1u)
            continue;
        unsigned char buffer[kCellWords * 8] = {};
        for (std::size_t i = 0; i < kCellWords; ++i)
        {
            std::uint64_t const word = cell.words[i].load(std::memory_order_relaxed);
            std::memcpy(buffer + i * 8, &word, sizeof(word));
        }
        std::atomic_thread_fence(std::memory_order_acquire);
        if (cell.seq.load(std::memory_order_relaxed) == before)
        {
            Mark copy;
            std::memcpy(&copy, buffer, sizeof(Mark));
            return copy;
        }
    }
    return Mark();
}

// AiPlayerbot.PerfSlowStepMs: one bot's update step over the threshold logs one line. `lastLogMs` is
// the bot's own memory of its last BOTSLOW line; the rule writes it when it fires the first time and
// then at most once per kRateLimitMs. 0 = off.
struct SlowStepRule
{
    std::uint32_t thresholdMs = 250;
    static constexpr std::int64_t kRateLimitMs = 10000;

    bool ShouldLog(std::uint32_t elapsedMs, std::int64_t nowMs, std::int64_t& lastLogMs) const
    {
        if (thresholdMs == 0 || elapsedMs <= thresholdMs)
            return false;
        if (lastLogMs != 0 && nowMs - lastLogMs < kRateLimitMs)
            return false;
        lastLogMs = nowMs;
        return true;
    }
};

// One bot's update step, split at every mark change and at every nested scope. A long step is usually one
// long piece of work followed by cheap ones; naming the last mark would blame a phase that only followed
// the stall. The tracker closes a span when the mark changes at the same level and writes the line then,
// with the mark that was running, and the bot's rate limit (one line per 10 s) decides how often.
//
// A nested scope (a navmesh query inside an action) is part of the work that encloses it: its time is
// folded into the enclosing span, so a quick query cannot cut a slow action into two spans that each look
// cheap, and the action is still named. A nested scope that is itself over the threshold names itself when
// it ends. A step whose parts each stayed under the threshold but together went over writes one line at the
// end naming the step total, never the cheap work it happened to end in.
struct SlowStepTracker
{
    static constexpr int kMaxDepth = 16;

    struct Frame
    {
        std::int64_t startMs = 0;
        std::int64_t nestedMs = 0;   // time spent in child scopes, part of the segment now open
        std::int64_t closedMs = 0;   // segments already closed at this level, part of this span too
    };

    SlowStepRule rule;
    Frame frames[kMaxDepth];
    int depth = 0;                   // 0 = no step, 1 = the step itself, more = nested scopes
    std::int64_t stepStartMs = 0;
    bool logged = false;

    static std::uint32_t Ms(std::int64_t elapsedMs)
    {
        return elapsedMs > 0 ? static_cast<std::uint32_t>(std::min<std::int64_t>(elapsedMs, 4294967295LL)) : 0;
    }

    void Begin(std::int64_t nowMs)
    {
        frames[0].startMs = stepStartMs = nowMs;
        frames[0].nestedMs = 0;
        frames[0].closedMs = 0;
        depth = 1;
        logged = false;
    }

    // A nested scope began at `nowMs`: the enclosing span pauses, so the scope's time is counted once.
    bool Push(std::int64_t nowMs)
    {
        if (depth <= 0 || depth >= kMaxDepth)
            return false;
        Frame& parent = frames[depth - 1];
        parent.nestedMs += nowMs - parent.startMs;
        parent.startMs = nowMs;
        frames[depth].startMs = nowMs;
        frames[depth].nestedMs = 0;
        frames[depth].closedMs = 0;
        ++depth;
        return true;
    }

    // The nested scope ended at `nowMs`: its own span writes the line when it was the slow piece, then it is
    // folded into the enclosing span, which resumes. Its whole span counts, not only the segment still open:
    // the segments its caller closed inside it (a command's check, the action's own part) are its time too.
    bool Pop(std::int64_t nowMs, std::int64_t& lastLogMs, std::uint32_t& outMs)
    {
        if (depth <= 1)
            return false;
        Frame const top = frames[--depth];
        std::int64_t const frameMs = top.closedMs + top.nestedMs + (nowMs - top.startMs);
        std::uint32_t const spanMs = Ms(frameMs);
        Frame& parent = frames[depth - 1];
        parent.nestedMs += frameMs;
        parent.startMs = nowMs;
        if (rule.thresholdMs == 0 || spanMs <= rule.thresholdMs)
            return false;
        logged = true;
        outMs = spanMs;
        return rule.ShouldLog(spanMs, nowMs, lastLogMs);
    }

    // The mark is about to change at `nowMs` in the current scope: true when the span that just ended
    // writes the line, with its time in `outMs`.
    bool CloseSpan(std::int64_t nowMs, std::int64_t& lastLogMs, std::uint32_t& outMs)
    {
        if (depth <= 0)
            return false;
        Frame& top = frames[depth - 1];
        std::int64_t const segmentMs = top.nestedMs + (nowMs - top.startMs);
        // Keep the closed segment: a nested scope still has to hand it to its enclosing span at Pop.
        top.closedMs += segmentMs;
        top.startMs = nowMs;
        top.nestedMs = 0;
        std::uint32_t const spanMs = Ms(segmentMs);
        if (rule.thresholdMs == 0 || spanMs <= rule.thresholdMs)
            return false;
        // The span names the step even when the rate limit drops its line: the fallback at the end must
        // not then blame whatever cheap work the step finished on.
        logged = true;
        outMs = spanMs;
        return rule.ShouldLog(spanMs, nowMs, lastLogMs);
    }

    // The step ended at `nowMs`: the span still running is named like any other, and when no span reached
    // the threshold the step total is reported with `outTotal` set, so the line does not name the work the
    // step happened to end in.
    bool End(std::int64_t nowMs, std::int64_t& lastLogMs, std::uint32_t& outMs, bool& outTotal)
    {
        outTotal = false;
        if (depth <= 0 || rule.thresholdMs == 0)
            return false;
        if (CloseSpan(nowMs, lastLogMs, outMs))
            return true;
        if (logged)
            return false;
        std::uint32_t const stepMs = Ms(nowMs - stepStartMs);
        if (stepMs <= rule.thresholdMs)
            return false;
        logged = true;
        outMs = stepMs;
        outTotal = true;
        return rule.ShouldLog(stepMs, nowMs, lastLogMs);
    }
};

// AiPlayerbot.PerfWatchdogMs: the module pass over the threshold is a hang. One line as soon as it is
// seen, then one every kRepeatMs while it lasts (the core's freeze detector gives it 60 s). 0 = off.
struct WatchdogRule
{
    std::uint32_t thresholdMs = 5000;
    static constexpr std::int64_t kRepeatMs = 5000;

    bool ShouldReport(std::uint32_t passElapsedMs, std::int64_t nowMs, std::int64_t& nextReportMs) const
    {
        if (thresholdMs == 0 || passElapsedMs <= thresholdMs)
            return false;
        if (nextReportMs != 0 && nowMs < nextReportMs)
            return false;
        nextReportMs = nowMs + kRepeatMs;
        return true;
    }
};

// The line for a step whose pieces each stayed under the threshold names the whole step: `step=total`, no
// phase and no detail, so neither the cheap phase the step happened to end in nor its last work is blamed.
inline Mark TotalMark(Mark const& mark)
{
    Mark total = mark;
    total.phase[0] = 0;
    CopyField(total.step, kStepLen, "total");
    total.detail[0] = 0;
    return total;
}

// One log line: `TortoiseBots: BOTSLOW ms=<n> bot=<name> guid=<n> map=<n> phase=<p> step=<s> detail=<d>`.
// BOTHANG uses the same shape with the pass's elapsed time. A field the mark did not fill reads `-`; the map
// reads `-` until the bot's character is known, because 0 is Eastern Kingdoms and not an absent map.
inline std::string Line(char const* tag, Mark const& mark, std::uint32_t ms)
{
    std::string out = "TortoiseBots: ";
    out += tag;
    out += " ms=";
    out += std::to_string(ms);
    out += " bot=";
    out += mark.bot[0] ? mark.bot : "-";
    out += " guid=";
    out += mark.guid ? std::to_string(mark.guid) : "-";
    out += " map=";
    out += mark.bot[0] ? std::to_string(mark.mapId) : "-";
    out += " phase=";
    out += mark.phase[0] ? mark.phase : "-";
    out += " step=";
    out += mark.step[0] ? mark.step : "-";
    out += " detail=";
    out += mark.detail[0] ? mark.detail : "-";
    return out;
}
} // namespace perfguard
} // namespace TortoiseBots
