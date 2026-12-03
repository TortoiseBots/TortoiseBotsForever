#include "host/TbHostGuildOrderSkin.h"
#include "host/TbHostGuildOrderLoot.h"
#include "host/TbHostGuildOrders.h"

#include "playerbot/GuildOrderSources.h"

#include "DatabaseEnv.h"
#include "host/TbSqlNames.h"
#include "CreatureData.h"
#include "Log.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "SharedDefines.h"

#include "runtime/GuildOrderContract.h"
#include "runtime/GuildOrderSourcesPolicy.h"

#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace tbhost
{
namespace guild_order_skin
{

namespace
{

using guild_order_loot::CollectChances;
using guild_order_loot::LoadLootRows;
using LootRows = guild_order_loot::LootRows;

struct SkinSourceState
{
    std::mutex mutex;
    bool loaded = false;
    // Item the skin loot can yield -> the creature entries whose corpse may yield it, with the
    // Skinning skill their level asks for.
    std::unordered_map<std::uint32_t, std::vector<SkinSource>> byItem;
    // Items an excluded-rank creature (elite, rare-elite, boss) can be skinned
    // for: the planner names that verdict when every source is one of these.
    std::unordered_set<std::uint32_t> eliteItems;
};

SkinSourceState& SourceState()
{
    static SkinSourceState state;
    return state;
}

} // namespace

void LoadSkinSources()
{
    {
        SkinSourceState& state = SourceState();
        std::lock_guard<std::mutex> lock(state.mutex);
        if (state.loaded)
            return;
    }

    LootRows skinLoot;
    LootRows references;
    LoadLootRows("skinning_loot_template", skinLoot);
    LoadLootRows("reference_loot_template", references);

    std::unordered_map<std::uint32_t, std::vector<SkinSource>> byItem;
    std::unordered_set<std::uint32_t> eliteItems;
    std::unordered_set<std::uint32_t> entries;
    if (QueryResult result = TbSqlNames::Query("SELECT `Entry`, `SkinLootID` FROM `creature_template_difficulty` WHERE `DifficultyID` = 0 AND `SkinLootID` <> 0"))
    {
        do
        {
            Field* fields = result->Fetch();
            std::uint32_t const entry = fields[0].GetUInt32();
            std::uint32_t const lootId = fields[1].GetUInt32();
            std::unordered_map<std::uint32_t, float> chances;
            CollectChances(skinLoot, references, lootId, 1.0f, 3, chances);
            if (chances.empty())
                continue;

            CreatureTemplate const* info = sObjectMgr->GetCreatureTemplate(entry);
            if (!info)
                continue;
            if (TortoiseBots::GuildOrders::CreatureRankExcludedFromSoloFarm(std::uint32_t(info->Classification)))
            {
                // A solo skin never touches these; keep the items they can
                // yield so an item only they supply reads `elite`.
                for (auto const& [itemId, chance] : chances)
                    if (TortoiseBots::GuildOrders::DropChanceFarmable(chance, false))
                        eliteItems.insert(itemId);
                continue;
            }

            // ForeverCore keeps no per-template level (Turtle level_max); the vanilla levels are
            // the creature_classic_level pair the travel planner also reads. No row = no planned
            // source, so the gate does not promise a mob the plan cannot use.
            std::pair<std::uint8_t, std::uint8_t> const* level = sObjectMgr->GetCreatureClassicLevel(entry);
            if (!level || !level->second)
                continue;
            std::uint32_t const reqSkill = TortoiseBots::GuildOrders::SkinningSkillForMobLevel(level->second);
            for (auto const& [itemId, chance] : chances)
                if (TortoiseBots::GuildOrders::DropChanceFarmable(chance, false))
                    byItem[itemId].push_back(SkinSource{ entry, reqSkill, level->second, chance });
            entries.insert(entry);
        } while (result->NextRow());
    }

    SkinSourceState& state = SourceState();
    std::lock_guard<std::mutex> lock(state.mutex);
    state.byItem = std::move(byItem);
    state.eliteItems = std::move(eliteItems);
    state.loaded = true;
    TC_LOG_INFO("tortoisebots", "[W7] skin sources: {} items, {} creature entries, {} elite-only items",
        std::uint32_t(state.byItem.size()), std::uint32_t(entries.size()), std::uint32_t(state.eliteItems.size()));
}

std::unordered_map<std::uint32_t, std::vector<SkinSource>> SkinSourcesSnapshot()
{
    SkinSourceState& state = SourceState();
    std::lock_guard<std::mutex> lock(state.mutex);
    return state.byItem;
}

std::unordered_set<std::uint32_t> EliteSkinItemsSnapshot()
{
    SkinSourceState& state = SourceState();
    std::lock_guard<std::mutex> lock(state.mutex);
    return state.eliteItems;
}

bool SkinMobFor(Player* bot, std::uint32_t creatureEntry)
{
    if (!bot || !creatureEntry)
        return false;
    if (!bot->HasSkill(SKILL_SKINNING))
        return false;

    std::optional<TortoiseBots::GuildOrders::OrderRecord> const record =
        tbhost::guild_orders::FindOrder(std::uint32_t(bot->GetGUID().GetCounter()));
    if (!record || record->type != TortoiseBots::GuildOrders::OrderType::Farm ||
        record->state != TortoiseBots::GuildOrders::OrderState::Working || !record->itemId)
        return false;

    std::uint32_t const skill = bot->GetSkillValue(SKILL_SKINNING);
    SkinSourceState& state = SourceState();
    std::lock_guard<std::mutex> lock(state.mutex);
    auto const sources = state.byItem.find(record->itemId);
    if (sources == state.byItem.end())
        return false;
    for (SkinSource const& source : sources->second)
        if (source.entry == creatureEntry && skill >= source.reqSkill)
            return true;
    return false;
}

} // namespace guild_order_skin
} // namespace tbhost

namespace ai
{
bool GuildOrderSkinMobFor(Player* bot, uint32_t creatureEntry)
{
    return tbhost::guild_order_skin::SkinMobFor(bot, creatureEntry);
}
} // namespace ai
