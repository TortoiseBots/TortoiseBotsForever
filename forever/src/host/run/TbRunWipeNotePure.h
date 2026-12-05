// The wipe's return refusal note (TbRun.cpp): the candidate points its target search tried, newest first, with the
// nearest live unit read at each and the radius that held it. Pure: no game types, no server, tested by
// forever/tools/test_run_wipe_note.cpp. One line, cut at a candidate boundary when it outgrows its cap.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace TortoiseBots
{
namespace run
{
namespace wipenote
{
// One unit of a point's live read, on the point's own floor: its distance to the point and the radius it holds within
// (its aggro reach plus the check's margin, LiveHostileHoldsPoint).
struct LiveUnit
{
    float distanceYd = 0.0f;
    float clearYd = 0.0f;
};

// The unit the return's search held the point by: the nearest one whose own radius covers it, as the search's live
// check judges; the nearest one otherwise (the note still names what stands near). A nearer unit with a shorter reach
// must not hide the farther one that really held the landing. npos when the read found none.
constexpr std::size_t kNoUnit = static_cast<std::size_t>(-1);
inline std::size_t NearestHoldingUnit(std::vector<LiveUnit> const& units)
{
    std::size_t nearest = kNoUnit;
    std::size_t holding = kNoUnit;
    for (std::size_t i = 0; i < units.size(); ++i)
    {
        bool const holds = units[i].distanceYd <= units[i].clearYd;
        if (nearest == kNoUnit || units[i].distanceYd < units[nearest].distanceYd)
            nearest = i;
        if (holds && (holding == kNoUnit || units[i].distanceYd < units[holding].distanceYd))
            holding = i;
    }
    return holding != kNoUnit ? holding : nearest;
}

// One candidate the target search tried, as the glue read it: the plan's own hold (PointNearLivePack with no live
// read) and the live read of that point (the nearest living, not evading, hostile creature on its floor).
struct Candidate
{
    std::size_t step = 0;              // the plan step whose point it is (0-based)
    float x = 0.0f, y = 0.0f, z = 0.0f;
    bool planHeld = false;             // a plan pack's authored radius holds it
    std::size_t planStep = 0;          // that pack's step (0-based)
    float planClearYd = 0.0f;          // its radius plus the clearance the search used
    bool liveRead = false;             // the point was read live
    bool hasUnit = false;              // a unit of that read stands within the scan range on the point's floor
    std::uint32_t entry = 0;
    std::uint64_t guidLow = 0;
    std::uint32_t hpPct = 0;
    float liveDistanceYd = 0.0f;
    float liveClearYd = 0.0f;          // that unit's reach plus the margin the check used
    bool unitPacked = false;           // the unit stands in a live plan pack's footprint (by its position)
    std::size_t unitStep = 0;          // that pack's step (0-based; never matched by the unit's entry)
    float readRangeYd = 0.0f;          // the scan's radius
};

inline std::string Yd(float v)
{
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.1f", static_cast<double>(v));
    return buf;
}

// One candidate's text, without the leading separator.
inline std::string CandidateText(Candidate const& c)
{
    std::string out = "step " + std::to_string(c.step + 1) + " at " + Yd(c.x) + " " + Yd(c.y) + " " + Yd(c.z) + ": ";
    if (!c.liveRead)
        out += "live read none";
    else if (c.hasUnit)
    {
        out += "entry " + std::to_string(c.entry) + " guid " + std::to_string(c.guidLow) + " hp " +
            std::to_string(c.hpPct) + "% at " + Yd(c.liveDistanceYd) + " yd, clear " + Yd(c.liveClearYd) + " yd";
        if (c.unitPacked)
            out += ", in the pack of step " + std::to_string(c.unitStep + 1) + " by its position";
    }
    else
        out += "no live unit within " + Yd(c.readRangeYd) + " yd";
    if (c.planHeld)
        out += "; plan pack of step " + std::to_string(c.planStep + 1) + ", clear " + Yd(c.planClearYd) + " yd";
    return out;
}

// The refusal's appendix: every candidate, newest first, up to `maxChars` of candidates. When some do not fit, the
// line ends with `; ...` at the last whole candidate (never mid-number). Empty: no candidates.
inline std::string Detail(std::vector<Candidate> const& candidates, std::size_t maxChars = 640)
{
    std::string out = " (tried, newest first: ";
    std::size_t used = 0;
    std::size_t kept = 0;
    for (Candidate const& c : candidates)
    {
        std::string const text = CandidateText(c);
        std::size_t const cost = text.size() + (kept > 0 ? 2 : 0);
        if (used + cost > maxChars)
            break;
        if (kept > 0)
            out += "; ";
        out += text;
        used += cost;
        ++kept;
    }
    if (kept == 0)
        return std::string();
    if (kept < candidates.size())
        out += "; ...";
    out += ")";
    return out;
}
} // namespace wipenote
} // namespace run
} // namespace TortoiseBots
