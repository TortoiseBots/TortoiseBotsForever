// BG3, see host/bg/TbBgWsg.h. World thread only: one 1 s step per bot, the flag states and carrier positions read once per
// instance per second, and the events in `.tb bg events` only when a bot's step changes.
#include "host/bg/TbBgWsg.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <iterator>
#include <map>
#include <vector>

#include "host/bg/TbBgMapData.h"
#include "host/bg/TbBgDroppedFlag.h"
#include "host/bg/TbBgObjective.h"
#include "host/bg/TbBgQueue.h"
#include "TbBotMgr.h"

#include "ai/playerbot/policy/bg/BgIds.h"
#include "ai/playerbot/policy/bg/BgLimits.h"
#include "ai/playerbot/policy/bg/WsgObjectivePolicy.h"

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

std::size_t SideIndex(BgSide side)
{
    return side == BgSide::Alliance ? 0 : 1;
}

// The module's free bots present in this instance on `side`, dead or alive, by guid counter: the role split is over a bot's
// stay, so a death must not move a role. A bound bot gets no objective from the policy, so it takes no carrier or defender
// slot; a bot that is not in the match's own player list still plays as its side's only bot.
void WsgRoster(Player* player, Battleground const* battleground, BgSide side, std::vector<std::uint64_t>& roster)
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
    std::sort(roster.begin(), roster.end());
}

// The match's two flags and the two carriers, read once per instance per second and shared by every bot of the match. The array
// is indexed by the side that owns the flag: [0] Alliance, [1] Horde. A side's carrier point is where one of that side's players
// carries the OTHER side's flag.
struct InstanceFlags
{
    std::uint32_t atMs = 0;
    std::array<WsgFlagState, 2> flagState{};
    std::array<bool, 2> carrierKnown{};
    std::array<std::uint64_t, 2> carrierGuid{};   // the bot carrying it, kept off a surplus-role move
    std::array<WsgPoint, 2> carrierPoint{};
    std::array<DroppedFlagTrack, 2> dropped;
    // Each side's roles, kept for the bots' whole stay: a death does not move a role, a leaver's role is refilled.
    std::array<std::vector<WsgRoleSlot>, 2> roles;
};

struct Lane
{
    std::uint32_t instanceId = 0;
    std::uint32_t lastTickMs = 0;
    bool bound = false;
    WsgRole role = WsgRole::Midfielder;
    WsgWhy why = WsgWhy::None;
};

std::map<std::uint32_t, InstanceFlags>& InstanceCache()
{
    static std::map<std::uint32_t, InstanceFlags> cache;
    return cache;
}

std::map<std::uint32_t, Lane>& Lanes()
{
    static std::map<std::uint32_t, Lane> lanes;
    return lanes;
}

// The flag world states must be scoped to map 489 before an instance-local reading means anything.
bool WsgWorldStatesScoped()
{
    static bool checked = false;
    static bool scoped = false;
    if (!checked)
    {
        checked = true;
        std::int32_t const badId = WsgFirstUnscopedWorldState([](std::int32_t id)
        {
            WorldStateTemplate const* templ = WorldStateMgr::GetWorldStateTemplate(id);
            return templ && !templ->MapIds.empty() && templ->MapIds.contains(kWsgMapId);
        });
        scoped = badId == 0;
        if (!scoped)
            TC_LOG_ERROR("tortoisebots",
                "TortoiseBots bg: WSG objective play disabled: world_state {} is missing or not scoped to map {}",
                badId, kWsgMapId);
    }
    return scoped;
}

// The flags, the carriers and the dropped flags of one instance. The flag state only says a flag is on the ground: the live
// dropped object is confirmed every second and its own position answers, so a knockback or a fall cannot leave bots walking to
// where the carrier last stood. The carrier point is a one-update hint for a drop the map has not spawned yet.
InstanceFlags const& FlagsOf(Player* sample, Battleground const* battleground, Map* map, std::uint32_t now)
{
    InstanceFlags& entry = InstanceCache()[battleground->GetInstanceID()];
    if (entry.atMs != now)
    {
        std::array<WsgFlagState, 2> const previousState = entry.flagState;
        std::array<bool, 2> const previousCarrierKnown = entry.carrierKnown;
        std::array<WsgPoint, 2> const previousCarrierPoint = entry.carrierPoint;

        entry.atMs = now;
        entry.flagState[0] = WsgDecodeFlagState(WorldStateMgr::GetValue(kWsgFlagTakenAlliance, map));
        entry.flagState[1] = WsgDecodeFlagState(WorldStateMgr::GetValue(kWsgFlagTakenHorde, map));
        entry.carrierKnown = {};
        entry.carrierGuid = {};

        for (auto const& [guid, data] : battleground->GetPlayers())
        {
            if (data.Team != ALLIANCE && data.Team != HORDE)
                continue;
            BgSide const side = data.Team == ALLIANCE ? BgSide::Alliance : BgSide::Horde;
            std::size_t const index = SideIndex(side);
            if (entry.carrierKnown[index])
                continue;
            Player* carrier = ObjectAccessor::GetPlayer(*sample, guid);
            if (!carrier || !carrier->HasAura(WsgCarrierAuraOf(side)))
                continue;
            entry.carrierKnown[index] = true;
            entry.carrierGuid[index] = guid.GetCounter();
            entry.carrierPoint[index] = { carrier->GetPositionX(), carrier->GetPositionY(), carrier->GetPositionZ() };
        }

        for (std::size_t index = 0; index < 2; ++index)
        {
            DroppedFlagTrack& track = entry.dropped[index];
            if (entry.flagState[index] != WsgFlagState::Dropped)
            {
                track.Clear();
                continue;
            }
            // The carrier of this flag plays for the OTHER side, so the carrier arrays are indexed by that side.
            std::size_t const carrierIndex =
                SideIndex(BgOtherSide(index == 0 ? BgSide::Alliance : BgSide::Horde));
            bool const dropJustSeen = previousState[index] == WsgFlagState::Carried &&
                previousCarrierKnown[carrierIndex];
            BgPoint const carrierPoint = { previousCarrierPoint[carrierIndex].x,
                previousCarrierPoint[carrierIndex].y, previousCarrierPoint[carrierIndex].z };
            std::uint32_t const dropped =
                index == 0 ? kWsgSilverwingFlagDropped : kWsgWarsongFlagDropped;
            RefreshDroppedFlag(sample, map, dropped, track, dropJustSeen, carrierPoint);
        }

        // Roles are sticky per stay: the last answer is the input, so only an entering or a leaving bot changes them.
        std::vector<std::uint64_t> roster;
        for (std::size_t index = 0; index < 2; ++index)
        {
            WsgRoster(sample, battleground, index == 0 ? BgSide::Alliance : BgSide::Horde, roster);
            entry.roles[index] = WsgStickyRoles(roster, entry.roles[index], entry.carrierGuid[index]);
        }
    }
    return entry;
}

WsgPoint PointOf(BgPoint const& point)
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

// `.tb bg events` once per change of step: a bot that keeps its step is silent.
void LogStep(Lane& lane, Player* player, WsgRole role, WsgWhy why)
{
    lane.role = role;
    if (lane.why == why)
        return;
    lane.why = why;
    if (why != WsgWhy::None)
        LogObjectiveEvent(player, "bg ws", WsgWhyWord(why), -1);
}

} // namespace

void TickWsgTactics(Player* player, std::uint32_t now)
{
    if (!player || player->GetMapId() != kWsgMapId)
        return;

    BgMapInfo const* map = BgMapByMapId(kWsgMapId);
    if (!map || !map->offWhy.empty())
        return;                       // BG1 turned the map off at boot
    if (!WsgWorldStatesScoped())
    {
        ClearBgObjective(player);
        Lanes().erase(player->GetGUID().GetCounter());
        return;
    }

    Battleground* battleground = player->GetBattleground();
    if (!battleground || battleground->GetMapId() != kWsgMapId)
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
    std::size_t const own = SideIndex(side);
    std::size_t const enemy = SideIndex(BgOtherSide(side));

    InstanceFlags const& flags = FlagsOf(player, battleground, player->GetMap(), now);

    WsgObjectiveFacts facts;
    facts.inProgress = battleground->GetStatus() == STATUS_IN_PROGRESS;
    facts.bound = !BotMgr::Instance().IsFreeBot(player->GetGUID());
    facts.role = WsgRoleInRoster(flags.roles[own], guid);
    facts.ownFlag = flags.flagState[own];
    facts.enemyFlag = flags.flagState[enemy];
    facts.carriesEnemyFlag = player->HasAura(WsgOwnCarrierAura(side));
    facts.position = { player->GetPositionX(), player->GetPositionY(), player->GetPositionZ() };
    facts.start = PointOf(map->start[side == BgSide::Alliance ? 0 : 1]);
    facts.ownFlagStand = PointOf(map->flags[side == BgSide::Alliance ? 0 : 1]);
    facts.enemyFlagStand = PointOf(map->flags[side == BgSide::Alliance ? 1 : 0]);
    facts.teamCarrierKnown = flags.carrierKnown[own];
    facts.teamCarrierPoint = flags.carrierPoint[own];
    facts.enemyCarrierKnown = flags.carrierKnown[enemy];
    facts.enemyCarrierPoint = flags.carrierPoint[enemy];
    facts.ownDroppedKnown = flags.dropped[own].known;
    facts.ownDroppedPoint = { flags.dropped[own].x, flags.dropped[own].y, flags.dropped[own].z };
    facts.enemyDroppedKnown = flags.dropped[enemy].known;
    facts.enemyDroppedPoint = { flags.dropped[enemy].x, flags.dropped[enemy].y, flags.dropped[enemy].z };

    WsgObjective const objective = WsgChooseObjective(facts);
    lane.bound = facts.bound;
    LogStep(lane, player, facts.role, objective.why);
    if (objective.action == WsgAction::None)
    {
        // A bot that just got a master stops walking its old objective; the human's orders take over.
        if (facts.bound)
            ClearBgObjective(player);
        return;
    }

    BgObjectiveStep step;
    step.point = { objective.point.x, objective.point.y, objective.point.z };
    // The carrier's route home outranks the fight: stopping to fight would otherwise leave the flag in the enemy flag room. A
    // defender's chase does not: the engine's own chase follows the moving carrier, while this walk would run to where it last
    // stood and hold the chase off until it re-paths.
    step.movesInCombat = objective.why == WsgWhy::CarryHome;
    switch (objective.click)
    {
        case WsgClick::EnemyFlag:
            step.click.kind = BgClickKind::Entry;
            step.click.entry = side == BgSide::Alliance ? kWsgWarsongFlag : kWsgSilverwingFlag;
            step.click.searchYd = kBgClickSearchYd;
            break;
        case WsgClick::OwnDroppedFlag:
            step.click.kind = BgClickKind::Entry;
            step.click.entry = side == BgSide::Alliance ? kWsgSilverwingFlagDropped : kWsgWarsongFlagDropped;
            step.click.searchYd = kWsgDroppedPickupYd;
            break;
        case WsgClick::EnemyDroppedFlag:
            step.click.kind = BgClickKind::Entry;
            step.click.entry = side == BgSide::Alliance ? kWsgWarsongFlagDropped : kWsgSilverwingFlagDropped;
            step.click.searchYd = kWsgDroppedPickupYd;
            break;
        default:
            break;
    }
    ApplyBgObjective(player, step);
}

bool WsgBotActivity(std::uint32_t guid, char const*& role, char const*& objective, char const*& why, std::int32_t& node)
{
    auto const found = Lanes().find(guid);
    if (found == Lanes().end())
        return false;
    // A bot a human commands follows its orders, not the round: the line says so instead of a dash.
    role = found->second.bound ? "human" : WsgRoleWord(found->second.role);
    objective = found->second.bound ? "orders" : WsgWhyWord(found->second.why);
    why = WsgWhyWord(found->second.why);
    node = -1;
    return true;
}

} // namespace bg
} // namespace TortoiseBots
