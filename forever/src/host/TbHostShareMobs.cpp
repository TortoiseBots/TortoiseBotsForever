// #24 host service: see TbHostShareMobs.h. World thread only, memory only, no database read: the rows are built from the online
// players the core already holds, and the loot question is the core's own LootStore answer. Slice OFF: not compiled.
#include "compat/forever-compat-shim.h"
#include "host/TbHostShareMobs.h"


#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <tuple>
#include <typeinfo>
#include <unordered_map>
#include <utility>
#include <vector>

#include "Group.h"
#include "Loot/LootMgr.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "QuestDef.h"
#include "WorldSession.h"

#include "TbBotMgr.h"
#include "compat/TbCompat_Unit.h"
#include "host/TbHostGuildOrders.h"
#include "playerbot/PlayerbotAI.h"
#include "playerbot/TravelMgr.h"
#include "PlayerbotAIStorage.h"

namespace tbhost
{
namespace sharemobs
{
namespace
{
using TortoiseBots::world::BotFacts;
using TortoiseBots::world::MobPoint;
using TortoiseBots::world::MobVerdict;
using TortoiseBots::world::PlayerRow;
using TortoiseBots::world::ShareMobsConfig;
using TortoiseBots::world::WorkClock;
using TortoiseBots::world::YieldLedger;
using TortoiseBots::world::Worker;
using TortoiseBots::world::WorkerRank;

constexpr std::uint32_t TickIntervalMs = 1000;

// One sampled player (real player or bot). The row is the rule's own view; the rest is for the cap's rank and objective lookup,
// so a query never walks a quest log on the world thread. `seenThisPass` prunes players who left during a sweep.
struct RowSlot
{
    PlayerRow row;
    ObjectGuid guid;
    bool realPlayer = false;
    bool indexed = false;        // in Cells() (every sampled player: the quest-spot cap ranks bots against players)
    bool realIndexed = false;    // in RealCells() (real players only: the mob rule and the spot drop never wade through bots)
    bool workCounted = false;    // counted in WorkingByMap() under `workKey`
    std::uint64_t workKey = 0;
    bool seenThisPass = false;
    WorkerRank rank = WorkerRank::PoolBot;
    std::vector<std::uint32_t> objectiveIds;   // QuestObjective::ID of every incomplete objective, sorted
};


std::unordered_map<std::uint64_t, RowSlot>& Rows()
{
    static std::unordered_map<std::uint64_t, RowSlot> rows;
    return rows;
}

// One work clock per real player (the policy's WorkClock: the fight, the grace after it, and where it started).
std::unordered_map<std::uint64_t, WorkClock>& WorkClocks()
{
    static std::unordered_map<std::uint64_t, WorkClock> clocks;
    return clocks;
}

// The spatial index of every sampled player, bots included: only the quest-spot cap reads it (it ranks bots against players).
TortoiseBots::world::PlayerCellIndex& Cells()
{
    static TortoiseBots::world::PlayerCellIndex cells;
    return cells;
}

// The spatial index of real players alone: the mob rule and the spot drop read this one, so a lookup in a bot-dense camp or
// city never walks the bot entries.
TortoiseBots::world::PlayerCellIndex& RealCells()
{
    static TortoiseBots::world::PlayerCellIndex cells;
    return cells;
}

std::uint64_t MapKey(std::uint32_t mapId, std::uint32_t instanceId)
{
    return (std::uint64_t(instanceId) << 32) | mapId;
}

// How many real players are working a camp on each (map, instance): a pick on a map where nobody works answers at once.
std::unordered_map<std::uint64_t, std::uint32_t>& WorkingByMap()
{
    static std::unordered_map<std::uint64_t, std::uint32_t> working;
    return working;
}

// Per-bot anti-thrash clock: the last time the tick made this bot step aside (the policy's YieldLedger stamps it).
YieldLedger& Yields()
{
    static YieldLedger yields;
    return yields;
}

// The guids of the pass being sampled, refreshed at the start of each pass.
std::vector<ObjectGuid>& Snapshot()
{
    static std::vector<ObjectGuid> snapshot;
    return snapshot;
}

// (player raw guid -> loot id -> does this mob's loot hold a quest drop for that player), cleared with the pass. The answer is
// a fact of the loot template and the player's open quests, so one answer lasts for a pass.
std::unordered_map<std::uint64_t, std::unordered_map<std::uint32_t, bool>>& LootMemo()
{
    static std::unordered_map<std::uint64_t, std::unordered_map<std::uint32_t, bool>> memo;
    return memo;
}

std::size_t g_sampleCursor = 0;
std::size_t g_botCursor = 0;
std::uint32_t g_elapsedMs = 0;
std::uint32_t g_yieldProbes = 0;

ShareMobsConfig CurrentConfig()
{
    return TortoiseBots::BotMgr::Instance().GetShareMobsConfig();
}

// A party with a real player in it is the bot's own play: the same rule the open-world PvP role uses
// (host/TbHostWorldPvp.cpp, TB AiFactory.cpp:1195-1254).
bool GroupedWithRealPlayer(Player* bot)
{
    Group* group = bot->GetGroup();
    if (!group)
        return false;
    for (Group::MemberSlot const& slot : group->GetMemberSlots())
    {
        Player* member = ObjectAccessor::FindPlayer(slot.guid);
        if (member && member != bot && member->IsInWorld() && HasNetworkTransportCompat(member->GetSession()))
            return true;
    }
    return false;
}

// The creature entries of the player's incomplete MONSTER objectives and the item ids of his incomplete ITEM objectives. Only
// what a kill or a drop can serve is kept: no gameobject, talk-to or currency objectives, and nothing already complete. The
// policy's AddQuestObjective holds that rule; this loop only maps the core's objective type onto it and hands it the core's
// own completion answer.
void CollectQuestNeeds(Player* player, PlayerRow& row)
{
    row.monsterEntries.clear();
    row.itemIds.clear();
    for (std::uint16_t slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
    {
        std::uint32_t const questId = player->GetQuestSlotQuestId(slot);
        if (!questId)
            continue;
        Quest const* quest = sObjectMgr->GetQuestTemplate(questId);
        if (!quest)
            continue;
        for (QuestObjective const& objective : quest->GetObjectives())
        {
            TortoiseBots::world::QuestNeedKind kind = TortoiseBots::world::QuestNeedKind::None;
            if (objective.Type == QUEST_OBJECTIVE_MONSTER)
                kind = TortoiseBots::world::QuestNeedKind::Monster;
            else if (objective.Type == QUEST_OBJECTIVE_ITEM)
                kind = TortoiseBots::world::QuestNeedKind::Item;
            TortoiseBots::world::AddQuestObjective(row, kind, std::uint32_t(objective.ObjectID), objective.Amount,
                player->IsQuestObjectiveComplete(questId, objective.ID));
        }
    }
    auto tidy = [](std::vector<std::uint32_t>& ids)
    {
        std::sort(ids.begin(), ids.end());
        ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    };
    tidy(row.monsterEntries);
    tidy(row.itemIds);
}

// Every incomplete objective row id of the player's open quests, sorted: the quest-spot cap asks whether this player still
// needs the objective at the point, and a sorted id list answers it without a quest-log walk per bot.
void CollectObjectiveIds(Player* player, std::vector<std::uint32_t>& ids)
{
    ids.clear();
    for (std::uint16_t slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
    {
        std::uint32_t const questId = player->GetQuestSlotQuestId(slot);
        if (!questId)
            continue;
        Quest const* quest = sObjectMgr->GetQuestTemplate(questId);
        if (!quest)
            continue;
        for (QuestObjective const& objective : quest->GetObjectives())
            if (!player->IsQuestObjectiveComplete(questId, objective.ID))
                ids.push_back(objective.ID);
    }
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
}

// Monotonic milliseconds for the book's expiry: never a wall-clock jump and no 49-day wrap (the reason it is not the tick's
// own ms counter).
std::uint64_t NowMs()
{
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
}

// The one gate: the switch on and this bot a pool bot still playing free (not owned, not mastered, no open guild order, not
// in a party with a real player, on an open-world map).
BotFacts Facts(Player* bot, ShareMobsConfig const& config)
{
    BotFacts facts;
    facts.switchOn = config.enabled;
    TortoiseBots::BotMgr& manager = TortoiseBots::BotMgr::Instance();
    ObjectGuid const guid = bot->GetGUID();
    facts.poolBot = manager.IsPoolBot(guid);
    facts.freeBot = manager.IsFreeBot(guid);
    facts.owned = manager.IsOwnedBot(guid);
    PlayerbotAI* ai = PlayerbotAIStorage::Instance().GetAI(bot);
    facts.hasRealPlayerMaster = ai && ai->HasRealPlayerMaster();
    facts.openGuildOrder = tbhost::guild_orders::HasOpenOrder(guid.GetCounter());
    facts.groupHasRealPlayer = GroupedWithRealPlayer(bot);
    Map* map = bot->GetMap();
    facts.mapInstanceable = map && map->Instanceable();
    return facts;
}

bool Applies(Player* bot, ShareMobsConfig const& config)
{
    return bot && TortoiseBots::world::ShareMobsApplies(Facts(bot, config));
}

// One bot's give-up book (host/TbHostShareMobs.h: GiveUpBook), by guid low, dropped at logout (ForgetBot).
std::unordered_map<std::uint64_t, TortoiseBots::world::GiveUpBook>& Books()
{
    static std::unordered_map<std::uint64_t, TortoiseBots::world::GiveUpBook> books;
    return books;
}

// The objective row id (QuestObjective::ID: the key Player::IsQuestObjectiveComplete and the book use) of the destination's
// storage slot. 0 when the quest or the slot is unknown - nothing is booked then, so a bad id can never block anything.
std::uint32_t ObjectiveRowId(std::uint32_t questId, std::uint8_t index)
{
    Quest const* quest = sObjectMgr->GetQuestTemplate(questId);
    if (!quest)
        return 0;
    for (QuestObjective const& objective : quest->GetObjectives())
        if (objective.StorageIndex == int8(index))
            return objective.ID;
    return 0;
}

// Takes the row out of every table it is in, under the position it was added at.
void Unindex(RowSlot& slot, std::uint64_t guidLow)
{
    if (slot.indexed)
        Cells().Remove(slot.row.mapId, slot.row.instanceId, slot.row.x, slot.row.y, guidLow);
    slot.indexed = false;
    if (slot.realIndexed)
        RealCells().Remove(slot.row.mapId, slot.row.instanceId, slot.row.x, slot.row.y, guidLow);
    slot.realIndexed = false;
    if (slot.workCounted)
    {
        auto const found = WorkingByMap().find(slot.workKey);
        if (found != WorkingByMap().end() && --found->second == 0)
            WorkingByMap().erase(found);
    }
    slot.workCounted = false;
}

void DropRow(std::uint64_t guidLow)
{
    auto const found = Rows().find(guidLow);
    if (found != Rows().end())
    {
        Unindex(found->second, guidLow);
        Rows().erase(found);
    }
    WorkClocks().erase(guidLow);
    Yields().Forget(guidLow);
    LootMemo().erase(guidLow);
}

// One player's row, refreshed in place. The old index entry goes before the position changes, so a query never sees the row
// twice or in the wrong cell.
void UpdateRow(Player* player, std::uint64_t now, ShareMobsConfig const& config)
{
    TortoiseBots::BotMgr& manager = TortoiseBots::BotMgr::Instance();
    ObjectGuid const guid = player->GetGUID();
    std::uint64_t const guidLow = guid.GetCounter();
    RowSlot& slot = Rows()[guidLow];
    Unindex(slot, guidLow);

    PlayerRow& row = slot.row;
    slot.guid = guid;
    slot.seenThisPass = true;
    slot.realPlayer = player->GetSession() && HasNetworkTransportCompat(player->GetSession()) &&
        !manager.IsKnownBot(guid);

    row.guid = guidLow;
    row.mapId = player->GetMapId();
    row.instanceId = player->GetInstanceId();
    row.x = player->GetPositionX();
    row.y = player->GetPositionY();
    row.z = player->GetPositionZ();
    row.groupGuid = player->GetGroup() ? player->GetGroup()->GetGUID().GetCounter() : 0;
    row.inCombat = player->IsInCombat();
    if (slot.realPlayer)
    {
        // The policy's clock decides what work is (the grace, and the spot the fight began at); the host only feeds it.
        row.workMs = WorkClocks()[guidLow].Sample(now, row.inCombat, row.mapId, row.instanceId, row.x, row.y, row.z,
            config.nearYd);
        CollectQuestNeeds(player, row);
    }
    else
    {
        row.workMs = 0;
        WorkClocks().erase(guidLow);
    }
    CollectObjectiveIds(player, slot.objectiveIds);

    if (slot.realPlayer)
        slot.rank = WorkerRank::RealPlayer;
    else if (manager.IsOwnedBot(guid))
        slot.rank = WorkerRank::Companion;
    else
    {
        slot.rank = WorkerRank::PoolBot;
        if (PlayerbotAI* whoAi = PlayerbotAIStorage::Instance().GetAI(player))
            if (whoAi->HasRealPlayerMaster())
                slot.rank = WorkerRank::Companion;
    }

    Cells().Add(row.mapId, row.instanceId, row.x, row.y, row.z, guidLow);
    slot.indexed = true;
    if (slot.realPlayer)
    {
        RealCells().Add(row.mapId, row.instanceId, row.x, row.y, row.z, guidLow);
        slot.realIndexed = true;
        if (row.workingCamp())
        {
            slot.workKey = MapKey(row.mapId, row.instanceId);
            ++WorkingByMap()[slot.workKey];
            slot.workCounted = true;
        }
    }
}

// The sampled pass: the guid list is refreshed at its start, then each tick rebuilds at most ShareMobsPlayersPerTick rows.
// Players not reached this tick keep the row they last had (a position stale by at most one pass), and players the pass never
// saw are dropped with its end.
void SamplePlayers(ShareMobsConfig const& config)
{
    std::vector<ObjectGuid>& snapshot = Snapshot();
    if (!g_sampleCursor)
    {
        snapshot.clear();
        for (auto const& entry : ObjectAccessor::GetPlayers())
        {
            Player* player = entry.second;
            if (player && player->IsInWorld())
                snapshot.push_back(player->GetGUID());
        }
        for (auto& slot : Rows())
            slot.second.seenThisPass = false;
    }

    std::uint64_t const now = NowMs();
    TortoiseBots::world::SweepWindow const window = TortoiseBots::world::NextSweep(g_sampleCursor, snapshot.size(),
        TortoiseBots::world::ShareMobsPlayersPerTick);
    for (std::size_t index = window.begin; index < window.begin + window.count; ++index)
    {
        ObjectGuid const guid = snapshot[index];
        Player* player = ObjectAccessor::FindPlayer(guid);
        if (!player || !player->IsInWorld())
        {
            DropRow(guid.GetCounter());
            continue;
        }
        UpdateRow(player, now, config);
    }
    g_sampleCursor = window.next;

    if (!window.passEnds)
        return;
    for (auto it = Rows().begin(); it != Rows().end();)
    {
        if (it->second.seenThisPass)
        {
            ++it;
            continue;
        }
        Unindex(it->second, it->first);
        WorkClocks().erase(it->first);
        Yields().Forget(it->first);
        it = Rows().erase(it);
    }
    // Answers outlive a tick but not a pass: a quest turned in mid-pass is re-read at the next one.
    LootMemo().clear();
}

// Does this mob's loot hold a quest drop for the row's player? Asked only inside the far ring (and only when the player's
// MONSTER list does not already name the entry), answered once per row per loot id per pass.
bool LootNeeded(PlayerRow const& row, ObjectGuid const& playerGuid, std::uint32_t lootId)
{
    if (!lootId)
        return false;
    auto& memo = LootMemo()[row.guid];
    auto const found = memo.find(lootId);
    if (found != memo.end())
        return found->second;
    bool needed = false;
    if (Player* player = ObjectAccessor::FindPlayer(playerGuid))
        needed = LootTemplates_Creature.HaveQuestLootForPlayer(lootId, player);
    memo.emplace(lootId, needed);
    return needed;
}

bool SpotWorkedAt(ShareMobsConfig const& config, std::uint32_t mapId, std::uint32_t instanceId, float x, float y, float z,
    float radiusYd)
{
    // Nobody works a camp on this map: no lookup at all.
    if (!WorkingByMap().count(MapKey(mapId, instanceId)))
        return false;
    std::vector<std::uint32_t> nearby;
    RealCells().Collect(mapId, instanceId, x, y, z, radiusYd, nearby);
    for (std::uint32_t guidLow : nearby)
    {
        auto const found = Rows().find(guidLow);
        if (found == Rows().end() || !found->second.realPlayer)
            continue;
        if (TortoiseBots::world::SpotWorked(config, found->second.row, mapId, instanceId, x, y, z, radiusYd))
            return true;
    }
    return false;
}

// Is there another spawn point of this Grind destination that no working player has? The points are the destination's own
// (TravelDestination::GetPoints), looked at only for a bot about to step aside and only up to the named probe cap; the first
// free one answers yes, and a destination with nothing free keeps its bot where it is.
bool HasFreeSpot(Player* bot, ai::TravelDestination* destination, ShareMobsConfig const& config)
{
    if (!destination)
        return false;
    std::vector<ai::WorldPosition*> const points = destination->GetPoints();
    std::uint32_t examined = 0;
    for (ai::WorldPosition* point : points)
    {
        if (!point)
            continue;
        if (++examined > TortoiseBots::world::ShareMobsAltPointsPerProbe)
            break;
        if (!SpotWorkedAt(config, point->GetMapId(), bot->GetInstanceId(), point->getX(), point->getY(), point->getZ(),
                config.farYd))
            return true;
    }
    return false;
}

// A held Grind target (TRAVEL or WORK) whose point a working player has inside the near ring: the bot leaves the spot, once
// per cooldown and only when another spawn point is free. A target further off is left alone - the pick rule keeps fresh
// picks out of the far ring, and an already working bot does not walk away from a wide camp because a player crossed its edge.
void ExpireHeldTarget(Player* bot, ai::TravelTarget* target, ShareMobsConfig const& config)
{
    if (!target || !target->IsActive())
        return;
    ai::TravelStatus const status = target->GetStatus();
    if (status != ai::TravelStatus::TRAVEL_STATUS_TRAVEL && status != ai::TravelStatus::TRAVEL_STATUS_WORK)
        return;
    ai::TravelDestination* destination = target->GetDestination();
    ai::WorldPosition* point = target->getPosition();
    if (!destination || !point || destination->GetPurpose() != ai::TravelDestinationPurpose::Grind)
        return;
    if (!SpotWorkedAt(config, point->GetMapId(), bot->GetInstanceId(), point->GetX(), point->GetY(), point->GetZ(),
            config.nearYd))
        return;

    std::uint64_t const guidLow = bot->GetGUID().GetCounter();
    std::uint64_t const now = NowMs();
    TortoiseBots::world::SpotYieldFacts facts;
    facts.worked = true;
    facts.alternative = true;   // the cooldown is the first question; the probe answers the real one below
    if (!Yields().WouldLeave(config, guidLow, facts, now))
        return;
    // The alternative costs a walk over the destination's points: a few probes a tick, the rest waits for the next tick.
    if (g_yieldProbes >= TortoiseBots::world::ShareMobsYieldProbesPerTick)
        return;
    ++g_yieldProbes;
    facts.alternative = HasFreeSpot(bot, destination, config);
    // The ledger asks the same question again and stamps the answer: the cooldown starts here, in the policy.
    if (!Yields().Leave(config, guidLow, facts, now))
        return;

    target->SetStatus(ai::TravelStatus::TRAVEL_STATUS_EXPIRED);
}

// A pool bot WORKING a quest objective site where more workers than QuestSpotCap still need that objective gives it up: the
// target expires and the (quest, objective) is booked for GiveUpSeconds, so IsActive answers false and the bot picks another.
// The workers come from the spatial index around the point - never a walk over the online players. The order is the spec's -
// real players, then companions (a bot with a real master, or an owner's alt), then pool bots, each by guid - so no shared
// counter decides who stays.
void CheckQuestSpotCap(Player* bot, ai::TravelTarget* target, ShareMobsConfig const& config)
{
    if (!target || !target->IsActive() || target->GetStatus() != ai::TravelStatus::TRAVEL_STATUS_WORK)
        return;
    ai::TravelDestination* destination = target->GetDestination();
    ai::WorldPosition* point = target->getPosition();
    if (!destination || !point || typeid(*destination) != typeid(ai::QuestObjectiveTravelDestination))
        return;
    auto* objectiveDestination = static_cast<ai::QuestObjectiveTravelDestination*>(destination);
    std::uint32_t const questId = objectiveDestination->GetQuestId();
    std::uint32_t const objectiveId = ObjectiveRowId(questId, objectiveDestination->GetObjective());
    if (!objectiveId)
        return;

    std::vector<std::uint32_t> nearby;
    Cells().Collect(point->GetMapId(), bot->GetInstanceId(), point->GetX(), point->GetY(), point->GetZ(), config.farYd,
        nearby);
    std::vector<Worker> workers;
    workers.reserve(nearby.size());
    for (std::uint32_t guidLow : nearby)
    {
        auto const found = Rows().find(guidLow);
        if (found == Rows().end())
            continue;
        if (!std::binary_search(found->second.objectiveIds.begin(), found->second.objectiveIds.end(), objectiveId))
            continue;
        workers.push_back(Worker{ found->second.rank, guidLow });
    }

    if (!TortoiseBots::world::PastQuestSpotCap(workers, config.questSpotCap, bot->GetGUID().GetCounter()))
        return;
    target->SetStatus(ai::TravelStatus::TRAVEL_STATUS_EXPIRED);
    Books()[bot->GetGUID().GetCounter()].GiveUp(questId, objectiveId, NowMs(), config.giveUpSeconds);
}

// Once a second, for the pool bots of this tick's slice: leave the Grind spot a working player has, and give up the quest
// objective site it came to past the cap. The slice is ShareMobsBotsPerTick bots; the rest come next tick.
void TickHeldTargets(ShareMobsConfig const& config)
{
    TortoiseBots::BotMgr& manager = TortoiseBots::BotMgr::Instance();
    std::vector<ObjectGuid> const guids = manager.BotGuids();
    TortoiseBots::world::SweepWindow const window = TortoiseBots::world::NextSweep(g_botCursor, guids.size(),
        TortoiseBots::world::ShareMobsBotsPerTick);
    g_botCursor = window.next;
    g_yieldProbes = 0;

    for (std::size_t index = window.begin; index < window.begin + window.count; ++index)
    {
        ObjectGuid const guid = guids[index];
        if (!manager.IsPoolBot(guid) || !manager.IsFreeBot(guid))
            continue;
        Player* bot = manager.FindBot(guid);
        if (!bot || !bot->IsInWorld() || bot->IsBeingTeleported())
            continue;
        if (!Applies(bot, config))
            continue;
        PlayerbotAI* pai = PlayerbotAIStorage::Instance().GetAI(bot);
        if (!pai || !pai->GetAiObjectContext())
            continue;
        ai::Value<ai::TravelTarget*>* value = pai->GetAiObjectContext()->GetValue<ai::TravelTarget*>("travel target");
        if (!value)
            continue;
        ai::TravelTarget* target = value->Get();
        ExpireHeldTarget(bot, target, config);
        CheckQuestSpotCap(bot, target, config);
    }
}

void ClearTables()
{
    Rows().clear();
    WorkClocks().clear();
    Yields().Clear();
    Cells().Clear();
    RealCells().Clear();
    WorkingByMap().clear();
    LootMemo().clear();
    Snapshot().clear();
    g_sampleCursor = 0;
    g_botCursor = 0;
    g_yieldProbes = 0;
}
} // namespace

void Tick(std::uint32_t diff)
{
    ShareMobsConfig const config = CurrentConfig();
    if (!config.enabled)
    {
        if (!Rows().empty() || Cells().Size() || RealCells().Size())
            ClearTables();
        g_elapsedMs = 0;
        return;
    }

    g_elapsedMs += diff;
    if (g_elapsedMs < TickIntervalMs)
        return;
    g_elapsedMs = 0;
    SamplePlayers(config);
    TickHeldTargets(config);
}

void DropSpots(Player* bot, ShareMobsTravelPoints& points)
{
    ShareMobsConfig const config = CurrentConfig();
    if (!config.enabled || !Applies(bot, config))
        return;

    std::uint32_t const instanceId = bot->GetInstanceId();
    // Nobody works a camp where this bot is: the list is left as it is, at the cost of one lookup.
    if (!WorkingByMap().count(MapKey(bot->GetMapId(), instanceId)))
        return;
    // At most ShareMobsDropPointsPerPick Grind points are asked per pick; the rest of the list stays (the tick expires a held
    // target a working player has, so a point past the bound costs one early arrival, never a stall).
    std::uint32_t asked = 0;
    for (auto it = points.begin(); it != points.end();)
    {
        std::vector<ShareMobsTravelPoint>& list = it->second;
        list.erase(std::remove_if(list.begin(), list.end(), [&](ShareMobsTravelPoint const& point)
        {
            ai::TravelDestination* destination = std::get<0>(point);
            ai::WorldPosition* position = std::get<1>(point);
            if (!destination || !position || destination->GetPurpose() != ai::TravelDestinationPurpose::Grind)
                return false;
            if (asked >= TortoiseBots::world::ShareMobsDropPointsPerPick)
                return false;
            ++asked;
            return SpotWorkedAt(config, position->GetMapId(), instanceId, position->GetX(), position->GetY(),
                position->GetZ(), config.farYd);
        }), list.end());
        // The range goes with its last point, as in TravelMgr::DropCrowdedGrindPoints: an empty range would make the pick's
        // "skip to a longer range" roll abandon it.
        it = list.empty() ? points.erase(it) : std::next(it);
    }
}

bool GivenUp(Player* bot, std::uint32_t questId, std::uint8_t objectiveIndex)
{
    if (!bot)
        return false;
    ShareMobsConfig const config = CurrentConfig();
    if (!config.enabled)
        return false;
    auto const found = Books().find(bot->GetGUID().GetCounter());
    if (found == Books().end())
        return false;
    std::uint32_t const objectiveId = ObjectiveRowId(questId, objectiveIndex);
    if (!objectiveId || !found->second.IsGivenUp(questId, objectiveId, NowMs()))
        return false;
    // The book outlives a master binding mid-session: a bot that became somebody's, joined a party with a real player or left
    // the open world is no longer a pool bot of the share, so its given-up objective is active again at once.
    return Applies(bot, config);
}

void ForgetBot(std::uint64_t guidLow)
{
    Books().erase(guidLow);
    Yields().Forget(guidLow);
}

MobVerdict Judge(Player* bot, Unit* unit)
{
    if (!bot || !unit)
        return MobVerdict::None;

    ShareMobsConfig const config = CurrentConfig();
    if (!config.enabled)
        return MobVerdict::None;

    // The two flags are the cheapest way to leave: only a pool bot still playing free is asked at all, and every other fact
    // (owner, master, guild order, party, map) is read only for those.
    TortoiseBots::BotMgr& manager = TortoiseBots::BotMgr::Instance();
    ObjectGuid const guid = bot->GetGUID();
    if (!manager.IsPoolBot(guid) || !manager.IsFreeBot(guid))
        return MobVerdict::None;

    Creature* creature = unit->ToCreature();
    if (!creature)
        return MobVerdict::None;

    MobPoint mob;
    mob.mapId = unit->GetMapId();
    mob.instanceId = unit->GetInstanceId();
    mob.x = unit->GetPositionX();
    mob.y = unit->GetPositionY();
    mob.z = unit->GetPositionZ();
    mob.entry = creature->GetEntry();

    std::uint64_t const botGroupGuid = bot->GetGroup() ? bot->GetGroup()->GetGUID().GetCounter() : 0;
    std::uint32_t const lootId = creature->GetLootId();

    // Only the real players near this mob come back from the index: the query cost is bounded by what stands around it, not
    // by how many are online.
    std::vector<std::uint32_t> nearby;
    RealCells().Collect(mob.mapId, mob.instanceId, mob.x, mob.y, mob.z, config.farYd, nearby);
    // Every other fact (owner, master, guild order, party, map) is a group walk and a guild-order lookup: it is read once per
    // bot per pass, and only when a real player is actually in range of this mob.
    bool haveFacts = false;
    BotFacts facts;
    for (std::uint32_t playerGuidLow : nearby)
    {
        auto const found = Rows().find(playerGuidLow);
        if (found == Rows().end() || !found->second.realPlayer)
            continue;
        PlayerRow const& row = found->second.row;
        float const distance = TortoiseBots::world::ShareMobsDistanceYd(row, mob);
        if (distance > config.farYd)
            continue;
        if (!haveFacts)
        {
            facts = Facts(bot, config);
            haveFacts = true;
            if (!TortoiseBots::world::ShareMobsApplies(facts))
                return MobVerdict::None;
        }
        // The mob this player has tagged is his even before the work clock says so. The core's own tapped answer names the
        // player, so no guid is guessed.
        Player* who = distance <= config.nearYd ? ObjectAccessor::FindPlayer(found->second.guid) : nullptr;
        MobPoint rowMob = mob;
        if (who && CreatureIsTappedByCompat(creature, who))
            rowMob.taggedBy = row.guid;
        bool const lootNeeded = distance > config.nearYd && !row.needsMonster(mob.entry) &&
            LootNeeded(row, found->second.guid, lootId);
        MobVerdict const verdict = TortoiseBots::world::JudgeMob(config, row, botGroupGuid, rowMob, lootNeeded);
        if (verdict != MobVerdict::None)
            return verdict;
    }
    return MobVerdict::None;
}

} // namespace sharemobs
} // namespace tbhost
