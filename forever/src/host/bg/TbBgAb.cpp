// BG4, see host/bg/TbBgAb.h. World thread only: one 1 s step per bot, the node states read once per instance per second, and the
// events in `.tb bg events` only when a bot's step changes.
#include "host/bg/TbBgAb.h"

#include <array>
#include <cstdint>
#include <iterator>
#include <map>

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
    std::array<std::uint32_t, kAbNodeBannerCount> stateSinceMs{};   // the first tick the node read as its current state
};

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
    std::int32_t node = -1;
    bool logged = false;
    AbKind kind = AbKind::None;
    AbWhy why = AbWhy::None;
    AbClickState click;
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

// The instance's five node states, decoded from the twenty node world states; one read per instance per second, shared by every
// bot of the match. A node's state clock starts on the first tick it read as that state, so the attacker's hold window measures
// the same capture time the map does.
InstanceNodes const& NodesOf(Battleground const* battleground, Map const* map, std::uint32_t now)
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

        std::array<AbNodeState, kAbNodeBannerCount> const decoded = AbDecodeNodes(values);
        for (std::int32_t node = 0; node < std::int32_t(kAbNodeBannerCount); ++node)
        {
            std::size_t const index = std::size_t(node);
            if (decoded[index] == entry.nodes[index])
                continue;
            entry.nodes[index] = decoded[index];
            entry.stateSinceMs[index] = now;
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
    InstanceNodes const& instance = NodesOf(battleground, player->GetMap(), now);

    AbObjectiveFacts facts;
    facts.side = side;
    facts.inProgress = battleground->GetStatus() == STATUS_IN_PROGRESS;
    facts.bound = !BotMgr::Instance().IsFreeBot(player->GetGUID());
    facts.attacker = !AbDefends(guid);
    facts.position = { player->GetPositionX(), player->GetPositionY(), player->GetPositionZ() };
    facts.start = PointOf(map->start[side == BgSide::Alliance ? 0 : 1]);
    facts.nodes = instance.nodes;
    for (std::int32_t node = 0; node < std::int32_t(kAbNodeBannerCount); ++node)
    {
        std::size_t const index = std::size_t(node);
        facts.nodePoints[index] = PointOf(map->nodes[index]);
        // Our contested node has been contested for the core's whole capture window: holding it no longer helps, walk on.
        facts.holdExpired[index] = AbOursContested(instance.nodes[index], side) &&
            instance.stateSinceMs[index] != 0 && now - instance.stateSinceMs[index] >= kAbAssaultHoldMs;
        // The layer could not walk this bot to the node: the step takes another node for a while instead of standing off this
        // one until its state changes.
        facts.routeBlocked[index] = lane.routeRefusedAtMs[index] != 0 &&
            now - lane.routeRefusedAtMs[index] < kAbObjectiveRouteBlockMs;
    }

    AbPrepareClickFacts(lane.click, instance.nodes, now, facts);

    AbObjective const objective = AbChooseObjective(facts);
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
    AbRecordClickAttempt(lane.click, step.click.node, instance.nodes, attemptedAtNode, stepResult.clickSent, now);
}

bool AbBotActivity(std::uint32_t guid, char const*& role, char const*& objective)
{
    auto const found = Lanes().find(guid);
    if (found == Lanes().end())
        return false;
    role = AbRoleWord(AbDefends(guid) ? AbRole::Defender : AbRole::Attacker);
    objective = AbWhyWord(found->second.why);
    return true;
}

} // namespace bg
} // namespace TortoiseBots
