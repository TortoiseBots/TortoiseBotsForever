// The level-zone spot rules, core- and engine-free: which validated graveyard spot of a level-fitting zone a bot is
// moved to - an alt that starts on its own outside its band, or a pool bot rescued after dying where it cannot
// survive. The host half (TbHostAltLevelZone.cpp) answers the switches, the world and the teleport.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace tbhost
{
namespace altlevelzone
{
namespace pure
{
constexpr int kMinBotLevel = 10;
constexpr int kMaxLevel = 60;
constexpr int kNearWindow = 5;
constexpr int kWideWindow = 8;
constexpr unsigned kMaxAttempts = 8;
// Attempts the near band leaves for the wider band when a wider-band spot exists: the first look must not spend the
// whole budget before the second one is tried.
constexpr unsigned kWideReserve = 3;
constexpr float kGuardRadiusYd = 120.0f;

// The core's AREATEAM_ALLY / AREATEAM_HORDE values (AreaTableEntry::FactionGroupMask).
constexpr std::uint8_t kAreaTeamAlly = 2;
constexpr std::uint8_t kAreaTeamHorde = 4;

enum class Team : std::uint8_t
{
    Alliance,
    Horde
};

enum class Skip : std::uint8_t
{
    None,
    BelowMinLevel,
    UnknownZoneLevel,
    InBand
};

enum class Reason : std::uint8_t
{
    Ok,
    Disabled,
    BelowMinLevel,
    Dead,
    Teleporting,
    InCombat,
    InFlight,
    GroupedWithPlayer,
    Instance,
    UnknownZoneLevel,
    InBand,
    NoSpot,
    TeleportFailed
};

inline char const* ReasonText(Reason why)
{
    switch (why)
    {
        case Reason::Ok: return "ok";
        case Reason::Disabled: return "disabled";
        case Reason::BelowMinLevel: return "below-min-level";
        case Reason::Dead: return "dead";
        case Reason::Teleporting: return "teleporting";
        case Reason::InCombat: return "in-combat";
        case Reason::InFlight: return "in-flight";
        case Reason::GroupedWithPlayer: return "grouped-with-player";
        case Reason::Instance: return "instance";
        case Reason::UnknownZoneLevel: return "unknown-zone-level";
        case Reason::InBand: return "in-band";
        case Reason::NoSpot: return "no-spot";
        case Reason::TeleportFailed: return "teleport-failed";
    }
    return "no-spot";
}

// One table row as the host knows it: homeMask and capital are filled from the area store at startup.
struct Spot
{
    std::uint32_t safeLoc = 0;
    std::uint32_t zone = 0;
    std::int32_t level = 0;
    std::uint32_t map = 0;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    std::uint8_t homeMask = 0;
    bool capital = false;
    std::string name;
};

// One answer the core's terrain gives for a point: the zone it lies in and the area under it.
struct Placement
{
    std::uint32_t zone = 0;
    std::uint32_t area = 0;
};

// Did the answer change once the point's tile was loaded? The core answers an unloaded tile from its grid file alone
// (the vmap manager has no map tree yet), so the first lookup of a destination can name the neighbouring zone where
// the second names an interior's own. The host logs the difference as the evidence that the load happened.
inline bool PlacementChanged(Placement const& cold, Placement const& loaded)
{
    return cold.zone != loaded.zone || cold.area != loaded.area;
}

// Why the startup index keeps or drops one row of the table. The point must be the core's own safe loc, on a
// continent, inside an area the store knows, and the core's terrain data must place that point in the zone the row
// names; the row's own level is evidence only, so a zone the world rates nothing drops the row too.
//
// `cold` is the point's first terrain answer, the lookup that loads its tile, and `loaded` the answer the server gives
// a player standing there. Only `loaded` decides: a grid answer can name the row's zone while the vmap tile under the
// point is a capital's floor or a building of a neighbouring zone, and a point neither read can place has no terrain
// the teleport could use.
enum class Drop : std::uint8_t
{
    None,
    NoSafeLoc,
    Elsewhere,
    NoMap,
    NotContinent,
    NoZone,
    PointUnplaced,
    ZoneMismatch,
    NoLevel
};

inline char const* DropText(Drop why)
{
    switch (why)
    {
        case Drop::None: return "kept";
        case Drop::NoSafeLoc: return "no such safe loc";
        case Drop::Elsewhere: return "the safe loc is elsewhere";
        case Drop::NoMap: return "no such map";
        case Drop::NotContinent: return "the map is not a continent";
        case Drop::NoZone: return "no such zone";
        case Drop::PointUnplaced: return "the terrain data cannot place its point";
        case Drop::ZoneMismatch: return "its point lies in another zone";
        case Drop::NoLevel: return "the world rates its zone no level";
    }
    return "the world rates its zone no level";
}

// The order is the order the host checks the stores, so the log line names the first answer that is missing.
inline Drop WhyDropSpot(bool safeLocKnown, bool samePoint, bool mapKnown, bool continent, bool zoneKnown,
    Placement const& cold, Placement const& loaded, std::uint32_t rowZone, bool levelKnown)
{
    if (!safeLocKnown)
        return Drop::NoSafeLoc;
    if (!samePoint)
        return Drop::Elsewhere;
    if (!mapKnown)
        return Drop::NoMap;
    if (!continent)
        return Drop::NotContinent;
    if (!zoneKnown)
        return Drop::NoZone;
    if (!cold.zone || !loaded.zone)
        return Drop::PointUnplaced;
    if (loaded.zone != rowZone)
        return Drop::ZoneMismatch;
    if (!levelKnown)
        return Drop::NoLevel;
    return Drop::None;
}

// The shape of the shared level-fitting rule: a zone within +-window of the bot's level, clamped to 1..60; a capital
// never fits (capitals carry a nominal level of 10).
inline bool InWindow(std::int32_t zoneLevel, std::int32_t botLevel, int window, bool capital)
{
    if (capital)
        return false;
    std::int32_t const lower = botLevel - window < 1 ? 1 : botLevel - window;
    std::int32_t const upper = botLevel + window > kMaxLevel ? kMaxLevel : botLevel + window;
    return zoneLevel >= lower && zoneLevel <= upper;
}

// Does the bot have to move at all? An unknown current level fails closed: it stays.
inline Skip WhySkip(std::int32_t botLevel, std::int32_t currentLevel, bool currentCapital)
{
    if (botLevel < kMinBotLevel)
        return Skip::BelowMinLevel;
    if (currentLevel <= 0)
        return Skip::UnknownZoneLevel;
    if (InWindow(currentLevel, botLevel, kNearWindow, currentCapital))
        return Skip::InBand;
    return Skip::None;
}

// A zone whose faction group is the other team's home zone is never a candidate for this team. A zone with no mask
// (contested) and a zone that names both teams fit.
inline bool EnemyHome(std::uint8_t homeMask, Team team)
{
    return (homeMask == kAreaTeamAlly && team == Team::Horde) || (homeMask == kAreaTeamHorde && team == Team::Alliance);
}

// A spot is strictly closer to the bot's level than the zone the bot stands in; a capital counts as infinitely far.
inline bool Improves(std::int32_t spotLevel, std::int32_t botLevel, std::int32_t currentLevel, bool currentCapital)
{
    if (currentCapital)
        return true;
    std::int32_t const spotDistance = spotLevel > botLevel ? spotLevel - botLevel : botLevel - spotLevel;
    std::int32_t const currentDistance = currentLevel > botLevel ? currentLevel - botLevel : botLevel - currentLevel;
    return spotDistance < currentDistance;
}

// Indexes of the spots that fit the bot and the team, in table order.
inline std::vector<std::size_t> Candidates(std::vector<Spot> const& spots, std::int32_t botLevel, int window, Team team)
{
    std::vector<std::size_t> found;
    for (std::size_t i = 0; i < spots.size(); ++i)
    {
        Spot const& spot = spots[i];
        if (spot.capital || !InWindow(spot.level, botLevel, window, spot.capital))
            continue;
        if (EnemyHome(spot.homeMask, team))
            continue;
        found.push_back(i);
    }
    return found;
}

// Spots a post-death rescue may move a bot to: the alt start's near window and team rules, minus the zone the bot
// stands in. A rescue that landed back in the same zone would walk the bot into the same guards or mobs. An unknown
// current zone excludes nothing (the caller fails closed on the miss before asking). `sameMap` pins the rescue to one
// continent: a bot working a guild order must not be moved off the ground its order can farm.
inline constexpr std::uint32_t kAnyMap = 0xFFFFFFFFu;

inline std::vector<std::size_t> RelocationCandidates(std::vector<Spot> const& spots, std::int32_t botLevel, Team team,
    std::uint32_t currentZone, std::uint32_t sameMap = kAnyMap)
{
    std::vector<std::size_t> found = Candidates(spots, botLevel, kNearWindow, team);
    found.erase(std::remove_if(found.begin(), found.end(),
        [&spots, currentZone, sameMap](std::size_t index)
        {
            return (currentZone && spots[index].zone == currentZone) ||
                (sameMap != kAnyMap && spots[index].map != sameMap);
        }), found.end());
    return found;
}

// One band's share of the plan: the candidate zones in random order, each zone's own spots in random order, then the
// spots handed out round-robin across the zones, so a zone's second graveyard follows its first and a guarded or
// refused point never shadows the zone's other spots. At most `limit` entries, and no spot listed twice over `used`.
// `rnd(n)` returns 0..n-1.
inline std::vector<std::size_t> PlanPass(std::vector<Spot> const& spots, std::vector<std::size_t> const& cand,
    std::vector<char>& used, std::size_t limit, std::function<std::size_t(std::size_t)>& rnd)
{
    std::vector<std::uint32_t> zoneOrder;
    std::vector<std::vector<std::size_t>> byZone;
    for (std::size_t const index : cand)
    {
        if (index >= spots.size() || used[index])
            continue;
        std::uint32_t const zone = spots[index].zone;
        std::size_t at = 0;
        while (at < zoneOrder.size() && zoneOrder[at] != zone)
            ++at;
        if (at == zoneOrder.size())
        {
            zoneOrder.push_back(zone);
            byZone.push_back({index});
        }
        else
            byZone[at].push_back(index);
    }

    for (std::size_t left = zoneOrder.size(); left > 1; --left)
    {
        std::size_t const pick = rnd(left) % left;
        std::swap(zoneOrder[left - 1], zoneOrder[pick]);
        std::swap(byZone[left - 1], byZone[pick]);
    }
    for (std::vector<std::size_t>& spotsOfZone : byZone)
        for (std::size_t left = spotsOfZone.size(); left > 1; --left)
        {
            std::size_t const pick = rnd(left) % left;
            std::swap(spotsOfZone[left - 1], spotsOfZone[pick]);
        }

    std::vector<std::size_t> order;
    for (std::size_t round = 0; order.size() < limit; ++round)
    {
        bool any = false;
        for (std::vector<std::size_t> const& spotsOfZone : byZone)
        {
            if (round >= spotsOfZone.size())
                continue;
            any = true;
            if (order.size() >= limit)
                break;
            std::size_t const index = spotsOfZone[round];
            used[index] = 1;
            order.push_back(index);
        }
        if (!any)
            break;
    }
    return order;
}

// The whole fallback plan in the order it is tried: the near band first, then the spots only the wider band fits.
// The near band leaves kWideReserve attempts for the wider band whenever one is available, so a run of guarded or
// refused near points cannot spend the budget before the second look; every entry is a distinct spot index.
inline std::vector<std::size_t> AttemptPlan(std::vector<Spot> const& spots, std::vector<std::size_t> const& near,
    std::vector<std::size_t> const& wide, std::function<std::size_t(std::size_t)> rnd)
{
    std::vector<char> used(spots.size(), 0);
    std::size_t const nearLimit =
        wide.empty() || kMaxAttempts <= kWideReserve ? kMaxAttempts : kMaxAttempts - kWideReserve;
    std::vector<std::size_t> plan = PlanPass(spots, near, used, nearLimit, rnd);
    std::vector<std::size_t> const rest = PlanPass(spots, wide, used, kMaxAttempts - plan.size(), rnd);
    plan.insert(plan.end(), rest.begin(), rest.end());
    return plan;
}

// Levels 10..60 with no candidate for the team in the near window, for the startup warning.
inline std::vector<int> UncoveredLevels(std::vector<Spot> const& spots, Team team)
{
    std::vector<int> uncovered;
    for (int level = kMinBotLevel; level <= kMaxLevel; ++level)
        if (Candidates(spots, level, kNearWindow, team).empty())
            uncovered.push_back(level);
    return uncovered;
}
} // namespace pure
} // namespace altlevelzone
} // namespace tbhost
