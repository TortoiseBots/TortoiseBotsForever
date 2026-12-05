#pragma once

// Warsong Gulch objective play (BG3). Core-free: the host reads the flag world states and the carrier positions from the match,
// the bot's side, role, position and the map's two flag stands, and gets back one step of the match. The step's action is what
// the bot does with `point` (stand near it, walk to it) and with `click` (use the flag object at that point).
//
// The roles are a roster split: about four bots in ten carry, three in ten defend, the rest play midfield, and a team of one
// still has a carrier. A bot's role is its own for its whole stay in the match: WsgStickyRoles keeps it through death and
// resurrection, a bot that enters takes a role whose quota is short, and a role whose holder leaves is refilled. Ranks within
// the split are the bot's guid order among its team's free bots present in the instance.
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
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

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

// A bot's role for its stay in the match. `order` is when it last took that role (bigger is newer): a role move always picks
// the holder who has held its surplus role longest, so the same bots are not shuffled back and forth.
struct WsgRoleSlot
{
    std::uint64_t guid = 0;
    WsgRole role = WsgRole::Midfielder;
    std::uint32_t order = 0;
};

// The roles of a team, sticky for each bot's stay. `roster` is the guids of the team's free bots present in the instance,
// dead or alive, ascending; `previous` is the last answer for the same match. A present bot keeps the role it had, a bot the
// roster has just gained takes a role whose quota is short, and every role whose holder left is refilled from a role over its
// quota, midfield included. `flagCarrier` is the bot carrying the flag, kept out of those moves: it stays in its role while it
// runs. A death or a resurrection changes nothing: the bot is still in the match.
inline std::vector<WsgRoleSlot> WsgStickyRoles(std::vector<std::uint64_t> const& roster,
    std::vector<WsgRoleSlot> const& previous, std::uint64_t flagCarrier = 0)
{
    std::vector<WsgRoleSlot> roles;
    roles.reserve(roster.size());
    std::vector<char> assigned(roster.size(), 0);
    std::array<std::uint32_t, 3> counts{};
    std::uint32_t nextOrder = 1;
    for (WsgRoleSlot const& slot : previous)
        nextOrder = std::max(nextOrder, slot.order + 1);
    for (std::size_t i = 0; i < roster.size(); ++i)
    {
        WsgRole role = WsgRole::Midfielder;
        std::uint32_t order = 0;
        for (WsgRoleSlot const& slot : previous)
            if (slot.guid == roster[i])
            {
                role = slot.role;
                order = slot.order;
                assigned[i] = 1;
                break;
            }
        roles.push_back({ roster[i], role, order });
        if (assigned[i])
            ++counts[std::size_t(role)];
    }

    WsgRoleCounts const split = WsgRoleSplit(std::uint32_t(roster.size()));
    std::uint32_t const teamBots = std::uint32_t(roster.size());
    auto const quotaOf = [&](WsgRole role) -> std::uint32_t
    {
        return role == WsgRole::Carrier ? split.carriers
            : role == WsgRole::Defender ? split.defenders
            : teamBots - split.carriers - split.defenders;
    };

    // Fill one role up to its quota: a newcomer first, otherwise promote a holder of a role over its own quota (the largest
    // surplus, then the longest-held role), which is what refills a role whose holder left. The flag carrier is not moved.
    auto const fill = [&](WsgRole want)
    {
        while (counts[std::size_t(want)] < quotaOf(want))
        {
            int pick = -1;
            for (std::size_t i = 0; i < roles.size(); ++i)
                if (!assigned[i])
                {
                    pick = int(i);
                    break;
                }
            if (pick < 0)
            {
                std::uint32_t bestSurplus = 0;
                for (std::size_t i = 0; i < roles.size(); ++i)
                {
                    if (!assigned[i] || roles[i].guid == flagCarrier)
                        continue;
                    WsgRole const role = roles[i].role;
                    if (role == want)
                        continue;
                    std::uint32_t const surplus = counts[std::size_t(role)] > quotaOf(role)
                        ? counts[std::size_t(role)] - quotaOf(role) : 0;
                    if (surplus == 0)
                        continue;
                    if (surplus > bestSurplus ||
                        (surplus == bestSurplus && (pick < 0 || roles[i].order < roles[std::size_t(pick)].order)))
                    {
                        bestSurplus = surplus;
                        pick = int(i);
                    }
                }
            }
            if (pick < 0)
                return;
            if (assigned[std::size_t(pick)])
                --counts[std::size_t(roles[std::size_t(pick)].role)];
            roles[std::size_t(pick)].role = want;
            roles[std::size_t(pick)].order = nextOrder++;
            assigned[std::size_t(pick)] = 1;
            ++counts[std::size_t(want)];
        }
    };
    fill(WsgRole::Carrier);
    fill(WsgRole::Defender);
    fill(WsgRole::Midfielder);
    return roles;
}

// The role a bot holds in the last answer, and midfielder when it is not in it (a bound bot, or a lane that has not ticked).
inline WsgRole WsgRoleInRoster(std::vector<WsgRoleSlot> const& roles, std::uint64_t guid)
{
    for (WsgRoleSlot const& slot : roles)
        if (slot.guid == guid)
            return slot.role;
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

    // Rule 5: midfield escorts our carrier, chases theirs, helps with a dropped flag underfoot, and holds the middle. A dropped
    // enemy flag underfoot is picked up even when its carrier died with it, so the flag does not lie there for the round.
    if (facts.ownFlag == WsgFlagState::Dropped && facts.ownDroppedKnown &&
        detail::WsgDistance2d(facts.position, facts.ownDroppedPoint) <= kWsgAssistYd)
        return WsgMake(WsgAction::Click, WsgWhy::ReturnFlag, facts.ownDroppedPoint, WsgClick::OwnDroppedFlag);
    if (facts.enemyFlag == WsgFlagState::Dropped && facts.enemyDroppedKnown &&
        detail::WsgDistance2d(facts.position, facts.enemyDroppedPoint) <= kWsgAssistYd)
        return WsgMake(WsgAction::Click, WsgWhy::EnemyDropped, facts.enemyDroppedPoint, WsgClick::EnemyDroppedFlag);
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
