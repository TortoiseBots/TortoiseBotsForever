#pragma once

// Arathi Basin objective play (BG4). Core-free: the host reads the five node states from the core's world-state table, the bot's
// side, role, position and the map's five node points, and gets back one step of the match. The step's action is what the bot
// does with `point` (stand near it, walk to it) and with `node` (use that node's banner when close).
//
// The roles are a guid split: one bot in five defends, the rest attack. A defender answers the first node of its side an enemy
// has assaulted, otherwise it stands at the nearest node its side still holds, and with none it takes its home node back. An
// attacker walks its side's order and uses the banner of the first node its side neither holds nor is already taking; a node it
// took stays held beside until it flips or the core's one-minute capture window passes. With every node of the order ours, it
// garrisons the nearest one.
//
// The node state is the one state world state that reads 1 (BgIds.h kAbNodeStateWorldStates: +0 alliance held, +1 horde held,
// +2 alliance contested, +3 horde contested). Neutral is all four at 0. A node the host could not walk to (routeBlocked) and a
// node whose banner did not change the state after the bounded retries (clickBlocked) are skipped the way Alterac Valley skips
// them, so a bot goes to an objective it can reach instead of standing off one it cannot.

#include <array>
#include <cmath>
#include <cstdint>

#include "BgIds.h"
#include "BgLimits.h"

namespace TortoiseBots
{
namespace bg
{

enum class AbNodeState : std::uint8_t
{
    Neutral = 0,
    AllianceContested,
    HordeContested,
    AllianceOccupied,
    HordeOccupied,
};

enum class AbRole : std::uint8_t
{
    Attacker = 0,
    Defender,
};

// The role split (one in five defends), read off the bot's guid counter the way the AV round splits its roles.
inline constexpr bool AbDefends(std::uint32_t guidCounter)
{
    return guidCounter % 5 == 0;
}

inline constexpr char const* AbRoleWord(AbRole role)
{
    return role == AbRole::Defender ? "defender" : "attacker";
}

// The state a non-zero column of a node's four world states names. The column order is the core's table (BgIds.h).
inline constexpr AbNodeState AbNodeStateOfColumn(std::int32_t column)
{
    switch (column)
    {
        case 0: return AbNodeState::AllianceOccupied;
        case 1: return AbNodeState::HordeOccupied;
        case 2: return AbNodeState::AllianceContested;
        default: return AbNodeState::HordeContested;
    }
}

inline constexpr bool AbOursContested(AbNodeState state, BgSide side)
{
    return state == (side == BgSide::Alliance ? AbNodeState::AllianceContested : AbNodeState::HordeContested);
}

inline constexpr bool AbOursHeld(AbNodeState state, BgSide side)
{
    return state == (side == BgSide::Alliance ? AbNodeState::AllianceOccupied : AbNodeState::HordeOccupied);
}

inline constexpr bool AbEnemyContested(AbNodeState state, BgSide side)
{
    return state == (side == BgSide::Alliance ? AbNodeState::HordeContested : AbNodeState::AllianceContested);
}

// The node a side reaches first from its start (Stables for the Alliance, Farm for the Horde), used as the defender's garrison
// when it holds nothing yet. It is also the first objective of that side's order.
inline constexpr std::int32_t AbHomeNode(BgSide side)
{
    return side == BgSide::Alliance ? 0 : 2;
}

// The two attack orders: the node nearest each side's start first, then across the map. Node indices are the core's NodeData
// order (BgIds.h).
inline constexpr std::array<std::int32_t, kAbNodeBannerCount> kAbAllianceOrder = { 0, 1, 3, 4, 2 };
inline constexpr std::array<std::int32_t, kAbNodeBannerCount> kAbHordeOrder = { 2, 1, 4, 0, 3 };

// The core's CaptureTime for a node (battleground_arathi_basin.cpp): an attacker that assaulted a node holds it for one window
// before it gives up and walks on. The node itself flips at the end of this window when uncontested.
inline constexpr std::uint32_t kAbAssaultHoldMs = 60000;

struct AbPoint
{
    float x = 0;
    float y = 0;
    float z = 0;
};

struct AbDecodedNode
{
    std::int32_t node = -1;
    AbNodeState state = AbNodeState::Neutral;
};

// One world state id, as the node and the state it names. A value of 0 means the column is not the node's active state.
inline constexpr AbDecodedNode AbDecodeNodeWorldState(std::int32_t worldStateId, std::int32_t value)
{
    for (std::int32_t node = 0; node < std::int32_t(kAbNodeBannerCount); ++node)
        for (std::int32_t column = 0; column < 4; ++column)
            if (kAbNodeStateWorldStates[node] + column == worldStateId)
                return { node, value != 0 ? AbNodeStateOfColumn(column) : AbNodeState::Neutral };
    return {};
}

// The five node states, from the twenty world-state values in the table's order (node major, then the four columns). The core
// writes 1 on exactly one column, 0 on the other three; all four at 0 is a neutral node.
inline std::array<AbNodeState, kAbNodeBannerCount> AbDecodeNodes(
    std::array<std::int32_t, kAbNodeBannerCount * 4> const& values)
{
    std::array<AbNodeState, kAbNodeBannerCount> nodes{};
    for (std::int32_t node = 0; node < std::int32_t(kAbNodeBannerCount); ++node)
        for (std::int32_t column = 0; column < 4; ++column)
            if (values[std::size_t(node) * 4 + std::size_t(column)] != 0)
            {
                nodes[std::size_t(node)] = AbNodeStateOfColumn(column);
                break;
            }
    return nodes;
}

enum class AbAction : std::uint8_t
{
    None = 0,
    Hold,
    Click,
};

enum class AbWhy : std::uint8_t
{
    None = 0,
    Start,
    Assault,
    AssaultHold,
    Defend,
    Garrison,
};

struct AbObjective
{
    AbAction action = AbAction::None;
    std::int32_t node = -1;
    AbWhy why = AbWhy::None;
    AbPoint point;
};

struct AbObjectiveFacts
{
    BgSide side = BgSide::Alliance;
    bool inProgress = false;
    bool bound = false;
    bool attacker = true;                           // AbDefends(guid) is false
    AbPoint position;
    AbPoint start;                                  // the bot's side's start location
    std::array<AbNodeState, kAbNodeBannerCount> nodes{};
    std::array<AbPoint, kAbNodeBannerCount> nodePoints{};
    std::array<bool, kAbNodeBannerCount> holdExpired{};   // our contested node has been contested for the whole capture window
    std::array<bool, kAbNodeBannerCount> clickBlocked{};  // bounded click retries exhausted without a state change
    std::array<bool, kAbNodeBannerCount> routeBlocked{};  // no walkable route to this node's objective for now
};

struct AbClickState
{
    std::int32_t pendingNode = -1;
    AbNodeState pendingState = AbNodeState::Neutral;
    std::uint8_t attempts = 0;
    std::array<bool, kAbNodeBannerCount> blocked{};
    std::array<AbNodeState, kAbNodeBannerCount> blockedState{};
    std::array<std::uint32_t, kAbNodeBannerCount> blockedAtMs{};
};

// Clears a click block whose node changed since it was set, or whose retry cooldown expired, and fills facts.clickBlocked.
inline void AbPrepareClickFacts(AbClickState& click, std::array<AbNodeState, kAbNodeBannerCount> const& nodes,
    std::uint32_t now, AbObjectiveFacts& facts)
{
    for (std::int32_t node = 0; node < std::int32_t(kAbNodeBannerCount); ++node)
    {
        std::size_t const index = std::size_t(node);
        if (click.blocked[index] &&
            (nodes[index] != click.blockedState[index] || now - click.blockedAtMs[index] >= kAbClickBlockMs))
            click.blocked[index] = false;
        facts.clickBlocked[index] = click.blocked[index];
    }
    if (click.pendingNode >= 0 && click.pendingNode < std::int32_t(kAbNodeBannerCount))
    {
        if (nodes[std::size_t(click.pendingNode)] != click.pendingState)
        {
            click.pendingNode = -1;
            click.attempts = 0;
        }
    }
}

// Records one click step; a later node-state change confirms it. After kAbMaxClickAttempts ticks at the node without a change,
// the node is blocked until its state changes or the cooldown passes.
inline void AbRecordClickAttempt(AbClickState& click, std::int32_t node,
    std::array<AbNodeState, kAbNodeBannerCount> const& nodes, bool atNode, bool clickSent, std::uint32_t now)
{
    if (node < 0 || node >= std::int32_t(kAbNodeBannerCount))
    {
        click.pendingNode = -1;
        click.attempts = 0;
        return;
    }
    std::size_t const index = std::size_t(node);
    if (click.pendingNode != node)
    {
        click.pendingNode = node;
        click.pendingState = nodes[index];
        click.attempts = 0;
    }
    if (!atNode && !clickSent)
        return;
    if (click.attempts < kAbMaxClickAttempts)
        ++click.attempts;
    if (click.attempts >= kAbMaxClickAttempts)
    {
        click.blocked[index] = true;
        click.blockedState[index] = click.pendingState;
        click.blockedAtMs[index] = now;
        click.pendingNode = -1;
        click.attempts = 0;
    }
}

namespace detail
{

inline float AbDistance(AbPoint const& a, AbPoint const& b)
{
    float const dx = a.x - b.x;
    float const dy = a.y - b.y;
    float const dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

// The point `radius` from `centre` on the line back to where the bot stands, and the bot's own position when it is already
// inside the radius: a bot that walks after it converges and then stands still instead of stepping past the node.
inline AbPoint AbHoldPoint(AbPoint const& centre, AbPoint const& position, float radius)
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

inline AbObjective AbMake(AbAction action, AbWhy why, std::int32_t node, AbPoint const& point)
{
    AbObjective objective;
    objective.action = action;
    objective.why = why;
    objective.node = node;
    objective.point = point;
    return objective;
}

} // namespace detail

inline AbObjective AbChooseObjective(AbObjectiveFacts const& facts)
{
    using detail::AbMake;

    // Rule 0: a bot a human commands has no objective of its own.
    if (facts.bound)
        return AbObjective();

    // Rule 1: the match has not started yet.
    if (!facts.inProgress)
        return AbMake(AbAction::Hold, AbWhy::Start, -1, facts.start);

    if (facts.attacker)
    {
        // Rule 3: the side's order; ours are skipped, a node our team already assaulted is held until it flips.
        for (std::int32_t node : (facts.side == BgSide::Alliance ? kAbAllianceOrder : kAbHordeOrder))
        {
            std::size_t const index = std::size_t(node);
            AbNodeState const state = facts.nodes[index];
            if (AbOursHeld(state, facts.side) || facts.routeBlocked[index])
                continue;
            if (AbOursContested(state, facts.side))
            {
                if (facts.holdExpired[index])
                    continue;
                return AbMake(AbAction::Hold, AbWhy::AssaultHold, node,
                    detail::AbHoldPoint(facts.nodePoints[index], facts.position, kAbHoldYd));
            }
            if (facts.clickBlocked[index])
                continue;
            return AbMake(AbAction::Click, AbWhy::Assault, node, facts.nodePoints[index]);
        }

        // Every node of the order is ours: garrison the nearest one.
        std::int32_t best = -1;
        float bestDistance = 0;
        for (std::int32_t node = 0; node < std::int32_t(kAbNodeBannerCount); ++node)
        {
            std::size_t const index = std::size_t(node);
            if (facts.routeBlocked[index] || !AbOursHeld(facts.nodes[index], facts.side))
                continue;
            float const distance = detail::AbDistance(facts.position, facts.nodePoints[index]);
            if (best < 0 || distance < bestDistance)
            {
                best = node;
                bestDistance = distance;
            }
        }
        if (best >= 0)
            return AbMake(AbAction::Hold, AbWhy::Garrison, best,
                detail::AbHoldPoint(facts.nodePoints[std::size_t(best)], facts.position, kAbDefendStandYd));
        return AbMake(AbAction::Hold, AbWhy::Start, -1, facts.start);
    }

    // Rule 2: a defender saves the nearest node its side has that an enemy is assaulting.
    std::int32_t best = -1;
    float bestDistance = 0;
    for (std::int32_t node = 0; node < std::int32_t(kAbNodeBannerCount); ++node)
    {
        std::size_t const index = std::size_t(node);
        if (facts.clickBlocked[index] || facts.routeBlocked[index] ||
            !AbEnemyContested(facts.nodes[index], facts.side))
            continue;
        float const distance = detail::AbDistance(facts.position, facts.nodePoints[index]);
        if (best < 0 || distance < bestDistance)
        {
            best = node;
            bestDistance = distance;
        }
    }
    if (best >= 0)
        return AbMake(AbAction::Click, AbWhy::Defend, best, facts.nodePoints[std::size_t(best)]);

    // With nothing to save, stand at the nearest node our side still holds.
    for (std::int32_t node = 0; node < std::int32_t(kAbNodeBannerCount); ++node)
    {
        std::size_t const index = std::size_t(node);
        if (facts.routeBlocked[index] || !AbOursHeld(facts.nodes[index], facts.side))
            continue;
        float const distance = detail::AbDistance(facts.position, facts.nodePoints[index]);
        if (best < 0 || distance < bestDistance)
        {
            best = node;
            bestDistance = distance;
        }
    }
    if (best >= 0)
        return AbMake(AbAction::Hold, AbWhy::Garrison, best,
            detail::AbHoldPoint(facts.nodePoints[std::size_t(best)], facts.position, kAbDefendStandYd));

    // Holding nothing yet: hold a home node we already contest, otherwise take it back.
    std::int32_t const home = AbHomeNode(facts.side);
    std::size_t const homeIndex = std::size_t(home);
    if (AbOursContested(facts.nodes[homeIndex], facts.side))
        return detail::AbMake(AbAction::Hold, AbWhy::AssaultHold, home,
            detail::AbHoldPoint(facts.nodePoints[homeIndex], facts.position, kAbHoldYd));
    if (!facts.clickBlocked[homeIndex] && !facts.routeBlocked[homeIndex])
        return AbMake(AbAction::Click, AbWhy::Assault, home, facts.nodePoints[homeIndex]);
    return AbMake(AbAction::Hold, AbWhy::Start, -1, facts.start);
}

inline constexpr char const* AbWhyWord(AbWhy why)
{
    switch (why)
    {
        case AbWhy::Start: return "start";
        case AbWhy::Assault: return "assault";
        case AbWhy::AssaultHold: return "assault-hold";
        case AbWhy::Defend: return "defend";
        case AbWhy::Garrison: return "garrison";
        default: return "-";
    }
}

// All twenty node world states must be scoped to map 529. The first failing id, or 0 when all pass.
template <typename IsScopedFn>
inline std::int32_t AbFirstUnscopedNodeWorldState(IsScopedFn&& isScoped)
{
    for (std::int32_t node = 0; node < std::int32_t(kAbNodeBannerCount); ++node)
        for (std::int32_t column = 0; column < 4; ++column)
        {
            std::int32_t const id = kAbNodeStateWorldStates[node] + column;
            if (!isScoped(id))
                return id;
        }
    return 0;
}

} // namespace bg
} // namespace TortoiseBots
