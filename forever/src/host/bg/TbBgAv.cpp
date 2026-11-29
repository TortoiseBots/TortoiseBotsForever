// R2, see host/bg/TbBgAv.h. World thread only: one 1 s step per bot, the node states read once per instance per second, and the
// events in `.tb bg events` only when a bot's step changes.
#include "host/bg/TbBgAv.h"

#include <array>
#include <iterator>
#include <map>

#include "host/bg/TbBgMapData.h"
#include "host/bg/TbBgObjective.h"
#include "host/bg/TbBgQueue.h"
#include "TbBotMgr.h"

#include "ai/playerbot/policy/bg/AvObjectivePolicy.h"
#include "ai/playerbot/policy/bg/BgIds.h"

#include "Battleground.h"
#include "Log.h"
#include "Map.h"
#include "Player.h"
#include "WorldStateDefines.h"
#include "WorldStateMgr.h"

namespace TortoiseBots
{
namespace bg
{
namespace
{

// A lane is forgotten this long after the bot's last tick: a bot that left the match (or the world) stops ticking, and a later
// stay in a new match starts with a clean lane instead of the old step's.
constexpr std::uint32_t kLaneStaleMs = 10000;
constexpr std::uint32_t kInstanceStaleMs = 60000;

// Why a step was taken, kept as a token for the event and compared by value.
enum class AvWhy : std::uint8_t
{
    None = 0,
    Start,
    Tower,
    AssaultHold,
    Assault,
    Defend,
};

char const* WhyWord(AvWhy why)
{
    switch (why)
    {
        case AvWhy::Start: return "start";
        case AvWhy::Tower: return "tower";
        case AvWhy::AssaultHold: return "assault-hold";
        case AvWhy::Assault: return "assault";
        case AvWhy::Defend: return "defend";
        default: return "";
    }
}

struct InstanceNodes
{
    std::uint32_t atMs = 0;
    std::array<AvNodeState, kAvNodeCount> nodes{};
    std::array<std::uint32_t, kAvNodeCount> assaultedSinceMs{};  // the first tick this node read as assaulted (either side)
};

// The `.tb bg events` kind of a step: the node under assault or defence, the plain objective, the general push.
enum class AvKind : std::uint8_t
{
    None = 0,
    Node,
    Objective,
    General,
};

char const* KindWord(AvKind kind)
{
    switch (kind)
    {
        case AvKind::Node: return "bg node";
        case AvKind::Objective: return "bg objective";
        case AvKind::General: return "bg general";
        default: return "";
    }
}

struct Lane
{
    std::uint32_t instanceId = 0;
    std::uint32_t lastTickMs = 0;
    std::int32_t node = -1;
    bool logged = false;
    AvKind kind = AvKind::None;
    AvWhy why = AvWhy::None;
    AvClickState click;
    std::array<std::uint32_t, kAvNodeCount> routeRefusedAtMs{};   // the objective walk to this node had no route at that tick
};

// WorldStateMgr reads and writes realm-wide values whenever a world_state row is missing or has empty MapIDs.
// Validate once that all 60 AV node world states are scoped to map 30 before trusting instance-local readings.
bool AvNodeWorldStatesScoped()
{
    static bool checked = false;
    static bool scoped = false;
    if (!checked)
    {
        checked = true;
        std::int32_t const badId = AvFirstUnscopedNodeWorldState([](std::int32_t id)
        {
            WorldStateTemplate const* templ = WorldStateMgr::GetWorldStateTemplate(id);
            return templ && !templ->MapIds.empty() && templ->MapIds.contains(kAvMapId);
        });
        scoped = badId == 0;
        if (!scoped)
            TC_LOG_ERROR("tortoisebots",
                "TortoiseBots bg: AV tactics disabled: world_state {} is missing or not scoped to map {}",
                badId, kAvMapId);
    }
    return scoped;
}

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

bool Assaulted(AvNodeState state)
{
    return state == AvNodeState::AllianceAssaulted || state == AvNodeState::HordeAssaulted;
}

// The instance's fifteen node states, decoded from the core's NodeWorldStates rows; one read per instance per second, shared by
// every bot of the match. A node's assault clock starts on the first tick it reads as assaulted (the core's own capture timer
// starts at the assault), so the hold window below measures the same five minutes the map does.
InstanceNodes const& NodesOf(Battleground const* battleground, Map const* map, std::uint32_t now)
{
    InstanceNodes& entry = InstanceCache()[battleground->GetInstanceID()];
    if (entry.atMs != now)
    {
        entry.atMs = now;
        std::array<std::int32_t, kAvNodeCount * 4> values{};
        for (std::int32_t node = 0; node < std::int32_t(kAvNodeCount); ++node)
            for (std::int32_t column = 0; column < 4; ++column)
                values[std::size_t(node) * 4 + std::size_t(column)] =
                    WorldStateMgr::GetValue(kAvNodeWorldStates[node][column], map);

        std::array<AvNodeState, kAvNodeCount> const previous = entry.nodes;
        entry.nodes = AvDecodeNodes(values);
        for (std::int32_t node = 0; node < std::int32_t(kAvNodeCount); ++node)
        {
            std::size_t const index = std::size_t(node);
            if (!Assaulted(entry.nodes[index]))
                entry.assaultedSinceMs[index] = 0;
            else if (entry.nodes[index] != previous[index] || !Assaulted(previous[index]))
                entry.assaultedSinceMs[index] = now;
        }
    }
    return entry;
}

AvPoint PointOf(BgPoint const& point)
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
void LogStep(Lane& lane, Player* player, AvObjective const& objective, bool attacker, std::uint32_t now)
{
    lane.lastTickMs = now;

    AvKind kind = AvKind::None;
    AvWhy why = AvWhy::None;
    switch (objective.action)
    {
        case AvAction::Click:
            kind = AvKind::Node;
            why = attacker ? AvWhy::Assault : AvWhy::Defend;
            break;
        case AvAction::General:
            kind = AvKind::General;
            break;
        case AvAction::Hold:
            kind = AvKind::Objective;
            if (objective.node < 0)
                why = AvWhy::Start;
            else
                why = attacker ? AvWhy::AssaultHold : AvWhy::Tower;
            break;
        default:
            break;
    }
    if (kind == AvKind::None)
        return;
    if (lane.logged && lane.node == objective.node && lane.why == why && lane.kind == kind)
        return;
    lane.logged = true;
    lane.node = objective.node;
    lane.why = why;
    lane.kind = kind;
    LogObjectiveEvent(player, KindWord(kind), WhyWord(why), objective.node);
}

} // namespace

void TickAvTactics(Player* player, std::uint32_t now)
{
    if (!player || player->GetMapId() != kAvMapId)
        return;
    if (!AvTactics())
    {
        // A switch turned off mid-match must not leave BG2 a leash point or an active AV point walk from the last objective.
        ClearBgObjective(player);
        Lanes().erase(player->GetGUID().GetCounter());
        return;
    }
    if (!AvNodeWorldStatesScoped())
    {
        ClearBgObjective(player);
        Lanes().erase(player->GetGUID().GetCounter());
        return;
    }

    BgMapInfo const* map = BgMapByMapId(kAvMapId);
    if (!map || !map->offWhy.empty() || map->avNodesLoaded != kAvNodeCount)
        return;                       // R1 turned the map off at boot

    Battleground* battleground = player->GetBattleground();
    if (!battleground || battleground->GetMapId() != kAvMapId)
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

    AvObjectiveFacts facts;
    facts.side = player->GetBGTeam() == ALLIANCE ? BgSide::Alliance : BgSide::Horde;
    facts.inProgress = battleground->GetStatus() == STATUS_IN_PROGRESS;
    facts.attacker = !AvDefends(guid);
    facts.snowfallFirst = facts.attacker && AvSnowfallFirst(guid);
    facts.bound = !BotMgr::Instance().IsFreeBot(player->GetGUID());
    facts.position = { player->GetPositionX(), player->GetPositionY(), player->GetPositionZ() };
    facts.start = PointOf(map->start[facts.side == BgSide::Alliance ? 0 : 1]);
    InstanceNodes const& instance = NodesOf(battleground, player->GetMap(), now);
    facts.nodes = instance.nodes;
    for (std::int32_t node = 0; node < std::int32_t(kAvNodeCount); ++node)
    {
        std::size_t const index = std::size_t(node);
        facts.nodePoints[index] = PointOf(map->avNodes[index]);
        // The node has read as assaulted for the core's whole capture window: standing beside it no longer takes it, so the
        // walk continues down the list.
        facts.holdExpired[index] = instance.assaultedSinceMs[index] != 0 &&
            now - instance.assaultedSinceMs[index] >= kAvAssaultHoldMs;
        // The layer could not walk this bot to the node's objective: the step takes another node for a while instead of
        // standing off this one until its state changes.
        facts.routeBlocked[index] = lane.routeRefusedAtMs[index] != 0 &&
            now - lane.routeRefusedAtMs[index] < kAvObjectiveRouteBlockMs;
    }
    for (std::size_t general = 0; general < facts.generals.size(); ++general)
        facts.generals[general] = PointOf(map->generals[general]);

    AvPrepareClickFacts(lane.click, instance.nodes, now, facts);

    AvObjective const objective = AvChooseObjective(facts);
    if (objective.action == AvAction::None)
        return;

    LogStep(lane, player, objective, facts.attacker, now);

    BgObjectiveResult stepResult;
    BgObjectiveStep step;
    step.point = { objective.point.x, objective.point.y, objective.point.z };
    if (objective.action == AvAction::Click)
    {
        step.click.kind = BgClickKind::AvNode;
        step.click.node = objective.node;
    }
    step.result = &stepResult;
    ApplyBgObjective(player, step);

    if (stepResult.routeRefused && objective.node >= 0)
        lane.routeRefusedAtMs[std::size_t(objective.node)] = now;

    bool const attemptedAtNode = stepResult.atNode && (stepResult.clickSent || !player->IsInCombat());
    AvRecordClickAttempt(lane.click, step.click.node, instance.nodes, attemptedAtNode, stepResult.clickSent, now);
}

} // namespace bg
} // namespace TortoiseBots
