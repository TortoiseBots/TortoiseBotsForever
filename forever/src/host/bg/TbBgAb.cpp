// BG4, see host/bg/TbBgAb.h. World thread only: one 1 s step per bot, the node states read once per instance per second, and the
// events in `.tb bg events` only when a bot's step changes.
#include "host/bg/TbBgAb.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <iterator>
#include <map>
#include <vector>

#include "host/bg/TbBgMapData.h"
#include "host/bg/TbBgObjective.h"
#include "host/bg/TbBgQueue.h"
#include "TbBotMgr.h"

#include "ai/playerbot/policy/bg/AbObjectivePolicy.h"
#include "ai/playerbot/policy/bg/BgIds.h"
#include "ai/playerbot/policy/bg/BgLimits.h"

#include "Battleground.h"
#include "Log.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "WorldStateDefines.h"
#include "WorldStateMgr.h"

namespace TortoiseBots
{
namespace bg
{
namespace
{

// A lane is forgotten this long after the bot's last tick: a dead bot stops ticking for up to one spirit-healer wave, so its lane
// and status line outlive that; a bot that left the match starts a new stay with a clean lane.
constexpr std::uint32_t kLaneStaleMs = 60000;
constexpr std::uint32_t kInstanceStaleMs = 60000;

struct InstanceNodes
{
    std::uint32_t atMs = 0;
    std::array<AbNodeState, kAbNodeBannerCount> nodes{};
    std::array<AbNodeTrack, kAbNodeBannerCount> tracks{};   // per node: last owner and contest clock (AbNextNodeTrack)
    std::array<std::vector<std::uint64_t>, 2> rosters;      // each side's free bots, dead or alive, by guid counter
    std::array<std::vector<AbRoleEntry>, 2> roles;          // each side's roles, kept for the bots' stay (AbStickyRoles)
    std::array<std::array<bool, kAbNodeBannerCount>, 2> guarded{};   // per side and node: AbGuardedNodes
    std::array<std::vector<std::uint64_t>, 2> responders;   // per side: the attackers that answer an unguarded call
    std::array<std::uint64_t, 2> preempted{};               // per side: the responder a home call pulls off its other call (0 = none)
    std::map<std::uint64_t, std::uint32_t> lastDeadMs;      // per bot: the last sample it was dead (its graveyard clock)
    std::map<std::uint64_t, std::uint32_t> lastSeenMs;      // per bot: the last sample it was seen in the match (AbCarryRoster)
    std::array<std::uint32_t, 2> shortSinceMs{};            // per side: since when it lacks a defender (AbRefillDefender)
};

std::size_t SideIndex(BgSide side)
{
    return side == BgSide::Alliance ? 0 : 1;
}

// The `.tb bg events` kind of a step: a node under assault or defence, or a plain objective (start, garrison).
enum class AbKind : std::uint8_t
{
    None = 0,
    Node,
    Objective,
};

char const* KindWord(AbKind kind)
{
    switch (kind)
    {
        case AbKind::Node: return "bg node";
        case AbKind::Objective: return "bg objective";
        default: return "";
    }
}

struct Lane
{
    std::uint32_t instanceId = 0;
    std::uint32_t lastTickMs = 0;
    bool bound = false;
    std::int32_t node = -1;
    bool logged = false;
    AbKind kind = AbKind::None;
    AbWhy why = AbWhy::None;
    AbClickState click;
    AbMemory memory;
    bool defender = false;
    std::array<std::uint32_t, kAbNodeBannerCount> routeRefusedAtMs{};
};

std::map<std::uint32_t, InstanceNodes>& InstanceCache()
{
    static std::map<std::uint32_t, InstanceNodes> cache;
    return cache;
}

std::map<std::uint32_t, Lane>& Lanes()
{
    static std::map<std::uint32_t, Lane> lanes;
    return lanes;
}

// All twenty node world states must be scoped to map 529 before an instance-local reading means anything.
bool AbNodeWorldStatesScoped()
{
    static bool checked = false;
    static bool scoped = false;
    if (!checked)
    {
        checked = true;
        std::int32_t const badId = AbFirstUnscopedNodeWorldState([](std::int32_t id)
        {
            WorldStateTemplate const* templ = WorldStateMgr::GetWorldStateTemplate(id);
            return templ && !templ->MapIds.empty() && templ->MapIds.contains(kAbMapId);
        });
        scoped = badId == 0;
        if (!scoped)
            TC_LOG_ERROR("tortoisebots",
                "TortoiseBots bg: AB objective play disabled: world_state {} is missing or not scoped to map {}",
                badId, kAbMapId);
    }
    return scoped;
}

// The module's free bots present in this instance on `side`, dead or alive, by guid counter: a death must not move a role or an
// attacker's rank. A bound bot gets no objective, so it takes no slot. A bot not yet in the match's own player list still plays:
// the sampling bot is added to the list, and a rostered bot the list lacks stays by the carried roles (AbCarryRoster), so it does
// not drop out on the seconds another bot is the sample and come back as a joiner with a new order.
void AbRoster(Player* player, Battleground const* battleground, BgSide side, std::vector<AbRoleEntry> const& previous,
    std::map<std::uint64_t, std::uint32_t>& lastSeenMs, std::uint32_t now, std::vector<std::uint64_t>& roster)
{
    roster.clear();
    std::uint32_t const team = side == BgSide::Alliance ? ALLIANCE : HORDE;
    for (auto const& [guid, data] : battleground->GetPlayers())
        if (data.Team == team && BotMgr::Instance().IsFreeBot(guid))
            roster.push_back(guid.GetCounter());
    std::uint64_t const own = player->GetGUID().GetCounter();
    if (player->GetBGTeam() == team && BotMgr::Instance().IsFreeBot(player->GetGUID()) &&
        std::find(roster.begin(), roster.end(), own) == roster.end())
        roster.push_back(own);
    AbCarryRoster(roster, previous, lastSeenMs, [&](std::uint64_t counter)
    {
        // Connected players of any map: a bot that left the battleground is found (Elsewhere) and frees its slot at once; only a
        // bot found nowhere is Unknown and carried.
        // A bot not in the world yet (loading, switching map) or in the match's map with no battleground for a moment is Unknown
        // and carried; only a bot in the world on another map, or on this map as someone else's, is Elsewhere.
        Player* other = ObjectAccessor::FindConnectedPlayer(ObjectGuid::Create<HighGuid::Player>(counter));
        if (!other || !other->IsInWorld())
            return AbPresence::Unknown;
        if (other->GetMap() == player->GetMap() && !other->GetBattleground())
            return AbPresence::Unknown;
        return other->GetBattleground() == battleground && other->GetBGTeam() == team &&
            BotMgr::Instance().IsFreeBot(other->GetGUID()) ? AbPresence::Here : AbPresence::Elsewhere;
    }, now);
}

// The side's rostered bots as this second's sample sees them: alive, the last sample each was dead (kept per instance, so a bot
// just risen at its graveyard guards nothing yet; AbAtGraveyard) and its position. The pure helpers turn this into the guarded
// nodes and the call responders.
void SideBots(Player* sample, std::vector<std::uint64_t> const& roster, std::map<std::uint64_t, std::uint32_t>& lastDeadMs,
    std::uint32_t now, BgSide side, std::array<AbNodeState, kAbNodeBannerCount> const& nodes,
    std::array<AbPoint, kAbNodeBannerCount> const& nodePoints, std::vector<AbSideBot>& bots)
{
    bots.clear();
    for (std::uint64_t const counter : roster)
    {
        AbSideBot bot;
        bot.guid = counter;
        Player* player = ObjectAccessor::GetPlayer(*sample, ObjectGuid::Create<HighGuid::Player>(counter));
        if (player)
        {
            bot.alive = player->IsAlive();
            bot.position = { player->GetPositionX(), player->GetPositionY(), player->GetPositionZ() };
        }
        bot.lastDeadMs = AbStampDeath(lastDeadMs, counter, player == nullptr || bot.alive, now);
        if (player && !bot.alive)
        {
            // Seen dead: its call is over (a dead bot does not tick, so it could not drop the call itself, and the bot risen at
            // the graveyard walked back to it while a stand-in answered too).
            auto const lane = Lanes().find(std::uint32_t(counter));
            if (lane != Lanes().end())
                AbForgetCallOfDead(lane->second.memory, false);
        }
        // The call it holds (a live one, not standing on it) takes one of the answerers' places (AbCallResponders), so a risen bot
        // without a call does not add a third answerer next to the stand-ins.
        auto const holder = Lanes().find(std::uint32_t(counter));
        if (player && bot.alive && holder != Lanes().end())
            AbSampleCall(bot, holder->second.memory.call, nodes, nodePoints, side);
        bots.push_back(bot);
    }
}

// The instance's five node states, decoded from the twenty node world states; one read per instance per second, shared by every
// bot of the match. Each node's track (AbNextNodeTrack) keeps its last owner and its contest clock: the clock starts on the
// first tick it read contested in either column and ends when the node settles (occupied by either side or neutral) or when the
// samples show a capture and a re-click inside one second, so the give-up window measures the fight, not the last column change.
// The sides' rosters, their sticky roles (AbStickyRoles), the nodes a defender guards and the call responders are read with it.
InstanceNodes const& NodesOf(Player* sample, Battleground const* battleground, BgMapInfo const& mapInfo, Map const* map,
    std::uint32_t now)
{
    InstanceNodes& entry = InstanceCache()[battleground->GetInstanceID()];
    if (entry.atMs != now)
    {
        entry.atMs = now;
        std::array<std::int32_t, kAbNodeBannerCount * 4> values{};
        for (std::int32_t node = 0; node < std::int32_t(kAbNodeBannerCount); ++node)
            for (std::int32_t column = 0; column < 4; ++column)
                values[std::size_t(node) * 4 + std::size_t(column)] =
                    WorldStateMgr::GetValue(kAbNodeStateWorldStates[node] + column, map);

        entry.nodes = AbDecodeNodes(values);
        for (std::int32_t node = 0; node < std::int32_t(kAbNodeBannerCount); ++node)
        {
            std::size_t const index = std::size_t(node);
            entry.tracks[index] = AbNextNodeTrack(entry.tracks[index], entry.nodes[index], now);
        }
        std::array<AbPoint, kAbNodeBannerCount> points{};
        for (std::size_t node = 0; node < kAbNodeBannerCount; ++node)
            points[node] = { mapInfo.nodes[node].x, mapInfo.nodes[node].y, mapInfo.nodes[node].z };
        // A death older than the graveyard window no longer matters (AbAtGraveyard), so its stamp goes.
        AbPruneDeaths(entry.lastDeadMs, now);
        std::vector<std::uint64_t> callHolders;          // the bots of this match that hold a call (AbMemory::call)
        for (auto const& [counter, lane] : Lanes())
            if (lane.instanceId == battleground->GetInstanceID() && lane.memory.call >= 0)
                callHolders.push_back(counter);
        std::vector<AbSideBot> bots;
        for (BgSide const side : { BgSide::Alliance, BgSide::Horde })
        {
            std::size_t const index = SideIndex(side);
            AbRoster(sample, battleground, side, entry.roles[index], entry.lastSeenMs, now, entry.rosters[index]);
            entry.roles[index] = AbStickyRoles(entry.rosters[index], entry.roles[index]);
            AbRefillDefender(entry.roles[index], entry.shortSinceMs[index], callHolders, now);
            SideBots(sample, entry.rosters[index], entry.lastDeadMs, now, side, entry.nodes, points, bots);
            entry.guarded[index] = AbGuardedNodes(entry.roles[index], bots, points, now);
            std::array<bool, kAbNodeBannerCount> wasOurs{};
            std::array<bool, kAbNodeBannerCount> holdExpired{};
            for (std::size_t node = 0; node < kAbNodeBannerCount; ++node)
            {
                wasOurs[node] = AbOursHeld(entry.tracks[node].owner, side);
                holdExpired[node] = AbContestGivenUp(entry.tracks[node].contestedSinceMs, now);
            }
            entry.responders[index] = AbCallResponders(entry.roles[index], bots, now,
                AbHomeCallNode(side, entry.nodes, wasOurs, entry.guarded[index], holdExpired), &entry.preempted[index]);
        }
    }
    return entry;
}

AbPoint PointOf(BgPoint const& point)
{
    return { point.x, point.y, point.z };
}

void Prune(std::uint32_t now)
{
    for (auto itr = Lanes().begin(); itr != Lanes().end();)
        itr = now - itr->second.lastTickMs > kLaneStaleMs ? Lanes().erase(itr) : std::next(itr);
    for (auto itr = InstanceCache().begin(); itr != InstanceCache().end();)
        itr = now - itr->second.atMs > kInstanceStaleMs ? InstanceCache().erase(itr) : std::next(itr);
}

// `.tb bg events` once per change of step: two bots on the same node each say so once, and a bot that keeps its step is silent.
void LogStep(Lane& lane, Player* player, AbWhy why, std::int32_t node)
{
    AbKind kind = AbKind::None;
    switch (why)
    {
        case AbWhy::Assault:
        case AbWhy::AssaultHold:
        case AbWhy::Defend:
            kind = AbKind::Node;
            break;
        case AbWhy::Start:
        case AbWhy::Garrison:
            kind = AbKind::Objective;
            break;
        default:
            break;
    }
    if (kind == AbKind::None)
        return;
    if (lane.logged && lane.node == node && lane.why == why && lane.kind == kind)
        return;
    lane.logged = true;
    lane.node = node;
    lane.why = why;
    lane.kind = kind;
    LogObjectiveEvent(player, KindWord(kind), AbWhyWord(why), node);
}

} // namespace

void TickAbTactics(Player* player, std::uint32_t now)
{
    if (!player || player->GetMapId() != kAbMapId)
        return;

    BgMapInfo const* map = BgMapByMapId(kAbMapId);
    if (!map || !map->offWhy.empty() || map->nodesLoaded != kAbNodeBannerCount)
        return;                       // BG1 turned the map off at boot
    if (!AbNodeWorldStatesScoped())
    {
        ClearBgObjective(player);
        Lanes().erase(player->GetGUID().GetCounter());
        return;
    }

    Battleground* battleground = player->GetBattleground();
    if (!battleground || battleground->GetMapId() != kAbMapId)
        return;

    Prune(now);

    std::uint32_t const guid = player->GetGUID().GetCounter();
    Lane& lane = Lanes()[guid];
    if (lane.instanceId != battleground->GetInstanceID())
    {
        lane = Lane{};
        lane.instanceId = battleground->GetInstanceID();
    }
    lane.lastTickMs = now;

    BgSide const side = player->GetBGTeam() == ALLIANCE ? BgSide::Alliance : BgSide::Horde;
    InstanceNodes const& instance = NodesOf(player, battleground, *map, player->GetMap(), now);
    // The side's roles are kept for each bot's stay (AbStickyRoles: the guid rank on the first sight, a joiner fills a defender
    // slot only while the side is short of one) instead of a guid modulo.
    AbRoleSlot const role = AbRoleOf(instance.roles[SideIndex(side)], guid);
    lane.defender = role.defender;

    AbObjectiveFacts facts;
    facts.side = side;
    facts.inProgress = battleground->GetStatus() == STATUS_IN_PROGRESS;
    facts.bound = !BotMgr::Instance().IsFreeBot(player->GetGUID());
    facts.attacker = !role.defender;
    facts.attackerRank = role.attackerRank;
    facts.answersCall = AbAnswersCall(instance.responders[SideIndex(side)], guid);
    facts.dropCall = instance.preempted[SideIndex(side)] == guid;
    facts.guarded = instance.guarded[SideIndex(side)];
    facts.position = { player->GetPositionX(), player->GetPositionY(), player->GetPositionZ() };
    facts.start = PointOf(map->start[side == BgSide::Alliance ? 0 : 1]);
    facts.nodes = instance.nodes;
    for (std::int32_t node = 0; node < std::int32_t(kAbNodeBannerCount); ++node)
    {
        std::size_t const index = std::size_t(node);
        facts.nodePoints[index] = PointOf(map->nodes[index]);
        // The node has read contested in either column for the give-up window: the fight has not settled, so standing beside it
        // no longer takes it and the order walks on.
        facts.holdExpired[index] = AbContestGivenUp(instance.tracks[index].contestedSinceMs, now);
        // The node's last owner is our side: the enemy taking it is the defenders' to answer, not the attackers'.
        facts.wasOurs[index] = AbOursHeld(instance.tracks[index].owner, side);
        // The layer could not walk this bot to the node: the step takes another node for a while instead of standing off this
        // one until its state changes.
        facts.routeBlocked[index] = lane.routeRefusedAtMs[index] != 0 &&
            now - lane.routeRefusedAtMs[index] < kAbObjectiveRouteBlockMs;
    }

    AbPrepareClickFacts(lane.click, instance.nodes, now, facts);

    AbObjective const objective = AbChooseObjective(facts, lane.memory, now);
    lane.bound = facts.bound;
    if (objective.action == AbAction::None)
    {
        // A bot that just got a master stops walking its old objective; the human's orders take over.
        if (facts.bound)
        {
            lane.why = AbWhy::None;
            ClearBgObjective(player);
        }
        return;
    }

    LogStep(lane, player, objective.why, objective.node);

    BgObjectiveResult stepResult;
    BgObjectiveStep step;
    step.point = { objective.point.x, objective.point.y, objective.point.z };
    if (objective.action == AbAction::Click)
    {
        step.click.kind = BgClickKind::AbNode;
        step.click.node = objective.node;
    }
    step.result = &stepResult;
    ApplyBgObjective(player, step);

    if (stepResult.routeRefused && objective.node >= 0)
        lane.routeRefusedAtMs[std::size_t(objective.node)] = now;

    bool const attemptedAtNode = stepResult.atNode && (stepResult.clickSent || !player->IsInCombat());
    AbRecordClickAttempt(lane.click, step.click.node, instance.nodes, side, attemptedAtNode, stepResult.clickSent, now);
}

bool AbBotActivity(std::uint32_t guid, char const*& role, char const*& objective, char const*& why, std::int32_t& node)
{
    auto const found = Lanes().find(guid);
    if (found == Lanes().end())
        return false;
    Lane const& lane = found->second;
    // A bot a human commands follows its orders, not the round: the line says so instead of a dash.
    role = lane.bound ? "human" : AbRoleWord(lane.defender ? AbRole::Defender : AbRole::Attacker);
    objective = lane.bound ? "orders" : AbWhyWord(lane.why);
    why = AbWhyWord(lane.why);
    node = lane.bound ? -1 : lane.node;
    return true;
}

} // namespace bg
} // namespace TortoiseBots
