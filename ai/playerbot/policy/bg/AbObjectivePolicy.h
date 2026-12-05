#pragma once

// Arathi Basin objective play (BG4). Core-free: the host reads the five node states from the core's world-state table, the bot's
// side, role, position and the map's five node points, and gets back one step of the match. The step's action is what the bot
// does with `point` (stand near it, walk to it) and with `node` (use that node's banner when close).
//
// The roles are a rank split kept for each bot's stay in the match (AbStickyRoles): on the first sight each team's free bots,
// ordered by guid, give their first max(1, n/5) to defence and the rest attack; a bot that joins later defends only while the
// side is below max(1, n/5) defenders, a bot that leaves frees its slot, and no other bot's role changes; a side short of a
// defender for kAbRefillMs promotes its lowest-ranked attacker that holds no call (AbRefillDefender). Attackers are ranked
// by when they were first seen (the guid rank on the first sight, then the join order). A defender answers the nearest node an enemy is taking that its side held before (the host tracks each node's
// last owner), or one within kAbDefendReachYd of its post; otherwise it stands at the nearest node its side still holds, and with
// none it takes its home node back. A garrison is kept until that node is contested (no timer re-picks it). It keeps a defence
// it chose while the fight there lasts (both teams' attackers on one node flip the state between the two contested columns, so
// there is no stable answer without the memory the host passes in), but only up to one dwell after the enemy's last contest
// there, and it gives the node up at once when its banner is blocked or the enemy holds it; the node's own point is the step's
// point both while it clicks the enemy's contested banner and while it stands by. Defenders do not read the give-up window.
// An attacker walks its side's order over the nodes open to it: not ours, not given up, not blocked, and not a node the enemy
// is taking from us. Saving such a node is the defenders' job while one guards it (AbGuardedNodes: a live defender of ours
// within kAbDefendReachYd, not just risen at a graveyard); a node nobody guards is answered by the side's two lowest-ranked
// live attackers only (AbCallResponders: not a bot dead or just risen), the rest keep their targets; at most two bots answer
// at once (the bots that already hold a live call come first, so two responders dying together and rising never add two more);
// an attacker already on a call
// keeps it while the enemy's or our own contested column shows without being one of the two (AbCallKept). An attacker standing on a node (kAbOwnNodeYd) always
// answers the enemy taking it, guarded or not, instead of walking off. The attackers are spread by rank: every second one takes the second open node of the order,
// the others the first. An attacker keeps the node it picked until that node is ours or no longer open (the give-up), so a
// node changing hands elsewhere does not walk it back and forth. A node that has read contested in either column for
// kAbContestGiveUpMs (both teams clicking it keep the core's capture timer from ever running out; the clock runs through the
// seconds it reads held again and restarts after kAbDefendHoldMs settled) is left until it settles, and the give-up ends a call and
// the stand-on rule there;
// with nothing open it garrisons the nearest node of ours, and holding none it goes to the first node of the order it is not
// shut out of (a given-up one) instead of its start. Whether an attacker's step
// clicks or waits at a node both teams contest is held the same way a defender's fallback to its home node is
// (AbContestClick): the column flickers once a second, so the answer changes only when the other has been the live one for
// kAbContestHoldMs, in either direction; the attacker's step keeps the answer's objective word and only stands by
// (AbClickAction) while the node reads as ours, because that banner refuses the click (a defender's stand-by shows the hold
// word). A node captured still moves the order on, and a node the enemy holds answers at once.
//
// The node state is the one state world state that reads 1 (BgIds.h kAbNodeStateWorldStates: +0 alliance held, +1 horde held,
// +2 alliance contested, +3 horde contested). Neutral is all four at 0. A node the host could not walk to (routeBlocked) and a
// node whose banner did not change the state after the bounded retries (clickBlocked) are skipped the way Alterac Valley skips
// them, so a bot goes to an objective it can reach instead of standing off one it cannot.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <map>
#include <utility>
#include <vector>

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

// The role split. Each team's free bots in the match are ranked by guid counter and the first max(1, n/5) of them defend; the
// live bg5 match had `guid % 5` give one team three defenders of seven and the other one.
inline constexpr std::size_t AbDefenderCount(std::size_t bots)
{
    return bots == 0 ? 0 : (bots / 5 > 1 ? bots / 5 : 1);
}

struct AbRoleSlot
{
    bool defender = false;
    std::uint32_t attackerRank = 0;   // the bot's place among its team's attackers, 0 first
};

// One bot's role for its whole stay in the match. `order` is when the side first saw it: its guid rank on the first sight, then
// the join order; it ranks the side's attackers.
struct AbRoleEntry
{
    std::uint64_t guid = 0;
    bool defender = false;
    std::uint32_t order = 0;
};

// The side's roles after this roster (its free bots in the match, dead or alive). A bot already in `previous` keeps its role and
// order, through death too; a bot that left is dropped, which frees its slot; the bots new to the side are taken in guid order
// and defend only while the side is below AbDefenderCount of the roster, so a joiner never moves an existing bot's role (the
// old rank split re-ranked the whole side on every join or leave with a lower guid).
inline std::vector<AbRoleEntry> AbStickyRoles(std::vector<std::uint64_t> const& roster, std::vector<AbRoleEntry> const& previous)
{
    std::vector<AbRoleEntry> roles;
    roles.reserve(roster.size());
    std::uint32_t nextOrder = 0;
    for (AbRoleEntry const& entry : previous)
        nextOrder = std::max(nextOrder, entry.order + 1);
    std::size_t defenders = 0;
    std::vector<std::uint64_t> joiners;
    for (std::uint64_t guid : roster)
    {
        auto const kept = std::find_if(previous.begin(), previous.end(),
            [guid](AbRoleEntry const& entry) { return entry.guid == guid; });
        if (kept == previous.end())
        {
            joiners.push_back(guid);
            continue;
        }
        roles.push_back(*kept);
        if (kept->defender)
            ++defenders;
    }
    std::sort(joiners.begin(), joiners.end());
    std::size_t const quota = AbDefenderCount(roster.size());
    for (std::uint64_t guid : joiners)
    {
        AbRoleEntry entry;
        entry.guid = guid;
        entry.order = nextOrder++;
        entry.defender = defenders < quota;
        if (entry.defender)
            ++defenders;
        roles.push_back(entry);
    }
    return roles;
}

// One bot's slot in its side's roles: a defender, or an attacker ranked by order among the side's attackers. A guid the roles do
// not list attacks with rank 0.
inline AbRoleSlot AbRoleOf(std::vector<AbRoleEntry> const& roles, std::uint64_t guid)
{
    AbRoleSlot slot;
    auto const own = std::find_if(roles.begin(), roles.end(), [guid](AbRoleEntry const& entry) { return entry.guid == guid; });
    if (own == roles.end())
        return slot;
    if (own->defender)
    {
        slot.defender = true;
        return slot;
    }
    for (AbRoleEntry const& entry : roles)
        if (!entry.defender && (entry.order < own->order || (entry.order == own->order && entry.guid < own->guid)))
            ++slot.attackerRank;
    return slot;
}

// How long a side may stand short of its defenders (fewer than AbDefenderCount of the roster) before an attacker is promoted.
inline constexpr std::uint32_t kAbRefillMs = 30000;

// Refills a missing defender: when the side has had fewer than AbDefenderCount(roles.size()) defenders for kAbRefillMs
// (`shortSinceMs`, 0 = not short; the defenders left or became bound and nobody joined to take the slot), the lowest-ranked
// attacker that does not hold a call (`callHolders`) becomes a defender, the way WSG refills a role. One bot per window.
inline void AbRefillDefender(std::vector<AbRoleEntry>& roles, std::uint32_t& shortSinceMs,
    std::vector<std::uint64_t> const& callHolders, std::uint32_t nowMs)
{
    std::size_t defenders = 0;
    for (AbRoleEntry const& entry : roles)
        if (entry.defender)
            ++defenders;
    if (defenders >= AbDefenderCount(roles.size()))
    {
        shortSinceMs = 0;
        return;
    }
    if (shortSinceMs == 0)
    {
        shortSinceMs = nowMs != 0 ? nowMs : 1;
        return;
    }
    if (nowMs - shortSinceMs < kAbRefillMs)
        return;
    AbRoleEntry* pick = nullptr;
    for (AbRoleEntry& entry : roles)
    {
        if (entry.defender || std::find(callHolders.begin(), callHolders.end(), entry.guid) != callHolders.end())
            continue;
        if (!pick || entry.order < pick->order || (entry.order == pick->order && entry.guid < pick->guid))
            pick = &entry;
    }
    if (!pick)
        return;                           // every attacker holds a call: try again next second
    pick->defender = true;
    shortSinceMs = 0;
}

// Where the host finds a bot that is not in the match's own player list.
enum class AbPresence : std::uint8_t
{
    Here = 0,      // in the match, on this side, a free bot
    Elsewhere,     // left the match, changed side or is commanded now
    Unknown,       // not found this second
};

// How long a bot not found at all keeps its place in the roster.
inline constexpr std::uint32_t kAbRosterCarryMs = 60000;

// Keeps a bot that is not in the match's player list (yet, or this second) in the side's roster while the roles still carry it:
// the list lacks it on the seconds another bot is the sample, and dropping it re-added it as a joiner with a new order that
// could take a defender slot. A bot found `Here` stays, one `Elsewhere` goes, and one `Unknown` stays until it has been unseen
// for kAbRosterCarryMs. `lastSeenMs` is the per-instance sight clock.
template <typename PresenceFn>
inline void AbCarryRoster(std::vector<std::uint64_t>& roster, std::vector<AbRoleEntry> const& previous,
    std::map<std::uint64_t, std::uint32_t>& lastSeenMs, PresenceFn&& presence, std::uint32_t nowMs)
{
    for (std::uint64_t guid : roster)
        lastSeenMs[guid] = nowMs;
    std::vector<std::uint64_t> carried;
    for (AbRoleEntry const& entry : previous)
    {
        if (std::find(roster.begin(), roster.end(), entry.guid) != roster.end())
            continue;
        AbPresence const where = presence(entry.guid);
        auto const seen = lastSeenMs.find(entry.guid);
        if (where == AbPresence::Here)
        {
            lastSeenMs[entry.guid] = nowMs;
            carried.push_back(entry.guid);
        }
        else if (where == AbPresence::Unknown && seen != lastSeenMs.end() && nowMs - seen->second < kAbRosterCarryMs)
            carried.push_back(entry.guid);
        else if (seen != lastSeenMs.end())
            lastSeenMs.erase(seen);
    }
    roster.insert(roster.end(), carried.begin(), carried.end());
    std::sort(roster.begin(), roster.end());
}

// The roles a side gets on its first sight of this roster: its guid rank, the first max(1, n/5) defending.
inline AbRoleSlot AbRoleInRoster(std::vector<std::uint64_t> const& roster, std::uint64_t guid)
{
    return AbRoleOf(AbStickyRoles(roster, {}), guid);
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

inline constexpr bool AbEnemyHeld(AbNodeState state, BgSide side)
{
    return state == (side == BgSide::Alliance ? AbNodeState::HordeOccupied : AbNodeState::AllianceOccupied);
}

inline constexpr bool AbEnemyContested(AbNodeState state, BgSide side)
{
    return state == (side == BgSide::Alliance ? AbNodeState::HordeContested : AbNodeState::AllianceContested);
}

// A node either team is taking; the column names one team, then the other, every second while both fight there.
inline constexpr bool AbNodeContested(AbNodeState state)
{
    return state == AbNodeState::AllianceContested || state == AbNodeState::HordeContested;
}

// The core's CaptureTime (battleground_arathi_basin.cpp): a contested node is captured this long after the last click.
inline constexpr std::uint32_t kAbCaptureMs = 60000;
// Both ends of a column's span are sample times at least a second apart, so a re-click just under the capture minute can
// measure as a minute or more: the capture edge needs this much over kAbCaptureMs. A capture missed by it keeps the clock running.
inline constexpr std::uint32_t kAbCaptureEdgeSlackMs = 1500;

// One node as the host has seen it, sampled once a second: the last state, the last owner (the last occupied state, Neutral
// before anyone took it) and the contest clock. The clock starts on the first tick the node reads contested in either column
// and keeps running while the column still names either team, so a node whose column changes every second still reaches the
// give-up window. It also runs through the seconds the node reads occupied or neutral until the node has stayed settled for
// kAbDefendHoldMs (lastContestedMs is the last contested sample): a node both teams keep clicking back reads held and
// contested on alternate seconds, and a clock cleared on every held sample never reached the give-up window. Only the other team
// can click a contested banner, so a column that has stood unchanged for the capture time (plus the sampling slack) had captured
// the node: when the next sample shows the other team's column, the node was taken and re-clicked inside one sample, so the
// owner is the old column's team and the clock starts again (the capture edge). A different team's occupied column after
// any sample is a capture too: the clock clears at once, so the enemy's click right after it starts a fresh fight, while a
// click-back to the node's own team keeps the owner and the clock.
struct AbNodeTrack
{
    AbNodeState state = AbNodeState::Neutral;
    AbNodeState owner = AbNodeState::Neutral;
    std::uint32_t contestedSinceMs = 0;   // 0 = not contested
    std::uint32_t columnSinceMs = 0;      // the sample the live contested column first showed
    std::uint32_t lastContestedMs = 0;    // the last sample the node read contested (the clock's settle test)
};

inline AbNodeTrack AbNextNodeTrack(AbNodeTrack track, AbNodeState state, std::uint32_t nowMs)
{
    std::uint32_t const stamp = nowMs != 0 ? nowMs : 1;   // 0 means "not contested"
    AbNodeState const previous = track.state;
    track.state = state;
    if (!AbNodeContested(state))
    {
        // A different team's occupied column is a real capture: the fight that led to it is over, so the clock clears at once and
        // the enemy's next click starts a new one (a click-back to the node's own team keeps the owner and keeps the clock).
        bool const captured = (state == AbNodeState::AllianceOccupied || state == AbNodeState::HordeOccupied) &&
            track.owner != state;
        track.owner = state;              // occupied names its owner; neutral has none
        if (track.contestedSinceMs != 0 && (captured || nowMs - track.lastContestedMs >= kAbDefendHoldMs))
        {
            track.contestedSinceMs = 0;   // captured, or settled for a full hold: the fight is over
            track.columnSinceMs = 0;
            track.lastContestedMs = 0;
        }
        return track;
    }
    track.lastContestedMs = stamp;
    if (track.contestedSinceMs == 0)
    {
        track.contestedSinceMs = stamp;
        track.columnSinceMs = stamp;
        return track;
    }
    if (!AbNodeContested(previous))
    {
        track.columnSinceMs = stamp;      // contested again inside the hold: the clock goes on
        return track;
    }
    if (state != previous)
    {
        if (nowMs - track.columnSinceMs >= kAbCaptureMs + kAbCaptureEdgeSlackMs)
        {
            track.owner = previous == AbNodeState::AllianceContested ? AbNodeState::AllianceOccupied
                                                                    : AbNodeState::HordeOccupied;
            track.contestedSinceMs = stamp;
        }
        track.columnSinceMs = stamp;
    }
    return track;
}

// A node our side reads as its own, whether it is still contested or already taken: the core refuses a click on that banner.
inline constexpr bool AbOurs(AbNodeState state, BgSide side)
{
    return AbOursContested(state, side) || AbOursHeld(state, side);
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

// The core's CaptureTime for a node (battleground_arathi_basin.cpp) is one minute, and every click restarts it. A node that has
// read contested in either column for this long, counted from its first contested tick, is one both teams keep re-clicking:
// the attacker gives it up and walks on to the next node of its order. A node that settles (occupied, or neutral) ends it.
inline constexpr std::uint32_t kAbContestGiveUpMs = 90000;

// The give-up test on one node's contest clock (AbNodeTrack::contestedSinceMs; 0 = the node is not contested).
inline constexpr bool AbContestGivenUp(std::uint32_t contestedSinceMs, std::uint32_t nowMs)
{
    return contestedSinceMs != 0 && nowMs - contestedSinceMs >= kAbContestGiveUpMs;
}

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
    bool attacker = true;                           // AbRoleInRoster: not a defender
    std::uint32_t attackerRank = 0;                 // AbRoleInRoster: odd ranks take the second open node of the order
    bool answersCall = false;                       // AbCallResponders: one of the (at most two) answerers of the side
    bool dropCall = false;                          // AbCallResponders: a home call preempts this bot's call on another node
    AbPoint position;
    AbPoint start;                                  // the bot's side's start location
    std::array<AbNodeState, kAbNodeBannerCount> nodes{};
    std::array<AbPoint, kAbNodeBannerCount> nodePoints{};
    std::array<bool, kAbNodeBannerCount> holdExpired{};   // the node has read contested in either column for kAbContestGiveUpMs
    std::array<bool, kAbNodeBannerCount> wasOurs{};       // the node's last owner (AbNodeTrack::owner) is our side
    std::array<bool, kAbNodeBannerCount> guarded{};       // AbGuardedNodes: a live defender of ours, not at a graveyard, is near it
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

// The defender's current answer, so the choice survives the node state swinging under it: both teams' attackers on one node
// make the core's column alternate between the two contested states, and a defender that re-picked every tick walked from
// that node to its home and back once a second. `why` is Defend or Garrison, the choice this memory holds; a garrison is held
// until its node is contested, and `lastEnemyMs` is the last tick the enemy was taking a defended node (the defence outlives
// that by kAbDefendHoldMs, then the picker answers anything newer).
struct AbDefendMemory
{
    AbWhy why = AbWhy::None;
    std::int32_t node = -1;
    std::uint32_t lastEnemyMs = 0;
};

// The answer at a node both teams' attackers fight on. The core's column names one team, then the other, every second there,
// so a fresh pick each tick made the step click, stand, click again. This holds the answer while the state flickers: `node`
// names the node it belongs to, `click` the answer (use the banner or stand by), `flipSinceMs` the tick the live answer first
// disagreed with it.
struct AbContestMemory
{
    std::int32_t node = -1;
    bool click = false;
    std::uint32_t flipSinceMs = 0;
};

// The held answer at `node`: true means use its banner, false means stand by. A flickering column names one team, then the
// other, every second, so the answer changes only after the other answer has been the live one for kAbContestHoldMs, in both
// directions: the wait answer is not taken back one tick after the click answer won the window. A different node and a node the
// enemy now holds (`lost`, where no contest is left to wait out) answer at once.
inline bool AbContestClick(AbContestMemory& memory, std::int32_t node, bool click, bool lost, std::uint32_t nowMs)
{
    if (memory.node != node)
    {
        memory = AbContestMemory{};
        memory.node = node;
        memory.click = click;
        return click;
    }
    if (click == memory.click)
    {
        memory.flipSinceMs = 0;
        return memory.click;
    }
    if (lost)
    {
        memory.click = click;
        memory.flipSinceMs = 0;
        return click;
    }
    if (!memory.flipSinceMs)
        memory.flipSinceMs = nowMs;
    if (nowMs - memory.flipSinceMs >= kAbContestHoldMs)
    {
        memory.click = click;
        memory.flipSinceMs = 0;
    }
    return memory.click;
}

// The step's action under a held answer: the banner is used only while the tick's node state allows it. A node that reads as
// ours (contested or taken) refuses the click, so the bot stands by for that tick without changing the answer; a banner whose
// retries are exhausted is not used either.
inline AbAction AbClickAction(bool click, AbNodeState state, BgSide side, bool clickBlocked)
{
    return click && !AbOurs(state, side) && !clickBlocked ? AbAction::Click : AbAction::Hold;
}

// One bot's step memory: the defender's answer and its post (the node it last garrisoned; its home node before that), the
// answer at a node both teams contest, the nearest reachable node the defender last took while its home node could not be
// reached, the node an attacker is committed to, and the node of ours an attacker answers the enemy taking (AbTakenCall; kept
// while we take it back, so the attacker does not walk off the moment its own click turns the column).
struct AbMemory
{
    AbDefendMemory defence;
    AbContestMemory contest;
    std::int32_t fallbackNode = -1;
    std::int32_t post = -1;
    std::int32_t target = -1;
    std::int32_t call = -1;
    std::uint32_t callEnemyMs = 0;   // the last tick the enemy was taking the call node
};

// A bot the host sees dead drops its call: a dead bot does not tick, so it cannot drop the call itself, and the stand-in the
// responder set picked keeps the call too, so a risen bot that walked back to it made one more answerer per death.
inline void AbForgetCallOfDead(AbMemory& memory, bool alive)
{
    if (!alive)
    {
        memory.call = -1;
        memory.callEnemyMs = 0;
    }
}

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
// the node is blocked until its state changes or the cooldown passes. A click the core refused on our own banner says nothing
// about the node being unusable, so it never counts toward the block.
inline void AbRecordClickAttempt(AbClickState& click, std::int32_t node,
    std::array<AbNodeState, kAbNodeBannerCount> const& nodes, BgSide side, bool atNode, bool clickSent, std::uint32_t now)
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
    if (!clickSent && AbOurs(nodes[index], side))
        return;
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

// How many attackers a side sends to a node of ours the enemy is taking while no defender guards it.
inline constexpr std::size_t kAbCallResponders = 2;

// One bot of a side as the host sampled it this second: alive, the last sample it was dead (0 = not seen dead) and where it is.
struct AbSideBot
{
    std::uint64_t guid = 0;
    bool alive = false;
    std::uint32_t lastDeadMs = 0;
    AbPoint position;
    std::int32_t callNode = -1;   // the node of ours the bot holds a call on while that node is not ours-held yet (AbSampleCall)
    bool onCall = false;          // it stands on that node (kAbOwnNodeYd): a defender of its own node, not an answerer
};

// The call a bot holds, as the host samples it: the node (AbMemory::call) while it is still being fought for, and whether the
// bot already stands on it. A node ours-held again ends the count (the bot only settles there), so a new call finds a slot.
inline void AbSampleCall(AbSideBot& bot, std::int32_t call, std::array<AbNodeState, kAbNodeBannerCount> const& nodes,
    std::array<AbPoint, kAbNodeBannerCount> const& nodePoints, BgSide side)
{
    bot.callNode = -1;
    bot.onCall = false;
    if (call < 0 || call >= std::int32_t(kAbNodeBannerCount) || AbOursHeld(nodes[std::size_t(call)], side))
        return;
    bot.callNode = call;
    bot.onCall = detail::AbDistance(bot.position, nodePoints[std::size_t(call)]) <= kAbOwnNodeYd;
}

// A bot dead within kAbRisenMs stands at its graveyard, or is still walking from it: it guards nothing yet.
inline bool AbAtGraveyard(AbSideBot const& bot, std::uint32_t nowMs)
{
    return bot.lastDeadMs != 0 && nowMs - bot.lastDeadMs < kAbRisenMs;
}

// The per-instance graveyard clock: the last sample each bot was seen dead (so the window runs from the bot's rise). A dead
// sample stamps it, a live one leaves it, and a stamp older than the window is dropped. Returns the bot's stamp (0 = none).
inline std::uint32_t AbStampDeath(std::map<std::uint64_t, std::uint32_t>& lastDeadMs, std::uint64_t guid, bool alive,
    std::uint32_t nowMs)
{
    if (!alive)
        lastDeadMs[guid] = nowMs != 0 ? nowMs : 1;
    auto const found = lastDeadMs.find(guid);
    return found != lastDeadMs.end() ? found->second : 0;
}

inline void AbPruneDeaths(std::map<std::uint64_t, std::uint32_t>& lastDeadMs, std::uint32_t nowMs)
{
    for (auto itr = lastDeadMs.begin(); itr != lastDeadMs.end();)
        itr = nowMs - itr->second >= kAbRisenMs ? lastDeadMs.erase(itr) : std::next(itr);
}

// Per node: a live defender of the side, not at its graveyard, within kAbDefendReachYd of it. Only then do the side's attackers
// leave the enemy taking that node to the defenders.
inline std::array<bool, kAbNodeBannerCount> AbGuardedNodes(std::vector<AbRoleEntry> const& roles,
    std::vector<AbSideBot> const& bots, std::array<AbPoint, kAbNodeBannerCount> const& nodePoints, std::uint32_t nowMs)
{
    std::array<bool, kAbNodeBannerCount> guarded{};
    for (AbSideBot const& bot : bots)
    {
        if (!bot.alive || AbAtGraveyard(bot, nowMs) || !AbRoleOf(roles, bot.guid).defender)
            continue;
        for (std::size_t node = 0; node < kAbNodeBannerCount; ++node)
            if (detail::AbDistance(bot.position, nodePoints[node]) <= kAbDefendReachYd)
                guarded[node] = true;
    }
    return guarded;
}

// Our home node when the enemy is taking it, nobody guards it and it is still open (not given up): the node a home call preempts
// a non-home call for (AbCallResponders). -1 when there is no such node.
inline std::int32_t AbHomeCallNode(BgSide side, std::array<AbNodeState, kAbNodeBannerCount> const& nodes,
    std::array<bool, kAbNodeBannerCount> const& wasOurs, std::array<bool, kAbNodeBannerCount> const& guarded,
    std::array<bool, kAbNodeBannerCount> const& holdExpired)
{
    std::size_t const home = std::size_t(AbHomeNode(side));
    return wasOurs[home] && AbEnemyContested(nodes[home], side) && !guarded[home] && !holdExpired[home] ? std::int32_t(home) : -1;
}

// The side's attackers that answer an unguarded node of ours being taken: at most kAbCallResponders live answerers in all, one
// node at a time except for home (below). A bot already standing on its call node (AbSideBot::onCall) takes one of the places
// but is not added to the set (it defends its own node, and an arriving responder must not free a place for the next one). The
// other bots that hold a live call (callNode) come next, lowest rank first, and only the places left are filled with the
// lowest-ranked live attackers that hold none. A bot dead, or risen at its graveyard within kAbRisenMs (AbAtGraveyard), is left
// out: it is not near the node. A risen bot with no call therefore does not re-enter while the places are held, so responders
// dying together and rising, or arriving at the node, never grow the answerers past the cap.
// Home preempts: when our home node (`homeCall`, AbHomeCallNode) is taken while unguarded, nobody holds a call on it and the
// places are all held on other nodes, the lowest-ranked holder that is not standing on its node switches to home (`preempted`:
// the host tells that bot to drop its call). The rest of the side keeps its answers: one other node is answered at a time.
inline std::vector<std::uint64_t> AbCallResponders(std::vector<AbRoleEntry> const& roles, std::vector<AbSideBot> const& bots,
    std::uint32_t nowMs, std::int32_t homeCall = -1, std::uint64_t* preempted = nullptr)
{
    std::vector<std::pair<std::uint32_t, std::uint64_t>> holders;
    std::vector<std::pair<std::uint32_t, std::uint64_t>> free;
    std::size_t onCall = 0;
    bool homeHeld = false;
    for (AbSideBot const& bot : bots)
    {
        if (!bot.alive || AbAtGraveyard(bot, nowMs))
            continue;
        auto const own = std::find_if(roles.begin(), roles.end(),
            [&bot](AbRoleEntry const& entry) { return entry.guid == bot.guid; });
        if (own == roles.end() || own->defender)
            continue;
        std::pair<std::uint32_t, std::uint64_t> const ranked(AbRoleOf(roles, bot.guid).attackerRank, bot.guid);
        homeHeld = homeHeld || (homeCall >= 0 && bot.callNode == homeCall);
        if (bot.callNode < 0)
            free.push_back(ranked);
        else if (bot.onCall)
            ++onCall;
        else
            holders.push_back(ranked);
    }
    std::sort(holders.begin(), holders.end());
    std::sort(free.begin(), free.end());
    std::size_t const places = onCall < kAbCallResponders ? kAbCallResponders - onCall : 0;
    std::vector<std::uint64_t> responders;
    for (std::size_t i = 0; i < holders.size() && responders.size() < places; ++i)
        responders.push_back(holders[i].second);
    for (std::size_t i = 0; i < free.size() && responders.size() < places; ++i)
        responders.push_back(free[i].second);
    if (preempted)
        *preempted = 0;
    if (preempted && homeCall >= 0 && !homeHeld && places > 0 && !holders.empty() && onCall + holders.size() >= kAbCallResponders)
        *preempted = holders.front().second;
    return responders;
}

inline bool AbAnswersCall(std::vector<std::uint64_t> const& responders, std::uint64_t guid)
{
    return std::find(responders.begin(), responders.end(), guid) != responders.end();
}

// The defender's step at the node it answers: the banner is used while the enemy's column is the answer (the core refuses
// that click on our own contested banner), otherwise the bot stands by the node. Both steps keep the node's own point, and the
// click/stand answer is held like an attacker's at the node (AbContestClick): on a node both teams fight on the answer also
// flipped every second, walking the bot to the live banner and back to the point.
inline AbObjective AbDefendStep(AbObjectiveFacts const& facts, AbContestMemory& contest, std::int32_t node,
    std::uint32_t nowMs)
{
    std::size_t const index = std::size_t(node);
    AbNodeState const state = facts.nodes[index];
    bool const click = AbContestClick(contest, node, AbEnemyContested(state, facts.side),
        AbEnemyHeld(state, facts.side), nowMs);
    return detail::AbMake(AbClickAction(click, state, facts.side, facts.clickBlocked[index]), AbWhy::Defend, node,
        facts.nodePoints[index]);
}

// The defender's post: the node it last garrisoned, its home node before it garrisoned any.
inline std::int32_t AbDefenderPost(AbObjectiveFacts const& facts, AbMemory const& memory)
{
    return memory.post >= 0 && memory.post < std::int32_t(kAbNodeBannerCount) ? memory.post : AbHomeNode(facts.side);
}

// A node the enemy is taking that is the defender's to save: one its side held before, or one within kAbDefendReachYd of its
// post. The live bg5 defenders answered any enemy contest, the enemy's own home node and the Blacksmith their side never held
// included, and commuted across the map every ten seconds.
inline bool AbDefenderAnswers(AbObjectiveFacts const& facts, AbMemory const& memory, std::int32_t node)
{
    std::size_t const index = std::size_t(node);
    if (facts.wasOurs[index])
        return true;
    std::size_t const post = std::size_t(AbDefenderPost(facts, memory));
    return detail::AbDistance(facts.nodePoints[post], facts.nodePoints[index]) <= kAbDefendReachYd;
}

// Rule 2 without the defender's memory: the nearest node an enemy is taking from us (AbDefenderAnswers), then the nearest node
// our side still holds, then the home node.
inline AbObjective AbChooseDefenderStep(AbObjectiveFacts const& facts, AbMemory& memory, std::uint32_t nowMs)
{
    using detail::AbMake;

    AbContestMemory& contest = memory.contest;
    // The fallback pick below keeps its node only while that pick is the answer; every other branch resolves it.
    std::int32_t const keptFallback = memory.fallbackNode;
    memory.fallbackNode = -1;

    // Rule 2: a defender saves the nearest node an enemy is taking that is its to save.
    std::int32_t best = -1;
    float bestDistance = 0;
    for (std::int32_t node = 0; node < std::int32_t(kAbNodeBannerCount); ++node)
    {
        std::size_t const index = std::size_t(node);
        if (facts.clickBlocked[index] || facts.routeBlocked[index] ||
            !AbEnemyContested(facts.nodes[index], facts.side) || !AbDefenderAnswers(facts, memory, node))
            continue;
        float const distance = detail::AbDistance(facts.position, facts.nodePoints[index]);
        if (best < 0 || distance < bestDistance)
        {
            best = node;
            bestDistance = distance;
        }
    }
    if (best >= 0)
        return AbDefendStep(facts, contest, best, nowMs);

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

    // Holding nothing yet: hold a home node we already contest, otherwise take it back. A home node whose route the host
    // refused takes no walk for the shared retry window, so the defender takes the nearest reachable node instead of re-pathing
    // to the same point every few seconds.
    std::int32_t const home = AbHomeNode(facts.side);
    std::size_t const homeIndex = std::size_t(home);
    if (!facts.routeBlocked[homeIndex])
    {
        AbNodeState const state = facts.nodes[homeIndex];
        bool const click = AbContestClick(contest, home, !AbOursContested(state, facts.side),
            AbEnemyHeld(state, facts.side), nowMs);
        if (!click)
            return detail::AbMake(AbAction::Hold, AbWhy::AssaultHold, home,
                detail::AbHoldPoint(facts.nodePoints[homeIndex], facts.position, kAbHoldYd));
        // A blocked banner falls through to the nearest reachable node below; the held click answer stands by for a tick the
        // node reads as ours.
        if (!facts.clickBlocked[homeIndex])
        {
            AbAction const action = AbClickAction(click, state, facts.side, false);
            return action == AbAction::Click
                ? detail::AbMake(AbAction::Click, AbWhy::Assault, home, facts.nodePoints[homeIndex])
                : detail::AbMake(AbAction::Hold, AbWhy::AssaultHold, home,
                    detail::AbHoldPoint(facts.nodePoints[homeIndex], facts.position, kAbHoldYd));
        }
    }

    best = -1;
    float bestDistance2d = 0;
    for (std::int32_t node = 0; node < std::int32_t(kAbNodeBannerCount); ++node)
    {
        std::size_t const index = std::size_t(node);
        if (facts.routeBlocked[index])
            continue;
        if (!AbOursContested(facts.nodes[index], facts.side) && facts.clickBlocked[index])
            continue;
        float const distance = detail::AbDistance(facts.position, facts.nodePoints[index]);
        if (best < 0 || distance < bestDistance2d)
        {
            best = node;
            bestDistance2d = distance;
        }
    }
    if (best >= 0)
    {
        // The pick keeps the node it took while that node still answers: the distance order of two reachable nodes swaps by a
        // few yards as the bot walks, and a fresh nearest pick each tick walked it between them. Another node takes over only
        // when it is clearly nearer (kAbNearestSwitchYd) or the current one stopped answering.
        std::int32_t const current = keptFallback;
        if (current >= 0 && current < std::int32_t(kAbNodeBannerCount) && current != best &&
            !facts.routeBlocked[std::size_t(current)] &&
            (AbOursContested(facts.nodes[std::size_t(current)], facts.side) || !facts.clickBlocked[std::size_t(current)]))
        {
            float const currentDistance = detail::AbDistance(facts.position, facts.nodePoints[std::size_t(current)]);
            if (currentDistance <= bestDistance2d + kAbNearestSwitchYd)
                best = current;
        }
        memory.fallbackNode = best;
        std::size_t const index = std::size_t(best);
        bool const click = AbContestClick(contest, best, !AbOursContested(facts.nodes[index], facts.side),
            AbEnemyHeld(facts.nodes[index], facts.side), nowMs);
        AbAction const action = AbClickAction(click, facts.nodes[index], facts.side, facts.clickBlocked[index]);
        return action == AbAction::Click
            ? AbMake(AbAction::Click, AbWhy::Assault, best, facts.nodePoints[index])
            : detail::AbMake(AbAction::Hold, AbWhy::AssaultHold, best,
                detail::AbHoldPoint(facts.nodePoints[index], facts.position, kAbHoldYd));
    }
    return AbMake(AbAction::Hold, AbWhy::Start, -1, facts.start);
}

// Adopts the defender's answer into its memory and forgets it for any other step. A garrison also moves the defender's post.
inline void AbRememberDefence(AbMemory& memory, std::uint32_t nowMs, AbObjective const& objective)
{
    if (objective.why != AbWhy::Defend && objective.why != AbWhy::Garrison)
    {
        memory.defence = AbDefendMemory{};
        return;
    }
    memory.defence.why = objective.why;
    memory.defence.node = objective.node;
    if (objective.why == AbWhy::Defend)
        memory.defence.lastEnemyMs = nowMs;
    else
        memory.post = objective.node;
}

// A node of ours the enemy is taking: its last owner is our side and the enemy's column shows.
inline bool AbTakenFromUs(AbObjectiveFacts const& facts, std::int32_t node)
{
    std::size_t const index = std::size_t(node);
    return facts.wasOurs[index] && AbEnemyContested(facts.nodes[index], facts.side);
}

// The attacker stands on the node (kAbOwnNodeYd: its garrison stand and some slack).
inline bool AbStandsOn(AbObjectiveFacts const& facts, std::int32_t node)
{
    return detail::AbDistance(facts.position, facts.nodePoints[std::size_t(node)]) <= kAbOwnNodeYd;
}

// Whether this attacker answers the enemy taking a node of ours: always when it stands on that node (an attacker garrisoning a
// node walked off when one enemy clicked it, and nobody saved it), otherwise only while no defender guards the node and the
// attacker is one of the side's call responders (every attacker ran home at once before).
inline bool AbTakenCall(AbObjectiveFacts const& facts, std::int32_t node)
{
    if (!AbTakenFromUs(facts, node))
        return false;
    return AbStandsOn(facts, node) || (!facts.guarded[std::size_t(node)] && facts.answersCall);
}

// A node an attacker may take now: not ours, reachable, not given up (contested in either column for the give-up window), with
// a usable banner unless we are already taking it, and not one the enemy is taking from us unless the attacker answers that
// (AbTakenCall). Saving a guarded node is the defenders' job; the live bg5 attackers turned back to the Blacksmith each time
// the enemy clicked it and walked off again when it was clicked back.

inline bool AbAttackOpen(AbObjectiveFacts const& facts, std::int32_t node)
{
    std::size_t const index = std::size_t(node);
    AbNodeState const state = facts.nodes[index];
    if (AbOursHeld(state, facts.side) || facts.routeBlocked[index] || facts.holdExpired[index])
        return false;
    if (AbOursContested(state, facts.side))
        return true;
    if (facts.clickBlocked[index])
        return false;
    return !AbTakenFromUs(facts, node) || AbTakenCall(facts, node);
}

// A call the attacker already holds stays open while the node is not ours, its route and banner are usable, it is not given
// up, and the attacker stands on it or no defender guards it. It does not ask whether the attacker is still one of the side's
// call responders (AbMemory::call): a responder's death or rise changes that set, and the bot that took the call over walked
// back to its target when the first rose again.
inline bool AbCallKept(AbObjectiveFacts const& facts, std::int32_t node)
{
    std::size_t const index = std::size_t(node);
    AbNodeState const state = facts.nodes[index];
    if (AbOursHeld(state, facts.side) || facts.routeBlocked[index] || facts.holdExpired[index])
        return false;
    if (AbOursContested(state, facts.side))
        return true;
    if (facts.clickBlocked[index] || !AbTakenFromUs(facts, node))
        return false;
    return AbStandsOn(facts, node) || !facts.guarded[index];
}

inline AbObjective AbChooseObjective(AbObjectiveFacts const& facts, AbMemory& memory, std::uint32_t nowMs)
{
    using detail::AbMake;

    // Rule 0: a bot a human commands has no objective of its own.
    if (facts.bound)
        return AbObjective();

    // Rule 1: the match has not started yet.
    if (!facts.inProgress)
        return AbMake(AbAction::Hold, AbWhy::Start, -1, facts.start);

    // A node of ours that is occupied confirms the contest there: the click/wait answer is done, so the next contest at that
    // node starts fresh instead of inheriting the old answer's hold window.
    if (memory.contest.node >= 0 && memory.contest.node < std::int32_t(kAbNodeBannerCount) &&
        AbOursHeld(facts.nodes[std::size_t(memory.contest.node)], facts.side))
        memory.contest = AbContestMemory{};

    if (facts.attacker)
    {
        // Rule 3: the side's order over the nodes open to the attacker (AbAttackOpen). A node of ours the enemy is taking that
        // this attacker answers (AbTakenCall) comes first: the one it stands on, then an unguarded one in the order (home
        // first) for a call responder. The call is kept (AbMemory::call) while the enemy's or our own contested column shows
        // there and does not replace the attacker's target, so it walks back to that once the node is saved. Otherwise the attacker keeps the node it picked while that node is open, and a fresh pick spreads the side:
        // every second attacker by rank takes the second open node of the order, the others the first (the live bg5 attackers
        // all walked one order and stood on one node together). Both teams' attackers on one node flip its column every
        // second, so the click or the hold picked there is kept (AbContestClick) instead of re-deciding it every tick; only the
        // chosen node's own memory is touched.
        auto const& order = facts.side == BgSide::Alliance ? kAbAllianceOrder : kAbHordeOrder;
        std::int32_t chosen = -1;
        // A home call preempts: the side's places are held on another node while our home node is taken, so this bot (the
        // lowest-ranked holder not standing on its node) drops its call and takes home.
        if (facts.dropCall && memory.call >= 0 && memory.call != AbHomeNode(facts.side) &&
            AbTakenCall(facts, AbHomeNode(facts.side)) && AbAttackOpen(facts, AbHomeNode(facts.side)))
            memory.call = -1;
        // The call is kept while the fight there lasts, and for kAbDefendHoldMs after the enemy's last attempt while the node
        // reads ours again: our own re-click returns a node we held to occupied at once, so a node both teams keep clicking
        // reads ours-held and enemy-contested on alternate seconds, and an attacker that dropped the call on the held second
        // walked to its target and back once a second (the bg6 Horde attackers flipped 1<->4 and 1<->0 in bursts).
        if (memory.call >= 0 && memory.call < std::int32_t(kAbNodeBannerCount))
        {
            std::size_t const callIndex = std::size_t(memory.call);
            AbNodeState const callState = facts.nodes[callIndex];
            bool const fighting = AbCallKept(facts, memory.call) &&
                (AbOursContested(callState, facts.side) || AbTakenFromUs(facts, memory.call));
            bool const settling = AbOursHeld(callState, facts.side) && !facts.routeBlocked[callIndex] &&
                !facts.holdExpired[callIndex] && nowMs - memory.callEnemyMs < kAbDefendHoldMs;
            if (fighting || settling)
                chosen = memory.call;
        }
        if (chosen < 0)
            memory.call = -1;
        if (chosen < 0)
            for (std::int32_t node : order)
                if (AbTakenFromUs(facts, node) && AbStandsOn(facts, node) && AbAttackOpen(facts, node))
                {
                    chosen = node;
                    break;
                }
        if (chosen < 0)
            for (std::int32_t node : order)
                if (AbTakenCall(facts, node) && AbAttackOpen(facts, node))
                {
                    chosen = node;
                    break;
                }
        if (chosen >= 0)
        {
            if (memory.call != chosen || AbTakenFromUs(facts, chosen))
                memory.callEnemyMs = nowMs;
            memory.call = chosen;
        }
        if (chosen < 0 && memory.target >= 0 && memory.target < std::int32_t(kAbNodeBannerCount) &&
            AbAttackOpen(facts, memory.target))
            chosen = memory.target;
        else if (chosen < 0)
        {
            std::int32_t first = -1;
            std::int32_t second = -1;
            for (std::int32_t node : order)
            {
                if (!AbAttackOpen(facts, node))
                    continue;
                if (first < 0)
                    first = node;
                else
                {
                    second = node;
                    break;
                }
            }
            chosen = facts.attackerRank % 2 == 1 && second >= 0 ? second : first;
            memory.target = chosen;
        }

        if (chosen < 0)
        {
            // Nothing is open: garrison the nearest node of ours.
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

            // Holding none, with every other node given up or shut: the first node of the order the attacker can still use
            // (a given-up one, or one the enemy is taking from us) instead of a walk back to the start.
            for (std::int32_t node : order)
            {
                std::size_t const index = std::size_t(node);
                AbNodeState const state = facts.nodes[index];
                if (facts.routeBlocked[index] || (facts.clickBlocked[index] && !AbOursContested(state, facts.side)))
                    continue;
                chosen = node;
                break;
            }
            if (chosen < 0)
                return AbMake(AbAction::Hold, AbWhy::Start, -1, facts.start);
        }

        std::size_t const index = std::size_t(chosen);
        AbNodeState const state = facts.nodes[index];
        bool const click = AbContestClick(memory.contest, chosen, !AbOursContested(state, facts.side),
            AbEnemyHeld(state, facts.side), nowMs);
        AbAction const action = AbClickAction(click, state, facts.side, facts.clickBlocked[index]);
        return action == AbAction::Click
            ? AbMake(AbAction::Click, AbWhy::Assault, chosen, facts.nodePoints[index])
            : AbMake(AbAction::Hold, click ? AbWhy::Assault : AbWhy::AssaultHold, chosen,
                detail::AbHoldPoint(facts.nodePoints[index], facts.position, kAbHoldYd));
    }

    // Rule 2: the defender keeps its answer while the fight at that node lasts. Both teams' attackers on one node make the
    // core's column alternate between the two contested states every second, so a fresh pick each tick walked the defender
    // between that node and its home. A defend choice outlives the enemy's last contest by kAbDefendHoldMs only: after that
    // the picker answers a newer assault, and a node the enemy holds, one whose route is refused or whose banner is blocked
    // ends it at once. A garrison is kept while its node is ours and reachable: it ends only when that node is contested (the
    // live bg5 defenders left a quiet garrison every ten seconds for any enemy contest on the map). Defenders do not read the
    // give-up window: a node both teams keep contesting stays a defender's fight.
    AbDefendMemory& defence = memory.defence;
    if (defence.node >= 0 && defence.node < std::int32_t(kAbNodeBannerCount))
    {
        std::size_t const index = std::size_t(defence.node);
        AbNodeState const state = facts.nodes[index];
        if (defence.why == AbWhy::Defend)
        {
            bool const enemy = AbEnemyContested(state, facts.side);
            if (enemy)
                defence.lastEnemyMs = nowMs;
            if (!facts.routeBlocked[index] && !facts.clickBlocked[index] &&
                (enemy || (!AbEnemyHeld(state, facts.side) && nowMs - defence.lastEnemyMs < kAbDefendHoldMs)))
            {
                memory.fallbackNode = -1;   // the memory answers, not last tick's fallback pick
                return AbDefendStep(facts, memory.contest, defence.node, nowMs);
            }
        }
        if (defence.why == AbWhy::Garrison && !facts.routeBlocked[index] && AbOursHeld(state, facts.side))
        {
            memory.fallbackNode = -1;
            return AbMake(AbAction::Hold, AbWhy::Garrison, defence.node,
                detail::AbHoldPoint(facts.nodePoints[index], facts.position, kAbDefendStandYd));
        }
    }

    AbObjective const objective = AbChooseDefenderStep(facts, memory, nowMs);
    AbRememberDefence(memory, nowMs, objective);
    return objective;
}

// A one-off choice with no memory behind it.
inline AbObjective AbChooseObjective(AbObjectiveFacts const& facts)
{
    AbMemory memory;
    return AbChooseObjective(facts, memory, 0);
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
