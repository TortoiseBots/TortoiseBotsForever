#include "host/TbHostGuildOrderFish.h"
#include "host/TbHostFishing.h"

#include "host/TbHostGuildOrderFishPure.h"

#include "DatabaseEnv.h"
#include "host/TbFishingStore.h"
#include "host/TbSqlNames.h"
#include "DB2Stores.h"
#include "Log.h"
#include "ObjectMgr.h"
#include "Player.h"

#include "runtime/GuildOrderFishingPolicy.h"

#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace tbhost
{
namespace guild_order_fish
{

namespace
{

struct FishingSourceState
{
    std::mutex mutex;
    bool loaded = false;
    // Item any fishing loot can yield -> lowest positive
    // skill_fishing_base_level among its source zones (0: no positive
    // requirement).
    std::unordered_map<std::uint32_t, std::uint32_t> minSkillByItem;
    // The same, open water only: the host errand casts in open water.
    std::unordered_map<std::uint32_t, std::uint32_t> minOpenWaterSkillByItem;
    // Item -> the open-water areas whose loot table yields it at a useful
    // chance. A bobber rolls the table of its own area and walks up the
    // parent areas, so the errand asks this chain before fishing.
    std::unordered_map<std::uint32_t, std::unordered_set<std::uint32_t>> usefulOpenWaterAreas;
};

FishingSourceState& SourceState()
{
    static FishingSourceState state;
    return state;
}

std::uint32_t AreaFishingSkill(std::uint32_t areaId)
{
    if (!areaId)
        return 0;
    std::int32_t const required = tbcompat::FishingBaseSkill(areaId);
    return required > 0 ? std::uint32_t(required) : 0u;
}

// Expands a reference_loot_template id into the item ids it can yield,
// following nested references once and caching the answer.
void ExpandReference(std::uint32_t refId, std::unordered_map<std::uint32_t, std::vector<std::uint32_t>>& cache,
    std::unordered_map<std::uint32_t, bool>& expanding, std::vector<std::uint32_t>& out)
{
    if (!refId)
        return;

    auto cached = cache.find(refId);
    if (cached != cache.end())
    {
        out.insert(out.end(), cached->second.begin(), cached->second.end());
        return;
    }
    if (expanding[refId])
        return;
    expanding[refId] = true;

    std::vector<std::uint32_t> items;
    std::string const sql = "SELECT `ItemType`, `Item` FROM `reference_loot_template` WHERE `Entry` = " +
        std::to_string(refId);
    if (QueryResult result = TbSqlNames::Query(sql.c_str()))
    {
        do
        {
            Field* fields = result->Fetch();
            std::uint32_t const type = fields[0].GetUInt32();
            std::uint32_t const item = fields[1].GetUInt32();
            if (!item)
                continue;
            if (type == 0)
                items.push_back(item);
            else if (type == 1)
            {
                std::vector<std::uint32_t> nested;
                ExpandReference(item, cache, expanding, nested);
                items.insert(items.end(), nested.begin(), nested.end());
            }
        } while (result->NextRow());
    }

    expanding[refId] = false;
    cache.emplace(refId, items);
    out.insert(out.end(), items.begin(), items.end());
}

} // namespace

void LoadFishingSources()
{
    std::unordered_map<std::uint32_t, std::uint32_t> minSkillByItem;
    std::unordered_map<std::uint32_t, std::uint32_t> minOpenWaterSkillByItem;
    std::unordered_map<std::uint32_t, std::unordered_set<std::uint32_t>> openWaterAreas;
    std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> refCache;
    std::unordered_map<std::uint32_t, bool> refExpanding;

    auto addItem = [&minSkillByItem](std::uint32_t itemId, std::uint32_t skill)
    {
        if (!itemId)
            return;
        auto [it, inserted] = minSkillByItem.emplace(itemId, skill);
        if (!inserted && skill < it->second)
            it->second = skill;
    };

    auto addOpenWaterItem = [&](std::uint32_t itemId, std::uint32_t skill, std::uint32_t areaId)
    {
        if (!itemId)
            return;
        addItem(itemId, skill);
        openWaterAreas[itemId].insert(areaId);
        auto [it, inserted] = minOpenWaterSkillByItem.emplace(itemId, skill);
        if (!inserted && skill < it->second)
            it->second = skill;
    };

    auto addReference = [&](std::uint32_t refId, std::uint32_t skill)
    {
        std::vector<std::uint32_t> items;
        ExpandReference(refId, refCache, refExpanding, items);
        for (std::uint32_t itemId : items)
            addItem(itemId, skill);
    };

    auto addOpenWaterReference = [&](std::uint32_t refId, std::uint32_t skill, std::uint32_t areaId)
    {
        std::vector<std::uint32_t> items;
        ExpandReference(refId, refCache, refExpanding, items);
        for (std::uint32_t itemId : items)
            addOpenWaterItem(itemId, skill, areaId);
    };

    // Open water: the core rolls fishing_loot_template by area id, and the
    // area's skill_fishing_base_level is the requirement. Only a row that
    // really yields the item makes it a fish order; a pool leftover is not.
    // A group rolls its explicit chances in order, then picks one equal-chanced
    // (chance 0) row from the remainder, so a zero row can be the main catch
    // and its effective chance is the group's leftover share.
    struct FishRow
    {
        std::uint32_t areaId = 0;
        std::uint32_t type = 0;
        std::uint32_t itemId = 0;
        float chance = 0.0f;
        std::uint8_t groupId = 0;
    };
    std::vector<FishRow> fishRows;
    if (QueryResult result = TbSqlNames::Query(
            "SELECT `Entry`, `ItemType`, `Item`, `Chance`, `GroupId` FROM `fishing_loot_template`"))
    {
        do
        {
            Field* fields = result->Fetch();
            FishRow row;
            row.areaId = fields[0].GetUInt32();
            row.type = fields[1].GetUInt32();
            row.itemId = fields[2].GetUInt32();
            row.chance = fields[3].GetFloat();
            row.groupId = fields[4].GetUInt8();
            fishRows.push_back(row);
        } while (result->NextRow());
    }

    struct GroupChances
    {
        float explicitChance = 0.0f;
        std::uint32_t equalRows = 0;
    };
    std::unordered_map<std::uint64_t, GroupChances> groupChances;
    auto const groupKey = [](std::uint32_t areaId, std::uint8_t groupId)
    {
        return (std::uint64_t(areaId) << 8) | groupId;
    };
    for (FishRow const& row : fishRows)
    {
        if (!row.groupId)
            continue;
        GroupChances& group = groupChances[groupKey(row.areaId, row.groupId)];
        if (row.chance > 0.0f)
            group.explicitChance += row.chance;
        else
            ++group.equalRows;
    }

    for (FishRow const& row : fishRows)
    {
        float effectiveChance = row.chance;
        if (row.groupId)
        {
            auto const group = groupChances.find(groupKey(row.areaId, row.groupId));
            float const explicitSum = group == groupChances.end() ? 0.0f : group->second.explicitChance;
            std::uint32_t const equalRows = group == groupChances.end() ? 0 : group->second.equalRows;
            effectiveChance = GroupLootChancePercent(row.chance, explicitSum, equalRows);
        }
        if (!UsefulFishingChance(effectiveChance))
            continue;
        std::uint32_t const skill = AreaFishingSkill(row.areaId);
        if (row.type == 0)
            addOpenWaterItem(row.itemId, skill, row.areaId);
        else if (row.type == 1)
            addOpenWaterReference(row.itemId, skill, row.areaId);
    }

    // Fishing holes: gameobject_template type 25 names the loot id in Data1;
    // an unlocked pool has no positive requirement of its own.
    std::vector<std::uint32_t> holeLootIds;
    if (QueryResult result = TbSqlNames::Query("SELECT `entry`, `Data1` FROM `gameobject_template` WHERE `type` = 25"))
    {
        do
        {
            std::uint32_t const lootId = result->Fetch()[1].GetUInt32();
            if (lootId)
                holeLootIds.push_back(lootId);
        } while (result->NextRow());
    }

    for (std::uint32_t lootId : holeLootIds)
    {
        std::string const sql = "SELECT `ItemType`, `Item` FROM `gameobject_loot_template` WHERE `Entry` = " +
            std::to_string(lootId);
        if (QueryResult result = TbSqlNames::Query(sql.c_str()))
        {
            do
            {
                Field* fields = result->Fetch();
                std::uint32_t const type = fields[0].GetUInt32();
                std::uint32_t const itemId = fields[1].GetUInt32();
                if (type == 0)
                    addItem(itemId, 0);
                else if (type == 1)
                    addReference(itemId, 0);
            } while (result->NextRow());
        }
    }

    size_t usefulAreas = 0;
    for (auto const& [itemId, itemAreas] : openWaterAreas)
        usefulAreas += itemAreas.size();

    FishingSourceState& state = SourceState();
    std::lock_guard<std::mutex> lock(state.mutex);
    state.minSkillByItem = std::move(minSkillByItem);
    state.minOpenWaterSkillByItem = std::move(minOpenWaterSkillByItem);
    state.usefulOpenWaterAreas = std::move(openWaterAreas);
    state.loaded = true;
    TC_LOG_INFO("tortoisebots", "[W9] fishing sources: {} items ({} open water, {} useful areas)",
        uint32_t(state.minSkillByItem.size()), uint32_t(state.usefulOpenWaterAreas.size()),
        uint32_t(usefulAreas));
}

bool IsFishingSource(std::uint32_t itemId)
{
    if (!itemId)
        return false;
    FishingSourceState& state = SourceState();
    std::lock_guard<std::mutex> lock(state.mutex);
    return state.minSkillByItem.find(itemId) != state.minSkillByItem.end();
}

bool IsOpenWaterFishingSource(std::uint32_t itemId)
{
    if (!itemId)
        return false;
    FishingSourceState& state = SourceState();
    std::lock_guard<std::mutex> lock(state.mutex);
    return state.usefulOpenWaterAreas.find(itemId) != state.usefulOpenWaterAreas.end();
}

bool OpenWaterSourceArea(std::uint32_t itemId, std::uint32_t areaId)
{
    if (!itemId || !areaId)
        return false;
    FishingSourceState& state = SourceState();
    std::lock_guard<std::mutex> lock(state.mutex);
    auto const it = state.usefulOpenWaterAreas.find(itemId);
    if (it == state.usefulOpenWaterAreas.end())
        return false;
    // The bobber's own area is rolled first and its parent areas after it, so
    // a sub-area with no row of its own still yields a parent area's item.
    uint32_t id = areaId;
    for (int depth = 0; id && depth < 8; ++depth)
    {
        if (it->second.count(id))
            return true;
        AreaTableEntry const* area = sAreaTableStore.LookupEntry(id);
        if (!area)
            break;
        id = area->ParentAreaID;
    }
    return false;
}

std::uint32_t MinFishingZoneSkill(std::uint32_t itemId)
{
    if (!itemId)
        return 0;
    FishingSourceState& state = SourceState();
    std::lock_guard<std::mutex> lock(state.mutex);
    auto const it = state.minOpenWaterSkillByItem.find(itemId);
    return it == state.minOpenWaterSkillByItem.end() ? 0u : it->second;
}

bool HostFishingAvailable()
{
    return fishing::HostAvailable();
}

std::optional<TortoiseBots::GuildOrders::OrderReason> ResolveFarmRefusal(Player* bot, std::uint32_t itemId)
{
    if (!bot || !itemId)
        return std::nullopt;

    std::uint32_t minSkill = 0;
    {
        FishingSourceState& state = SourceState();
        std::lock_guard<std::mutex> lock(state.mutex);
        auto const open = state.minOpenWaterSkillByItem.find(itemId);
        // No open-water area really yields it: a hole-only item or a pool
        // leftover is not a fishing order, so the caller keeps its own
        // no-source path instead of answering a fishing verdict.
        if (open == state.minOpenWaterSkillByItem.end())
            return std::nullopt;
        minSkill = open->second;
    }

    bool const hasSkill = bot->HasSkill(SKILL_FISHING);
    std::uint32_t const botSkill = hasSkill ? bot->GetSkillValue(SKILL_FISHING) : 0;
    bool const reachable = TortoiseBots::GuildOrders::FishingZoneReachable(int32_t(minSkill), botSkill);

    FishFarmVerdict const verdict = DecideFishFarmVerdict(
        true, hasSkill, reachable, HostFishingAvailable());
    TortoiseBots::GuildOrders::OrderReason const reason = FishFarmReason(verdict);
    if (reason == TortoiseBots::GuildOrders::OrderReason::None)
        return std::nullopt;
    return reason;
}

} // namespace guild_order_fish
} // namespace tbhost
