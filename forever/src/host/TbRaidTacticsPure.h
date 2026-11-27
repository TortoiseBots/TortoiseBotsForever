// The raid tactics verbs without the core: the tank-face landing point, the douse pick, the status text and the
// answer caps (TBF #357). Core-free so forever/tools/test_raid_tactics_pure.cpp runs it standalone; the live half that
// reads the world and moves the bot is host/TbHostRaidTactics.cpp.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace TortoiseBots
{
namespace raidtactics
{
namespace pure
{
// The per-requester wait between two tank-face or douse orders.
inline constexpr std::int64_t kRaidVerbCooldownMs = 2000;
// The landing is this far past the bot, away from the raid, clamped: far enough that the boss's front turns off the
// raid, near enough that the tank does not run out of the fight.
inline constexpr float kTankFaceMinPullYd = 6.0f;
inline constexpr float kTankFaceMaxPullYd = 20.0f;
// Group members farther than this from the tank are not the raid the boss is being turned away from.
inline constexpr float kAnchorRadiusYd = 60.0f;
// A tank this close to the raid's centre has no direction to walk to.
inline constexpr float kDegenerateYd = 1.0f;
// A landing this much above or below the tank is a platform edge, not a step.
inline constexpr float kFloorDeltaMaxYd = 4.0f;
// A path 1.5x longer than the straight line walks around a wall, not out of the boss's reach.
inline constexpr float kPathDetourMax = 1.5f;
// The chat form of `raid status` shows this many bots, then one "more bots" line.
inline constexpr std::size_t kStatusChatMaxLines = 10;
// The ACK detail of tankface/douse names this many acting bots, then "+N".
inline constexpr std::size_t kNameListMax = 6;

struct Pt
{
    float x = 0.0f;
    float y = 0.0f;
};

inline float Dist(Pt a, Pt b)
{
    return std::hypot(b.x - a.x, b.y - a.y);
}

// The raid's centre: the mean of the anchors. False when there is no anchor.
inline bool Centroid(std::vector<Pt> const& anchors, Pt& out)
{
    if (anchors.empty())
        return false;
    double sumX = 0.0, sumY = 0.0;
    for (Pt const& anchor : anchors)
    {
        sumX += anchor.x;
        sumY += anchor.y;
    }
    out.x = static_cast<float>(sumX / static_cast<double>(anchors.size()));
    out.y = static_cast<float>(sumY / static_cast<double>(anchors.size()));
    return true;
}

// Where the tank steps to turn the boss: straight away from the raid's centroid, one pull past the bot and no more
// than the cap. False when there is no anchor or the tank already stands on the centroid (no direction).
inline bool TankFacePoint(Pt bot, Pt boss, std::vector<Pt> const& anchors, Pt& out)
{
    Pt centre;
    if (!Centroid(anchors, centre))
        return false;
    float const away = Dist(centre, bot);
    if (away < kDegenerateYd)
        return false;
    float const pull = std::min(Dist(bot, boss) + kTankFaceMinPullYd, kTankFaceMaxPullYd);
    out.x = bot.x + pull * ((bot.x - centre.x) / away);
    out.y = bot.y + pull * ((bot.y - centre.y) / away);
    return true;
}

inline bool FloorOk(float botZ, float landZ, bool found)
{
    return found && std::fabs(landZ - botZ) <= kFloorDeltaMaxYd;
}

// A route the tank can walk: the navmesh built the whole way to the landing. `navigable` is false for the straight-line
// fallback a missing tile or an off-mesh endpoint produces, for a shortcut and for a partial route, so those never pass
// the detour test below. A detour longer than the cap walks around a wall, not out of the boss's reach.
inline bool PathOk(float pathLen, float straightLen, bool navigable)
{
    return navigable && pathLen <= kPathDetourMax * std::max(straightLen, 1.0f);
}

// The tank before the step. The step is a HIGHEST-priority move, the same priority as the core's fear and confusion
// generators, and the core replaces a generator at equal priority: ordering the step on a tank the boss already holds by
// a fear, confusion or stun would take that movement away and steer the tank itself. So the tank must still own its
// movement, stand free of a root and be between casts.
struct TankFaceState
{
    bool tank = false;
    bool alive = false;
    bool lossOfControl = false;   // feared, charmed, confused, stunned or possessed
    bool rooted = false;
    bool casting = false;
};

// The state that keeps the tank from stepping, as the refusal's own words. Empty means the step is allowed.
inline char const* TankFaceBlocker(TankFaceState const& state)
{
    if (!state.tank)
        return "not a tank";
    if (!state.alive)
        return "dead";
    if (state.lossOfControl)
        return "under loss of control";
    if (state.rooted)
        return "rooted";
    if (state.casting)
        return "casting";
    return "";
}

inline bool TankFaceAllowed(TankFaceState const& state)
{
    return TankFaceBlocker(state)[0] == '\0';
}

struct DouseRow
{
    std::uint32_t item = 0;
    std::uint32_t object = 0;
    float range = 0.0f;
    std::uint32_t runeData = 0;   // the owning instance script's completion record for this rune
};

struct DousePick
{
    bool ok = false;
    std::uint32_t item = 0;
    std::uint32_t object = 0;
    std::string reason;   // no-item | no-rune | ""
};

// A rune the instance already records as done is skipped: using a quintessence on it spends the item and changes nothing.
inline bool RuneEligible(bool done)
{
    return !done;
}

// A douse counts only when the instance's own record for that rune moved from not done to done. The rune game object is
// a button that re-arms after its auto-close timer and the core's rune AI accepts another use on a completed rune, so
// its active state afterwards is not proof; and a use the core refuses, or that leaves the record alone, doused nothing.
inline bool RuneDoused(bool doneBefore, bool doneAfter)
{
    return !doneBefore && doneAfter;
}

// The first row in file order whose item the bot carries and whose object it stands within range of. The item count
// is asked once per item; the nearest object is asked once per carried row and only until a row wins.
inline DousePick PickDouse(std::vector<DouseRow> const& rows,
    std::function<std::uint32_t(std::uint32_t)> itemCount,
    std::function<float(std::uint32_t, float)> nearestObject)
{
    std::unordered_map<std::uint32_t, std::uint32_t> counts;
    bool anyItem = false;
    for (DouseRow const& row : rows)
    {
        auto const found = counts.find(row.item);
        std::uint32_t count = 0;
        if (found != counts.end())
            count = found->second;
        else
            count = counts.emplace(row.item, itemCount(row.item)).first->second;
        if (!count)
            continue;
        anyItem = true;
        if (nearestObject(row.object, row.range) < 0.0f)
            continue;
        DousePick pick;
        pick.ok = true;
        pick.item = row.item;
        pick.object = row.object;
        return pick;
    }
    DousePick pick;
    pick.reason = anyItem ? "no-rune" : "no-item";
    return pick;
}

// The reason of the bot that got furthest, so a refusal says what the scope came closest to doing. Empty -> "failed".
inline std::string FurthestReason(std::vector<std::string> const& reasons)
{
    struct Rank
    {
        char const* reason;
        int rank;
    };
    static constexpr Rank kRanks[] = {
        { "no-tank", 1 },
        { "no-target", 2 },
        { "no-item", 3 },
        { "no-anchor", 4 },
        { "no-rune", 5 },
        { "no-path", 6 },
        { "cast-failed", 7 },
        { "unsupported", 8 },
    };
    std::string furthest;
    int best = 0;
    for (std::string const& reason : reasons)
        for (Rank const& rank : kRanks)
            if (reason == rank.reason && rank.rank > best)
            {
                best = rank.rank;
                furthest = reason;
            }
    return furthest.empty() ? "failed" : furthest;
}

// The refused bots an ERR text names, with the reason's own words when it has some.
inline constexpr std::size_t kRefusalMax = 3;

struct Refusal
{
    std::string name;
    std::string code;
    std::string detail;   // empty when the code says enough
};

inline std::string RefusalText(std::vector<Refusal> const& bots)
{
    std::string text;
    for (std::size_t i = 0; i < bots.size() && i < kRefusalMax; ++i)
    {
        if (i)
            text += ", ";
        text += bots[i].name + " (" + bots[i].code;
        if (!bots[i].detail.empty())
            text += ": " + bots[i].detail;
        text += ')';
    }
    return text;
}

// The `raid status` detail: the raid work this bot can do, in a fixed order. An empty list is the map answer, which is
// TB's wording for a bot with no raid strategy running.
inline std::string StatusText(bool boss, bool reactions, bool consumables, bool resist, bool dungeonMap,
    std::uint32_t mapId)
{
    std::string text;
    auto add = [&text](char const* token)
    {
        if (!text.empty())
            text += ',';
        text += token;
    };
    if (boss)
        add("boss tactics");
    if (reactions)
        add("raid reactions");
    if (consumables)
        add("raid consumables");
    if (resist)
        add("resist gear");
    if (!text.empty())
        return text;
    if (dungeonMap)
        return "instance map " + std::to_string(mapId) + ", no raid strategy";
    return "outdoor";
}

// The acting bots of a tankface/douse ACK: the first kNameListMax, then "+N".
inline std::string NameList(std::vector<std::string> const& names)
{
    std::string text;
    std::size_t const shown = std::min(names.size(), kNameListMax);
    for (std::size_t i = 0; i < shown; ++i)
    {
        if (i)
            text += ',';
        text += names[i];
    }
    if (names.size() > shown)
        text += ",+" + std::to_string(names.size() - shown);
    return text;
}

// The per-requester wait: `elapsedMs` is the core's wrap-safe getMSTimeDiff of two getMSTime() stamps, whose 32-bit
// millisecond clock wraps after about 49.7 days. A widened subtraction of a stamp taken before the wrap would read as
// negative and lock the player out for another cycle; this rule never sees a negative number.
inline bool CooldownOk(std::uint32_t elapsedMs)
{
    return elapsedMs >= static_cast<std::uint32_t>(kRaidVerbCooldownMs);
}

// How many of the scope's status lines are printed: the chat sink cuts at kStatusChatMaxLines, the addon shows all.
inline bool CapStatusLines(std::size_t scopeSize, bool chatForm, std::size_t& shown)
{
    if (!chatForm)
    {
        shown = scopeSize;
        return false;
    }
    shown = std::min(scopeSize, kStatusChatMaxLines);
    return scopeSize > shown;
}
} // namespace pure
} // namespace raidtactics
} // namespace TortoiseBots
