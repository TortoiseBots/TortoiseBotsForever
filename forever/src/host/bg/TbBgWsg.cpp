// BG3, see host/bg/TbBgWsg.h. World thread only: one 1 s step per bot, the flag states and carrier positions read once per
// instance per second, and the events in `.tb bg events` only when a bot's step changes.
#include "host/bg/TbBgWsg.h"

#include <array>
#include <cstdint>
#include <iterator>
#include <map>
#include <vector>

#include "host/TbBackpackSlots.h"
#include "host/bg/TbBgMapData.h"
#include "host/bg/TbBgObjective.h"
#include "host/bg/TbBgQueue.h"
#include "TbBotMgr.h"

#include "ai/playerbot/policy/bg/BgIds.h"
#include "ai/playerbot/policy/bg/BgLimits.h"
#include "ai/playerbot/policy/bg/WsgObjectivePolicy.h"
#include "ai/playerbot/policy/combat/NamedCombatItemPolicy.h"

#include "Bag.h"
#include "Battleground.h"
#include "GameObject.h"
#include "Item.h"
#include "Log.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "SpellDefines.h"
#include "SpellHistory.h"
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

// The match's two flags and the two carriers, read once per instance per second and shared by every bot of the match. The array
// is indexed by the side that owns the flag: [0] Alliance, [1] Horde. A side's carrier point is where one of that side's players
// carries the OTHER side's flag.
struct InstanceFlags
{
    std::uint32_t atMs = 0;
    std::array<WsgFlagState, 2> flagState{};
    std::array<bool, 2> carrierKnown{};
    std::array<WsgPoint, 2> carrierPoint{};
    std::array<bool, 2> droppedKnown{};
    std::array<WsgPoint, 2> droppedPoint{};
    std::array<bool, 2> droppedSearched{};   // the fallback grid search ran for the current drop
};

struct Lane
{
    std::uint32_t instanceId = 0;
    std::uint32_t lastTickMs = 0;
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

// The flags, the carriers and the dropped flags of one instance. A drop is normally located from where its carrier stood on the
// second it dropped; only a drop whose carrier was never seen falls back to one wide grid search for the flag object. A normal
// round therefore never runs a wide search.
InstanceFlags const& FlagsOf(Player* sample, Battleground const* battleground, Map const* map, std::uint32_t now)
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
            entry.carrierPoint[index] = { carrier->GetPositionX(), carrier->GetPositionY(), carrier->GetPositionZ() };
        }

        std::vector<GameObject*> found;
        for (std::size_t index = 0; index < 2; ++index)
        {
            if (entry.flagState[index] != WsgFlagState::Dropped)
            {
                entry.droppedKnown[index] = false;
                entry.droppedSearched[index] = false;
                continue;
            }
            // A new drop starts a fresh lookup: one wide search at most, and the carrier's last position is the better answer.
            // The carrier of this flag plays for the OTHER side, so the carrier arrays are indexed by that side.
            if (previousState[index] != WsgFlagState::Dropped)
            {
                entry.droppedKnown[index] = false;
                entry.droppedSearched[index] = false;
            }
            std::size_t const carrierIndex =
                SideIndex(BgOtherSide(index == 0 ? BgSide::Alliance : BgSide::Horde));
            if (!entry.droppedKnown[index] && previousState[index] == WsgFlagState::Carried &&
                previousCarrierKnown[carrierIndex])
            {
                entry.droppedKnown[index] = true;
                entry.droppedPoint[index] = previousCarrierPoint[carrierIndex];
            }
            if (entry.droppedKnown[index] || entry.droppedSearched[index])
                continue;

            entry.droppedSearched[index] = true;
            std::uint32_t const dropped =
                index == 0 ? kWsgSilverwingFlagDropped : kWsgWarsongFlagDropped;
            found.clear();
            sample->GetGameObjectListWithEntryInGrid(found, dropped, kWsgDroppedSearchYd);
            for (GameObject* flag : found)
            {
                if (!flag)
                    continue;
                entry.droppedKnown[index] = true;
                entry.droppedPoint[index] = { flag->GetPositionX(), flag->GetPositionY(), flag->GetPositionZ() };
                break;
            }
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

// The role split counts the module's free bots of the bot's own side in this instance, ranked by guid counter: a bound bot gets
// no objective from the policy, so it must not take a carrier or defender slot from a bot that does. A bot that is not in the
// match's own player list still plays as its side's only bot.
void TeamRoster(Player* player, Battleground const* battleground, std::uint32_t& teamBots, std::uint32_t& rank)
{
    teamBots = 0;
    rank = 0;
    std::uint64_t const qid = player->GetGUID().GetCounter();
    for (auto const& [guid, data] : battleground->GetPlayers())
    {
        if (data.Team != player->GetBGTeam() || !BotMgr::Instance().IsFreeBot(guid))
            continue;
        ++teamBots;
        if (guid.GetCounter() < qid)
            ++rank;
    }
    if (teamBots == 0)
        teamBots = 1;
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

bool IsRocketBoots(Item* item)
{
    return item && item->GetEntry() == ai::nameditem::kGoblinRocketBootsItemId;
}

// Goblin Rocket Boots, worn or in the bags: TortoiseBots' "player has flag" row needs the pair the carrier owns.
Item* RocketBootsOf(Player* player)
{
    if (Item* worn = player->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_FEET))
        if (IsRocketBoots(worn))
            return worn;
    for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < BackpackSlotEnd(player); ++slot)
        if (Item* item = player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot); IsRocketBoots(item))
            return item;
    for (uint8 bagPos = INVENTORY_SLOT_BAG_START; bagPos < INVENTORY_SLOT_BAG_END; ++bagPos)
    {
        Bag* bag = player->GetBagByPos(bagPos);
        if (!bag)
            continue;
        for (uint32 slot = 0; slot < bag->GetBagSize(); ++slot)
            if (Item* item = bag->GetItemByPos(slot); IsRocketBoots(item))
                return item;
    }
    return nullptr;
}

// A carrier that owns the boots sprints home on them, as TortoiseBots' UseRocketBootsAction does on the flag trigger: no
// speed buff up and the item off cooldown, or the 5 min cooldown would only be spent twice.
void TryRocketBoots(Player* player)
{
    if (!ai::nameditem::RocketBootsUseful(player->HasAura(ai::nameditem::kGoblinRocketBootsSpellId)))
        return;
    if (player->GetSpellHistory()->HasCooldown(ai::nameditem::kGoblinRocketBootsSpellId))
        return;
    Item* boots = RocketBootsOf(player);
    if (!boots)
        return;
    SpellCastTargets targets;
    targets.SetUnitTarget(player);
    player->CastItemUseSpell(boots, ai::nameditem::kGoblinRocketBootsSpellId, targets, ObjectGuid::Empty, { 0, 0, 0 });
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

    std::uint32_t teamBots = 0;
    std::uint32_t rank = 0;
    TeamRoster(player, battleground, teamBots, rank);

    InstanceFlags const& flags = FlagsOf(player, battleground, player->GetMap(), now);

    WsgObjectiveFacts facts;
    facts.inProgress = battleground->GetStatus() == STATUS_IN_PROGRESS;
    facts.bound = !BotMgr::Instance().IsFreeBot(player->GetGUID());
    facts.role = WsgRoleOf(teamBots, rank);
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
    facts.ownDroppedKnown = flags.droppedKnown[own];
    facts.ownDroppedPoint = flags.droppedPoint[own];
    facts.enemyDroppedKnown = flags.droppedKnown[enemy];
    facts.enemyDroppedPoint = flags.droppedPoint[enemy];

    WsgObjective const objective = WsgChooseObjective(facts);
    LogStep(lane, player, facts.role, objective.why);
    // The carrier's own pair of boots is a run-home tool, not a bot order: a bound bot keeps its human's calls.
    if (facts.carriesEnemyFlag && !facts.bound)
        TryRocketBoots(player);
    if (objective.action == WsgAction::None)
    {
        // A bot that just got a master stops walking its old objective; the human's orders take over.
        if (facts.bound)
            ClearBgObjective(player);
        return;
    }

    BgObjectiveStep step;
    step.point = { objective.point.x, objective.point.y, objective.point.z };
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

bool WsgBotActivity(std::uint32_t guid, char const*& role, char const*& objective)
{
    auto const found = Lanes().find(guid);
    if (found == Lanes().end())
        return false;
    role = WsgRoleWord(found->second.role);
    objective = WsgWhyWord(found->second.why);
    return true;
}

} // namespace bg
} // namespace TortoiseBots
