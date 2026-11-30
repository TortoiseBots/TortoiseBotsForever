#include "host/TbHostGuildOrderFarm.h"

#include "host/TbHostGuildOrders.h"
#include "host/TbSqlNames.h"
#include "host/TbTravelHelpers.h"

#include "playerbot/GuildOrderSources.h"
#include "playerbot/PlayerbotAI.h"
#include "PlayerbotAIStorage.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "playerbot/TravelMgr.h"
#include "playerbot/policy/profession/ProfessionPickPolicy.h"
#include "runtime/GuildOrderContract.h"
#include "runtime/GuildOrderGiveUpPolicy.h"
#include "runtime/GuildOrderSourcesPolicy.h"
#include "runtime/GuildOrderStore.h"

#include "DB2Stores.h"
#include "DatabaseEnv.h"
#include "GameTime.h"
#include "Log.h"
#include "Maps/TerrainMgr.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "SharedDefines.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

using namespace TortoiseBots::GuildOrders;

namespace
{

// A node spawn point the trip may walk to. Only the open continents are
// indexed, so a zone is always on the bot's own map before the trip starts.
struct FarmPoint
{
    uint32_t mapId = 0;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

// One herb or ore node template: the item each loot row can yield and what
// the node's lock asks from the gatherer.
struct NodeEntry
{
    uint32_t entry = 0; // gameobject template entry
    uint32_t skillId = 0;
    uint32_t reqSkill = 0;
    std::vector<std::pair<uint32_t, float>> items; // itemId, best chance percent
};

struct FarmSourceIndex
{
    bool built = false;
    std::unordered_map<uint32_t, std::vector<ai::GuildOrderEntrySource>> byItem;
    std::unordered_map<int32_t, std::vector<ai::GuildOrderZoneSlice>> zonesByEntry;
    std::unordered_map<int32_t, std::unordered_map<uint32_t, std::vector<FarmPoint>>> pointsByEntryZone;
};

std::mutex& IndexMutex()
{
    static std::mutex mutex;
    return mutex;
}

FarmSourceIndex& Index()
{
    static FarmSourceIndex index;
    return index;
}

// ---------------------------------------------------------------------------------------------------------------------
// The node loot tables. One guarded read of the two tables, then the item
// chances of a node's loot id with one level of reference resolution. The
// world resolves a single indirection, and a nested reference is not promised
// by a farm plan either.
// ---------------------------------------------------------------------------------------------------------------------

struct LootRow
{
    uint32_t itemId = 0;
    float chance = 0.0f;
    uint8_t group = 0;
    bool reference = false;
};

using LootRows = std::unordered_map<uint32_t, std::vector<LootRow>>;

void LoadLootRows(char const* tableName, LootRows& out)
{
    std::string const sql = std::string("SELECT `Entry`, `ItemType`, `Item`, `Chance`, `QuestRequired`, `GroupId` FROM `") +
        tableName + "`";
    bool schemaMissing = false;
    QueryResult result = TbSqlNames::Query(sql.c_str(), &schemaMissing);
    if (schemaMissing || !result)
        return;

    do
    {
        Field* fields = result->Fetch();
        LootRow row;
        uint32_t const lootId = fields[0].GetUInt32();
        int32_t const itemType = fields[1].GetInt32();
        uint32_t const itemId = fields[2].GetUInt32();
        row.chance = fields[3].GetFloat();
        bool const questOnly = fields[4].GetBool();
        row.group = fields[5].GetUInt8();
        if (!lootId || !itemId || questOnly || (itemType != 0 && itemType != 1))
            continue;
        row.itemId = itemId;
        row.reference = itemType == 1;
        out[lootId].push_back(row);
    } while (result->NextRow());
}

struct LootChances
{
    std::unordered_map<uint32_t, float> best;
};

// Every item of one loot id with its chance percent. `multiplier` is the gate
// of the reference row that led here (1.0 at the top). Rows in a group share
// the group's budget; an explicit chance is its own, a zero chance is the
// even split of the group.
void CollectChances(LootRows const& rows, LootRows const& references, uint32_t lootId, float multiplier,
    int depth, LootChances& out)
{
    if (!lootId || depth <= 0 || multiplier <= 0.0f)
        return;
    auto const found = rows.find(lootId);
    if (found == rows.end())
        return;

    std::unordered_map<uint8_t, uint32_t> groupSizes;
    for (LootRow const& row : found->second)
        if (row.group)
            ++groupSizes[row.group];

    for (LootRow const& row : found->second)
    {
        float gate = row.chance;
        if (gate <= 0.0f && row.group)
        {
            uint32_t const size = groupSizes[row.group];
            gate = size ? 100.0f / float(size) : 0.0f;
        }
        if (gate <= 0.0f)
            continue;
        float const chance = (gate >= 100.0f ? 100.0f : gate) * multiplier;
        if (row.reference)
        {
            CollectChances(references, references, row.itemId, chance / 100.0f, depth - 1, out);
            continue;
        }
        auto const known = out.best.find(row.itemId);
        if (known == out.best.end() || chance > known->second)
            out.best[row.itemId] = chance;
    }
}

std::vector<NodeEntry> LoadNodeEntries(LootRows const& goLoot, LootRows const& refLoot)
{
    std::vector<NodeEntry> out;
    for (auto const& [entry, info] : sObjectMgr->GetGameObjectTemplates())
    {
        if (info.type != GAMEOBJECT_TYPE_CHEST)
            continue;
        uint32_t const lootId = info.GetLootId();
        if (!lootId)
            continue;

        LockEntry const* lock = sLockStore.LookupEntry(info.GetLockId());
        if (!lock)
            continue;
        uint32_t skillId = 0;
        uint32_t reqSkill = 0;
        for (uint32_t i = 0; i < MAX_LOCK_CASE; ++i)
        {
            if (lock->Type[i] != LOCK_KEY_SKILL)
                continue;
            skillId = uint32_t(SkillByLockType(LockType(lock->Index[i])));
            reqSkill = std::max<uint32_t>(1, lock->Skill[i]);
            break;
        }
        if (skillId != TortoiseBots::prof::SkillMining && skillId != TortoiseBots::prof::SkillHerbalism)
            continue;

        LootChances chances;
        CollectChances(goLoot, refLoot, lootId, 1.0f, 3, chances);
        if (chances.best.empty())
            continue;

        NodeEntry node;
        node.entry = entry;
        node.skillId = skillId;
        node.reqSkill = reqSkill;
        for (auto const& [itemId, chance] : chances.best)
            if (chance > 0.0f)
                node.items.emplace_back(itemId, chance);
        if (!node.items.empty())
            out.push_back(std::move(node));
    }
    return out;
}

} // namespace

namespace ai
{

// The boot-time farm source index: herb and ore node templates (chest nodes
// whose lock asks Herbalism or Mining), the item each loot row can yield, and
// the spawn points per zone on the two open continents. One pass over the
// templates and one over the game-object spawns; no database read per tick.
void BuildGuildOrderSourceIndex()
{
    std::lock_guard<std::mutex> lock(IndexMutex());
    FarmSourceIndex& index = Index();
    if (index.built)
        return;
    index.built = true;

    LootRows goLoot;
    LootRows refLoot;
    LoadLootRows("gameobject_loot_template", goLoot);
    LoadLootRows("reference_loot_template", refLoot);
    if (goLoot.empty())
    {
        TC_LOG_ERROR("tortoisebots", "TortoiseBots: gameobject_loot_template is missing or empty: guild farm orders cannot plan a zone");
        return;
    }

    std::vector<NodeEntry> nodes = LoadNodeEntries(goLoot, refLoot);
    if (nodes.empty())
    {
        TC_LOG_INFO("tortoisebots", "[W9] farm zones: no herb or ore node has loot");
        return;
    }

    std::unordered_set<uint32_t> wanted;
    for (NodeEntry const& node : nodes)
    {
        wanted.insert(node.entry);

        int32_t const entry = -int32_t(node.entry);
        for (auto const& [itemId, chance] : node.items)
        {
            if (!DropChanceFarmable(chance, false))
                continue;
            ai::GuildOrderEntrySource source;
            source.entry = entry;
            source.flag = node.skillId == TortoiseBots::prof::SkillHerbalism ? uint8_t(SourceHerb) : uint8_t(SourceOre);
            source.chance = chance;
            source.skillId = node.skillId;
            source.reqSkill = node.reqSkill;

            std::vector<ai::GuildOrderEntrySource>& list = index.byItem[itemId];
            auto const known = std::find_if(list.begin(), list.end(),
                [&](ai::GuildOrderEntrySource const& row)
                {
                    return row.entry == source.entry && row.flag == source.flag;
                });
            if (known == list.end())
                list.push_back(source);
            else
                known->chance = std::max(known->chance, source.chance);
        }
    }

    // The area table rows are read per spawn; the two continents' terrain is
    // held for the pass so each area flag is a grid read (the same shape the
    // travel destination index uses).
    std::vector<std::shared_ptr<TerrainInfo>> terrain;
    for (uint32_t mapId : { 0u, 1u })
        if (std::shared_ptr<TerrainInfo> continent = TerrainMgr::Instance().LoadTerrain(mapId))
            terrain.push_back(continent);

    std::unordered_map<uint32_t, int32_t> zoneLevels;
    uint32_t points = 0;
    for (auto const& [spawnId, data] : sObjectMgr->GetAllGameObjectData())
    {
        if (data.mapId > 1 || !wanted.count(data.id))
            continue;

        AsyncGuidPosition point(GuidPosition(
            ObjectGuid::Create<HighGuid::GameObject>(data.mapId, data.id, spawnId),
            WorldPosition(data.mapId, data.spawnPoint.GetPositionX(), data.spawnPoint.GetPositionY(),
                data.spawnPoint.GetPositionZ(), data.spawnPoint.GetOrientation())));
        if (!point.isValid() || point.IsEventUnspawned())
            continue;
        point.FetchArea();

        // ForeverCore's WorldPosition carries an AreaTable id (TerrainInfo::GetAreaId),
        // not the classic area *bit* a stored fish row uses.
        uint32_t const areaId = uint32_t(point.GetAreaFlag());
        AreaTableEntry const* area = areaId ? sAreaTableStore.LookupEntry(areaId) : nullptr;
        if (!area)
            continue;
        uint32_t const zoneId = AreaZoneIdOrSelfWL4(area);
        if (!zoneId || !FarmZoneMapSoloWalkable(point.WorldPosition::GetMapId()))
            continue;

        int32_t const entry = -int32_t(data.id);
        auto& slices = index.zonesByEntry[entry];
        auto slice = std::find_if(slices.begin(), slices.end(),
            [zoneId](ai::GuildOrderZoneSlice const& row) { return row.zoneId == zoneId; });
        if (slice == slices.end())
        {
            ai::GuildOrderZoneSlice row;
            row.zoneId = zoneId;
            row.mapId = point.WorldPosition::GetMapId();
            row.x = point.getX();
            row.y = point.getY();
            row.z = point.getZ();
            uint32_t const team = AreaTeamWL4(area);
            if (team & AREATEAM_ALLY)
                row.team |= 1 << 0;
            if (team & AREATEAM_HORDE)
                row.team |= 1 << 1;
            slices.push_back(row);
            slice = slices.end() - 1;

            auto const knownLevel = zoneLevels.find(zoneId);
            if (knownLevel != zoneLevels.end())
            {
                slice->zoneLevel = knownLevel->second;
            }
            else
            {
                int32_t level = 0;
                if (!sTravelMgr.TryGetValidatedAreaLevel(areaId, level) || level <= 0)
                    if (!sTravelMgr.TryGetValidatedAreaLevel(zoneId, level))
                        level = 0;
                slice->zoneLevel = level;
                zoneLevels[zoneId] = level;
            }
        }
        ++slice->spawns;

        FarmPoint farmPoint;
        farmPoint.mapId = point.WorldPosition::GetMapId();
        farmPoint.x = point.getX();
        farmPoint.y = point.getY();
        farmPoint.z = point.getZ();
        index.pointsByEntryZone[entry][zoneId].push_back(farmPoint);
        ++points;
    }

    uint32_t zones = 0;
    for (auto const& [entry, slices] : index.zonesByEntry)
        zones += uint32_t(slices.size());
    TC_LOG_INFO("tortoisebots", "[W9] farm zones: {} items, {} node entries, {} zone slices, {} spawn points",
        uint32_t(index.byItem.size()), uint32_t(nodes.size()), zones, points);
}

bool GuildOrderSourcesReady()
{
    return Index().built && !Index().byItem.empty();
}

TortoiseBots::GuildOrders::SourcePlan PlanGuildOrderSources(Player* bot, uint32_t itemId,
    TortoiseBots::GuildOrders::OrderType type, bool rankByTravelRoute)
{
    (void)rankByTravelRoute; // the host leg ranks by straight-line distance only
    using namespace TortoiseBots::GuildOrders;
    SourcePlan plan;
    if (!bot || !itemId)
    {
        plan.verdict = OrderReason::NoSource;
        return plan;
    }
    if (type != OrderType::Farm)
    {
        plan.verdict = OrderReason::NoSource;
        return plan;
    }

    FarmSourceIndex const& index = Index();
    auto const found = index.byItem.find(itemId);
    if (!Index().built || found == index.byItem.end())
    {
        plan.verdict = OrderReason::NoSource;
        return plan;
    }

    struct ZoneAccum
    {
        uint32_t spawns = 0;
        float chance = 0.0f;
        float nearest = 0.0f;
        bool hasNearest = false;
    };

    uint32_t const botLevel = bot->GetLevel();
    Team const team = bot->GetTeam();
    WorldPosition const botPos(bot);
    bool const lowGatherLevel = botLevel < kGatherTripMinLevel;

    bool sawAny = false;
    bool sawHerbOre = false;
    bool sawInRange = false;
    bool unskilledRangeFail = false;
    uint8_t skillFail = 0;
    uint8_t usableSources = 0;
    uint32_t usableMinLevel = 0;
    uint32_t usableSkillId = 0;
    uint32_t usableSkillValue = 0;
    uint8_t fallbackSources = 0;
    uint32_t fallbackMinLevel = 0;
    uint32_t fallbackSkillId = 0;
    uint32_t fallbackSkillValue = 0;
    std::unordered_map<uint32_t, ZoneAccum> zones;

    for (GuildOrderEntrySource const& source : found->second)
    {
        if (source.flag != SourceHerb && source.flag != SourceOre)
            continue;
        sawAny = true;
        sawHerbOre = true;

        auto const entryZones = index.zonesByEntry.find(source.entry);
        if (entryZones == index.zonesByEntry.end())
            continue;

        for (GuildOrderZoneSlice const& slice : entryZones->second)
        {
            if (!FarmZoneMapSoloWalkable(slice.mapId))
                continue;
            bool const enemyHome = team == ALLIANCE ? (slice.team & (1 << 1)) != 0
                                                    : (slice.team & (1 << 0)) != 0;
            if (enemyHome)
                continue;
            if (slice.spawns == 0)
                continue;
            uint32_t const sourceLevel = slice.zoneLevel > 0 ? uint32_t(slice.zoneLevel) : 0;
            if (!sourceLevel)
                continue;

            fallbackSources |= source.flag;
            if (!fallbackMinLevel || sourceLevel < fallbackMinLevel)
                fallbackMinLevel = sourceLevel;
            if (source.skillId != SKILL_NONE &&
                (fallbackSkillId == 0 || source.reqSkill < fallbackSkillValue))
            {
                fallbackSkillId = source.skillId;
                fallbackSkillValue = source.reqSkill;
            }

            if (!SourceLevelFits(sourceLevel, botLevel))
            {
                if (source.skillId == SKILL_NONE)
                    unskilledRangeFail = true;
                continue;
            }
            sawInRange = true;
            if (lowGatherLevel)
                continue;
            if (source.skillId != SKILL_NONE)
            {
                if (!bot->HasSkill(source.skillId))
                {
                    skillFail = 2;
                    continue;
                }
                if (bot->GetSkillValue(source.skillId) < source.reqSkill)
                {
                    skillFail = std::max<uint8_t>(skillFail, 1);
                    continue;
                }
            }

            usableSources |= source.flag;
            if (!usableMinLevel || sourceLevel < usableMinLevel)
                usableMinLevel = sourceLevel;
            if (source.skillId != SKILL_NONE &&
                (usableSkillId == 0 || source.reqSkill > usableSkillValue))
            {
                usableSkillId = source.skillId;
                usableSkillValue = source.reqSkill;
            }

            ZoneAccum& accum = zones[slice.zoneId];
            accum.spawns += slice.spawns;
            accum.chance = std::max(accum.chance, source.chance);
            if (slice.mapId == botPos.GetMapId())
            {
                float const dx = slice.x - botPos.getX();
                float const dy = slice.y - botPos.getY();
                float const dz = slice.z - botPos.getZ();
                float const distance = dx * dx + dy * dy + dz * dz;
                if (!accum.hasNearest || distance < accum.nearest)
                {
                    accum.nearest = distance;
                    accum.hasNearest = true;
                }
            }
        }
    }

    if (zones.empty())
    {
        plan.sources = fallbackSources;
        plan.minLevel = fallbackMinLevel;
        plan.skillId = fallbackSkillId;
        plan.skillValue = fallbackSkillValue;
        plan.verdict = OrderVerdict(lowGatherLevel && sawHerbOre, skillFail, sawInRange, sawAny,
            unskilledRangeFail);
        return plan;
    }

    plan.sources = usableSources;
    plan.minLevel = usableMinLevel;
    plan.skillId = usableSkillId;
    plan.skillValue = usableSkillValue;
    plan.verdict = OrderReason::None;

    for (auto const& [zoneId, accum] : zones)
    {
        FarmZone zone;
        zone.zoneId = zoneId;
        zone.chance = uint8_t(std::min(100.0f, std::floor(accum.chance)));
        zone.score = ZoneScore(accum.spawns, accum.chance);
        zone.onBotMap = accum.hasNearest;
        zone.distanceSq = accum.hasNearest ? accum.nearest : -1.0f;
        plan.zones.push_back(zone);
    }

    uint32_t const nowMs = GameTime::GetGameTimeMS();
    std::vector<uint8_t> unreachable;
    unreachable.reserve(plan.zones.size());
    for (FarmZone const& zone : plan.zones)
        unreachable.push_back(FarmZoneSkipped(FarmZoneFailures(bot->GetGUID().GetCounter(), zone.zoneId), nowMs) ? 1 : 0);
    DropUnreachableFarmZones(plan.zones, unreachable);

    std::sort(plan.zones.begin(), plan.zones.end(), FarmZoneBefore);
    plan.bestChance = plan.zones.empty() ? 0.0f : zones[plan.zones.front().zoneId].chance;
    return plan;
}

} // namespace ai

namespace tbhost
{
namespace guild_order_farm
{

namespace
{

// The bot is within this many yards of a spot before the leg calls the spot
// searched: the 150-yard node scan then covers the whole farm point.
constexpr float kArriveYd = 30.0f;
// Standing at a spot with no node in sight this long marks the spot empty;
// three empty spots in a row move the order to the next planned zone.
constexpr uint32_t kSpotDwellMs = 15 * 1000;

// A travel destination for one farm spot: the same point every tick, and the
// trip is over when the bot stands beside it. The engine's travel layer walks
// it (mount, path) and its arrival handling reads these answers.
class FarmZoneDestination final : public ai::TravelDestination
{
public:
    FarmZoneDestination(uint32_t zoneId, ai::WorldPosition const& point)
        : zoneId(zoneId), point(point) {}

    std::string GetTitle() const override { return "guild order farm zone"; }
    std::string GetShortName() const override { return "farm zone"; }
    int32_t GetEntry() const override { return int32_t(zoneId); }
    ai::TravelDestinationPurpose GetPurpose() const override
    {
        return ai::TravelDestinationPurpose::GatherHerbalism;
    }

    bool IsIn(ai::WorldPosition const& pos, float radius = 0.0f) const override
    {
        if (pos.GetMapId() != point.WorldPosition::GetMapId())
            return false;
        float const reach = radius > 0.0f ? radius : kArriveYd;
        return point.sqDistance2d(pos) <= reach * reach;
    }
    bool IsPossible(ai::PlayerTravelInfo const&) const override { return true; }
    bool IsActive(Player* bot, ai::PlayerTravelInfo const&) const override
    {
        return bot && bot->IsAlive() && !bot->IsInCombat();
    }

    ai::WorldPosition& Point() { return point; }
    ai::WorldPosition const& Point() const { return point; }

private:
    uint32_t zoneId = 0;
    ai::WorldPosition point;
};

struct Trip
{
    uint32_t itemId = 0;
    uint32_t zoneId = 0;
    std::vector<FarmPoint> points;
    std::unordered_set<size_t> tried;
    size_t pointIndex = size_t(-1);
    uint32_t pointSinceMs = 0;
    uint32_t zoneSinceMs = 0;
    uint32_t lastCount = 0;
    std::unique_ptr<FarmZoneDestination> destination;
};

std::mutex& TripMutex()
{
    static std::mutex mutex;
    return mutex;
}

std::unordered_map<uint32_t, std::unique_ptr<Trip>>& Trips()
{
    static std::unordered_map<uint32_t, std::unique_ptr<Trip>> trips;
    return trips;
}

std::vector<FarmPoint> PointsFor(uint32_t itemId, uint32_t zoneId, uint32_t mapId)
{
    std::vector<FarmPoint> points;
    FarmSourceIndex const& index = Index();
    auto const found = index.byItem.find(itemId);
    if (found == index.byItem.end())
        return points;
    std::unordered_set<int32_t> seen;
    for (ai::GuildOrderEntrySource const& source : found->second)
    {
        if (!seen.insert(source.entry).second)
            continue;
        auto const entry = index.pointsByEntryZone.find(source.entry);
        if (entry == index.pointsByEntryZone.end())
            continue;
        auto const zone = entry->second.find(zoneId);
        if (zone == entry->second.end())
            continue;
        for (FarmPoint const& point : zone->second)
            if (point.mapId == mapId)
                points.push_back(point);
    }
    return points;
}

ai::TravelTarget* TravelTargetFor(Player* bot)
{
    PlayerbotAI* ai = PlayerbotAIStorage::Instance().GetAI(bot);
    if (!ai)
        return nullptr;
    ai::AiObjectContext* context = ai->GetAiObjectContext();
    if (!context)
        return nullptr;
    ai::Value<ai::TravelTarget*>* value = context->GetValue<ai::TravelTarget*>("travel target");
    return value ? value->Get() : nullptr;
}

void DropTarget(Player* bot, Trip& trip)
{
    ai::TravelTarget* target = TravelTargetFor(bot);
    if (!target || !trip.destination)
        return;
    if (target->GetDestination() == trip.destination.get())
        sTravelMgr.SetNullTravelTarget(target);
}

bool SetTarget(Player* bot, Trip& trip)
{
    if (!trip.destination)
        return false;
    PlayerbotAI* ai = PlayerbotAIStorage::Instance().GetAI(bot);
    if (!ai)
        return false;
    ai::AiObjectContext* context = ai->GetAiObjectContext();
    if (!context)
        return false;
    ai::Value<ai::TravelTarget*>* value = context->GetValue<ai::TravelTarget*>("travel target");
    ai::TravelTarget* target = value ? value->Get() : nullptr;
    if (!target)
        return false;

    target->SetTarget(trip.destination.get(), &trip.destination->Point());
    // A fresh trip starts with a fresh retry budget: SetTarget resets the
    // move count but deliberately keeps the destination re-point count.
    target->SetRetry(true, 0);
    target->SetRetry(false, 0);
    target->SetConditions({});
    if (ai::Value<std::string>* purpose = context->GetValue<std::string>("manual string", "future travel purpose"))
        purpose->Set("guild order");
    return true;
}

void ClearSpot(Trip& trip)
{
    trip.pointIndex = size_t(-1);
    trip.pointSinceMs = 0;
}

void ResetZoneClock(Trip& trip, uint32_t nowMs, uint32_t bagCount)
{
    trip.zoneSinceMs = nowMs;
    trip.lastCount = bagCount;
}

} // namespace

int32_t ZoneLevel(uint32_t zoneId)
{
    if (!zoneId)
        return 0;
    int32_t level = 0;
    return sTravelMgr.TryGetValidatedAreaLevel(zoneId, level) && level > 0 ? level : 0;
}

bool HasFarmPlan(Player* bot, uint32_t itemId)
{
    if (!bot || !itemId)
        return false;
    std::optional<OrderRecord> const row = tbhost::guild_orders::FindOrder(bot->GetGUID().GetCounter());
    if (!row || row->state != OrderState::Working || row->type != OrderType::Farm || !row->itemId)
        return false;
    // The host leg moves the bot through the engine's travel target, so only
    // a bot that runs the travel strategy can walk a zone. Owned companions
    // and hires keep the local 150-yard farm they had.
    PlayerbotAI* ai = PlayerbotAIStorage::Instance().GetAI(bot);
    if (!ai || !ai->HasStrategy("travel", BotState::BOT_STATE_NON_COMBAT))
        return false;
    SourcePlan const plan = ai::PlanGuildOrderSources(bot, itemId, OrderType::Farm, false);
    std::vector<FarmZone> zones = plan.zones;
    DropCrossSeaFarmZones(zones);
    return !zones.empty() && zones.front().onBotMap;
}

bool StepTravel(Player* bot, uint32_t botGuidLow, uint32_t itemId, std::string& outReason)
{
    using namespace TortoiseBots::GuildOrders;
    outReason.clear();
    if (!bot || !bot->IsInWorld() || !bot->FindMap())
    {
        outReason = "not-in-world";
        return false;
    }
    PlayerbotAI* ai = PlayerbotAIStorage::Instance().GetAI(bot);
    if (!ai || !ai->HasStrategy("travel", BotState::BOT_STATE_NON_COMBAT))
    {
        outReason = "cannot: travel";
        return false;
    }
    std::optional<OrderRecord> const row = tbhost::guild_orders::FindOrder(botGuidLow);
    if (!row || row->state != OrderState::Working || row->type != OrderType::Farm || !row->itemId)
    {
        outReason = "not-farm";
        return false;
    }

    SourcePlan plan = ai::PlanGuildOrderSources(bot, itemId, OrderType::Farm, false);
    DropCrossSeaFarmZones(plan.zones);
    if (plan.zones.empty() || !plan.zones.front().onBotMap)
    {
        // No zone on this continent: the host leg does not cross the sea.
        outReason = "cannot: travel";
        return false;
    }

    uint32_t const nowMs = GameTime::GetGameTimeMS();
    uint32_t const bagCount = tbhost::guild_orders::BotBagItemCount(bot, itemId);
    uint32_t const botLevel = bot->GetLevel();

    std::lock_guard<std::mutex> lock(TripMutex());
    std::unique_ptr<Trip>& tripPtr = Trips()[botGuidLow];
    if (!tripPtr)
        tripPtr = std::make_unique<Trip>();
    Trip& trip = *tripPtr;

    uint32_t zoneId = row->farmZoneId;
    bool listed = false;
    size_t listedIndex = 0;
    for (size_t i = 0; i < plan.zones.size(); ++i)
        if (plan.zones[i].zoneId == zoneId)
        {
            listed = true;
            listedIndex = i;
            break;
        }
    bool const acrossSea = listed && !plan.zones[listedIndex].onBotMap;

    // The worked clock is per zone: a fresh item in the bags starts it over,
    // and a zone change (below) starts it over too. Deaths come from the row.
    if (trip.zoneId != zoneId || trip.itemId != itemId)
    {
        ResetZoneClock(trip, nowMs, bagCount);
        trip.itemId = itemId;
    }
    else if (bagCount > trip.lastCount)
    {
        trip.lastCount = bagCount;
        trip.zoneSinceMs = nowMs;
    }
    uint32_t const workedSec = trip.zoneSinceMs ? (nowMs - trip.zoneSinceMs) / 1000 : 0;
    ZoneMoveTrigger const trigger = ClassifyZoneMove(workedSec, row->deathsInZone);

    // An outgrown zone only moves when another planned zone is not outgrown:
    // otherwise every request would cycle the same low zones.
    bool outgrownMove = false;
    if (listed && FarmZoneOutgrown(ZoneLevel(zoneId), botLevel))
    {
        for (size_t i = 0; i < plan.zones.size(); ++i)
        {
            if (i == listedIndex)
                continue;
            if (!FarmZoneOutgrown(ZoneLevel(plan.zones[i].zoneId), botLevel))
            {
                outgrownMove = true;
                break;
            }
        }
    }

    if (zoneId == 0 || !listed || acrossSea || trigger != ZoneMoveTrigger::None || outgrownMove)
    {
        size_t const pick = NextZonePick(listed, listedIndex, row->zoneIndex, plan.zones.size());
        if (pick >= plan.zones.size())
        {
            outReason = "cannot: travel";
            return false;
        }
        uint32_t const nextZone = plan.zones[pick].zoneId;
        if (nextZone != zoneId)
        {
            TortoiseBots::GuildOrders::SetFarmZone(botGuidLow, nextZone, plan.zones[pick].chance,
                uint32_t(pick), itemId);
            DropTarget(bot, trip);
            ClearSpot(trip);
            trip.zoneId = nextZone;
            trip.points.clear();
            trip.tried.clear();
            trip.destination.reset();
            ResetZoneClock(trip, nowMs, bagCount);
            zoneId = nextZone;
        }
        else
        {
            // One-zone plan (or the same zone wrapped around by a farm rule):
            // record the pick so the row names the zone the bot works, and
            // restart the zone's clocks so the rule does not fire every tick.
            TortoiseBots::GuildOrders::SetFarmZone(botGuidLow, nextZone, plan.zones[pick].chance,
                uint32_t(pick), itemId);
            ResetZoneClock(trip, nowMs, bagCount);
            zoneId = nextZone;
        }
    }

    if (trip.zoneId != zoneId)
    {
        DropTarget(bot, trip);
        ClearSpot(trip);
        trip.zoneId = zoneId;
        trip.points.clear();
        trip.tried.clear();
        trip.destination.reset();
    }
    if (trip.points.empty())
        trip.points = PointsFor(itemId, zoneId, bot->GetMapId());

    if (trip.points.empty())
    {
        // The plan promises spawns here but the point index has none: count
        // it as a failed search so the zone moves on.
        TortoiseBots::GuildOrders::NoteSearchFailed(botGuidLow, zoneId);
        outReason = "walking";
        return true;
    }

    ai::WorldPosition const botPos(bot);
    if (trip.pointIndex < trip.points.size())
    {
        FarmPoint const& point = trip.points[trip.pointIndex];
        ai::WorldPosition const target(point.mapId, point.x, point.y, point.z);
        if (target.sqDistance2d(botPos) <= kArriveYd * kArriveYd)
        {
            if (!trip.pointSinceMs)
                trip.pointSinceMs = nowMs;
            if (nowMs - trip.pointSinceMs >= kSpotDwellMs)
            {
                trip.tried.insert(trip.pointIndex);
                TortoiseBots::GuildOrders::NoteSearchFailed(botGuidLow, zoneId);
                DropTarget(bot, trip);
                ClearSpot(trip);
                outReason = "walking";
                return true;
            }
        }
        else
        {
            trip.pointSinceMs = 0;
        }
    }

    if (trip.pointIndex >= trip.points.size())
    {
        size_t best = size_t(-1);
        float bestDistance = 0.0f;
        for (size_t i = 0; i < trip.points.size(); ++i)
        {
            if (trip.tried.count(i))
                continue;
            FarmPoint const& point = trip.points[i];
            ai::WorldPosition const candidate(point.mapId, point.x, point.y, point.z);
            float const distance = candidate.sqDistance2d(botPos);
            if (best == size_t(-1) || distance < bestDistance)
            {
                best = i;
                bestDistance = distance;
            }
        }
        if (best == size_t(-1))
        {
            // Every spot in the zone was searched empty: try them again
            // rather than pinning the bot at a spot it already checked.
            trip.tried.clear();
            best = 0;
            bestDistance = -1.0f;
            for (size_t i = 0; i < trip.points.size(); ++i)
            {
                FarmPoint const& point = trip.points[i];
                ai::WorldPosition const candidate(point.mapId, point.x, point.y, point.z);
                float const distance = candidate.sqDistance2d(botPos);
                if (bestDistance < 0.0f || distance < bestDistance)
                {
                    best = i;
                    bestDistance = distance;
                }
            }
        }

        DropTarget(bot, trip);
        trip.destination.reset();
        FarmPoint const& point = trip.points[best];
        trip.destination = std::make_unique<FarmZoneDestination>(zoneId,
            ai::WorldPosition(point.mapId, point.x, point.y, point.z));
        trip.pointIndex = best;
        trip.pointSinceMs = 0;
    }

    if (!trip.destination)
    {
        outReason = "cannot: travel";
        return false;
    }

    ai::TravelTarget* target = TravelTargetFor(bot);
    if (!target || target->GetDestination() != trip.destination.get() || !target->IsActive())
        SetTarget(bot, trip);
    outReason = "walking";
    return true;
}

void ClearTrip(Player* bot)
{
    if (!bot)
        return;
    uint32_t const botGuidLow = bot->GetGUID().GetCounter();
    std::lock_guard<std::mutex> lock(TripMutex());
    auto it = Trips().find(botGuidLow);
    if (it == Trips().end())
        return;
    if (it->second)
        DropTarget(bot, *it->second);
    Trips().erase(it);
}

void ForgetTrip(uint32_t botGuidLow)
{
    if (!botGuidLow)
        return;
    std::lock_guard<std::mutex> lock(TripMutex());
    Trips().erase(botGuidLow);
}

} // namespace guild_order_farm
} // namespace tbhost
