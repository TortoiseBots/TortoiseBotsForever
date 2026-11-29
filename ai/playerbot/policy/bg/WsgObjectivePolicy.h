#pragma once

// Warsong Gulch objective play (BG3). Core-free: the host reads the flag world states and the carrier positions from the match,
// the bot's side, role, position and the map's two flag stands, and gets back one step of the match. The step's action is what
// the bot does with `point` (stand near it, walk to it) and with `click` (use the flag object at that point).
//
// The roles are a roster split: about four bots in ten carry, three in ten defend, the rest play midfield, and a team of one
// still has a carrier. Rank is the bot's order by guid among its own team's bots, so the split is stable while the roster is.
//
// The rules, in order:
//   0 a bound bot (a human commands it) has no objective: its human's orders win;
//   1 before STATUS_IN_PROGRESS: hold at the side's start location;
//   2 a bot carrying the enemy flag runs to its own flag stand, where the core captures it while its own flag is in base; while
//     its own flag is out the same walk puts it in the fight to get that flag back;
//   3 a carrier (no enemy flag yet) uses the enemy flag stand while the enemy flag is in base, chases the dropped enemy flag, or
//     escorts its own team's carrier and otherwise pushes the enemy flag stand;
//   4 a defender returns its own flag when it lies on the ground, chases the enemy carrier when its flag is carried, and holds
//     the flag room otherwise;
//   5 a midfielder escorts its carrier, chases the enemy carrier, returns its own dropped flag when it is close, and otherwise
//     fights at the middle of the map.
//
// A flag on the ground is only worth a non-specialist's walk inside kWsgAssistYd; a defender and a carrier go to it from
// anywhere, because returning or taking it is their job. kWsgDefendStandYd keeps a defender's hold point off the stand itself, so
// a flag stand is never blocked by one bot standing on it.

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "BgIds.h"
#include "BgLimits.h"

namespace TortoiseBots
{
namespace bg
{

// The core writes 1 in the flag's "taken" world state while a player carries it, -1 while it lies on the ground, 0 at its stand
// (battleground_warsong_gulch.cpp, PickUpFlag / HandleFlagDrop / PlaceFlagInBase).
enum class WsgFlagState : std::int8_t
{
    InBase = 0,
    Carried = 1,
    Dropped = -1,
};

inline constexpr WsgFlagState WsgDecodeFlagState(std::int32_t value)
{
    return value > 0 ? WsgFlagState::Carried : value < 0 ? WsgFlagState::Dropped : WsgFlagState::InBase;
}

enum class WsgRole : std::uint8_t
{
    Carrier = 0,
    Defender,
    Midfielder,
};

// The split of a team (four carriers, three defenders, three midfielders in ten), with one carrier even for a team of one: a
// lone bot that played midfield would never touch a flag.
struct WsgRoleCounts
{
    std::uint32_t carriers = 0;
    std::uint32_t defenders = 0;
};

inline constexpr WsgRoleCounts WsgRoleSplit(std::uint32_t teamBots)
{
    if (teamBots == 0)
        return {};
    return { std::max<std::uint32_t>(1, (teamBots * 4 + 5) / 10), (teamBots * 3 + 5) / 10 };
}

// The role of the bot whose guid counter is `rank`-th among its team's bots (0 is the lowest).
inline constexpr WsgRole WsgRoleOf(std::uint32_t teamBots, std::uint32_t rank)
{
    WsgRoleCounts const counts = WsgRoleSplit(teamBots);
    if (rank < counts.carriers)
        return WsgRole::Carrier;
    if (rank < counts.carriers + counts.defenders)
        return WsgRole::Defender;
    return WsgRole::Midfielder;
}

inline constexpr char const* WsgRoleWord(WsgRole role)
{
    switch (role)
    {
        case WsgRole::Carrier: return "carrier";
        case WsgRole::Defender: return "defender";
        default: return "midfielder";
    }
}

struct WsgPoint
{
    float x = 0;
    float y = 0;
    float z = 0;
};

enum class WsgClick : std::uint8_t
{
    None = 0,
    EnemyFlag,          // the enemy flag at its stand
    OwnDroppedFlag,     // our flag on the ground, returned by a click
    EnemyDroppedFlag,   // the enemy flag on the ground, taken by a click
};

enum class WsgAction : std::uint8_t
{
    None = 0,
    Hold,
    Move,
    Click,
};

// Why the step was taken, for `.tb bg status` and `.tb bg events`.
enum class WsgWhy : std::uint8_t
{
    None = 0,
    Start,
    CarryHome,
    EnemyFlag,
    EnemyDropped,
    Escort,
    Chase,
    ReturnFlag,
    FlagRoom,
    Push,
    Midfield,
};

struct WsgObjective
{
    WsgAction action = WsgAction::None;
    WsgClick click = WsgClick::None;
    WsgWhy why = WsgWhy::None;
    WsgPoint point;
};

struct WsgObjectiveFacts
{
    bool inProgress = false;
    bool bound = false;
    WsgRole role = WsgRole::Midfielder;
    WsgFlagState ownFlag = WsgFlagState::InBase;     // the flag of the bot's side
    WsgFlagState enemyFlag = WsgFlagState::InBase;   // the other side's flag
    bool carriesEnemyFlag = false;                  // the bot holds the enemy flag's carrier aura
    WsgPoint position;
    WsgPoint start;                                 // the bot's side's start location
    WsgPoint ownFlagStand;                          // the bot's own flag stand, also its capture point
    WsgPoint enemyFlagStand;
    bool teamCarrierKnown = false;                  // one of our players carries the enemy flag
    WsgPoint teamCarrierPoint;
    bool enemyCarrierKnown = false;                 // one of their players carries our flag
    WsgPoint enemyCarrierPoint;
    bool ownDroppedKnown = false;                   // our flag lies on the ground
    WsgPoint ownDroppedPoint;
    bool enemyDroppedKnown = false;                 // the enemy's flag lies on the ground
    WsgPoint enemyDroppedPoint;
};

namespace detail
{

inline float WsgDistance2d(WsgPoint const& a, WsgPoint const& b)
{
    float const dx = a.x - b.x;
    float const dy = a.y - b.y;
    return std::sqrt(dx * dx + dy * dy);
}

// The point `radius` from `centre` on the line back to where the bot stands, and the bot's own position when it is already
// inside the radius: the bot converges and stops instead of stepping past the stand.
inline WsgPoint WsgHoldPoint(WsgPoint const& centre, WsgPoint const& position, float radius)
{
    float const dx = position.x - centre.x;
    float const dy = position.y - centre.y;
    float const dz = position.z - centre.z;
    float const distance = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (distance <= radius || distance <= 0)
        return position;
    float const scale = radius / distance;
    return { centre.x + dx * scale, centre.y + dy * scale, centre.z + dz * scale };
}

inline WsgPoint WsgMidPoint(WsgPoint const& a, WsgPoint const& b)
{
    return { (a.x + b.x) / 2, (a.y + b.y) / 2, (a.z + b.z) / 2 };
}

inline WsgObjective WsgMake(WsgAction action, WsgWhy why, WsgPoint const& point, WsgClick click = WsgClick::None)
{
    WsgObjective objective;
    objective.action = action;
    objective.click = click;
    objective.why = why;
    objective.point = point;
    return objective;
}

} // namespace detail

inline WsgObjective WsgChooseObjective(WsgObjectiveFacts const& facts)
{
    using detail::WsgMake;

    // Rule 0: a bot a human commands has no objective of its own.
    if (facts.bound)
        return WsgObjective();

    // Rule 1: the match has not started yet.
    if (!facts.inProgress)
        return WsgMake(WsgAction::Hold, WsgWhy::Start, facts.start);

    // Rule 2: a carrier runs its flag home; the core captures it there while our flag is in base.
    if (facts.carriesEnemyFlag)
        return WsgMake(WsgAction::Move, WsgWhy::CarryHome, facts.ownFlagStand);

    if (facts.role == WsgRole::Carrier)
    {
        // Rule 3: take the enemy flag, chase it when it is on the ground, or help the teammate who already has it.
        if (facts.enemyFlag == WsgFlagState::InBase)
            return WsgMake(WsgAction::Click, WsgWhy::EnemyFlag, facts.enemyFlagStand, WsgClick::EnemyFlag);
        if (facts.enemyFlag == WsgFlagState::Dropped && facts.enemyDroppedKnown)
            return WsgMake(WsgAction::Click, WsgWhy::EnemyDropped, facts.enemyDroppedPoint, WsgClick::EnemyDroppedFlag);
        if (facts.enemyFlag == WsgFlagState::Carried && facts.teamCarrierKnown)
            return detail::WsgDistance2d(facts.position, facts.teamCarrierPoint) <= kWsgEscortYd
                ? WsgMake(WsgAction::Hold, WsgWhy::Escort, facts.position)
                : WsgMake(WsgAction::Move, WsgWhy::Escort, facts.teamCarrierPoint);
        return WsgMake(WsgAction::Move, WsgWhy::Push, facts.enemyFlagStand);
    }

    if (facts.role == WsgRole::Defender)
    {
        // Rule 4: return our flag from the ground, hunt its carrier, otherwise hold the flag room.
        if (facts.ownFlag == WsgFlagState::Dropped && facts.ownDroppedKnown)
            return WsgMake(WsgAction::Click, WsgWhy::ReturnFlag, facts.ownDroppedPoint, WsgClick::OwnDroppedFlag);
        if (facts.ownFlag == WsgFlagState::Carried && facts.enemyCarrierKnown)
            return WsgMake(WsgAction::Move, WsgWhy::Chase, facts.enemyCarrierPoint);
        return WsgMake(WsgAction::Hold, WsgWhy::FlagRoom,
            detail::WsgHoldPoint(facts.ownFlagStand, facts.position, kWsgDefendStandYd));
    }

    // Rule 5: midfield escorts our carrier, chases theirs, helps with a dropped flag underfoot, and holds the middle.
    if (facts.ownFlag == WsgFlagState::Dropped && facts.ownDroppedKnown &&
        detail::WsgDistance2d(facts.position, facts.ownDroppedPoint) <= kWsgAssistYd)
        return WsgMake(WsgAction::Click, WsgWhy::ReturnFlag, facts.ownDroppedPoint, WsgClick::OwnDroppedFlag);
    if (facts.teamCarrierKnown)
        return detail::WsgDistance2d(facts.position, facts.teamCarrierPoint) <= kWsgEscortYd
            ? WsgMake(WsgAction::Hold, WsgWhy::Escort, facts.position)
            : WsgMake(WsgAction::Move, WsgWhy::Escort, facts.teamCarrierPoint);
    if (facts.enemyCarrierKnown)
        return WsgMake(WsgAction::Move, WsgWhy::Chase, facts.enemyCarrierPoint);
    return WsgMake(WsgAction::Move, WsgWhy::Midfield, detail::WsgMidPoint(facts.ownFlagStand, facts.enemyFlagStand));
}

inline constexpr char const* WsgWhyWord(WsgWhy why)
{
    switch (why)
    {
        case WsgWhy::Start: return "start";
        case WsgWhy::CarryHome: return "carry-home";
        case WsgWhy::EnemyFlag: return "enemy-flag";
        case WsgWhy::EnemyDropped: return "enemy-flag-dropped";
        case WsgWhy::Escort: return "escort";
        case WsgWhy::Chase: return "chase-carrier";
        case WsgWhy::ReturnFlag: return "return-flag";
        case WsgWhy::FlagRoom: return "flag-room";
        case WsgWhy::Push: return "push";
        case WsgWhy::Midfield: return "midfield";
        default: return "-";
    }
}

// The two flag world states the round reads must be scoped to map 489: a realm-wide value would let two matches overwrite each
// other's flag states. The score states are the status line's business, not the round's. The first failing id, or 0 when both pass.
template <typename IsScopedFn>
inline std::int32_t WsgFirstUnscopedWorldState(IsScopedFn&& isScoped)
{
    for (std::int32_t id : { kWsgFlagTakenAlliance, kWsgFlagTakenHorde })
        if (!isScoped(id))
            return id;
    return 0;
}

} // namespace bg
} // namespace TortoiseBots
