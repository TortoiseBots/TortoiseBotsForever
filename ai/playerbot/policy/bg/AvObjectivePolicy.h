#pragma once

// Alterac Valley tactics (SPEC-tbf-303-av-and-random-bg.md, round R2). Core-free: the host reads the fifteen node states from the
// core's world-state table, the bot's side, role, position and the map's points, and gets back one step of the match. The step's
// action is what the bot does with `point` (stand near it, walk to it) and with `node` (use that node's banner when close).
//
// The rules, in order:
//   0 a bound bot (a human commands it) has no objective at any time: the human's orders and the escort win over the tactic;
//   1 before STATUS_IN_PROGRESS: hold at the side's start location;
//   2 a bot whose guid counter is a multiple of 5 defends, every other bot attacks (AvDefends);
//   3 a defender uses the banner of the nearest node of its own side of the map that an enemy has assaulted; with nothing to
//     save it holds kAvDefendStandYd from the nearest own tower it still holds, and at the start when it holds none;
//   4 an attacker with an even guid counter goes to Snowfall (node 3) first while it is neutral or the enemy holds it;
//   5 an attacker walks its side's list and uses the banner of the first node our team neither holds nor has assaulted; when the
//     first such node is one our team assaulted, it holds kAvAssaultHoldYd from it until the node flips or kAvAssaultHoldMs
//     passes (the core's five-minute CaptureTime); past that window the walk continues down the list;
//   6 with every enemy tower of the list ours, the attacker walks to the enemy side's general (Vanndar for the Horde, Drek'Thar
//     for the Alliance) and the bot's own AI fights him there.
//
// The lists are TB's attack order (BattleGroundTacticsAV.cpp), in the classic script's node indices: the Horde takes Stonehearth
// Bunker, then Stonehearth Graveyard, Icewing Bunker, Stormpike Graveyard, Dun Baldar South and North, Stormpike Aid Station; the
// Alliance takes Iceblood Tower, Iceblood Graveyard, Tower Point, Frostwolf Graveyard, East and West Frostwolf towers, Frostwolf
// Relief Hut. The defender's share of the team (one bot in five) is this round's replacement for TB's role index.
//
// A node the host could not find a walkable route to (routeBlocked) is skipped the way an exhausted click retry is, so a bot goes
// to an objective it can reach instead of standing off one it cannot; the host drops the skip after its own wait.

#include <array>
#include <cmath>
#include <cstdint>

#include "BgIds.h"
#include "BgLimits.h"

namespace TortoiseBots
{
namespace bg
{

// What a node currently is, as the one NodeWorldStates column that reads 1 says it (BgIds.h kAvNodeWorldStates). Neutral is both
// Snowfall before its first capture and a node the script has not written yet (a destroyed tower keeps reading as its owner's).
enum class AvNodeState : std::uint8_t
{
    Neutral = 0,
    AllianceAssaulted,
    AllianceControlled,
    HordeAssaulted,
    HordeControlled,
};

inline constexpr bool AvOursAssaulted(AvNodeState state, BgSide side)
{
    return state == (side == BgSide::Alliance ? AvNodeState::AllianceAssaulted : AvNodeState::HordeAssaulted);
}

inline constexpr bool AvOursHeld(AvNodeState state, BgSide side)
{
    return state == (side == BgSide::Alliance ? AvNodeState::AllianceControlled : AvNodeState::HordeControlled);
}

// The node's owner is the other side and it is still being taken (not yet flipped).
inline constexpr bool AvEnemyAssaulted(AvNodeState state, BgSide side)
{
    return state == (side == BgSide::Alliance ? AvNodeState::HordeAssaulted : AvNodeState::AllianceAssaulted);
}

// The other side holds the node.
inline constexpr bool AvEnemyHeld(AvNodeState state, BgSide side)
{
    return state == (side == BgSide::Alliance ? AvNodeState::HordeControlled : AvNodeState::AllianceControlled);
}

// How long an attacker waits beside a node its team assaulted: the core's own CaptureTime (battleground_alterac_valley.cpp, the
// classic namespace). Past it the node is not worth standing beside any longer and the walk continues down the list.
inline constexpr std::uint32_t kAvAssaultHoldMs = 300000;

// Bounded retries when a node click does not change the node's world state (refused interaction, unreachable banner, missing spawn).
inline constexpr std::uint8_t kAvMaxClickAttempts = 6;
inline constexpr std::uint32_t kAvClickRetryCooldownMs = 120000;

// Validates that every AV node world state id in kAvNodeWorldStates satisfies the scoping predicate (mapped to map 30).
// Returns the first failing world state id, or 0 when all 60 pass.
template <typename IsScopedFn>
inline std::int32_t AvFirstUnscopedNodeWorldState(IsScopedFn&& isScoped)
{
    for (std::int32_t node = 0; node < std::int32_t(kAvNodeCount); ++node)
        for (std::int32_t column = 0; column < 4; ++column)
        {
            std::int32_t const id = kAvNodeWorldStates[node][column];
            if (!isScoped(id))
                return id;
        }
    return 0;
}

// The side of the map a node stands on (the initial owners, InitNode): 0-2 and the four Dun Baldar / Icewing / Stonehearth
// bunkers are the Alliance's, 4-6 and the four Iceblood / Tower Point / Frostwolf towers the Horde's, 3 (Snowfall) neither.
inline constexpr bool AvOwnNode(std::int32_t node, BgSide side)
{
    bool const allianceNode = node == 0 || node == 1 || node == 2 || node == 7 || node == 8 || node == 9 || node == 10;
    bool const hordeNode = node == 4 || node == 5 || node == 6 || node == 11 || node == 12 || node == 13 || node == 14;
    return side == BgSide::Alliance ? allianceNode : hordeNode;
}

// Nodes 7-14 are the eight towers (BG_AV_NODES_DUNBALDAR_SOUTH .. BG_AV_NODES_FROSTWOLF_WTOWER).
inline constexpr bool AvTowerNode(std::int32_t node)
{
    return node >= 7 && node < std::int32_t(kAvNodeCount);
}

// The role split (rule 2) and the Snowfall split (rule 4), both read off the bot's guid counter.
inline constexpr bool AvDefends(std::uint32_t guidCounter)
{
    return guidCounter % 5 == 0;
}

inline constexpr bool AvSnowfallFirst(std::uint32_t guidCounter)
{
    return guidCounter % 2 == 0;
}

// The two attack lists, in the classic node indices.
inline constexpr std::array<std::int32_t, 7> kAvHordeAttackOrder = { 10, 2, 9, 1, 7, 8, 0 };
inline constexpr std::array<std::int32_t, 7> kAvAllianceAttackOrder = { 11, 4, 12, 5, 13, 14, 6 };

// The general the side attacks: the enemy side's is the one to fight.
inline constexpr std::int32_t AvEnemyGeneralIndex(BgSide side)
{
    return side == BgSide::Alliance ? 1 : 0;
}

struct AvPoint
{
    float x = 0;
    float y = 0;
    float z = 0;
};

// One world state of the core's table, as the node and state it names. node is -1 for an id that is not a node world state; a
// value of 0 means the column is not the node's active state, so it names nothing (Neutral).
struct AvDecodedWorldState
{
    std::int32_t node = -1;
    AvNodeState state = AvNodeState::Neutral;
};

inline constexpr AvDecodedWorldState AvDecodeNodeWorldState(std::int32_t worldStateId, std::int32_t value)
{
    for (std::int32_t node = 0; node < std::int32_t(kAvNodeCount); ++node)
        for (std::int32_t column = 0; column < 4; ++column)
            if (kAvNodeWorldStates[node][column] == worldStateId)
                return { node, value != 0 ? static_cast<AvNodeState>(std::int32_t(AvNodeState::AllianceAssaulted) + column)
                                          : AvNodeState::Neutral };
    return {};
}

// The fifteen node states of one map, from the sixty world state values in the table's order (node major, then the four columns).
// The first column that reads non-zero names the state: the core writes 1 on exactly one of them.
inline std::array<AvNodeState, kAvNodeCount> AvDecodeNodes(std::array<std::int32_t, kAvNodeCount * 4> const& values)
{
    std::array<AvNodeState, kAvNodeCount> nodes{};
    for (std::int32_t node = 0; node < std::int32_t(kAvNodeCount); ++node)
        for (std::int32_t column = 0; column < 4; ++column)
            if (values[std::size_t(node) * 4 + std::size_t(column)] != 0)
            {
                nodes[std::size_t(node)] =
                    static_cast<AvNodeState>(std::int32_t(AvNodeState::AllianceAssaulted) + column);
                break;
            }
    return nodes;
}

enum class AvAction : std::uint8_t
{
    None = 0,               // nothing to do (a bound bot)
    Hold,                   // stay within kAvObjectiveMoveYd of point
    Move,                   // walk to point, with no banner to use
    Click,                  // use the banner of `node` from within kAvClickYd of point
    General,                // walk to the enemy general and fight him
};

struct AvObjectiveFacts
{
    BgSide side = BgSide::Alliance;
    bool inProgress = false;        // STATUS_IN_PROGRESS; before it the bot waits at its start location
    bool attacker = true;           // AvDefends(guid) is false
    bool snowfallFirst = false;     // AvSnowfallFirst(guid) and the bot attacks
    bool bound = false;             // has a human master: no objective, the human commands it
    AvPoint position;
    AvPoint start;                  // the bot's side's start location
    std::array<AvNodeState, kAvNodeCount> nodes{};
    std::array<AvPoint, kAvNodeCount> nodePoints{};
    std::array<AvPoint, 2> generals{};   // [0] Vanndar (the Alliance general), [1] Drek'Thar (the Horde's)
    std::array<bool, kAvNodeCount> holdExpired{};  // the node has read as assaulted for kAvAssaultHoldMs: no longer worth holding
    std::array<bool, kAvNodeCount> clickBlocked{}; // bounded click retries exhausted without a node-state change
    std::array<bool, kAvNodeCount> routeBlocked{}; // no walkable route to this node's objective for now: take the next one
};

struct AvClickState
{
    std::int32_t pendingNode = -1;
    AvNodeState pendingState = AvNodeState::Neutral;
    std::uint8_t attempts = 0;
    std::array<bool, kAvNodeCount> blocked{};
    std::array<AvNodeState, kAvNodeCount> blockedState{};
    std::array<std::uint32_t, kAvNodeCount> blockedAtMs{};
};

// Refreshes per-bot click-block state against the latest node states and populates facts.clickBlocked.
// Any node whose state changed since it was blocked (or whose retry cooldown expired) becomes clickable again.
inline void AvPrepareClickFacts(AvClickState& click, std::array<AvNodeState, kAvNodeCount> const& nodes,
    std::uint32_t now, AvObjectiveFacts& facts)
{
    for (std::int32_t node = 0; node < std::int32_t(kAvNodeCount); ++node)
    {
        std::size_t const index = std::size_t(node);
        if (click.blocked[index] &&
            (nodes[index] != click.blockedState[index] || now - click.blockedAtMs[index] >= kAvClickRetryCooldownMs))
        {
            click.blocked[index] = false;
        }
        facts.clickBlocked[index] = click.blocked[index];
    }
    if (click.pendingNode >= 0 && click.pendingNode < std::int32_t(kAvNodeCount))
    {
        if (nodes[std::size_t(click.pendingNode)] != click.pendingState)
        {
            click.pendingNode = -1;
            click.attempts = 0;
        }
    }
}

// Records one click step and requires a node-state change on a later tick to confirm success.
// Once kAvMaxClickAttempts ticks at the node pass without a state change, the node is marked blocked.
inline void AvRecordClickAttempt(AvClickState& click, std::int32_t node,
    std::array<AvNodeState, kAvNodeCount> const& nodes, bool atNode, bool clickSent, std::uint32_t now)
{
    if (node < 0 || node >= std::int32_t(kAvNodeCount))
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
    if (click.attempts < kAvMaxClickAttempts)
        ++click.attempts;
    if (click.attempts >= kAvMaxClickAttempts)
    {
        click.blocked[index] = true;
        click.blockedState[index] = click.pendingState;
        click.blockedAtMs[index] = now;
        click.pendingNode = -1;
        click.attempts = 0;
    }
}

struct AvObjective
{
    AvAction action = AvAction::None;
    std::int32_t node = -1;
    AvPoint point;
};

namespace detail
{

inline float AvDistance(AvPoint const& a, AvPoint const& b)
{
    float const dx = a.x - b.x;
    float const dy = a.y - b.y;
    float const dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

// The point `radius` from `centre` on the line back to where the bot stands, and the bot's own position when it is already inside
// the radius: a bot that walks after it converges and then stands still instead of stepping past the node.
inline AvPoint AvHoldPoint(AvPoint const& centre, AvPoint const& position, float radius)
{
    float const distance = AvDistance(centre, position);
    if (distance <= radius || distance <= 0)
        return position;
    float const scale = radius / distance;
    return { centre.x + (position.x - centre.x) * scale,
             centre.y + (position.y - centre.y) * scale,
             centre.z + (position.z - centre.z) * scale };
}

inline AvObjective AvHold(AvPoint const& point, std::int32_t node)
{
    AvObjective objective;
    objective.action = AvAction::Hold;
    objective.node = node;
    objective.point = point;
    return objective;
}

inline AvObjective AvClick(std::int32_t node, AvPoint const& point)
{
    AvObjective objective;
    objective.action = AvAction::Click;
    objective.node = node;
    objective.point = point;
    return objective;
}

inline AvObjective AvGeneral(AvPoint const& point)
{
    AvObjective objective;
    objective.action = AvAction::General;
    objective.point = point;
    return objective;
}

} // namespace detail

inline AvObjective AvChooseObjective(AvObjectiveFacts const& facts)
{
    // Rule 0: a bot a human commands has no objective of its own, before the start too (it escorts its human).
    if (facts.bound)
        return AvObjective();

    // Rule 1: the match has not started (or this is a bot the core has not put in one).
    if (!facts.inProgress)
        return detail::AvHold(facts.start, -1);

    // Rules 3-6: a defender saves what it has, an attacker takes what the enemy has.
    if (!facts.attacker)
    {
        std::int32_t best = -1;
        float bestDistance = 0;
        for (std::int32_t node = 0; node < std::int32_t(kAvNodeCount); ++node)
        {
            if (facts.clickBlocked[std::size_t(node)] || facts.routeBlocked[std::size_t(node)] ||
                !AvOwnNode(node, facts.side) || !AvEnemyAssaulted(facts.nodes[std::size_t(node)], facts.side))
                continue;
            float const distance = detail::AvDistance(facts.position, facts.nodePoints[std::size_t(node)]);
            if (best < 0 || distance < bestDistance)
            {
                best = node;
                bestDistance = distance;
            }
        }
        if (best >= 0)
            return detail::AvClick(best, facts.nodePoints[std::size_t(best)]);

        // Nothing of ours is being taken: stand at the nearest tower of ours still standing.
        best = -1;
        for (std::int32_t node = 0; node < std::int32_t(kAvNodeCount); ++node)
        {
            if (facts.routeBlocked[std::size_t(node)] || !AvTowerNode(node) || !AvOwnNode(node, facts.side) ||
                !AvOursHeld(facts.nodes[std::size_t(node)], facts.side))
                continue;
            float const distance = detail::AvDistance(facts.position, facts.nodePoints[std::size_t(node)]);
            if (best < 0 || distance < bestDistance)
            {
                best = node;
                bestDistance = distance;
            }
        }
        if (best >= 0)
            return detail::AvHold(
                detail::AvHoldPoint(facts.nodePoints[std::size_t(best)], facts.position, kAvDefendStandYd), best);
        return detail::AvHold(facts.start, -1);
    }

    // Rule 6 first: with every enemy tower of the list ours (taken or destroyed), the general is the match.
    bool towersDown = true;
    for (std::int32_t node : (facts.side == BgSide::Alliance ? kAvAllianceAttackOrder : kAvHordeAttackOrder))
        if (AvTowerNode(node) && !AvOursHeld(facts.nodes[std::size_t(node)], facts.side))
            towersDown = false;
    if (towersDown)
        return detail::AvGeneral(facts.generals[std::size_t(AvEnemyGeneralIndex(facts.side))]);

    // Rule 4: Snowfall while it is neutral or the enemy holds it.
    if (facts.snowfallFirst && !facts.clickBlocked[3] && !facts.routeBlocked[3] &&
        (facts.nodes[3] == AvNodeState::Neutral || AvEnemyHeld(facts.nodes[3], facts.side)))
        return detail::AvClick(3, facts.nodePoints[3]);

    // Rule 5: the side's order; ours are skipped, our own assault is held until it flips or the hold window passes, the rest is
    // taken.
    for (std::int32_t node : (facts.side == BgSide::Alliance ? kAvAllianceAttackOrder : kAvHordeAttackOrder))
    {
        AvNodeState const state = facts.nodes[std::size_t(node)];
        if (AvOursHeld(state, facts.side) || facts.routeBlocked[std::size_t(node)])
            continue;
        if (AvOursAssaulted(state, facts.side))
        {
            if (facts.holdExpired[std::size_t(node)])
                continue;
            return detail::AvHold(
                detail::AvHoldPoint(facts.nodePoints[std::size_t(node)], facts.position, kAvAssaultHoldYd), node);
        }
        if (facts.clickBlocked[std::size_t(node)])
            continue;
        return detail::AvClick(node, facts.nodePoints[std::size_t(node)]);
    }

    // Every node of the list is ours and held: the tower test above answered General already.
    return AvObjective();
}

} // namespace bg
} // namespace TortoiseBots
