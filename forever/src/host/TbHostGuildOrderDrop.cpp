#include "host/TbHostGuildOrderDrop.h"
#include "host/TbHostGuildOrderLoot.h"
#include "host/TbHostGuildOrders.h"

#include "playerbot/GuildOrderSources.h"

#include "CreatureData.h"
#include "ItemTemplate.h"
#include "Log.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "SharedDefines.h"

#include "runtime/GuildOrderContract.h"
#include "runtime/GuildOrderSourcesPolicy.h"

#include <mutex>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace tbhost
{
namespace guild_order_drop
{

namespace
{

using guild_order_loot::CollectChances;
using guild_order_loot::LootRows;

struct DropSourceState
{
    std::mutex mutex;
    bool loaded = false;
    // Item their body loot can yield -> the creature entries that drop it.
    std::unordered_map<std::uint32_t, std::vector<DropSource>> byItem;
    // Items an excluded-rank creature (elite, rare-elite, boss) can drop: the
    // planner names that verdict when every source is one of these.
    std::unordered_set<std::uint32_t> eliteItems;
};

DropSourceState& SourceState()
{
    static DropSourceState state;
    return state;
}

bool IsTradeGood(std::uint32_t itemId)
{
    ItemTemplate const* proto = sObjectMgr->GetItemTemplate(itemId);
    return proto && proto->GetClass() == ITEM_CLASS_TRADE_GOODS;
}

} // namespace

void LoadDropSources()
{
    {
        DropSourceState& state = SourceState();
        std::lock_guard<std::mutex> lock(state.mutex);
        if (state.loaded)
            return;
    }

    LootRows loot;
    LootRows references;
    guild_order_loot::LoadLootRows("creature_loot_template", loot);
    guild_order_loot::LoadLootRows("reference_loot_template", references);

    std::unordered_map<std::uint32_t, std::vector<DropSource>> byItem;
    std::unordered_set<std::uint32_t> eliteItems;
    std::unordered_set<std::uint32_t> entries;
    if (QueryResult result = TbSqlNames::Query("SELECT `Entry`, `LootID` FROM `creature_template_difficulty` WHERE `DifficultyID` = 0 AND `LootID` <> 0"))
    {
        do
        {
            Field* fields = result->Fetch();
            std::uint32_t const entry = fields[0].GetUInt32();
            std::uint32_t const lootId = fields[1].GetUInt32();
            std::unordered_map<std::uint32_t, float> chances;
            CollectChances(loot, references, lootId, 1.0f, 3, chances);
            if (chances.empty())
                continue;

            CreatureTemplate const* info = sObjectMgr->GetCreatureTemplate(entry);
            if (!info)
                continue;
            if (TortoiseBots::GuildOrders::CreatureRankExcludedFromSoloFarm(std::uint32_t(info->Classification)))
            {
                // A solo farm never touches these; keep the items they drop so
                // an item that only they supply reads `elite`, not `nosource`.
                for (auto const& [itemId, chance] : chances)
                    if (TortoiseBots::GuildOrders::CreatureDropChanceFarmable(chance) && IsTradeGood(itemId))
                        eliteItems.insert(itemId);
                continue;
            }

            // ForeverCore keeps no per-template level (Turtle level_max); the vanilla levels are
            // the creature_classic_level pair the travel planner also reads. No row = no planned
            // source, so the gate does not promise a mob the plan cannot use.
            std::pair<std::uint8_t, std::uint8_t> const* level = sObjectMgr->GetCreatureClassicLevel(entry);
            if (!level || !level->second)
                continue;

            bool any = false;
            for (auto const& [itemId, chance] : chances)
            {
                if (!TortoiseBots::GuildOrders::CreatureDropChanceFarmable(chance) || !IsTradeGood(itemId))
                    continue;
                byItem[itemId].push_back(DropSource{ entry, level->second, chance });
                any = true;
            }
            if (any)
                entries.insert(entry);
        } while (result->NextRow());
    }

    DropSourceState& state = SourceState();
    std::lock_guard<std::mutex> lock(state.mutex);
    state.byItem = std::move(byItem);
    state.eliteItems = std::move(eliteItems);
    state.loaded = true;
    TC_LOG_INFO("tortoisebots", "[W7] drop sources: {} items, {} creature entries, {} elite-only items",
        std::uint32_t(state.byItem.size()), std::uint32_t(entries.size()), std::uint32_t(state.eliteItems.size()));
}

std::unordered_map<std::uint32_t, std::vector<DropSource>> DropSourcesSnapshot()
{
    DropSourceState& state = SourceState();
    std::lock_guard<std::mutex> lock(state.mutex);
    return state.byItem;
}

std::unordered_set<std::uint32_t> EliteDropItemsSnapshot()
{
    DropSourceState& state = SourceState();
    std::lock_guard<std::mutex> lock(state.mutex);
    return state.eliteItems;
}

bool DropMobFor(Player* bot, std::uint32_t creatureEntry)
{
    if (!bot || !creatureEntry)
        return false;

    std::optional<TortoiseBots::GuildOrders::OrderRecord> const record =
        tbhost::guild_orders::FindOrder(std::uint32_t(bot->GetGUID().GetCounter()));
    if (!record || record->state != TortoiseBots::GuildOrders::OrderState::Working || !record->itemId)
        return false;

    // A craft order's farm leg works its missing reagent, not the product.
    std::uint32_t itemId = record->itemId;
    if (record->type == TortoiseBots::GuildOrders::OrderType::Craft)
    {
        if (record->supplyStep != TortoiseBots::GuildOrders::SupplyStep::Farm || !record->supplyItemId)
            return false;
        itemId = record->supplyItemId;
    }
    else if (record->type != TortoiseBots::GuildOrders::OrderType::Farm)
        return false;

    DropSourceState& state = SourceState();
    std::lock_guard<std::mutex> lock(state.mutex);
    auto const sources = state.byItem.find(itemId);
    if (sources == state.byItem.end())
        return false;
    for (DropSource const& source : sources->second)
        if (source.entry == creatureEntry &&
            TortoiseBots::GuildOrders::DropSourceLevelFits(source.level, bot->GetLevel()))
            return true;
    return false;
}

} // namespace guild_order_drop
} // namespace tbhost

namespace ai
{
bool GuildOrderDropMobFor(Player* bot, uint32_t creatureEntry)
{
    return tbhost::guild_order_drop::DropMobFor(bot, creatureEntry);
}
} // namespace ai
