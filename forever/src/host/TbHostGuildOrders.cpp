#include "host/TbHostCraftOrderPure.h"
#include "host/TbHostGuildOrderEnchant.h"
#include "host/TbHostGuildOrderFarm.h"
#include "host/TbHostGuildOrderFish.h"
#include "host/TbHostGuildOrderSkin.h"
#include "host/TbHostFishing.h"
#include "host/TbHostGuildOrders.h"
#include "host/TbHostGuildOrderAccess.h"
#include "host/TbHostGuildOrderBankerLeg.h"
#include "host/TbHostGuildOrderReassign.h"
#include "host/TbHostGuildOrderDisenchant.h"
#include "host/TbHostGuildOrderQueues.h"
#include "host/TbHostGuildOrderSubOrderStore.h"
#include "host/TbHostGuildOrderSubOrders.h"
#include "host/TbHostGuildOrderSupplyPure.h"
#include "host/TbBackpackSlots.h"

#include "SpellInfo.h"
#include "SpellMgr.h"

#include "TbBotMgr.h"
#include "host/TbCharStore.h"
#include "ObjectMgr.h"
#include "host/TbSqlNames.h"
#include "host/TbH3.h"
#include "host/TbHostAuction.h"
#include "host/TbHostGuild.h"
#include "host/TbHostGuildOrderRead.h"
#include "host/TbHostGuildPure.h"
#include "host/TbHostProfession.h"
#include "host/TbHostTown.h"
#include "host/TbText.h"

#include "Bag.h"
#include "CellImpl.h"
#include "CreatureData.h"
#include "CharacterCache.h"
#include "Chat.h"
#include "Creature.h"
#include "DB2Stores.h"
#include "DatabaseEnv.h"
#include "GameObject.h"
#include "GameTime.h"
#include "Guild.h"
#include "GuildMgr.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "Item.h"
#include "ItemDefines.h"
#include "ItemTemplate.h"
#include "Log.h"
#include "Map.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "SharedDefines.h"
#include "StringFormat.h"
#include "World.h"

#include "playerbot/policy/ah/AhBuyPolicy.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "PlayerbotAIStorage.h"
#include "runtime/GuildOrderAuctionPolicy.h"
#include "runtime/GuildOrderBankPolicy.h"
#include "runtime/GuildOrderBringPolicy.h"
#include "runtime/GuildOrderContract.h"
#include "runtime/GuildOrderDeliveryPolicy.h"
#include "runtime/GuildOrderGiveUpPolicy.h"
#include "runtime/GuildOrderKeepPolicy.h"
#include "runtime/GuildOrderNeedPolicy.h"
#include "runtime/GuildOrderRelistPolicy.h"
#include "runtime/GuildOrderSourcesPolicy.h"
#include "runtime/GuildOrderStore.h"
#include "runtime/GuildOrderStoreColumns.h"
#include "runtime/GuildOrderSubOrderPolicy.h"
#include "runtime/GuildOrderWorkPolicy.h"

#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <list>
#include <mutex>
#include <optional>
#include <set>
#include <unordered_map>
#include <unordered_set>

namespace tbtext = TortoiseBots::tbtext;

// The engine's room-making pass (ai/playerbot/strategy/actions/LootRollAction.cpp).
// Declared here, not included: that header pulls the bot-brain tree and the cmangos
// compat shim, whose function-like macros also rename host calls (GetLeaderGuid).
namespace ai
{
bool MakeRoomForGuildOrderLoot(PlayerbotAI* ai, Player* bot, uint32 itemId, uint32 count);
// The relist mail read (ai/playerbot/strategy/actions/MailAction.cpp): claims
// and takes a matching sale or expiry mail, then records the value in hand.
uint32_t TakeRelistMail(PlayerbotAI* ai);
}

namespace tbhost
{
namespace guild_orders
{

namespace
{
using namespace TortoiseBots::GuildOrders;

constexpr char const* kOrderTable = "tortoise_bots_guild_order";
constexpr char const* kRefundTable = "tortoise_bots_guild_order_refund";
constexpr char const* kRelistTable = "tortoise_bots_guild_relist";

constexpr char const* kRefundCreate =
    "CREATE TABLE IF NOT EXISTS `tortoise_bots_guild_order_refund` ("
    "`bot_guid` int unsigned NOT NULL,"
    "`guild_id` int unsigned NOT NULL,"
    "`gold_owed` int unsigned NOT NULL DEFAULT '0',"
    "`updated_at` bigint unsigned NOT NULL DEFAULT '0',"
    "PRIMARY KEY (`bot_guid`, `guild_id`),"
    "KEY `idx_guild` (`guild_id`)"
    ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4";

// The relist ledger (forever/sql/characters/2026_11_30_01_tb_guild_relist.sql).
// A server whose updater did not apply the file gets the table from here, so a
// posting is never left untracked for a missing migration.
constexpr char const* kRelistCreate =
    "CREATE TABLE IF NOT EXISTS `tortoise_bots_guild_relist` ("
    "`bot_guid` int unsigned NOT NULL,"
    "`seq` int unsigned NOT NULL,"
    "`guild_id` int unsigned NOT NULL,"
    "`item_id` int unsigned NOT NULL,"
    "`count` int unsigned NOT NULL,"
    "`unit_price` int unsigned NOT NULL,"
    "`bid` int unsigned NOT NULL DEFAULT '0',"
    "`buyout` int unsigned NOT NULL DEFAULT '0',"
    "`deposit` int unsigned NOT NULL DEFAULT '0',"
    "`posted_at` int unsigned NOT NULL,"
    "`expires_at` int unsigned NOT NULL DEFAULT '0',"
    "`state` tinyint unsigned NOT NULL DEFAULT '0',"
    "`claim_mail` int unsigned NOT NULL DEFAULT '0',"
    "`held_gold` int unsigned NOT NULL DEFAULT '0',"
    "`held_count` int unsigned NOT NULL DEFAULT '0',"
    "PRIMARY KEY (`bot_guid`, `seq`),"
    "KEY `idx_guild` (`guild_id`)"
    ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4";

struct RefundEntry
{
    uint32_t botGuidLow = 0;
    uint32_t guildId = 0;
    uint32_t goldOwed = 0;
    uint64_t updatedAt = 0;
};

uint64_t RefundKey(uint32_t botGuidLow, uint32_t guildId)
{
    return (uint64_t(botGuidLow) << 32) | uint64_t(guildId);
}

// The parked need row's slow lane, memory only: the last full recipe walk and
// the bag/mail counts it saw. A row wakes early when one of those counts grew
// (the player delivered something) and otherwise re-runs the ladder on the
// policy's ten-minute backstop, so an idle park never scans nodes or the
// auction house on every tick.
struct NeedLane
{
    uint32_t lastCheckMs = 0;
    uint32_t targetHave = 0;
    std::vector<NeedItem> haveAtCheck;
};

struct StoreState
{
    std::mutex mutex;
    bool loaded = false;
    bool available = false;
    bool warned = false;
    bool refundCreateTried = false;
    bool refundAvailable = false;
    bool refundWarned = false;
    bool relistCreateTried = false;
    bool relistAvailable = false;
    bool relistWarned = false;
    // The worked-time clock between synchronous row writes: whole seconds
    // land on the row, the remainder and the last persisted second stay here.
    struct WorkClock
    {
        uint64_t createdAt = 0;
        uint32_t carryMs = 0;
        uint32_t writtenSec = 0;
    };
    std::unordered_map<uint32_t, OrderRecord> orders;
    std::unordered_map<uint64_t, RefundEntry> refunds;
    std::unordered_map<uint32_t, std::vector<RelistLedgerEntry>> relists;
    std::unordered_set<uint32_t> workingBots;
    std::unordered_set<uint32_t> pendingAuctionGold;
    std::unordered_map<uint32_t, WorkClock> workClocks;
    // Parked-on-bring rows re-read the bags this often; the tick's bag and
    // mailbox walks are not per-pass work.
    std::unordered_map<uint32_t, uint32_t> needCheckMs;
    std::unordered_map<uint32_t, tbhost::guild::OrderTickThrottleState> tickThrottle;
    std::unordered_map<uint32_t, NeedLane> needLanes;
    // Farm-leg travel targets the navmesh could not reach, per bot and zone:
    // key (botGuidLow << 32) | zoneId. Memory only (a restart forgets them).
    std::unordered_map<uint64_t, std::vector<FarmZoneTargetFailure>> farmZoneFailures;
};

StoreState& State()
{
    static StoreState s;
    return s;
}

std::set<std::string> const& RequiredColumns()
{
    static std::set<std::string> const cols = []()
    {
        std::set<std::string> s;
        for (size_t i = 0; i < StoreColumns::kCount; ++i)
            s.insert(StoreColumns::kSelect[i]);
        s.insert("ah_gold_spent");
        return s;
    }();
    return cols;
}

std::set<std::string> const& RequiredRefundColumns()
{
    static std::set<std::string> const cols = {
        "bot_guid", "guild_id", "gold_owed", "updated_at"
    };
    return cols;
}

bool EnsureSchema(StoreState& s)
{
    if (s.available)
        return true;
    // The giver's right arrived with 2026_11_27_02. A server whose updater did
    // not apply it keeps the whole order store (and every row still holding
    // guild gold) off until the file is applied by hand, so the module adds
    // the one column itself, asked from information_schema first exactly as
    // the migration does.
    if (TbCharStore::HasColumns(kOrderTable, { "bot_guid" }) &&
        !TbCharStore::HasColumns(kOrderTable, { "giver_can_withdraw" }))
    {
        TbCharStore::Execute(
            "ALTER TABLE `tortoise_bots_guild_order` ADD COLUMN `giver_can_withdraw` "
            "tinyint unsigned NOT NULL DEFAULT '0' AFTER `given`");
        TC_LOG_INFO("tortoisebots", "TortoiseBots: added `giver_can_withdraw` to `{}`", kOrderTable);
    }
    if (!TbCharStore::HasColumns(kOrderTable, RequiredColumns()))
    {
        if (!s.warned)
        {
            s.warned = true;
            TC_LOG_WARN("tortoisebots", "TortoiseBots: `{}` is missing or lacks columns; guild orders are disabled. Apply forever/sql/characters/2026_11_20_01_tb_guild_orders.sql.", kOrderTable);
        }
        return false;
    }
    s.available = true;
    return true;
}

bool EnsureRefundSchema(StoreState& s)
{
    if (s.refundAvailable)
        return true;
    if (!s.refundCreateTried)
    {
        s.refundCreateTried = true;
        TbCharStore::Execute(kRefundCreate);
    }
    if (!TbCharStore::HasColumns(kRefundTable, RequiredRefundColumns()))
    {
        if (!s.refundWarned)
        {
            s.refundWarned = true;
            TC_LOG_WARN("tortoisebots", "TortoiseBots: `{}` is missing or lacks columns; order replacement while guild gold is held will be refused. Apply forever/sql/characters/2026_11_27_01_tb_guild_order_refund.sql.", kRefundTable);
        }
        return false;
    }
    s.refundAvailable = true;
    return true;
}

std::set<std::string> const& RequiredRelistColumns()
{
    static std::set<std::string> const cols = {
        "bot_guid", "seq", "guild_id", "item_id", "count", "unit_price", "bid", "buyout",
        "deposit", "posted_at", "expires_at", "state", "claim_mail", "held_gold", "held_count"
    };
    return cols;
}

bool EnsureRelistSchema(StoreState& s)
{
    if (s.relistAvailable)
        return true;
    if (!s.relistCreateTried)
    {
        s.relistCreateTried = true;
        TbCharStore::Execute(kRelistCreate);
    }
    if (!TbCharStore::HasColumns(kRelistTable, RequiredRelistColumns()))
    {
        if (!s.relistWarned)
        {
            s.relistWarned = true;
            TC_LOG_WARN("tortoisebots", "TortoiseBots: `{}` is missing or lacks columns; a guild order's auction surplus is posted but its value is not tracked. Apply forever/sql/characters/2026_11_30_01_tb_guild_relist.sql.", kRelistTable);
        }
        return false;
    }
    s.relistAvailable = true;
    return true;
}

QueryResult GuildRefundQueryCompat(std::string const& sql);
QueryResult GuildRelistQueryCompat(std::string const& sql);

// Replace the in-memory ledger with the table's rows. An unreadable table
// leaves it empty: paying no debt is safe until the next load, paying a debt
// the table no longer has is not.
void ReloadRefundsLocked(StoreState& s)
{
    s.refunds.clear();
    if (!EnsureRefundSchema(s))
        return;
    std::string const sql =
        "SELECT `bot_guid`, `guild_id`, `gold_owed`, `updated_at` FROM `tortoise_bots_guild_order_refund`";
    QueryResult result = GuildRefundQueryCompat(sql);
    if (!result)
    {
        TC_LOG_WARN("tortoisebots", "TortoiseBots: the guild order refund ledger could not be re-read");
        return;
    }
    do
    {
        Field* fields = result->Fetch();
        RefundEntry entry;
        entry.botGuidLow = fields[0].GetUInt32();
        entry.guildId = fields[1].GetUInt32();
        entry.goldOwed = fields[2].GetUInt32();
        entry.updatedAt = fields[3].GetUInt64();
        if (entry.botGuidLow && entry.guildId && entry.goldOwed)
            s.refunds[RefundKey(entry.botGuidLow, entry.guildId)] = entry;
    } while (result->NextRow());
}

// Replace the in-memory ledger with the table's rows, oldest first per bot.
// An unreadable table leaves it empty: a posting whose row cannot be read is
// left to normal mail handling instead of settling against a guessed row.
void ReloadRelistsLocked(StoreState& s)
{
    s.relists.clear();
    if (!EnsureRelistSchema(s))
        return;
    std::string const sql =
        "SELECT `bot_guid`, `seq`, `guild_id`, `item_id`, `count`, `unit_price`, `bid`, `buyout`, "
        "`deposit`, `posted_at`, `expires_at`, `state`, `claim_mail`, `held_gold`, `held_count` "
        "FROM `tortoise_bots_guild_relist` ORDER BY `bot_guid`, `seq`";
    QueryResult result = GuildRelistQueryCompat(sql);
    if (!result)
    {
        TC_LOG_WARN("tortoisebots", "TortoiseBots: the guild relist ledger could not be re-read");
        return;
    }
    do
    {
        Field* fields = result->Fetch();
        RelistLedgerEntry entry;
        entry.botGuidLow = fields[0].GetUInt32();
        entry.seq = fields[1].GetUInt32();
        entry.guildId = fields[2].GetUInt32();
        entry.itemId = fields[3].GetUInt32();
        entry.count = fields[4].GetUInt32();
        entry.unitPrice = fields[5].GetUInt32();
        entry.bid = fields[6].GetUInt32();
        entry.buyout = fields[7].GetUInt32();
        entry.deposit = fields[8].GetUInt32();
        entry.postedAtSec = fields[9].GetUInt64();
        entry.expiresAtSec = fields[10].GetUInt64();
        entry.state = RelistStateFromDb(fields[11].GetUInt32());
        entry.claimMailId = fields[12].GetUInt32();
        entry.heldGold = fields[13].GetUInt32();
        entry.heldCount = fields[14].GetUInt32();
        if (entry.botGuidLow && entry.seq && entry.guildId && entry.itemId && entry.count)
            s.relists[entry.botGuidLow].push_back(entry);
    } while (result->NextRow());
    uint32_t total = 0;
    for (auto const& rows : s.relists)
        total += uint32_t(rows.second.size());
    TC_LOG_INFO("tortoisebots", "[W9] loaded {} guild relist row(s)", total);
}

QueryResult GuildOrderQueryCompat(std::string const& sql)
{
    std::string table;
    std::set<std::string> columns;
    if (!TbSqlNames::SelectNames(sql, table, columns) || table != kOrderTable)
    {
        TC_LOG_ERROR("tortoisebots", "TortoiseBots: guild order query refused: {}", sql);
        return QueryResult();
    }
    if (!TbCharStore::HasColumns(table, columns))
        return QueryResult();
    return TbCharStore::Query(sql);
}

QueryResult GuildRefundQueryCompat(std::string const& sql)
{
    std::string table;
    std::set<std::string> columns;
    if (!TbSqlNames::SelectNames(sql, table, columns) || table != kRefundTable)
    {
        TC_LOG_ERROR("tortoisebots", "TortoiseBots: guild order refund query refused: {}", sql);
        return QueryResult();
    }
    if (!TbCharStore::HasColumns(table, columns))
        return QueryResult();
    return TbCharStore::Query(sql);
}

QueryResult GuildRelistQueryCompat(std::string const& sql)
{
    std::string table;
    std::set<std::string> columns;
    if (!TbSqlNames::SelectNames(sql, table, columns) || table != kRelistTable)
    {
        TC_LOG_ERROR("tortoisebots", "TortoiseBots: guild relist query refused: {}", sql);
        return QueryResult();
    }
    if (!TbCharStore::HasColumns(table, columns))
        return QueryResult();
    return TbCharStore::Query(sql);
}

void ReserveAuctionGold(uint32_t botGuidLow)
{
    if (!botGuidLow)
        return;
    StoreState& s = State();
    std::lock_guard<std::mutex> lock(s.mutex);
    s.pendingAuctionGold.insert(botGuidLow);
}

void ReleaseAuctionGold(uint32_t botGuidLow)
{
    if (!botGuidLow)
        return;
    StoreState& s = State();
    std::lock_guard<std::mutex> lock(s.mutex);
    s.pendingAuctionGold.erase(botGuidLow);
}

std::string EscapeSql(std::string value)
{
    CharacterDatabase.EscapeString(value);
    return value;
}

constexpr float kW2MaxVisitDistYd = 300.0f;

Player* FindOnlineBot(uint32_t botGuidLow)
{
    if (!botGuidLow)
        return nullptr;
    Player* bot = ObjectAccessor::FindPlayer(ObjectGuid::Create<HighGuid::Player>(botGuidLow));
    if (!bot || !bot->IsInWorld() || !bot->FindMap())
        return nullptr;
    return bot;
}

std::string ItemLabel(uint32_t itemId)
{
    if (ItemTemplate const* tpl = sObjectMgr->GetItemTemplate(itemId))
        return tpl->GetName(LOCALE_enUS);
    return std::to_string(itemId);
}

std::string NeedItemsLabel(std::vector<NeedItem> const& items)
{
    std::string out;
    for (NeedItem const& item : items)
    {
        if (!item.itemId || !item.count)
            continue;
        if (!out.empty())
            out += ", ";
        out += std::to_string(item.count) + " " + ItemLabel(item.itemId);
    }
    return out;
}

void ClearNeedList(OrderRecord& record)
{
    record.needItems.clear();
    record.needWhispered = false;
    record.lastNeedWhisper.clear();
}

// Apply one craft tick's recipe view to the row: prune what arrived, merge
// what is newly blocked, park only when no other leg is left, and tell the
// giver once about items/counts he has not heard. Returns whether the row has
// to be written.
bool ApplyCraftSupplyReport(OrderRecord& record, CraftSupplyReport const& supply, Player* bot)
{
    if (!supply.evaluated || !bot)
        return false;

    NeedListUpdate const update = UpdateNeedList(record.needItems, supply.blocked, supply.sourceableLeft);
    bool dirty = false;
    if (update.changed)
    {
        record.needItems = update.items;
        dirty = true;
    }

    OrderState const wantedState = update.park ? OrderState::Waiting : OrderState::Working;
    OrderReason const wantedReason = update.park ? OrderReason::NeedItems : OrderReason::None;
    bool const onNeedRow = record.state == OrderState::Working ||
        (record.state == OrderState::Waiting && record.reason == OrderReason::NeedItems);
    if (onNeedRow && (record.state != wantedState || record.reason != wantedReason))
    {
        record.state = wantedState;
        record.reason = wantedReason;
        dirty = true;
    }
    if (update.park)
    {
        if (record.supplyStep != SupplyStep::Need || record.supplyReturnStep != SupplyStep::None ||
            record.supplyItemId || record.supplyCount || record.supplyGoldCount)
        {
            record.supplyStep = SupplyStep::Need;
            record.supplyReturnStep = SupplyStep::None;
            record.supplyItemId = 0;
            record.supplyCount = 0;
            record.supplyGoldCount = 0;
            dirty = true;
        }
    }
    else if (record.supplyStep == SupplyStep::Need)
    {
        record.supplyStep = SupplyStep::None;
        dirty = true;
    }

    bool const fresh = NeedListNeedsWhisper(record.lastNeedWhisper, record.needItems);
    bool const told = !fresh;
    if (record.needWhispered != told)
    {
        record.needWhispered = told;
        dirty = true;
    }
    if (fresh && NeedWhisperDue(record.state, record.reason, !record.needItems.empty(), record.needWhispered))
    {
        Player* giver = record.giverGuidLow
            ? ObjectAccessor::FindPlayer(ObjectGuid::Create<HighGuid::Player>(record.giverGuidLow))
            : nullptr;
        if (giver && giver != bot && giver->IsInWorld())
        {
            tbtext::Whisper(bot, giver, "tb_order_need_items",
                { ItemLabel(record.itemId), NeedItemsLabel(record.needItems) });
            record.needWhispered = true;
            record.lastNeedWhisper = NeedWhisperTokenUnion(record.lastNeedWhisper, record.needItems);
            dirty = true;
        }
    }
    return dirty;
}

// The right stored when the order was given no longer suffices on its own: a
// demotion or a departure between giving and the banker visit must stop the
// draw. The stored bit still gates rows written before the right was recorded.
bool GiverStillMayDraw(OrderRecord const& row)
{
    return row.giverCanWithdrawGold && GiverMayDrawGuildGold(row.guildId, row.giverGuidLow);
}

GameObject* FindNearestGameObjectByType(Player* bot, GameobjectTypes type, float maxDistYd)
{
    if (!bot || !bot->IsInWorld() || !bot->FindMap())
        return nullptr;
    std::list<GameObject*> objects;
    Trinity::GameObjectInRangeCheck check(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), maxDistYd, 0);
    Trinity::GameObjectListSearcher<Trinity::GameObjectInRangeCheck> searcher(bot, objects, check);
    Cell::VisitGridObjects(bot, searcher, maxDistYd);

    GameObject* best = nullptr;
    float bestDist = maxDistYd + 1.0f;
    uint32 const botZone = bot->GetZoneId();
    for (GameObject* go : objects)
    {
        if (!go || !go->isSpawned() || go->GetGoType() != type)
            continue;
        if (go->GetZoneId() != botZone)
            continue;
        float const d = bot->GetDistance(go);
        if (d <= maxDistYd && d < bestDist)
        {
            bestDist = d;
            best = go;
        }
    }
    return best;
}

Item* FindBagItemByEntry(Player* bot, uint32_t itemId)
{
    if (!bot || !itemId)
        return nullptr;
    Item* best = nullptr;
    auto checkItem = [&](Item* item)
    {
        if (!item || item->GetEntry() != itemId)
            return;
        if (!best || item->GetCount() < best->GetCount())
            best = item;
    };
    for (uint8_t slot = INVENTORY_SLOT_ITEM_START; slot < TortoiseBots::BackpackSlotEnd(bot); ++slot)
        checkItem(bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot));
    for (uint8_t bag = INVENTORY_SLOT_BAG_START; bag < INVENTORY_SLOT_BAG_END; ++bag)
    {
        if (Bag* pBag = bot->GetBagByPos(bag))
        {
            for (uint32_t slot = 0; slot < pBag->GetBagSize(); ++slot)
                checkItem(pBag->GetItemByPos(slot));
        }
    }
    return best;
}

// Items the order can hand over: the backpack and the bags' contents, never the bags the bot wears (GetItemCount counts those too,
// so a Linen Bag order was "done" while every bag was equipped).
uint32_t BagItemCount(Player* bot, uint32_t itemId)
{
    if (!bot || !itemId)
        return 0;
    uint32_t total = 0;
    auto add = [&](Item* item)
    {
        if (item && item->GetEntry() == itemId)
            total += item->GetCount();
    };
    for (uint8_t slot = INVENTORY_SLOT_ITEM_START; slot < TortoiseBots::BackpackSlotEnd(bot); ++slot)
        add(bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot));
    for (uint8_t bag = INVENTORY_SLOT_BAG_START; bag < INVENTORY_SLOT_BAG_END; ++bag)
        if (Bag* pBag = bot->GetBagByPos(bag))
            for (uint32_t slot = 0; slot < pBag->GetBagSize(); ++slot)
                add(pBag->GetItemByPos(slot));
    return total;
}

// One more of `itemId` fits: a free slot, or a stack of it that can grow.
// CanStoreNewItem also refuses on unique-count and other eligibility rules,
// which are not "bags full".
bool HasBagRoomForItem(Player* bot, uint32_t itemId)
{
    if (!bot || !itemId)
        return false;
    auto hasRoom = [&](Item* item) -> bool
    {
        return !item || (item->GetEntry() == itemId && item->GetCount() < item->GetMaxStackCount());
    };
    for (uint8_t slot = INVENTORY_SLOT_ITEM_START; slot < TortoiseBots::BackpackSlotEnd(bot); ++slot)
        if (hasRoom(bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot)))
            return true;
    for (uint8_t bagSlot = INVENTORY_SLOT_BAG_START; bagSlot < INVENTORY_SLOT_BAG_END; ++bagSlot)
        if (Bag* bag = bot->GetBagByPos(bagSlot))
            for (uint32_t slot = 0; slot < bag->GetBagSize(); ++slot)
                if (hasRoom(bag->GetItemByPos(slot)))
                    return true;
    return false;
}

// The order item in the mailbox: the second lane a giver's materials may
// arrive through. Returned/expired mail and cash-on-delivery mail are not
// stock (taking COD mail charges the bot, so the order never does).
uint32_t MailItemCount(Player* bot, uint32_t itemId)
{
    if (!bot || !itemId)
        return 0;
    uint32_t total = 0;
    for (tbhost::town::MailView const& mail : tbhost::town::GetMails(bot))
    {
        if (mail.state == 2 || mail.cod != 0)
            continue;
        for (auto const& [itemGuid, templateId] : mail.items)
            if (templateId == itemId)
            {
                Item* item = tbhost::town::GetMailItem(bot, itemGuid);
                total += item ? item->GetCount() : 1;
            }
    }
    return total;
}

// What the bot can already put toward a needed item: its bags plus its
// takeable mail. The count is a wake signal, not the delivery amount (the
// recipe walk counts the real shortfall).
uint32_t NeedHaveNow(Player* bot, uint32_t itemId)
{
    if (!bot || !itemId)
        return 0;
    return BagItemCount(bot, itemId) + MailItemCount(bot, itemId);
}

uint32_t NeedHaveAtCheck(NeedLane const& lane, uint32_t itemId)
{
    for (NeedItem const& item : lane.haveAtCheck)
        if (item.itemId == itemId)
            return item.count;
    return 0;
}

bool NeedLaneShouldRun(uint32_t botGuidLow, Player* bot, OrderRecord const& record, uint32_t nowMs)
{
    NeedLane lane;
    bool known = false;
    {
        StoreState& s = State();
        std::lock_guard<std::mutex> lock(s.mutex);
        auto const it = s.needLanes.find(botGuidLow);
        if (it != s.needLanes.end())
        {
            lane = it->second;
            known = lane.lastCheckMs != 0;
        }
    }
    if (!known || NeedLadderCheckDue(nowMs, lane.lastCheckMs))
        return true;
    // The giver may hand over the finished item instead of the listed
    // material: any growth of the target wakes the row too.
    if (NeedHaveNow(bot, record.itemId) > lane.targetHave)
        return true;
    for (NeedItem const& item : record.needItems)
        if (NeedHaveNow(bot, item.itemId) > NeedHaveAtCheck(lane, item.itemId))
            return true;
    return false;
}

void NoteNeedLaneCheck(uint32_t botGuidLow, Player* bot, OrderRecord const& record, uint32_t nowMs)
{
    StoreState& s = State();
    std::lock_guard<std::mutex> lock(s.mutex);
    NeedLane& lane = s.needLanes[botGuidLow];
    lane.lastCheckMs = nowMs ? nowMs : 1; // 0 is the "never checked" sentinel
    lane.targetHave = NeedHaveNow(bot, record.itemId);
    lane.haveAtCheck.clear();
    for (NeedItem const& item : record.needItems)
        lane.haveAtCheck.push_back({ item.itemId, NeedHaveNow(bot, item.itemId) });
}

void ClearNeedLane(uint32_t botGuidLow)
{
    StoreState& s = State();
    std::lock_guard<std::mutex> lock(s.mutex);
    s.needLanes.erase(botGuidLow);
}

// Guild bank stock of one item. The core keeps the tabs private, so the
// count comes from the two tables the core saves every change to; the schema
// is probed once, because the core aborts the world on a missing table.
uint32_t GuildBankItemCount(uint32_t guildId, uint32_t itemId)
{
    if (!guildId || !itemId || !sGuildMgr->GetGuildById(guildId))
        return 0;
    static bool const readable = TbCharStore::HasColumns("guild_bank_item", { "guildid", "item_guid" }) &&
        TbCharStore::HasColumns("item_instance", { "guid", "itemEntry", "count" });
    if (!readable)
        return 0;
    QueryResult result = TbCharStore::Query(Trinity::StringFormat(
        "SELECT SUM(`ii`.`count`) FROM `guild_bank_item` `gbi` "
        "INNER JOIN `item_instance` `ii` ON `ii`.`guid` = `gbi`.`item_guid` "
        "WHERE `gbi`.`guildid` = {} AND `ii`.`itemEntry` = {}",
        guildId, itemId));
    if (!result)
        return 0;
    Field* fields = result->Fetch();
    return fields ? fields[0].GetUInt32() : 0;
}

// The craft recipe's ticked reagents still short in the bot's bags and
// mailbox. Ticked materials are never sourced; this is the giver's share.
std::vector<NeedItem> TickedReagentShortfall(Player* bot, OrderRecord const& rec)
{
    std::vector<NeedItem> out;
    if (!bot || rec.type != OrderType::Craft || rec.bringItems.empty())
        return out;
    uint32_t const spellId = tbhost::prof::FindCraftSpellForItem(bot, rec.itemId);
    if (!spellId)
        return out;
    SpellInfo const* spell = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
    if (!spell)
        return out;
    for (uint32_t i = 0; i < MAX_SPELL_REAGENTS; ++i)
    {
        if (spell->Reagent[i] <= 0 || spell->ReagentCount[i] <= 0)
            continue;
        uint32_t const reagentId = uint32_t(spell->Reagent[i]);
        if (!BringListHas(rec.bringItems, reagentId))
            continue;
        uint32_t const need = uint32_t(spell->ReagentCount[i]);
        uint32_t const have = BagItemCount(bot, reagentId) + MailItemCount(bot, reagentId);
        if (have < need)
            out.push_back(NeedItem{ reagentId, need - have });
    }
    return out;
}

// A round that ends cant/noskill ends the keep with it: there is no stock
// target left to watch.
void DropKeep(OrderRecord& rec)
{
    if (!rec.keep)
        return;
    rec.keep = false;
    rec.stockTarget = 0;
}

// A keep round landed in the guild bank: watch the stock instead of ending.
// The next round is armed by TickGuildOrderWatches when the bank drops.
void StartKeepWatch(OrderRecord& rec, uint32_t nowMs)
{
    rec.state = OrderState::Stocked;
    rec.reason = OrderReason::None;
    rec.amount = rec.stockTarget;
    rec.delivered = 0;
    rec.reportedHave = rec.stockTarget;
    rec.reportedCarry = 0;
    rec.lastBankCheckMs = nowMs;
    rec.supplyStep = SupplyStep::None;
    rec.supplyReturnStep = SupplyStep::None;
    rec.supplyItemId = 0;
    rec.supplyCount = 0;
    rec.supplyGoldCount = 0;
    rec.needItems.clear();
}

class HostGatherCraftProvider final : public IGatherCraftProvider
{
    struct PendingStep
    {
        uint32_t itemId = 0;
        uint32_t beforeCount = 0;
        bool isCraft = false;
        bool isFish = false;
    };
    std::unordered_map<uint32_t, PendingStep> _pending;
    std::unordered_map<uint32_t, uint32_t> _pendingAhMail;

    static bool HasMailWithItem(Player* bot, uint32_t itemId, bool deliverableOnly = false)
    {
        if (!bot || !itemId)
            return false;
        time_t const now = std::time(nullptr);
        for (tbhost::town::MailView const& mv : tbhost::town::GetMails(bot))
        {
            for (auto const& [itemGuid, itemTemplate] : mv.items)
            {
                if (!guild_order_supply::MailOffersOrderItem(mv.state, mv.cod, itemTemplate, itemId))
                    continue;
                if (deliverableOnly && now < mv.deliverTime)
                    continue;
                return true;
            }
        }
        return false;
    }

    static bool HasDeliverableMailWithItem(Player* bot, uint32_t itemId)
    {
        return HasMailWithItem(bot, itemId, true);
    }

    // Walk to a mailbox and take every attachment of `mailItemId`. Returns
    // true when the call did something (walking or taking); `outCollected`
    // says an attachment reached the bags. `trackPending` keeps the pending
    // map of an auction delivery in step: the farm leg reads mail it never
    // ordered, so it passes false.
    bool TryCollectMailItem(Player* bot, uint32_t botGuidLow, uint32_t mailItemId, std::string& outReason,
        bool& outCollected, bool trackPending)
    {
        outCollected = false;
        if (!bot || !mailItemId)
        {
            if (trackPending)
                _pendingAhMail.erase(botGuidLow);
            return false;
        }
        time_t const now = std::time(nullptr);
        bool anyMatchingMail = false;
        bool anyDeliverable = false;
        for (tbhost::town::MailView const& mv : tbhost::town::GetMails(bot))
        {
            for (auto const& [itemGuid, itemTemplate] : mv.items)
            {
                if (!guild_order_supply::MailOffersOrderItem(mv.state, mv.cod, itemTemplate, mailItemId))
                    continue;
                anyMatchingMail = true;
                if (now >= mv.deliverTime)
                    anyDeliverable = true;
            }
        }
        if (!anyMatchingMail)
        {
            if (trackPending)
                _pendingAhMail.erase(botGuidLow);
            return false;
        }
        if (!anyDeliverable)
        {
            outReason = "walking";
            return true;
        }

        GameObject* mailbox = tbhost::town::FindNearestMailbox(bot);
        if (!mailbox)
            mailbox = tbhost::town::FindNearestMailbox(bot, kW2MaxVisitDistYd);
        if (!mailbox)
        {
            if (trackPending)
                _pendingAhMail.erase(botGuidLow);
            outReason = "cannot: travel";
            return true;
        }
        if (!bot->GetGameObjectIfCanInteractWith(mailbox->GetGUID(), GAMEOBJECT_TYPE_MAILBOX))
        {
            bot->GetMotionMaster()->MovePoint(0, mailbox->GetPositionX(), mailbox->GetPositionY(), mailbox->GetPositionZ());
            outReason = "walking";
            return true;
        }

        bool tookAny = false;
        for (tbhost::town::MailView const& mv : tbhost::town::GetMails(bot))
        {
            if (now < mv.deliverTime)
                continue;
            for (auto const& [itemGuid, itemTemplate] : mv.items)
            {
                if (!guild_order_supply::MailOffersOrderItem(mv.state, mv.cod, itemTemplate, mailItemId))
                    continue;
                if (tbhost::town::TakeMailItem(bot, mailbox->GetGUID(), mv.messageId, itemGuid))
                    tookAny = true;
            }
        }
        if (trackPending)
            _pendingAhMail.erase(botGuidLow);
        if (tookAny)
        {
            outCollected = true;
            outReason = "mail-collected";
            return true;
        }
        outReason = "mail-collect-failed";
        return true;
    }

    bool TryCollectPendingAhMail(Player* bot, uint32_t botGuidLow, uint32_t mailItemId, std::string& outReason,
        bool& outCollected)
    {
        return TryCollectMailItem(bot, botGuidLow, mailItemId, outReason, outCollected, true);
    }

    // Reads the outcome of the gather/craft/fish step started on an earlier
    // tick. nullopt: no step is open. Otherwise the step's own result.
    std::optional<bool> ResolvePendingStep(Player* bot, uint32_t botGuidLow, std::string& outReason)
    {
        auto it = _pending.find(botGuidLow);
        if (it == _pending.end())
            return std::nullopt;
        PendingStep const pending = it->second;
        _pending.erase(it);
        uint32_t const afterCount = BagItemCount(bot, pending.itemId);
        if (pending.isFish && tbhost::fishing::TakeCaught(bot))
        {
            outReason = "fishing";
            return true;
        }
        tbhost::craft_order::PendingStepOutcome const outcome =
            tbhost::craft_order::EvaluatePendingStep(pending.beforeCount, afterCount, pending.isCraft);
        outReason = outcome.reason;
        return outcome.ok;
    }

public:
    void ClearPending(uint32_t botGuidLow)
    {
        _pending.erase(botGuidLow);
        _pendingAhMail.erase(botGuidLow);
    }

    bool CanGather(uint32_t botGuidLow, uint32_t itemId) const override
    {
        Player* bot = FindOnlineBot(botGuidLow);
        return bot && (tbhost::prof::HasGatherableNodeInSight(bot, 150.0f, itemId) ||
            tbhost::fishing::CanFishOrder(bot, itemId));
    }

    bool CanCraft(uint32_t botGuidLow, uint32_t itemId) const override
    {
        Player* bot = FindOnlineBot(botGuidLow);
        // The recipe, not a cast that could start: a missing reagent is what
        // the craft leg sources.
        return bot && tbhost::prof::FindCraftRecipeForItem(bot, itemId) != 0;
    }

    bool StepGatherOrCraft(uint32_t botGuidLow, uint32_t itemId, uint32_t wantCount, std::string& outReason,
        bool hasGoldCap, uint32_t remainingCopper, CraftSupplyReport& outSupply,
        std::vector<uint32_t> const& bring = {}) override
    {
        Player* bot = FindOnlineBot(botGuidLow);
        if (!bot)
        {
            ClearPending(botGuidLow);
            outReason = "not-in-world";
            return false;
        }

        if (tbhost::prof::HasActiveErrand(bot))
        {
            outReason = tbhost::prof::ActiveErrandPhase(bot);
            return false;
        }

        if (std::optional<bool> const done = ResolvePendingStep(bot, botGuidLow, outReason))
        {
            ReleaseAuctionGold(botGuidLow);
            return *done;
        }

        if (auto mit = _pendingAhMail.find(botGuidLow); mit != _pendingAhMail.end())
        {
            bool collected = false;
            if (TryCollectPendingAhMail(bot, botGuidLow, mit->second, outReason, collected))
                return collected;
        }

        // A finished child's output sits in the guild bank: take it before
        // planning reagents, so the parent crafts on the same tick it has all
        // of them. A banker walk owns the tick.
        guild_order_sub::DeliveryPull const pull =
            guild_order_sub::CollectDeliveredSubOrderItems(bot, botGuidLow);
        if (pull == guild_order_sub::DeliveryPull::Walking)
        {
            outReason = "walking";
            return false;
        }
        if (pull == guild_order_sub::DeliveryPull::Collected)
        {
            outReason = "sub-collected";
            return false;
        }

        uint32_t const beforeCount = BagItemCount(bot, itemId);
        // The recipe, not a cast that could start: a missing reagent is what
        // this leg exists to source.
        if (uint32_t const spellId = tbhost::prof::FindCraftRecipeForItem(bot, itemId))
        {
            std::vector<uint32_t> const covered = guild_order_sub::CoveredSubOrderItems(
                botGuidLow, GameTime::GetGameTimeMS());
            auto isCovered = [&covered](uint32_t checkItemId)
            {
                return std::find(covered.begin(), covered.end(), checkItemId) != covered.end();
            };
            std::optional<OrderRecord> const parentRow = FindOrder(botGuidLow);
            auto onNeedList = [&parentRow](uint32_t checkItemId)
            {
                if (!parentRow)
                    return false;
                return std::any_of(parentRow->needItems.begin(), parentRow->needItems.end(),
                    [checkItemId](NeedItem const& need) { return need.itemId == checkItemId; });
            };
            auto hasAllReagents = [&](uint32_t checkSpellId) -> bool
            {
                SpellInfo const* csi = sSpellMgr->GetSpellInfo(checkSpellId, DIFFICULTY_NONE);
                if (!csi)
                    return false;
                for (uint32_t i = 0; i < MAX_SPELL_REAGENTS; ++i)
                {
                    if (csi->Reagent[i] > 0 && csi->ReagentCount[i] > 0)
                    {
                        if (BagItemCount(bot, uint32_t(csi->Reagent[i])) < uint32_t(csi->ReagentCount[i]))
                            return false;
                    }
                }
                return true;
            };

            if (SpellInfo const* si = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE))
            {
                std::optional<OrderRecord> const order = FindOrder(botGuidLow);
                bool bankLane = false;
                if (order && order->guildId && sPlayerbotAIConfig.guildOrderBankWithdraw &&
                    tbhost::guild::GetGuildId(bot) == order->guildId)
                {
                    uint32_t const nowMs = uint32_t(GameTime::GetGameTimeMS());
                    bankLane = !TortoiseBots::GuildOrders::BankLaneBlocked(
                        order->needBankDenied, nowMs, order->bankEmptyMs);
                }
                std::vector<tbhost::craft_order::ReagentRequirement> reqs;
                tbhost::craft_order::CraftAhBudget const ahBudget =
                    tbhost::craft_order::ResolveCraftAhBudget(hasGoldCap, remainingCopper);
                for (uint32_t i = 0; i < MAX_SPELL_REAGENTS; ++i)
                {
                    if (si->Reagent[i] <= 0 || si->ReagentCount[i] <= 0)
                        continue;
                    uint32_t const rId = uint32_t(si->Reagent[i]);
                    uint32_t const need = uint32_t(si->ReagentCount[i]);
                    uint32_t const have = BagItemCount(bot, rId);
                    if (have >= need)
                        guild_order_sub::ClearNeedItem(botGuidLow, rId);
                    if (have < need && HasMailWithItem(bot, rId))
                    {
                        _pendingAhMail[botGuidLow] = rId;
                        bool collected = false;
                        if (TryCollectPendingAhMail(bot, botGuidLow, rId, outReason, collected))
                            return collected;
                    }
                    tbhost::craft_order::ReagentRequirement r;
                    r.itemId = rId;
                    r.needPerCraft = need;
                    r.inBags = have;
                    r.ticked = BringListHas(bring, rId);
                    r.coveredBySub = isCovered(rId);
                    r.onNeedList = onNeedList(rId);
                    if (have < need && !r.ticked)
                    {
                        uint32_t const subSpell = tbhost::prof::FindCraftSpellForItem(bot, rId);
                        r.canCraftSub = (subSpell != 0 && hasAllReagents(subSpell));
                        r.canGather = tbhost::prof::HasGatherableNodeInSight(bot, 150.0f, rId);
                        r.canBuyAh = ahBudget.canBuy && AuctionBuy().CanBuyOnAuction(botGuidLow, rId, ahBudget.maxCopper);
                        r.canBank = bankLane && order &&
                            tbhost::guild::BankItemCount(order->guildId, rId) > 0;
                    }
                    reqs.push_back(r);
                }

                tbhost::craft_order::CraftReagentDecision rdec =
                    tbhost::craft_order::DecideCraftReagentStep(reqs, wantCount);
                if (rdec.action == tbhost::craft_order::CraftReagentAction::WithdrawBank && order)
                {
                    // The bank leg is tried first; a refusal (or no banker in
                    // reach) hands the tick back to the normal legs below.
                    bool walking = false;
                    bool const banked = TryWithdrawFromBank(bot, botGuidLow, *order, rdec.reagentItemId,
                        rdec.missingCount, outReason, walking);
                    if (walking)
                        return false;
                    if (banked)
                    {
                        ReleaseAuctionGold(botGuidLow);
                        return true;
                    }
                    for (tbhost::craft_order::ReagentRequirement& r : reqs)
                        r.canBank = false;
                    rdec = tbhost::craft_order::DecideCraftReagentStep(reqs, wantCount);
                }
                outSupply.evaluated = true;
                outSupply.blocked = rdec.blocked;
                outSupply.sourceableLeft = rdec.action != tbhost::craft_order::CraftReagentAction::WaitForSub;
                // The giver's ticked materials join the same list: they are short for the order and no leg may source them.
                for (tbhost::craft_order::TickedReagentNeed const& ticked : rdec.tickedNeed)
                    outSupply.blocked.push_back({ ticked.itemId, ticked.count });
                if (rdec.action == tbhost::craft_order::CraftReagentAction::NeedTicked)
                    outSupply.sourceableLeft = false;
                if (rdec.action == tbhost::craft_order::CraftReagentAction::CraftSub)
                {
                    ReleaseAuctionGold(botGuidLow);
                    uint32_t const subSpell = tbhost::prof::FindCraftSpellForItem(bot, rdec.reagentItemId);
                    std::string stateOut, detail;
                    if (subSpell && tbhost::prof::StartCraft(bot, subSpell, 1, 0, stateOut, detail))
                    {
                        _pending[botGuidLow] = { rdec.reagentItemId, BagItemCount(bot, rdec.reagentItemId), true };
                        outReason = "casting";
                        return false;
                    }
                    outReason = stateOut.empty() ? "craft-failed" : stateOut;
                    return false;
                }
                if (rdec.action == tbhost::craft_order::CraftReagentAction::Gather)
                {
                    ReleaseAuctionGold(botGuidLow);
                    std::string stateOut, detail;
                    if (tbhost::prof::StartGatherNearest(bot, 150.0f, 0, stateOut, detail, rdec.reagentItemId))
                    {
                        _pending[botGuidLow] = { rdec.reagentItemId, BagItemCount(bot, rdec.reagentItemId), false };
                        outReason = tbhost::prof::ActiveErrandPhase(bot);
                        return false;
                    }
                    outReason = stateOut.empty() ? "gather-failed" : stateOut;
                    return false;
                }
                if (rdec.action == tbhost::craft_order::CraftReagentAction::BuyAh)
                {
                    if (AuctionBuy().StepBuyOnAuction(botGuidLow, rdec.reagentItemId, rdec.missingCount, ahBudget.maxCopper, outReason))
                    {
                        _pendingAhMail[botGuidLow] = rdec.reagentItemId;
                        outReason = "walking";
                    }
                    return false;
                }
                if (rdec.action == tbhost::craft_order::CraftReagentAction::NeedTicked)
                {
                    ReleaseAuctionGold(botGuidLow);
                    outReason = "need-items";
                    return false;
                }
                if (rdec.action == tbhost::craft_order::CraftReagentAction::Delegate)
                {
                    uint32_t maxDepth = sPlayerbotAIConfig.guildOrderSubOrderDepth;
                    if (maxDepth < 1 || maxDepth > 16)
                        maxDepth = TortoiseBots::GuildOrders::kSubOrderDefaultDepth;
                    guild_order_sub::RequestResult const request = guild_order_sub::RequestSubOrder(
                        botGuidLow, rdec.reagentItemId, rdec.missingCount,
                        sPlayerbotAIConfig.guildOrderSubOrders, maxDepth, GameTime::GetGameTimeMS());
                    ReleaseAuctionGold(botGuidLow);
                    if (request == guild_order_sub::RequestResult::Covered ||
                        request == guild_order_sub::RequestResult::Queued)
                    {
                        guild_order_sub::SetParentWaitingSub(botGuidLow, rdec.reagentItemId,
                            rdec.missingCount);
                        // The child owns these materials now: drop them from the
                        // report so the parent's need list prunes them.
                        outSupply.blocked.clear();
                        for (tbhost::craft_order::TickedReagentNeed const& ticked : rdec.tickedNeed)
                            outSupply.blocked.push_back({ ticked.itemId, ticked.count });
                        outSupply.sourceableLeft = true;
                        outReason = "sub-order";
                        return false;
                    }
                    // Switched off, a branch at its depth limit, a loop, or a
                    // vanished parent: the material falls back to the need list.
                    guild_order_sub::NoteSubOrderFailed(botGuidLow, rdec.reagentItemId,
                        rdec.missingCount);
                    outSupply.sourceableLeft = false;
                    outReason = "sub-order-blocked";
                    return false;
                }
                if (rdec.action == tbhost::craft_order::CraftReagentAction::WaitForSub)
                {
                    ReleaseAuctionGold(botGuidLow);
                    outReason = "waiting-sub-order";
                    return false;
                }
            }

            ReleaseAuctionGold(botGuidLow);
            std::string stateOut, detail;
            if (tbhost::prof::StartCraft(bot, spellId, 1, 0, stateOut, detail))
            {
                _pending[botGuidLow] = { itemId, beforeCount, true };
                outReason = "casting";
                return false;
            }
            outReason = stateOut.empty() ? "craft-failed" : stateOut;
            return false;
        }

        ReleaseAuctionGold(botGuidLow);
        return StepFarmItem(bot, botGuidLow, itemId, outReason);
    }

    bool CanFarm(uint32_t botGuidLow, uint32_t itemId) const override
    {
        Player* bot = FindOnlineBot(botGuidLow);
        if (!bot)
            return false;
        // Mail counts only once it can be taken and a mailbox can be reached;
        // otherwise the order would wait on a fetch it cannot make instead of
        // ending its verdict.
        if (guild_order_supply::FarmDefersToMail(HasDeliverableMailWithItem(bot, itemId),
                tbhost::town::FindNearestMailbox(bot) || tbhost::town::FindNearestMailbox(bot, kW2MaxVisitDistYd)))
            return true;
        if (tbhost::prof::HasGatherableNodeInSight(bot, 150.0f, itemId) ||
            tbhost::fishing::CanFishOrder(bot, itemId))
            return true;
        // A node that does not grow here: the farm leg walks to the nearest
        // planned zone on the bot's continent instead of ending no-source.
        return tbhost::guild_order_farm::HasFarmPlan(bot, itemId);
    }

    bool StepFarm(uint32_t botGuidLow, uint32_t itemId, std::string& outReason) override
    {
        Player* bot = FindOnlineBot(botGuidLow);
        if (!bot)
        {
            ClearPending(botGuidLow);
            outReason = "not-in-world";
            return false;
        }
        if (tbhost::prof::HasActiveErrand(bot))
        {
            outReason = tbhost::prof::ActiveErrandPhase(bot);
            return false;
        }
        if (std::optional<bool> const done = ResolvePendingStep(bot, botGuidLow, outReason))
            return *done;
        return StepFarmItem(bot, botGuidLow, itemId, outReason);
    }

private:
    // Take the missing reagent from the guild bank. A banker within reach is
    // walked to (outWalking) and a refused tab keeps the bank lane off this
    // order for the retry window; both answers leave the normal legs to run
    // once the helper returns false. True with outReason "bank-withdraw" when
    // stock reached the bags.
    bool TryWithdrawFromBank(Player* bot, uint32_t botGuidLow, OrderRecord const& order, uint32_t itemId,
        uint32_t want, std::string& outReason, bool& outWalking)
    {
        outWalking = false;
        if (!want || !order.guildId || tbhost::guild::GetGuildId(bot) != order.guildId)
            return false;
        GameObject* banker = tbhost::guild::FindGuildBanker(bot, kW2MaxVisitDistYd);
        if (!banker)
        {
            outReason = "no-banker"; // the normal legs run here
            return false;
        }
        if (!bot->GetGameObjectIfCanInteractWith(banker->GetGUID(), GAMEOBJECT_TYPE_GUILD_BANK))
        {
            bot->GetMotionMaster()->MovePoint(0, banker->GetPositionX(), banker->GetPositionY(), banker->GetPositionZ());
            outReason = "walking";
            outWalking = true;
            return false;
        }

        std::vector<tbhost::guild::BankItemStack> const stacks = tbhost::guild::BankItemStacks(order.guildId, itemId);
        if (stacks.empty())
        {
            // The cached count outlived the stack: an empty look is not a
            // rank refusal, so the lane stays open and the normal legs run.
            outReason = "bank-empty";
            return false;
        }

        uint32_t moved = 0;
        uint32_t remaining = want;
        bool refused = false;
        for (tbhost::guild::BankItemStack const& stack : stacks)
        {
            if (!remaining)
                break;
            uint32_t const take = std::min(stack.count, remaining);
            std::string failReason;
            uint32_t const got = tbhost::guild::WithdrawItem(bot, banker->GetGUID(), stack.tabId, stack.slotId,
                itemId, take, &failReason);
            if (!got)
            {
                if (failReason == "bags-full")
                {
                    outReason = failReason;
                    break;
                }
                // This tab refused (rank right or daily slot budget). Another
                // stack may sit in a tab the rank can use, so try it before
                // the lane is called refused.
                refused = true;
                continue;
            }
            moved += got;
            remaining = got >= remaining ? 0 : remaining - got;
        }

        if (!moved)
        {
            if (!refused)
                return false;
            // One refusal keeps the bank lane off the order for the retry
            // window: one probe per ten minutes, never one per tick.
            uint32_t const nowMs = uint32_t(GameTime::GetGameTimeMS());
            if (std::optional<OrderRecord> row = FindOrder(botGuidLow))
            {
                row->needBankDenied = true;
                row->bankEmptyItemId = itemId;
                row->bankEmptyMs = nowMs;
                GiveOrder(*row);
            }
            outReason = "bank-denied";
            TC_LOG_INFO("tortoisebots", "[W9] bank-denied bot={} guild={} item={}: the tabs refused the withdraw; the normal legs run",
                bot->GetName(), order.guildId, itemId);
            return false;
        }
        // Stock reached the bags: a stale denial must not keep the rest of the
        // order off a lane that now works.
        if (order.needBankDenied || order.bankEmptyItemId)
        {
            if (std::optional<OrderRecord> row = FindOrder(botGuidLow))
            {
                row->needBankDenied = false;
                row->bankEmptyItemId = 0;
                row->bankEmptyMs = 0;
                GiveOrder(*row);
            }
        }
        outReason = "bank-withdraw";
        return true;
    }

    // The farm leg's whole supply: the mailbox, a fishing spot or a node in
    // sight. A farm order never crafts, never buys and never delegates.
    bool StepFarmItem(Player* bot, uint32_t botGuidLow, uint32_t itemId, std::string& outReason)
    {
        uint32_t const beforeCount = BagItemCount(bot, itemId);
        // Mail still in transit is not supply yet: waiting on it would park the
        // order for up to an hour, so the farm leg gathers instead.
        if (HasDeliverableMailWithItem(bot, itemId))
        {
            // The mailbox leg owns the bot while it lasts: a farm trip would
            // fight it for the same move.
            tbhost::guild_order_farm::ClearTrip(bot);
            bool collected = false;
            std::string mailReason;
            bool const touched = TryCollectMailItem(bot, botGuidLow, itemId, mailReason, collected, false);
            if (touched && collected)
            {
                outReason = mailReason;
                return true;
            }
            if (touched && mailReason == "walking")
            {
                outReason = mailReason;
                return false;
            }
            // No mailbox in reach right now: the farm leg gathers instead of
            // parking the order on mail it cannot fetch.
        }

        if (tbhost::fishing::CanFishOrder(bot, itemId))
        {
            tbhost::guild_order_farm::ClearTrip(bot);
            std::string fishReason;
            if (tbhost::fishing::StartOrderErrand(bot, itemId, fishReason))
            {
                _pending[botGuidLow] = { itemId, beforeCount, false, true };
                outReason = "fishing";
                return false;
            }
            // The item is fishing loot, not a node: do not fall through to
            // the gather search that cannot find it and would hide the reason.
            outReason = fishReason.empty() ? "no-water" : fishReason;
            return false;
        }

        std::string stateOut, detail;
        if (tbhost::prof::StartGatherNearest(bot, 150.0f, 0, stateOut, detail, itemId))
        {
            // A landed node serves the planned zone: the failed-search streak
            // starts over.
            TortoiseBots::GuildOrders::NoteSearchLanded(botGuidLow);
            _pending[botGuidLow] = { itemId, beforeCount, false };
            outReason = tbhost::prof::ActiveErrandPhase(bot);
            return false;
        }

        // No node in reach: walk to the planned farm zone (or the next spawn
        // point of the one the order already works).
        std::string travelReason;
        if (tbhost::guild_order_farm::StepTravel(bot, botGuidLow, itemId, travelReason))
        {
            outReason = "walking";
            return false;
        }
        outReason = travelReason.empty() ? "cannot: travel" : travelReason;
        return false;
    }
};

class HostAuctionBuyProvider final : public IAuctionBuyProvider
{
    struct GoldTopUpFailure
    {
        uint32_t auctionId = 0;
        uint64_t atMs = 0;
    };

    // One auction leg in progress. `legStartedMs` is the travel cap, started
    // when the leg opens; `reachStartedMs` is the 120 s reach clock, started
    // only once an auctioneer is in sight. Both clear when the bot reaches a
    // counter. `usedSinceCheck` lets the order tick close a leg the previous
    // tick did not use, which is what makes a new entry a new visit.
    struct LegVisit
    {
        uint32_t itemId = 0;
        uint32_t legStartedMs = 0;
        uint32_t reachStartedMs = 0;
        bool open = false;
        bool usedSinceCheck = false;
    };

    // Per bot, memory only: a restart starts a fresh round. The ledger rows
    // and the surplus the auction house is holding are the durable half.
    struct AuctionMemory
    {
        uint64_t roundCreatedAt = 0;
        std::unordered_map<uint32_t, AuctionLegCycle> cycles; // per reagent
        LegVisit visit;
        uint32_t relistItemId = 0;
        uint32_t relistCount = 0;
        uint32_t relistUnitPrice = 0;
    };

    enum class CounterResult : uint8_t
    {
        Reached,
        Walking,
        Unreachable,
    };

    // The reach clock starts once a counter is this close, not the moment the
    // 300 yd visit search finds the city's house.
    static constexpr float kAuctionCityYd = 100.0f;

    AuctionMemory& MemoryFor(uint32_t botGuidLow)
    {
        std::optional<OrderRecord> const row = FindOrder(botGuidLow);
        uint64_t const round = row ? row->createdAt : 0;
        AuctionMemory& mem = _memory[botGuidLow];
        if (mem.roundCreatedAt != round)
        {
            mem = AuctionMemory{};
            mem.roundCreatedAt = round;
        }
        return mem;
    }

    AuctionMemory const* FindMemory(uint32_t botGuidLow) const
    {
        auto const it = _memory.find(botGuidLow);
        return it != _memory.end() ? &it->second : nullptr;
    }

    static bool LegOpenFor(AuctionMemory const& mem, uint32_t itemId)
    {
        return mem.visit.open && mem.visit.itemId == itemId;
    }

    static AuctionLegCycle& CycleFor(AuctionMemory& mem, uint32_t itemId)
    {
        return mem.cycles[itemId];
    }

    // The leg is over: the ladder may try the reagent's counter once more,
    // and nothing is timed any further.
    static void CloseVisit(AuctionMemory& mem)
    {
        if (mem.visit.open)
            NoteAuctionLadderEnd(CycleFor(mem, mem.visit.itemId), mem.visit.itemId);
        mem.visit = LegVisit{};
    }

    // The hand-off cause goes on the order row under the auction leg, so
    // `.tb guildorder steps` names whether the counter was unreachable or had
    // nothing that fit.
    static void NoteAuctionHandoff(uint32_t botGuidLow, uint32_t itemId, OrderReason reason)
    {
        std::optional<OrderRecord> row = FindOrder(botGuidLow);
        if (!row || row->cancelled || row->state != OrderState::Working || row->reason == reason)
            return;
        row->reason = reason;
        row->supplyStep = SupplyStep::AuctionHouse;
        row->supplyItemId = itemId;
        GiveOrder(*row);
    }

    // The two clocks of the auction leg. A counter in interact range clears
    // them; a house in sight starts the reach clock; the travel cap bounds the
    // walk from the leg's entry.
    static CounterResult ReachCounter(Player* bot, AuctionMemory& mem, uint32_t nowMs,
        Creature*& auctioneer, std::string& outReason)
    {
        auctioneer = tbhost::ah::FindNearestFactionAuctioneer(bot, kW2MaxVisitDistYd);
        if (!auctioneer)
        {
            if (AuctionLegTravelCapped(mem.visit.legStartedMs, nowMs))
            {
                outReason = "noauctioneer";
                return CounterResult::Unreachable;
            }
            outReason = "cannot: travel";
            return CounterResult::Walking;
        }
        if (!tbhost::ah::NpcIfCanInteract(bot, auctioneer->GetGUID()))
        {
            if (bot->GetDistance(auctioneer) <= kAuctionCityYd && !mem.visit.reachStartedMs)
                mem.visit.reachStartedMs = nowMs;
            if (AuctionUnreachableElapsed(mem.visit.reachStartedMs, nowMs) ||
                AuctionLegTravelCapped(mem.visit.legStartedMs, nowMs))
            {
                outReason = "noauctioneer";
                return CounterResult::Unreachable;
            }
            bot->GetMotionMaster()->MovePoint(0, auctioneer->GetPositionX(), auctioneer->GetPositionY(),
                auctioneer->GetPositionZ());
            outReason = "walking";
            return CounterResult::Walking;
        }
        mem.visit.legStartedMs = 0;
        mem.visit.reachStartedMs = 0;
        mem.visit.usedSinceCheck = true;
        return CounterResult::Reached;
    }

    // Listings as the pick policy sees them. A commodity can be bought for
    // exactly the miss, so a listing that covers it is priced for the miss; a
    // plain item auction is bought whole and may leave a surplus.
    std::vector<AuctionListing> CandidatesFrom(Player* bot, uint32_t botGuidLow,
        std::vector<tbhost::ah::AhListingView> const& listings, uint32_t missing, uint32_t maxCopper,
        uint64_t drawable) const
    {
        std::vector<AuctionListing> out;
        for (tbhost::ah::AhListingView const& l : listings)
        {
            if (l.isOwn || l.unitPrice == 0 || !l.count)
                continue;
            uint64_t unit = l.unitPrice;
            uint32_t count = l.count;
            uint64_t buyout = l.buyoutPrice;
            if (l.isCommodity)
            {
                count = std::min<uint32_t>(l.count, missing);
                if (!count)
                    continue;
                buyout = l.unitPrice * uint64_t(count);
            }
            else
                unit = l.buyoutPrice / l.count;
            uint64_t const budget = SpendableFor(botGuidLow, bot, maxCopper, l.auctionId, drawable);
            if (buyout > budget)
                continue;
            uint64_t const ceiling = PriceCeiling(l.itemId);
            if (ceiling && unit > ceiling)
                continue;
            out.push_back(AuctionListing{ l.auctionId, l.itemId,
                uint32_t(std::min<uint64_t>(buyout, UINT32_MAX)), count });
        }
        return out;
    }

    static uint32_t LowestListingUnitPrice(Player* bot, Creature* auctioneer, uint32_t itemId)
    {
        uint32_t lowest = 0;
        for (tbhost::ah::AhListingView const& l : tbhost::ah::QueryMarketByItemId(bot, auctioneer, itemId))
        {
            if (!l.unitPrice || l.isOwn)
                continue;
            uint32_t const unit = uint32_t(std::min<uint64_t>(l.unitPrice, UINT32_MAX));
            if (!lowest || unit < lowest)
                lowest = unit;
        }
        return lowest;
    }

    // The listing a banker leg last failed for, and whether its cooldown still
    // runs: the rank right, the daily limit and the bank's balance do not
    // change tick to tick, so neither leg is worth repeating.
    uint32_t FailedAuctionId(uint32_t botGuidLow) const
    {
        auto const it = _goldTopUpFailed.find(botGuidLow);
        return it != _goldTopUpFailed.end() ? it->second.auctionId : 0;
    }

    bool GoldTopUpCooling(uint32_t botGuidLow) const
    {
        auto const it = _goldTopUpFailed.find(botGuidLow);
        return it != _goldTopUpFailed.end() &&
            guild_order_supply::BankTopUpCoolingDown(GameTime::GetGameTimeMS(), it->second.atMs);
    }

    // Guild gold the next banker visit could still add for this order: the cap
    // less what the bot already holds. The bank's balance and the daily limit
    // are the core's answer when the withdrawal runs.
    uint64_t GuildGoldDrawable(uint32_t botGuidLow, Player* bot) const
    {
        if (!sPlayerbotAIConfig.guildOrderBankGold)
            return 0;
        std::optional<OrderRecord> const row = FindOrder(botGuidLow);
        if (!row || row->cancelled || !row->guildId || row->guildId != bot->GetGuildId() ||
            !row->hasGoldCap || !GiverStillMayDraw(*row))
            return 0;
        bool const giverMayDraw = GiverStillMayDraw(*row);
        uint32_t const capLeft = guild_order_supply::OrderCapRemaining(row->hasGoldCap, row->goldCap,
            row->ahGoldSpent, row->guildGoldWithdrawn, row->guildGoldHeld);
        Guild* guild = sGuildMgr->GetGuildById(row->guildId);
        uint64_t const bankMoney = guild ? guild->GetBankMoney() : 0;
        return guild_order_supply::GuildGoldDrawableAmount(row->giverCanWithdrawGold,
            giverMayDraw, row->hasGoldCap, capLeft, row->guildGoldHeld, bankMoney);
    }

    // What a listing may cost: the purse plus what a banker trip could add for
    // it, never past the order's cap (0 maxCopper = no cap). A listing whose
    // banker leg already moved nothing gets the purse alone, and unrefunded
    // guild gold owed from an earlier order is kept out of the budget.
    uint64_t SpendableFor(uint32_t botGuidLow, Player* bot, uint32_t maxCopper, uint32_t auctionId,
        uint64_t drawable) const
    {
        bool const legSpent = auctionId != 0 && FailedAuctionId(botGuidLow) == auctionId;
        uint64_t const guildAdd = (drawable && !legSpent && !GoldTopUpCooling(botGuidLow)) ? drawable : 0;
        uint32_t const priorDebt = PendingGuildGoldRefund(botGuidLow, bot->GetGuildId());
        uint64_t const purse = bot->GetMoney();
        uint64_t const usablePurse = purse > priorDebt ? purse - priorDebt : 0;
        uint64_t spendable = usablePurse + guildAdd;
        if (maxCopper > 0)
            spendable = std::min<uint64_t>(spendable, maxCopper);
        return spendable;
    }

    // The highest unit price the order will pay: the item's market/vendor
    // reference, so an uncapped order never pays an absurd listing.
    static uint64_t PriceCeiling(uint32_t itemId)
    {
        ItemTemplate const* proto = sObjectMgr->GetItemTemplate(itemId);
        if (!proto)
            return 0;
        return ai::AhComputeMaxUnitPrice(tbhost::ah::UnitValue(proto), proto->GetBuyPrice(), proto->GetSellPrice());
    }

public:
    bool CanBuyOnAuction(uint32_t botGuidLow, uint32_t itemId, uint32_t maxCopper) const override
    {
        Player* bot = FindOnlineBot(botGuidLow);
        if (!bot)
            return false;
        // A surplus ready to relist needs the counter, not a listing: the trip
        // posts the stack the order already owns.
        AuctionMemory const* mem = FindMemory(botGuidLow);
        bool const relistPending = mem && mem->relistItemId == itemId && mem->relistCount;
        if (relistPending)
            return BagItemCount(bot, itemId) >= mem->relistCount;
        // A banker leg under way owns the tick: the auctioneer is out of reach
        // for the whole walk, so a precheck that asks the counter here would
        // turn the bot back before it ever resumed the leg. The leg ends on its
        // own trip budget (StepBuyOnAuction drops an ineligible one).
        if (HasBankerLeg(botGuidLow))
            return true;
        // A leg that is open keeps its visit; a closed one may only be tried
        // again while the reagent's cycle allows it.
        if (mem && !LegOpenFor(*mem, itemId))
        {
            auto const cycle = mem->cycles.find(itemId);
            if (cycle != mem->cycles.end() && !AuctionReentryAllowed(cycle->second, itemId))
                return false;
        }
        Creature* auctioneer = tbhost::ah::FindNearestFactionAuctioneer(bot, kW2MaxVisitDistYd);
        if (!auctioneer)
            return false;
        auto const listings = tbhost::ah::QueryMarketByItemId(bot, auctioneer, itemId);
        if (listings.empty())
            return false;
        // The probe asks whether one unit is affordable; the step itself buys
        // what the miss and the purse allow.
        uint64_t const drawable = GuildGoldDrawable(botGuidLow, bot);
        return !CandidatesFrom(bot, botGuidLow, listings, 1, maxCopper, drawable).empty();
    }

    bool StepBuyOnAuction(uint32_t botGuidLow, uint32_t itemId, uint32_t wantCount, uint32_t maxCopper, std::string& outReason) override
    {
        Player* bot = FindOnlineBot(botGuidLow);
        if (!bot)
        {
            ForgetBot(botGuidLow);
            ReleaseAuctionGold(botGuidLow);
            outReason = "not-in-world";
            return false;
        }
        AuctionMemory& mem = MemoryFor(botGuidLow);

        // The surplus of an oversized purchase is not supply: buy nothing more
        // of the item until the relist trip has posted what the order owns.
        if (mem.relistItemId == itemId && mem.relistCount)
        {
            ReleaseAuctionGold(botGuidLow);
            outReason = "walking";
            return false;
        }

        // A banker leg already under way keeps the tick: the auctioneer is out
        // of reach for the whole walk to the bank, so the check below would
        // turn the bot back before it ever withdrew. Its trip budget ends a
        // walk that cannot reach the bank, and the bot then returns to the
        // counter with its own purse.
        if (HasBankerLeg(botGuidLow))
        {
            std::optional<OrderRecord> const row = FindOrder(botGuidLow);
            if (!row || row->cancelled || !row->guildId || row->guildId != bot->GetGuildId() ||
                !row->hasGoldCap || !GiverStillMayDraw(*row) || !sPlayerbotAIConfig.guildOrderBankGold)
            {
                ForgetBankerLeg(botGuidLow);
                // A right or a cap that went away releases the purse: the
                // refund pass returns whatever the order already holds.
                ReleaseAuctionGold(botGuidLow);
            }
            else
            {
                uint32_t const capLeft = guild_order_supply::OrderCapRemaining(row->hasGoldCap,
                    row->goldCap, row->ahGoldSpent, row->guildGoldWithdrawn, row->guildGoldHeld);
                BankerLegTick const leg = ResumeBankerLeg(botGuidLow, bot, row->guildGoldHeld,
                    capLeft, GameTime::GetGameTimeMS());
                if (leg.result == BankerLegResult::Walking)
                {
                    if (row->guildGoldHeld > 0)
                        ReserveAuctionGold(botGuidLow);
                    outReason = "walking";
                    return false;
                }
                if (leg.result == BankerLegResult::Withdrawn &&
                    !NoteGuildGoldWithdrawn(botGuidLow, bot, leg.bankerGuid, leg.copper))
                {
                    NoteGoldTopUpFailed(botGuidLow, leg.auctionId);
                    outReason = "bank-record-failed";
                    return false;
                }
                else if (leg.result == BankerLegResult::GaveUp)
                    GiveUpBankerLeg(botGuidLow, leg.auctionId, leg.failedTrips, outReason);
                // Either way the auctioneer check below walks the bot back to
                // the counter before it buys.
            }
        }

        if (!wantCount)
        {
            CloseVisit(mem);
            ReleaseAuctionGold(botGuidLow);
            outReason = "done";
            return false;
        }

        // One visit per entry: a leg the previous tick did not use is over,
        // and the reagent's cycle only has two entries a round.
        if (!LegOpenFor(mem, itemId))
        {
            if (!AuctionReentryAllowed(CycleFor(mem, itemId), itemId))
            {
                outReason = "no-listing";
                return false;
            }
            NoteAuctionLegEntered(CycleFor(mem, itemId), itemId);
            mem.visit = LegVisit{};
            mem.visit.itemId = itemId;
            mem.visit.open = true;
            mem.visit.legStartedMs = uint32_t(GameTime::GetGameTimeMS());
        }
        // The leg is used by this tick whether it reached the counter or only
        // walked: the next tick must not mistake the walk for a finished leg.
        mem.visit.usedSinceCheck = true;

        Creature* auctioneer = nullptr;
        CounterResult const reach =
            ReachCounter(bot, mem, uint32_t(GameTime::GetGameTimeMS()), auctioneer, outReason);
        if (reach == CounterResult::Unreachable)
        {
            CloseVisit(mem);
            ReleaseAuctionGold(botGuidLow);
            NoteAuctionHandoff(botGuidLow, itemId, OrderReason::NoAuctioneer);
            return false;
        }
        if (reach == CounterResult::Walking)
        {
            if (auto const row = FindOrder(botGuidLow); row && row->guildGoldHeld > 0)
                ReserveAuctionGold(botGuidLow);
            return false;
        }

        std::vector<tbhost::ah::AhListingView> listings =
            tbhost::ah::QueryMarketByItemId(bot, auctioneer, itemId);
        if (listings.empty())
        {
            CloseVisit(mem);
            ReleaseAuctionGold(botGuidLow);
            NoteAuctionHandoff(botGuidLow, itemId, OrderReason::NoListing);
            outReason = "no-listing";
            return false;
        }

        // Guild gold funds the whole visit once: one banker trip, however many
        // listings the miss takes.
        {
            uint64_t const drawable = GuildGoldDrawable(botGuidLow, bot);
            std::vector<AuctionListing> const planned =
                CandidatesFrom(bot, botGuidLow, listings, wantCount, maxCopper, drawable);
            std::size_t const pick = PickAuctionListing(planned, wantCount);
            if (pick != kNoAuctionListing)
            {
                uint64_t const visitCost = PlannedAuctionVisitCost(planned, wantCount);
                if (visitCost && StepGuildGoldTopUp(botGuidLow, bot, planned[pick].auctionId,
                        uint32_t(std::min<uint64_t>(visitCost, UINT32_MAX)), outReason))
                    return false;
            }
        }

        bool boughtAny = false;
        uint32_t missing = wantCount;
        while (missing)
        {
            uint64_t const drawable = GuildGoldDrawable(botGuidLow, bot);
            std::vector<AuctionListing> const candidates =
                CandidatesFrom(bot, botGuidLow, listings, missing, maxCopper, drawable);
            std::size_t const pick = PickAuctionListing(candidates, missing);
            if (pick == kNoAuctionListing)
                break;
            AuctionListing const& best = candidates[pick];
            auto const viewIt = std::find_if(listings.begin(), listings.end(),
                [&best](tbhost::ah::AhListingView const& l) { return l.auctionId == best.auctionId; });
            if (viewIt == listings.end())
                break;
            tbhost::ah::AhListingView const view = *viewIt;

            uint32_t const units = view.isCommodity ? std::min<uint32_t>(best.count, missing) : best.count;
            uint64_t const moneyBefore = bot->GetMoney();
            std::string failReason;
            bool const ok = view.isCommodity
                ? tbhost::ah::BuyCommodity(bot, auctioneer, view.itemId, units, &failReason)
                : tbhost::ah::BuyItem(bot, auctioneer, view.auctionId, view.buyoutPrice, &failReason);
            if (!ok)
                break;

            // The order paid: guild gold in hand first, the rest own gold.
            uint64_t const after = bot->GetMoney();
            if (moneyBefore > after)
                RecordOrderPurchase(botGuidLow,
                    uint32_t(std::min<uint64_t>(moneyBefore - after, UINT32_MAX)));
            _goldTopUpFailed.erase(botGuidLow);
            boughtAny = true;

            uint32_t const surplus = BuySurplus(units, missing);
            if (surplus)
            {
                // A stack larger than the miss: the surplus goes back to the
                // counter once the bought stack is in the bags.
                mem.relistItemId = itemId;
                mem.relistCount = surplus;
                mem.relistUnitPrice = AuctionUnitPrice(
                    uint32_t(std::min<uint64_t>(view.buyoutPrice, UINT32_MAX)),
                    view.count ? view.count : 1);
            }
            missing = units >= missing ? 0 : missing - units;
            // One search per visit: the picks come off the same snapshot, so
            // a counter that had nothing cannot be camped with re-scans.
            listings.erase(viewIt);
            if (surplus)
                break;
        }

        // Any purchase is progress the caller collects by mail; a visit that
        // bought nothing is the counter's dead end, and the next entry needs
        // the cycle's leave.
        CloseVisit(mem);
        if (boughtAny)
        {
            outReason = "bought";
            return true;
        }
        ReleaseAuctionGold(botGuidLow);
        NoteAuctionHandoff(botGuidLow, itemId, OrderReason::NoListing);
        outReason = "no-affordable-listing";
        return false;
    }

    bool RelistReady(uint32_t botGuidLow, uint32_t& itemId, uint32_t& count) const override
    {
        Player* bot = FindOnlineBot(botGuidLow);
        if (!bot)
            return false;
        AuctionMemory const* mem = FindMemory(botGuidLow);
        if (!mem || !mem->relistItemId || !mem->relistCount ||
            BagItemCount(bot, mem->relistItemId) < mem->relistCount)
            return false;
        itemId = mem->relistItemId;
        count = mem->relistCount;
        return true;
    }

    bool StepRelistOnAuction(uint32_t botGuidLow, std::string& outReason) override
    {
        Player* bot = FindOnlineBot(botGuidLow);
        if (!bot)
        {
            ForgetBot(botGuidLow);
            outReason = "not-in-world";
            return false;
        }
        AuctionMemory& mem = MemoryFor(botGuidLow);
        if (!mem.relistItemId || !mem.relistCount)
        {
            outReason = "no-relist";
            return false;
        }
        uint32_t const itemId = mem.relistItemId;

        // A relist trip is the same purchase's bookkeeping, not a search of
        // the counter: it uses the leg's clocks but never counts a visit.
        if (!LegOpenFor(mem, itemId))
        {
            mem.visit = LegVisit{};
            mem.visit.itemId = itemId;
            mem.visit.open = true;
            mem.visit.legStartedMs = uint32_t(GameTime::GetGameTimeMS());
        }
        mem.visit.usedSinceCheck = true;

        Creature* auctioneer = nullptr;
        CounterResult const reach =
            ReachCounter(bot, mem, uint32_t(GameTime::GetGameTimeMS()), auctioneer, outReason);
        if (reach == CounterResult::Walking)
            return false;
        if (reach == CounterResult::Unreachable)
        {
            // The counter is out of reach: the surplus stays in the bags for
            // the order's delivery leftover path.
            CloseVisit(mem);
            mem.relistItemId = 0;
            mem.relistCount = 0;
            mem.relistUnitPrice = 0;
            NoteAuctionHandoff(botGuidLow, itemId, OrderReason::NoAuctioneer);
            return false;
        }

        auto dropRelist = [&mem, &outReason](char const* reason)
        {
            mem.relistItemId = 0;
            mem.relistCount = 0;
            mem.relistUnitPrice = 0;
            outReason = reason;
            return false;
        };
        Item* stack = FindBagItemByEntry(bot, itemId);
        if (!stack)
            return dropRelist("no-items");
        uint32_t const postCount = std::min<uint32_t>(mem.relistCount, stack->GetCount());
        if (!postCount)
            return dropRelist("no-items");

        uint32_t const unitPrice =
            RelistUnitPriceFromUnit(mem.relistUnitPrice, LowestListingUnitPrice(bot, auctioneer, itemId));
        uint32_t const buyout = RelistTotal(unitPrice, postCount);
        if (!buyout)
            return dropRelist("relist-price");
        uint32_t const deposit = uint32_t(std::min<uint64_t>(
            tbhost::ah::GetDeposit(bot, auctioneer, stack, postCount, kRelistDurationMinutes, true),
            UINT32_MAX));
        // The core scales the listing's run time by Rate.Auction.Time, so the
        // row's expiry has to follow the same clock for the expiry mail to
        // match. The deposit itself is charged on the unscaled run time.
        double const rate = sWorld ? double(sWorld->getRate(RATE_AUCTION_TIME)) : 1.0;
        uint32_t const durationSec = uint32_t(std::min<double>(
            double(kRelistDurationMinutes) * 60.0 * rate, double(UINT32_MAX)));

        std::string failReason;
        if (!tbhost::ah::PostCommodity(bot, auctioneer, stack, postCount, unitPrice,
                kRelistDurationMinutes, &failReason))
            return dropRelist(failReason.empty() ? "relist-failed" : failReason.c_str());

        NoteRelistPosted(botGuidLow, bot->GetGuildId(), itemId, postCount, unitPrice, 0, buyout,
            deposit, durationSec);
        mem.relistCount = postCount >= mem.relistCount ? 0 : mem.relistCount - postCount;
        if (!mem.relistCount) {
            mem.relistItemId = 0;
            mem.relistUnitPrice = 0;
        }
        CloseVisit(mem);
        outReason = "relisted";
        return true;
    }

    void NoteAuctionLegLeft(uint32_t botGuidLow) override
    {
        // Also starts a fresh cycle when the bot's order row was replaced: the
        // tick calls this before any probe, so a new order never inherits the
        // old round's spent visits.
        AuctionMemory& mem = MemoryFor(botGuidLow);
        if (mem.visit.open && !mem.visit.usedSinceCheck)
            CloseVisit(mem);
        mem.visit.usedSinceCheck = false;
    }

    void ForgetBot(uint32_t botGuidLow) override
    {
        _memory.erase(botGuidLow);
        _goldTopUpFailed.erase(botGuidLow);
    }

private:
    // One banker trip funds the visit from the guild bank: the guild pays
    // first, within the order's cap. True while the buy waits for the leg.
    bool StepGuildGoldTopUp(uint32_t botGuidLow, Player* bot, uint32_t auctionId, uint32_t plannedCost,
        std::string& outReason)
    {
        if (!sPlayerbotAIConfig.guildOrderBankGold || !plannedCost)
            return false;
        std::optional<OrderRecord> const row = FindOrder(botGuidLow);
        if (!row || row->cancelled || !row->guildId || row->guildId != bot->GetGuildId())
            return false;
        // Giving orders needs officer notes; spending the bank's gold needs the
        // giver's withdraw-gold right (held when the order was created and
        // still held now) and a gold= cap that bounds the bank's exposure.
        if (!guild_order_supply::GuildGoldFundsOrder(sPlayerbotAIConfig.guildOrderBankGold,
                row->giverCanWithdrawGold, GiverStillMayDraw(*row), row->hasGoldCap))
            return false;
        uint32_t const capLeft = guild_order_supply::OrderCapRemaining(row->hasGoldCap, row->goldCap,
            row->ahGoldSpent, row->guildGoldWithdrawn, row->guildGoldHeld);
        uint32_t const wanted = guild_order_supply::GuildGoldWithdrawPlan(plannedCost, row->guildGoldHeld, capLeft);
        if (!guild_order_supply::GuildGoldTopUpAllowed(auctionId, FailedAuctionId(botGuidLow), wanted,
                sPlayerbotAIConfig.guildOrderBankGold) || GoldTopUpCooling(botGuidLow))
            return false;

        BankerLegTick const leg = StartBankerLeg(botGuidLow, bot, auctionId, plannedCost,
            row->guildGoldHeld, capLeft, GameTime::GetGameTimeMS());
        if (leg.result == BankerLegResult::Walking)
        {
            if (row->guildGoldHeld > 0)
                ReserveAuctionGold(botGuidLow);
            outReason = "walking";
            return true;
        }
        if (leg.result == BankerLegResult::Withdrawn)
        {
            if (!NoteGuildGoldWithdrawn(botGuidLow, bot, leg.bankerGuid, leg.copper))
            {
                // The withdrawal is back in the bank or parked as a refund
                // debt: this listing buys with the purse alone.
                NoteGoldTopUpFailed(botGuidLow, auctionId);
                outReason = "bank-record-failed";
                return false;
            }
            outReason = "bank-gold";
            return true;
        }
        if (leg.result == BankerLegResult::GaveUp)
            GiveUpBankerLeg(botGuidLow, leg.auctionId, leg.failedTrips, outReason);
        return false;
    }

    // The banker leg spent its trip budget: the listing keeps its guild-gold
    // ban, the order says why, and the buy goes ahead with the bot's own gold.
    // Logged once per give-up.
    void GiveUpBankerLeg(uint32_t botGuidLow, uint32_t auctionId, uint32_t failedTrips,
        std::string& outReason)
    {
        NoteGoldTopUpFailed(botGuidLow, auctionId);
        if (std::optional<OrderRecord> row = FindOrder(botGuidLow);
            row && !row->cancelled && row->reason != OrderReason::BankDenied)
        {
            row->reason = OrderReason::BankDenied;
            GiveOrder(*row);
        }
        TC_LOG_WARN("tortoisebots", "[W9] bank-gold blocked bot={} listing={} trips={}: the order pays from its own purse",
            botGuidLow, auctionId, failedTrips);
        outReason = "bank-blocked";
    }

    void NoteGoldTopUpFailed(uint32_t botGuidLow, uint32_t auctionId)
    {
        _goldTopUpFailed[botGuidLow] = GoldTopUpFailure{ auctionId, GameTime::GetGameTimeMS() };
    }

    std::unordered_map<uint32_t, GoldTopUpFailure> _goldTopUpFailed;
    std::unordered_map<uint32_t, AuctionMemory> _memory;
};

class HostDeliveryProvider final : public IDeliveryProvider
{
    static uint32_t ResolveMailTarget(Player const* bot, uint64_t guildId, uint32_t giverGuidLow, std::string& outReason)
    {
        uint32_t const botGuidLow = bot->GetGUID().GetCounter();
        uint32_t const leaderLow = tbhost::guild::GetLeaderGuid(guildId).GetCounter();
        uint32_t const probeGuidLow = (giverGuidLow != 0 && giverGuidLow != botGuidLow) ? giverGuidLow : leaderLow;
        bool const targetIsBot = probeGuidLow != 0 &&
            TortoiseBots::BotMgr::Instance().IsBot(ObjectGuid::Create<HighGuid::Player>(probeGuidLow));
        tbhost::guild::MailRecipientDecision const dec =
            tbhost::guild::DecideMailRecipient(botGuidLow, giverGuidLow, leaderLow, targetIsBot, guildId);
        if (!dec.allowed)
        {
            outReason = dec.reason;
            return 0;
        }
        return dec.targetGuidLow;
    }

    static Item* SplitDeliveryStack(Player* bot, uint32_t itemId, Item* item, uint32_t missingCount, std::string& outReason)
    {
        tbhost::guild::DeliveryStackPlan const plan = tbhost::guild::PlanDeliveryStack(item->GetCount(), missingCount);
        if (plan.deliverCount == 0)
        {
            outReason = "done";
            return nullptr;
        }
        if (!plan.needSplit)
            return item;

        uint16 const srcPos = (uint16(item->GetBagSlot()) << 8) | item->GetSlot();
        auto trySlot = [&](uint8_t dstBag, uint8_t dstSlot) -> Item*
        {
            if (bot->GetItemByPos(dstBag, dstSlot))
                return nullptr;
            uint16 const dstPos = (uint16(dstBag) << 8) | dstSlot;
            bot->SplitItem(srcPos, dstPos, plan.splitCount);
            Item* split = bot->GetItemByPos(dstBag, dstSlot);
            if (split && split->GetEntry() == itemId && split->GetCount() == plan.splitCount)
                return split;
            return nullptr;
        };

        for (uint8_t slot = INVENTORY_SLOT_ITEM_START; slot < TortoiseBots::BackpackSlotEnd(bot); ++slot)
        {
            if (Item* split = trySlot(INVENTORY_SLOT_BAG_0, slot))
                return split;
        }
        for (uint8_t bag = INVENTORY_SLOT_BAG_START; bag < INVENTORY_SLOT_BAG_END; ++bag)
        {
            if (Bag* pBag = bot->GetBagByPos(bag))
            {
                for (uint32_t slot = 0; slot < pBag->GetBagSize(); ++slot)
                {
                    if (Item* split = trySlot(bag, static_cast<uint8_t>(slot)))
                        return split;
                }
            }
        }
        outReason = "bags-full";
        return nullptr;
    }

public:
    bool CanDeliverToBank(uint32_t botGuidLow, uint64_t guildId) const override
    {
        Player* bot = FindOnlineBot(botGuidLow);
        if (!bot || !guildId || tbhost::guild::GetGuildId(bot) != guildId)
            return false;
        return FindNearestGameObjectByType(bot, GAMEOBJECT_TYPE_GUILD_BANK, kW2MaxVisitDistYd) != nullptr;
    }

    bool CanDeliverByMail(uint32_t botGuidLow, uint32_t recipientGuidLow) const override
    {
        Player* bot = FindOnlineBot(botGuidLow);
        if (!bot)
            return false;
        uint64_t const guildId = tbhost::guild::GetGuildId(bot);
        std::string ignoreReason;
        if (!ResolveMailTarget(bot, guildId, recipientGuidLow, ignoreReason))
            return false;
        return tbhost::town::FindNearestMailbox(bot, kW2MaxVisitDistYd) != nullptr;
    }

    bool Deliver(uint32_t botGuidLow, uint64_t guildId, uint32_t recipientGuidLow, uint32_t itemId, uint32_t count, std::string& outReason) override
    {
        Player* bot = FindOnlineBot(botGuidLow);
        if (!bot)
        {
            outReason = "not-in-world";
            return false;
        }
        if (count == 0)
        {
            outReason = "done";
            return false;
        }
        Item* item = FindBagItemByEntry(bot, itemId);
        if (!item)
        {
            outReason = "no-items";
            return false;
        }
        Item* deliveryItem = SplitDeliveryStack(bot, itemId, item, count, outReason);
        if (!deliveryItem)
            return false;

        bool bankRefused = false;
        if (guildId != 0 && tbhost::guild::GetGuildId(bot) == guildId)
        if (GameObject* banker = FindNearestGameObjectByType(bot, GAMEOBJECT_TYPE_GUILD_BANK, kW2MaxVisitDistYd))
        {
            // Walk to the vault only when no mailbox can take the delivery where the bot stands: a guild without bank tabs (or a
            // vault the bot cannot reach) otherwise sent it walking to the bank every tick and the order never mailed.
            bool const mailHere = tbhost::town::FindNearestMailbox(bot) != nullptr;
            if (!bot->GetGameObjectIfCanInteractWith(banker->GetGUID(), GAMEOBJECT_TYPE_GUILD_BANK) && !mailHere)
            {
                bot->GetMotionMaster()->MovePoint(0, banker->GetPositionX(), banker->GetPositionY(), banker->GetPositionZ());
                outReason = "walking";
                return false;
            }
            for (uint8_t tab = 0; tab < kDeliveryTabCount && bot->GetGameObjectIfCanInteractWith(banker->GetGUID(), GAMEOBJECT_TYPE_GUILD_BANK); ++tab)
            {
                std::string failReason;
                if (tbhost::guild::DepositItem(bot, banker->GetGUID(), tab, deliveryItem, &failReason))
                {
                    outReason = "bank";
                    return true;
                }
                if (failReason == "bank-refused")
                    bankRefused = true;
            }
        }

        uint32_t const targetLow = ResolveMailTarget(bot, guildId, recipientGuidLow, outReason);
        if (!targetLow)
            return false;

        // A mailbox the core accepts right here wins; the far search can name one the bot never reaches (two spawns on one spot,
        // a box behind geometry), and walking to it every tick kept the bot from mailing at the box it stood at.
        GameObject* mailbox = tbhost::town::FindNearestMailbox(bot);
        if (!mailbox)
            mailbox = tbhost::town::FindNearestMailbox(bot, kW2MaxVisitDistYd);
        if (!mailbox)
        {
            outReason = "cannot: travel";
            return false;
        }
        if (!bot->GetGameObjectIfCanInteractWith(mailbox->GetGUID(), GAMEOBJECT_TYPE_MAILBOX))
        {
            bot->GetMotionMaster()->MovePoint(0, mailbox->GetPositionX(), mailbox->GetPositionY(), mailbox->GetPositionZ());
            outReason = "walking";
            return false;
        }

        std::string targetName;
        if (!sCharacterCache->GetCharacterNameByGuid(ObjectGuid::Create<HighGuid::Player>(targetLow), targetName))
        {
            outReason = "no-recipient";
            return false;
        }

        uint32_t const beforeCount = BagItemCount(bot, itemId);
        std::vector<ObjectGuid> attachments;
        attachments.push_back(deliveryItem->GetGUID());
        std::string failReason;
        if (!tbhost::guild::SendMail(bot, mailbox->GetGUID(), targetName, "Guild Order", "", 0, 0, attachments, &failReason))
        {
            outReason = failReason.empty() ? "mail-failed" : failReason;
            return false;
        }
        if (BagItemCount(bot, itemId) >= beforeCount)
        {
            outReason = "mail-refused";
            return false;
        }
        // Keep one reason on the row when the bank refused and the mail took
        // the stock; a plain mailbox delivery stays `mailed`.
        outReason = bankRefused ? "mailed-bank-denied" : "mailed";
        return true;
    }
};

HostGatherCraftProvider g_hostGatherCraft;
HostAuctionBuyProvider g_hostAuctionBuy;
HostDeliveryProvider g_hostDelivery;

IGatherCraftProvider* g_gatherCraft = &g_hostGatherCraft;
IAuctionBuyProvider* g_auctionBuy = &g_hostAuctionBuy;
IDeliveryProvider* g_delivery = &g_hostDelivery;

} // namespace

uint32_t BotBagItemCount(Player* bot, uint32_t itemId)
{
    return BagItemCount(bot, itemId);
}

namespace
{
// Every item a spawned shop sells for gold, and the ones some spawned shop
// sells in limited stock. Built once from the core's loaded vendor store: a
// farm order has nothing to gather for an item only shops supply. A template
// with no spawn sells nothing, and a currency or condition-gated row is not
// stock on every shop's shelf.
struct ShopStock
{
    std::unordered_set<uint32_t> sold;
    std::unordered_set<uint32_t> limited;
};

ShopStock const& ShopStockIndex()
{
    static ShopStock const stock = []()
    {
        ShopStock built;
        if (!sObjectMgr)
            return built;

        std::unordered_set<uint32_t> spawnedEntries;
        for (auto const& entry : sObjectMgr->GetAllCreatureData())
            spawnedEntries.insert(entry.second.id);

        for (uint32_t entry : spawnedEntries)
        {
            VendorItemData const* items = sObjectMgr->GetNpcVendorItemList(entry);
            if (!items)
                continue;
            for (VendorItem const& vendorItem : items->m_items)
            {
                if (!vendorItem.item)
                    continue;
                if (!guild_order_supply::VendorRowSellsForGold(vendorItem.Type == ITEM_VENDOR_TYPE_ITEM,
                        vendorItem.ExtendedCost, vendorItem.PlayerConditionId))
                    continue;
                built.sold.insert(vendorItem.item);
                if (vendorItem.maxcount > 0)
                    built.limited.insert(vendorItem.item);
            }
        }
        return built;
    }();
    return stock;
}
} // namespace

bool IsUnlimitedShopItem(uint32_t itemId)
{
    if (!itemId)
        return false;
    ShopStock const& stock = ShopStockIndex();
    return stock.sold.count(itemId) != 0 && stock.limited.count(itemId) == 0;
}

namespace
{
// One row of `tortoise_bots_guild_order` in the store's column order: the load
// and the read-back a reassignment uses before it trusts a write share it.
OrderRecord ParseOrderRow(Field* fields)
{
    OrderRecord record;
    record.botGuidLow = fields[StoreColumns::ColBotGuid].GetUInt32();
    record.guildId = fields[StoreColumns::ColGuildId].GetUInt32();
    record.giverGuidLow = fields[StoreColumns::ColGiverGuid].GetUInt32();
    record.parentBotGuidLow = fields[StoreColumns::ColParentBot].GetUInt32();
    record.rootGiverGuidLow = fields[StoreColumns::ColRootGiver].GetUInt32();
    ParseType(fields[StoreColumns::ColType].GetString(), record.type);
    record.itemId = fields[StoreColumns::ColItemId].GetUInt32();
    record.amount = fields[StoreColumns::ColAmount].GetUInt32();
    record.hours = fields[StoreColumns::ColHours].GetUInt32();
    record.delivered = fields[StoreColumns::ColDelivered].GetUInt32();
    ParseState(fields[StoreColumns::ColState].GetString(), record.state);
    ParseReason(fields[StoreColumns::ColReason].GetString(), record.reason);
    record.farmZoneId = fields[StoreColumns::ColFarmZone].GetUInt32();
    record.farmChance = static_cast<uint8_t>(fields[StoreColumns::ColFarmChance].GetUInt32());
    record.farmItemId = fields[StoreColumns::ColFarmItem].GetUInt32();
    record.zoneIndex = fields[StoreColumns::ColZoneIndex].GetUInt32();
    record.deathsInZone = fields[StoreColumns::ColDeathsInZone].GetUInt32();
    record.workedSinceNewItemSec = fields[StoreColumns::ColWorkedSec].GetUInt32();
    record.workedTotalSec = fields[StoreColumns::ColWorkedTotal].GetUInt32();
    record.workedNoGainSec = fields[StoreColumns::ColWorkedNoGain].GetUInt32();
    record.reportedHave = fields[StoreColumns::ColReported].GetUInt32();
    record.farmRest = fields[StoreColumns::ColFarmRest].GetUInt32() != 0;
    record.keep = fields[StoreColumns::ColKeep].GetUInt32() != 0;
    record.goldCap = fields[StoreColumns::ColGoldCap].GetUInt32();
    record.hasGoldCap = fields[StoreColumns::ColGoldCapSet].GetUInt32() != 0;
    record.guildGoldWithdrawn = fields[StoreColumns::ColGuildGoldWithdrawn].GetUInt32();
    record.guildGoldHeld = fields[StoreColumns::ColGuildGoldHeld].GetUInt32();
    record.cancelled = fields[StoreColumns::ColCancelled].GetUInt32() != 0;
    ParseSupplyStep(fields[StoreColumns::ColSupplyStep].GetString(), record.supplyStep);
    ParseSupplyStep(fields[StoreColumns::ColSupplyReturnStep].GetString(), record.supplyReturnStep);
    record.supplyItemId = fields[StoreColumns::ColSupplyItem].GetUInt32();
    record.supplyCount = fields[StoreColumns::ColSupplyCount].GetUInt32();
    record.supplyGoldCount = fields[StoreColumns::ColSupplyGoldCount].GetUInt32();
    record.needItems = ParseNeedItems(fields[StoreColumns::ColNeedItems].GetString());
    record.needWhispered = fields[StoreColumns::ColNeedWhispered].GetUInt32() != 0;
    record.lastNeedWhisper = fields[StoreColumns::ColLastNeedWhisper].GetString();
    record.needBankDenied = fields[StoreColumns::ColNeedBankDenied].GetUInt32() != 0;
    record.stockTarget = fields[StoreColumns::ColStockTarget].GetUInt32();
    record.lastBankCheckMs = fields[StoreColumns::ColLastBankCheck].GetUInt32();
    record.createdAt = fields[StoreColumns::ColCreatedAt].GetUInt64();
    record.updatedAt = fields[StoreColumns::ColUpdatedAt].GetUInt64();
    record.reportedCarry = fields[StoreColumns::ColCarried].GetUInt32();
    record.bringItems = ParseBringItemsToken(fields[StoreColumns::ColBring].GetString());
    record.given = ParseGivenItems(fields[StoreColumns::ColGiven].GetString());
    record.giverCanWithdrawGold = fields[StoreColumns::ColGiverCanWithdraw].GetUInt32() != 0;
    record.ahGoldSpent = fields[StoreColumns::kCount].GetUInt32();
    return record;
}
} // namespace

void LoadOrders()
{
    tbhost::guild_order_fish::LoadFishingSources();
    tbhost::guild_order_skin::LoadSkinSources();

    StoreState& s = State();
    std::lock_guard<std::mutex> lock(s.mutex);
    s.orders.clear();
    s.refunds.clear();
    s.pendingAuctionGold.clear();
    s.needLanes.clear();
    s.workClocks.clear();
    s.needCheckMs.clear();
    TortoiseBots::h3::guild_read::ForgetAllOrderHistory();
    s.loaded = true;
    s.available = false;
    s.refundAvailable = false;

    if (EnsureRefundSchema(s))
    {
        ReloadRefundsLocked(s);
        TC_LOG_INFO("tortoisebots", "[W9] loaded {} guild order refund(s)", uint32_t(s.refunds.size()));
    }

    ReloadRelistsLocked(s);

    if (!EnsureSchema(s))
        return;

    std::string const sql = "SELECT " + StoreColumns::SelectList() + ", `ah_gold_spent` FROM `tortoise_bots_guild_order`";
    QueryResult result = GuildOrderQueryCompat(sql);
    if (!result)
        return;

    do
    {
        OrderRecord record = ParseOrderRow(result->Fetch());
        if (record.botGuidLow && record.itemId && record.amount)
            s.orders[record.botGuidLow] = std::move(record);
    } while (result->NextRow());

    TC_LOG_INFO("tortoisebots", "[W9] loaded {} guild orders", uint32_t(s.orders.size()));
}

bool IsOrderStoreAvailable()
{
    StoreState& s = State();
    std::lock_guard<std::mutex> lock(s.mutex);
    if (!s.loaded)
        return EnsureSchema(s);
    return s.available;
}

std::optional<OrderRecord> FindOrder(uint32_t botGuidLow)
{
    StoreState& s = State();
    std::lock_guard<std::mutex> lock(s.mutex);
    auto const it = s.orders.find(botGuidLow);
    if (it == s.orders.end())
        return std::nullopt;
    return it->second;
}

bool HasOpenOrder(uint32_t botGuidLow)
{
    std::optional<OrderRecord> const order = FindOrder(botGuidLow);
    return order && !order->cancelled && !IsFinished(order->state);
}

void NoteBagsFull(uint32_t botGuidLow)
{
    std::optional<OrderRecord> record = FindOrder(botGuidLow);
    if (!record || IsFinished(record->state) || record->state == OrderState::Delivering)
        return;
    record->state = OrderState::Delivering;
    record->reason = OrderReason::BagsFull;
    record->supplyStep = SupplyStep::Deliver;
    record->supplyItemId = record->itemId;
    record->supplyCount = 0;
    record->supplyGoldCount = 0;
    GiveOrder(*record);
}

std::vector<OrderRecord> ListOrdersForGuild(uint32_t guildId)
{
    StoreState& s = State();
    std::lock_guard<std::mutex> lock(s.mutex);
    std::vector<OrderRecord> out;
    for (auto const& [_, rec] : s.orders)
    {
        if (rec.guildId == guildId && !rec.cancelled)
            out.push_back(rec);
    }
    // Addon rows are indented by their parent field: order the list root
    // first, each child directly after its own branch, so a reader sees the
    // tree without sorting it again.
    std::unordered_map<uint32_t, uint32_t> parentOf;
    parentOf.reserve(out.size());
    for (OrderRecord const& row : out)
        parentOf.emplace(row.botGuidLow, row.parentBotGuidLow);
    auto rootPath = [&](OrderRecord const& row)
    {
        std::vector<uint32_t> path{ row.botGuidLow };
        uint32_t current = row.parentBotGuidLow;
        for (size_t guard = 0; guard < 64 && current; ++guard)
        {
            path.push_back(current);
            auto const found = parentOf.find(current);
            if (found == parentOf.end())
                break;
            current = found->second;
        }
        std::reverse(path.begin(), path.end());
        return path;
    };
    std::sort(out.begin(), out.end(), [&](OrderRecord const& left, OrderRecord const& right)
    {
        std::vector<uint32_t> const leftPath = rootPath(left);
        std::vector<uint32_t> const rightPath = rootPath(right);
        if (leftPath != rightPath)
            return leftPath < rightPath;
        return left.botGuidLow < right.botGuidLow;
    });
    return out;
}

std::vector<OrderRecord> AllOrders()
{
    StoreState& s = State();
    std::lock_guard<std::mutex> lock(s.mutex);
    std::vector<OrderRecord> out;
    out.reserve(s.orders.size());
    for (auto const& [_, rec] : s.orders)
        out.push_back(rec);
    return out;
}

std::vector<OrderRecord> ChildOrders()
{
    StoreState& s = State();
    std::lock_guard<std::mutex> lock(s.mutex);
    std::vector<OrderRecord> out;
    for (auto const& [_, rec] : s.orders)
        if (rec.parentBotGuidLow)
            out.push_back(rec);
    return out;
}

namespace
{
std::string OrderUpsertSql(OrderRecord const& record)
{
    return Trinity::StringFormat(
        "REPLACE INTO `tortoise_bots_guild_order` ({}, `ah_gold_spent`) VALUES "
        "({}, {}, {}, {}, {}, '{}', {}, {}, {}, {}, '{}', '{}', {}, {}, {}, {}, {}, "
        "{}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, '{}', '{}', {}, {}, {}, '{}', {}, '{}', {}, {}, {}, "
        "{}, {}, {}, '{}', '{}', {}, {})",
        StoreColumns::SelectList(),
        record.botGuidLow, record.guildId, record.giverGuidLow, record.parentBotGuidLow, record.rootGiverGuidLow,
        TypeToken(record.type), record.itemId, record.amount, record.hours, record.delivered,
        StateToken(record.state), ReasonToken(record.reason),
        record.farmZoneId, uint32_t(record.farmChance), record.farmItemId, record.zoneIndex, record.deathsInZone,
        record.workedSinceNewItemSec, record.workedTotalSec, record.workedNoGainSec, record.reportedHave,
        record.farmRest ? 1u : 0u, record.keep ? 1u : 0u, record.goldCap, record.hasGoldCap ? 1u : 0u,
        record.guildGoldWithdrawn, record.guildGoldHeld, record.cancelled ? 1u : 0u,
        SupplyStepToken(record.supplyStep), SupplyStepToken(record.supplyReturnStep),
        record.supplyItemId, record.supplyCount, record.supplyGoldCount,
        EscapeSql(NeedItemsToken(record.needItems)), record.needWhispered ? 1u : 0u,
        EscapeSql(record.lastNeedWhisper), record.needBankDenied ? 1u : 0u,
        record.stockTarget, record.lastBankCheckMs,
        record.createdAt, record.updatedAt,
        record.reportedCarry, EscapeSql(BringItemsToken(record.bringItems)), EscapeSql(GivenItemsToken(record.given)),
        record.giverCanWithdrawGold ? 1u : 0u, record.ahGoldSpent);
}

// The row as the table has it now, or nothing when it is not readable. Only a
// synchronous write may be trusted this way: the caller just committed it.
std::optional<OrderRecord> ReadOrderRow(uint32_t botGuidLow)
{
    std::string const sql = "SELECT " + StoreColumns::SelectList() +
        ", `ah_gold_spent` FROM `tortoise_bots_guild_order` WHERE `bot_guid` = " + std::to_string(botGuidLow);
    QueryResult result = GuildOrderQueryCompat(sql);
    if (!result)
        return std::nullopt;
    OrderRecord record = ParseOrderRow(result->Fetch());
    if (record.botGuidLow != botGuidLow)
        return std::nullopt;
    return record;
}

std::optional<uint32_t> ReadRefundOwed(uint32_t botGuidLow, uint32_t guildId)
{
    std::string const sql = Trinity::StringFormat(
        "SELECT `bot_guid`, `guild_id`, `gold_owed`, `updated_at` FROM `tortoise_bots_guild_order_refund` "
        "WHERE `bot_guid` = {} AND `guild_id` = {}",
        botGuidLow, guildId);
    QueryResult result = GuildRefundQueryCompat(sql);
    if (!result)
        return std::nullopt;
    return result->Fetch()[2].GetUInt32();
}

bool SameNeedItems(std::vector<NeedItem> const& left, std::vector<NeedItem> const& right)
{
    if (left.size() != right.size())
        return false;
    for (size_t i = 0; i < left.size(); ++i)
        if (left[i].itemId != right[i].itemId || left[i].count != right[i].count)
            return false;
    return true;
}

// Everything the row carries, so a read-back row proves the write landed as
// sent rather than merely that some earlier row is still there.
bool SameStoredOrder(OrderRecord const& want, OrderRecord const& got)
{
    return got.botGuidLow == want.botGuidLow && got.guildId == want.guildId &&
        got.giverGuidLow == want.giverGuidLow && got.parentBotGuidLow == want.parentBotGuidLow &&
        got.rootGiverGuidLow == want.rootGiverGuidLow && got.type == want.type &&
        got.itemId == want.itemId && got.amount == want.amount && got.hours == want.hours &&
        got.delivered == want.delivered && got.state == want.state && got.reason == want.reason &&
        got.farmZoneId == want.farmZoneId && got.farmChance == want.farmChance &&
        got.farmItemId == want.farmItemId && got.zoneIndex == want.zoneIndex &&
        got.deathsInZone == want.deathsInZone &&
        got.workedSinceNewItemSec == want.workedSinceNewItemSec &&
        got.workedTotalSec == want.workedTotalSec && got.workedNoGainSec == want.workedNoGainSec &&
        got.reportedHave == want.reportedHave && got.farmRest == want.farmRest && got.keep == want.keep &&
        got.goldCap == want.goldCap && got.hasGoldCap == want.hasGoldCap &&
        got.guildGoldWithdrawn == want.guildGoldWithdrawn && got.guildGoldHeld == want.guildGoldHeld &&
        got.cancelled == want.cancelled && got.supplyStep == want.supplyStep &&
        got.supplyReturnStep == want.supplyReturnStep && got.supplyItemId == want.supplyItemId &&
        got.supplyCount == want.supplyCount && got.supplyGoldCount == want.supplyGoldCount &&
        SameNeedItems(got.needItems, want.needItems) && got.needWhispered == want.needWhispered &&
        got.lastNeedWhisper == want.lastNeedWhisper && got.needBankDenied == want.needBankDenied &&
        got.stockTarget == want.stockTarget && got.lastBankCheckMs == want.lastBankCheckMs &&
        got.createdAt == want.createdAt && got.updatedAt == want.updatedAt &&
        got.reportedCarry == want.reportedCarry && got.bringItems == want.bringItems &&
        SameNeedItems(got.given, want.given) && got.giverCanWithdrawGold == want.giverCanWithdrawGold &&
        got.ahGoldSpent == want.ahGoldSpent;
}

std::string OrderDeleteSql(uint32_t botGuidLow)
{
    return Trinity::StringFormat(
        "DELETE FROM `tortoise_bots_guild_order` WHERE `bot_guid` = {}", botGuidLow);
}

enum class RowPresence : uint8_t { Absent, Present, Unknown };

// Whether the table holds a row for this bot. A count answers 0 or 1 whenever
// the database answers at all, so a failed read is never taken for "no row"
// (an empty SELECT result cannot be told apart from a failed one).
RowPresence OrderRowPresence(uint32_t botGuidLow)
{
    std::string const sql = "SELECT COUNT(*) FROM `tortoise_bots_guild_order` WHERE `bot_guid` = " +
        std::to_string(botGuidLow);
    QueryResult result = GuildOrderQueryCompat(sql);
    if (!result)
        return RowPresence::Unknown;
    return result->Fetch()[0].GetUInt64() ? RowPresence::Present : RowPresence::Absent;
}

bool GiveOrderImpl(OrderRecord record)
{
    if (!record.botGuidLow || !record.itemId || !record.amount)
        return false;

    StoreState& s = State();
    std::lock_guard<std::mutex> lock(s.mutex);
    if (!EnsureSchema(s))
        return false;

    uint64_t const now = uint64_t(std::time(nullptr));
    bool replacing = false;
    uint32_t carryGuildId = 0;
    uint32_t carryGold = 0;
    if (auto const existingIt = s.orders.find(record.botGuidLow); existingIt != s.orders.end())
    {
        OrderRecord const& existing = existingIt->second;
        replacing = guild_order_supply::IsOrderReplacement(
            existing.createdAt, existing.itemId, uint8_t(existing.type), existing.guildId, existing.cancelled,
            record.createdAt, record.itemId, uint8_t(record.type), record.guildId, record.cancelled);
        if (replacing && existing.guildGoldHeld > 0)
        {
            if (!existing.guildId || !EnsureRefundSchema(s))
                return false;
            carryGuildId = existing.guildId;
            carryGold = existing.guildGoldHeld;
        }
    }

    if (!record.createdAt)
        record.createdAt = now;
    record.updatedAt = now;
    // Unspent guild gold outlives the order: the row parks as a refund stub
    // instead of disappearing, and the refund pass pays it from any banker
    // visit, then deletes the stub.
    if (IsFinished(record.state) && record.guildGoldHeld > 0)
        record.cancelled = true;

    // Every order row write runs synchronously on the caller's thread: a
    // queued row write could land after a later direct one, which is exactly
    // how a move the store confirmed could be undone by a stale snapshot.
    // The order tick writes a row at most once every few seconds.
    std::vector<std::string> statements;
    std::optional<RefundEntry> carryRefund;
    if (carryGold > 0)
    {
        uint64_t const key = RefundKey(record.botGuidLow, carryGuildId);
        uint32_t const currentOwed = s.refunds.count(key) ? s.refunds[key].goldOwed : 0u;
        uint32_t const nextOwed = (carryGold > UINT32_MAX - currentOwed) ? UINT32_MAX : (currentOwed + carryGold);
        statements.push_back(Trinity::StringFormat(
            "REPLACE INTO `tortoise_bots_guild_order_refund` (`bot_guid`, `guild_id`, `gold_owed`, `updated_at`) "
            "VALUES ({}, {}, {}, {})",
            record.botGuidLow, carryGuildId, nextOwed, now));
        carryRefund = RefundEntry{ record.botGuidLow, carryGuildId, nextOwed, now };
    }
    statements.push_back(OrderUpsertSql(record));
    TbCharStore::Transaction(statements);

    if (carryRefund)
    {
        s.refunds[RefundKey(carryRefund->botGuidLow, carryRefund->guildId)] = *carryRefund;
        TC_LOG_INFO("tortoisebots", "[W9] preserved guild gold debt on replace bot={} guild={} moved={} owed={}",
            carryRefund->botGuidLow, carryRefund->guildId, carryGold, carryRefund->goldOwed);
    }
    if (replacing)
        s.pendingAuctionGold.erase(record.botGuidLow);

    bool fresh = true;
    if (auto const existing = s.orders.find(record.botGuidLow); existing != s.orders.end())
    {
        fresh = existing->second.createdAt != record.createdAt ||
            existing->second.itemId != record.itemId || existing->second.type != record.type;
    }
    TortoiseBots::h3::guild_read::NoteOrderHistory(record, fresh);

    s.needLanes.erase(record.botGuidLow);
    s.orders[record.botGuidLow] = std::move(record);
    return true;
}

// The bot's row goes, in the same synchronous way as every other order row
// write of the store.
bool DeleteOrderRow(uint32_t botGuidLow)
{
    StoreState& s = State();
    std::lock_guard<std::mutex> lock(s.mutex);
    if (!EnsureSchema(s))
        return false;

    TbCharStore::Execute(OrderDeleteSql(botGuidLow));

    s.orders.erase(botGuidLow);
    s.pendingAuctionGold.erase(botGuidLow);
    s.needLanes.erase(botGuidLow);
    s.workClocks.erase(botGuidLow);
    s.needCheckMs.erase(botGuidLow);
    TortoiseBots::h3::guild_read::ForgetOrderHistory(botGuidLow);
    return true;
}

// The rows of a move as the table now has them, replacing only those keys in
// memory: a failed verification must not drop unrelated orders or their
// auction reservations. Caller holds the store lock.
void ReconcileMoveRowsLocked(StoreState& s, uint32_t destinationBotGuidLow, uint32_t sourceBotGuidLow,
    std::vector<OrderRecord> const& children, std::optional<RefundEntry> const& carryRefund)
{
    auto reconcileOrder = [&s](uint32_t botGuidLow)
    {
        RowPresence const presence = OrderRowPresence(botGuidLow);
        if (presence == RowPresence::Unknown)
            return;
        if (presence == RowPresence::Absent)
        {
            s.orders.erase(botGuidLow);
            TortoiseBots::h3::guild_read::ForgetOrderHistory(botGuidLow);
            return;
        }
        std::optional<OrderRecord> const row = ReadOrderRow(botGuidLow);
        if (!row)
            return;
        s.orders[botGuidLow] = *row;
        TortoiseBots::h3::guild_read::NoteOrderHistory(*row, false);
    };
    reconcileOrder(destinationBotGuidLow);
    reconcileOrder(sourceBotGuidLow);
    for (OrderRecord const& child : children)
        reconcileOrder(child.botGuidLow);

    if (!carryRefund)
        return;
    std::string const countSql = Trinity::StringFormat(
        "SELECT COUNT(*) FROM `tortoise_bots_guild_order_refund` WHERE `bot_guid` = {} AND `guild_id` = {}",
        carryRefund->botGuidLow, carryRefund->guildId);
    QueryResult const count = GuildRefundQueryCompat(countSql);
    if (!count)
        return;
    uint64_t const key = RefundKey(carryRefund->botGuidLow, carryRefund->guildId);
    if (!count->Fetch()[0].GetUInt64())
    {
        s.refunds.erase(key);
        return;
    }
    std::optional<uint32_t> const owed = ReadRefundOwed(carryRefund->botGuidLow, carryRefund->guildId);
    if (owed)
        s.refunds[key] = RefundEntry{ carryRefund->botGuidLow, carryRefund->guildId, *owed, carryRefund->updatedAt };
}
} // namespace

bool GiveOrder(OrderRecord record)
{
    return GiveOrderImpl(std::move(record));
}

MoveRowResult MoveOrderRow(OrderRecord destination, std::optional<OrderRecord> const& sourceStub,
    uint32_t sourceBotGuidLow, std::vector<OrderRecord> const& children)
{
    if (!destination.botGuidLow || !destination.itemId || !destination.amount || !sourceBotGuidLow ||
        destination.botGuidLow == sourceBotGuidLow)
        return MoveRowResult::Refused;

    StoreState& s = State();
    std::lock_guard<std::mutex> lock(s.mutex);
    if (!EnsureSchema(s))
        return MoveRowResult::Refused;

    uint64_t const now = uint64_t(std::time(nullptr));
    bool replacing = false;
    uint32_t carryGuildId = 0;
    uint32_t carryGold = 0;
    if (auto const existingIt = s.orders.find(destination.botGuidLow); existingIt != s.orders.end())
    {
        OrderRecord const& existing = existingIt->second;
        replacing = guild_order_supply::IsOrderReplacement(
            existing.createdAt, existing.itemId, uint8_t(existing.type), existing.guildId,
            existing.cancelled, destination.createdAt, destination.itemId, uint8_t(destination.type),
            destination.guildId, destination.cancelled);
        if (replacing && existing.guildGoldHeld > 0)
        {
            if (!existing.guildId || !EnsureRefundSchema(s))
                return MoveRowResult::Refused;
            carryGuildId = existing.guildId;
            carryGold = existing.guildGoldHeld;
        }
    }

    if (!destination.createdAt)
        destination.createdAt = now;
    destination.updatedAt = now;
    if (IsFinished(destination.state) && destination.guildGoldHeld > 0)
        destination.cancelled = true;

    std::vector<OrderRecord> childRows = children;
    for (OrderRecord& child : childRows)
        child.updatedAt = now;

    std::vector<std::string> statements;
    std::optional<RefundEntry> carryRefund;
    if (carryGold > 0)
    {
        uint64_t const key = RefundKey(destination.botGuidLow, carryGuildId);
        uint32_t const currentOwed = s.refunds.count(key) ? s.refunds[key].goldOwed : 0u;
        uint32_t const nextOwed = (carryGold > UINT32_MAX - currentOwed) ? UINT32_MAX : (currentOwed + carryGold);
        statements.push_back(Trinity::StringFormat(
            "REPLACE INTO `tortoise_bots_guild_order_refund` (`bot_guid`, `guild_id`, `gold_owed`, `updated_at`) "
            "VALUES ({}, {}, {}, {})",
            destination.botGuidLow, carryGuildId, nextOwed, now));
        carryRefund = RefundEntry{ destination.botGuidLow, carryGuildId, nextOwed, now };
    }
    statements.push_back(OrderUpsertSql(destination));
    // Grandchildren follow the moved row in the same write, so completion and
    // failure still resolve a parent however the write landed.
    for (OrderRecord const& child : childRows)
        statements.push_back(OrderUpsertSql(child));
    if (sourceStub)
        statements.push_back(OrderUpsertSql(*sourceStub));
    else
        statements.push_back(OrderDeleteSql(sourceBotGuidLow));

    TbCharStore::Transaction(statements);

    // Read back what was written. A row the database cannot answer for is not
    // "gone": a wrong guess here is an order that returns after a restart.
    auto rowsMatch = [&]() -> bool
    {
        std::optional<OrderRecord> const stored = ReadOrderRow(destination.botGuidLow);
        if (!stored || !SameStoredOrder(destination, *stored))
            return false;
        for (OrderRecord const& child : childRows)
        {
            std::optional<OrderRecord> const storedChild = ReadOrderRow(child.botGuidLow);
            if (!storedChild || !SameStoredOrder(child, *storedChild))
                return false;
        }
        if (sourceStub)
        {
            std::optional<OrderRecord> const storedSource = ReadOrderRow(sourceBotGuidLow);
            if (!storedSource || !SameStoredOrder(*sourceStub, *storedSource))
                return false;
        }
        else if (OrderRowPresence(sourceBotGuidLow) != RowPresence::Absent)
            return false;
        if (carryRefund)
        {
            std::optional<uint32_t> const owed = ReadRefundOwed(carryRefund->botGuidLow, carryRefund->guildId);
            if (!owed || *owed != carryRefund->goldOwed)
                return false;
        }
        return true;
    };

    if (!rowsMatch())
    {
        // The rows may have landed and only the read failed. Reconcile the
        // keys this move touched from the table (other orders and their
        // auction reservations stay as they are) and let a second read decide.
        TC_LOG_WARN("tortoisebots", "[W9] move bot={} -> bot={} could not be read back: reconciling its rows",
            sourceBotGuidLow, destination.botGuidLow);
        ReconcileMoveRowsLocked(s, destination.botGuidLow, sourceBotGuidLow, childRows, carryRefund);
        if (!rowsMatch())
        {
            TC_LOG_ERROR("tortoisebots", "[W9] move bot={} -> bot={} is unresolved: the affected rows were "
                "reconciled from the table", sourceBotGuidLow, destination.botGuidLow);
            return MoveRowResult::Unresolved;
        }
    }

    if (carryRefund)
    {
        s.refunds[RefundKey(carryRefund->botGuidLow, carryRefund->guildId)] = *carryRefund;
        TC_LOG_INFO("tortoisebots", "[W9] preserved guild gold debt on move bot={} guild={} moved={} owed={}",
            carryRefund->botGuidLow, carryRefund->guildId, carryGold, carryRefund->goldOwed);
    }
    if (replacing)
        s.pendingAuctionGold.erase(destination.botGuidLow);

    bool fresh = true;
    if (auto const existing = s.orders.find(destination.botGuidLow); existing != s.orders.end())
    {
        fresh = existing->second.createdAt != destination.createdAt ||
            existing->second.itemId != destination.itemId ||
            existing->second.type != destination.type;
    }
    TortoiseBots::h3::guild_read::NoteOrderHistory(destination, fresh);
    s.orders[destination.botGuidLow] = destination;

    for (OrderRecord const& child : childRows)
    {
        TortoiseBots::h3::guild_read::NoteOrderHistory(child, false);
        s.orders[child.botGuidLow] = child;
    }

    if (sourceStub)
    {
        TortoiseBots::h3::guild_read::NoteOrderHistory(*sourceStub, false);
        s.orders[sourceBotGuidLow] = *sourceStub;
    }
    else
    {
        s.orders.erase(sourceBotGuidLow);
        s.pendingAuctionGold.erase(sourceBotGuidLow);
        TortoiseBots::h3::guild_read::ForgetOrderHistory(sourceBotGuidLow);
    }
    return MoveRowResult::Moved;
}

void ForgetUnconfirmedMove(uint32_t destinationBotGuidLow, uint32_t sourceBotGuidLow,
    std::vector<OrderRecord> const& children)
{
    StoreState& s = State();
    std::lock_guard<std::mutex> lock(s.mutex);
    auto forget = [&s](uint32_t botGuidLow)
    {
        s.orders.erase(botGuidLow);
        s.pendingAuctionGold.erase(botGuidLow);
        TortoiseBots::h3::guild_read::ForgetOrderHistory(botGuidLow);
    };
    forget(destinationBotGuidLow);
    forget(sourceBotGuidLow);
    for (OrderRecord const& child : children)
        forget(child.botGuidLow);
    ReloadRefundsLocked(s);
    TC_LOG_ERROR("tortoisebots", "[W9] unconfirmed move bot={} -> bot={}: its rows stay off until the next load",
        sourceBotGuidLow, destinationBotGuidLow);
}

bool OrderRefundStoreAvailable()
{
    StoreState& s = State();
    std::lock_guard<std::mutex> lock(s.mutex);
    return EnsureRefundSchema(s);
}

bool GiverMayDrawGuildGold(uint32_t guildId, uint32_t giverGuidLow)
{
    if (!guildId || !giverGuidLow)
        return false;
    return tbhost::guild::HasAnyRankRight(guildId,
        ObjectGuid::Create<HighGuid::Player>(giverGuidLow), GR_RIGHT_WITHDRAW_GOLD);
}

bool CancelOrder(uint32_t botGuidLow)
{
    if (!botGuidLow)
        return false;
    ForgetBankerLeg(botGuidLow);
    // A parent takes its unfinished branch with it. A child that already
    // carries its share detaches into a plain delivery instead of losing it.
    guild_order_sub::CancelBranch(botGuidLow);
    guild_order_sub::ClearQueuedSubOrders(botGuidLow);

    std::optional<OrderRecord> heldGoldRow;
    {
        StoreState& s = State();
        std::lock_guard<std::mutex> lock(s.mutex);
        if (!EnsureSchema(s))
            return false;
        auto const it = s.orders.find(botGuidLow);
        if (it == s.orders.end())
            return false;
        if (it->second.guildGoldHeld > 0)
            heldGoldRow = it->second;
    }

    // Unspent guild gold outlives the order: cancelling parks the row as a
    // refund stub the refund pass pays at the next banker visit, instead of
    // dropping a debt the guild is still owed.
    if (heldGoldRow)
    {
        OrderRecord stub = *heldGoldRow;
        stub.cancelled = true;
        stub.state = OrderState::Working;
        stub.reason = OrderReason::None;
        stub.supplyStep = SupplyStep::None;
        stub.supplyReturnStep = SupplyStep::None;
        stub.supplyItemId = 0;
        stub.supplyCount = 0;
        stub.supplyGoldCount = 0;
        stub.needItems.clear();
        stub.needWhispered = false;
        stub.needBankDenied = false;
        stub.reportedHave = 0;
        return GiveOrder(stub);
    }
    return DeleteOrderRow(botGuidLow);
}

void ReserveGuildGoldForPurchase(uint32_t botGuidLow)
{
    ReserveAuctionGold(botGuidLow);
}

// The copper the bot holds but no order row can carry becomes a refund-ledger
// debt, so the guild gets it back at the next banker visit instead of the
// withdrawal vanishing with the row it could not update.
bool ParkGuildGoldRefund(uint32_t botGuidLow, uint32_t guildId, uint32_t copper)
{
    if (!botGuidLow || !guildId || !copper)
        return false;
    StoreState& s = State();
    std::lock_guard<std::mutex> lock(s.mutex);
    if (!EnsureRefundSchema(s))
        return false;

    uint64_t const key = RefundKey(botGuidLow, guildId);
    uint32_t const currentOwed = s.refunds.count(key) ? s.refunds[key].goldOwed : 0u;
    uint32_t const nextOwed = (copper > UINT32_MAX - currentOwed) ? UINT32_MAX : (currentOwed + copper);
    uint64_t const now = uint64_t(std::time(nullptr));
    TbCharStore::Execute(Trinity::StringFormat(
        "REPLACE INTO `tortoise_bots_guild_order_refund` (`bot_guid`, `guild_id`, `gold_owed`, `updated_at`) "
        "VALUES ({}, {}, {}, {})",
        botGuidLow, guildId, nextOwed, now));
    s.refunds[key] = RefundEntry{ botGuidLow, guildId, nextOwed, now };
    TC_LOG_WARN("tortoisebots", "[W9] parked guild gold debt bot={} guild={} copper={} owed={}",
        botGuidLow, guildId, copper, nextOwed);
    return true;
}

void RecordOrderPurchase(uint32_t botGuidLow, uint32_t copper)
{
    if (!botGuidLow || !copper)
        return;
    std::optional<OrderRecord> row = FindOrder(botGuidLow);
    if (!row)
        return;
    guild_order_supply::ApplyOrderPurchase(copper, row->guildGoldHeld, row->ahGoldSpent);
    GiveOrder(*row);
}

bool CanRefundOrderHeldGold(uint32_t botGuidLow)
{
    if (!botGuidLow)
        return false;
    StoreState& s = State();
    std::lock_guard<std::mutex> lock(s.mutex);
    auto const it = s.orders.find(botGuidLow);
    if (it == s.orders.end())
        return false;
    OrderRecord const& ord = it->second;
    bool const working = s.workingBots.count(botGuidLow) > 0;
    bool const pendingAh = s.pendingAuctionGold.count(botGuidLow) > 0;
    return guild_order_supply::RefundAllowedForOrder(
        true, ord.cancelled, IsFinished(ord.state), working, pendingAh);
}

uint32_t PendingGuildGoldRefund(uint32_t botGuidLow, uint32_t guildId)
{
    if (!botGuidLow || !guildId)
        return 0;
    StoreState& s = State();
    std::lock_guard<std::mutex> lock(s.mutex);
    auto const it = s.refunds.find(RefundKey(botGuidLow, guildId));
    return it != s.refunds.end() ? it->second.goldOwed : 0;
}

bool RecordGuildGoldRefunded(uint32_t botGuidLow, uint32_t guildId, uint32_t moved)
{
    if (!botGuidLow || !guildId || !moved)
        return false;
    StoreState& s = State();
    std::lock_guard<std::mutex> lock(s.mutex);
    uint64_t const key = RefundKey(botGuidLow, guildId);
    auto it = s.refunds.find(key);
    if (it == s.refunds.end() || it->second.goldOwed == 0)
        return false;
    if (!EnsureRefundSchema(s))
        return false;

    uint32_t const left = moved >= it->second.goldOwed ? 0 : (it->second.goldOwed - moved);
    uint64_t const now = uint64_t(std::time(nullptr));
    if (left == 0)
    {
        TbCharStore::Execute(Trinity::StringFormat(
            "DELETE FROM `tortoise_bots_guild_order_refund` WHERE `bot_guid` = {} AND `guild_id` = {}",
            botGuidLow, guildId));
    }
    else
    {
        TbCharStore::Execute(Trinity::StringFormat(
            "REPLACE INTO `tortoise_bots_guild_order_refund` (`bot_guid`, `guild_id`, `gold_owed`, `updated_at`) "
            "VALUES ({}, {}, {}, {})",
            botGuidLow, guildId, left, now));
    }

    if (left == 0)
        s.refunds.erase(it);
    else
    {
        it->second.goldOwed = left;
        it->second.updatedAt = now;
    }
    return true;
}

bool NoteRelistPosted(uint32_t botGuidLow, uint32_t guildId, uint32_t itemId, uint32_t count,
    uint32_t unitPrice, uint32_t bid, uint32_t buyout, uint32_t deposit, uint32_t durationSec)
{
    if (!botGuidLow || !guildId || !itemId || !count)
        return false;
    StoreState& s = State();
    std::lock_guard<std::mutex> lock(s.mutex);
    if (!EnsureRelistSchema(s))
        return false;

    RelistLedgerEntry entry;
    entry.botGuidLow = botGuidLow;
    entry.guildId = guildId;
    entry.itemId = itemId;
    entry.count = count;
    entry.unitPrice = unitPrice;
    entry.bid = bid;
    entry.buyout = buyout;
    entry.deposit = deposit;
    entry.postedAtSec = uint64_t(std::time(nullptr));
    entry.expiresAtSec = entry.postedAtSec + durationSec;
    std::vector<RelistLedgerEntry>& rows = s.relists[botGuidLow];
    entry.seq = 1;
    for (RelistLedgerEntry const& row : rows)
        if (row.seq >= entry.seq)
            entry.seq = row.seq + 1;

    TbCharStore::Execute(Trinity::StringFormat(
        "REPLACE INTO `tortoise_bots_guild_relist` (`bot_guid`, `seq`, `guild_id`, `item_id`, "
        "`count`, `unit_price`, `bid`, `buyout`, `deposit`, `posted_at`, `expires_at`, `state`, "
        "`claim_mail`, `held_gold`, `held_count`) "
        "VALUES ({}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, 0, 0, 0, 0)",
        entry.botGuidLow, entry.seq, entry.guildId, entry.itemId, entry.count, entry.unitPrice,
        entry.bid, entry.buyout, entry.deposit, uint32_t(entry.postedAtSec),
        uint32_t(entry.expiresAtSec)));
    rows.push_back(entry);
    TC_LOG_INFO("tortoisebots", "[W9] relist posted bot={} guild={} item={} count={} unit={} buyout={} deposit={}",
        botGuidLow, guildId, itemId, count, unitPrice, buyout, deposit);
    return true;
}

std::vector<RelistLedgerEntry> RelistEntries(uint32_t botGuidLow)
{
    StoreState& s = State();
    std::lock_guard<std::mutex> lock(s.mutex);
    auto const it = s.relists.find(botGuidLow);
    return it != s.relists.end() ? it->second : std::vector<RelistLedgerEntry>();
}

// One state change of a ledger row: the statement is issued before memory
// changes, so the table and the store never disagree about a claimed mail.
bool WriteRelistState(uint32_t botGuidLow, uint32_t seq, RelistState state, uint32_t mailId,
    uint32_t gold, uint32_t items)
{
    StoreState& s = State();
    std::lock_guard<std::mutex> lock(s.mutex);
    if (!EnsureRelistSchema(s))
        return false;
    auto const mapIt = s.relists.find(botGuidLow);
    if (mapIt == s.relists.end())
        return false;
    auto const rowIt = std::find_if(mapIt->second.begin(), mapIt->second.end(),
        [seq](RelistLedgerEntry const& row) { return row.seq == seq; });
    if (rowIt == mapIt->second.end())
        return false;
    TbCharStore::Execute(Trinity::StringFormat(
        "UPDATE `tortoise_bots_guild_relist` SET `state` = {}, `claim_mail` = {}, `held_gold` = {}, "
        "`held_count` = {} WHERE `bot_guid` = {} AND `seq` = {}",
        uint32_t(state), mailId, gold, items, botGuidLow, seq));
    rowIt->state = state;
    rowIt->claimMailId = mailId;
    rowIt->heldGold = gold;
    rowIt->heldCount = items;
    return true;
}

bool NoteRelistClaimed(uint32_t botGuidLow, uint32_t seq, uint32_t mailId, uint32_t gold,
    uint32_t items)
{
    if (!mailId)
        return false;
    return WriteRelistState(botGuidLow, seq, RelistState::Claimed, mailId, gold, items);
}

bool NoteRelistReceived(uint32_t botGuidLow, uint32_t seq, uint32_t gold, uint32_t items)
{
    return WriteRelistState(botGuidLow, seq, RelistState::Received, 0, gold, items);
}

bool SaveHostRelistRow(RelistLedgerEntry const& row)
{
    if (!row.botGuidLow || !row.seq)
        return false;
    StoreState& s = State();
    std::lock_guard<std::mutex> lock(s.mutex);
    if (!EnsureRelistSchema(s))
        return false;
    TbCharStore::Execute(Trinity::StringFormat(
        "REPLACE INTO `tortoise_bots_guild_relist` (`bot_guid`, `seq`, `guild_id`, `item_id`, "
        "`count`, `unit_price`, `bid`, `buyout`, `deposit`, `posted_at`, `expires_at`, `state`, "
        "`claim_mail`, `held_gold`, `held_count`) "
        "VALUES ({}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {})",
        row.botGuidLow, row.seq, row.guildId, row.itemId, row.count, row.unitPrice, row.bid,
        row.buyout, row.deposit, uint32_t(row.postedAtSec), uint32_t(row.expiresAtSec),
        uint32_t(row.state), row.claimMailId, row.heldGold, row.heldCount));
    std::vector<RelistLedgerEntry>& rows = s.relists[row.botGuidLow];
    auto const it = std::find_if(rows.begin(), rows.end(),
        [&row](RelistLedgerEntry const& existing) { return existing.seq == row.seq; });
    if (it == rows.end())
        rows.push_back(row);
    else
        *it = row;
    return true;
}

bool DeleteRelistRow(uint32_t botGuidLow, uint32_t seq)
{
    if (!botGuidLow || !seq)
        return false;
    StoreState& s = State();
    std::lock_guard<std::mutex> lock(s.mutex);
    if (!EnsureRelistSchema(s))
        return false;
    TbCharStore::Execute(Trinity::StringFormat(
        "DELETE FROM `tortoise_bots_guild_relist` WHERE `bot_guid` = {} AND `seq` = {}",
        botGuidLow, seq));
    auto const mapIt = s.relists.find(botGuidLow);
    if (mapIt == s.relists.end())
        return true;
    std::vector<RelistLedgerEntry>& rows = mapIt->second;
    rows.erase(std::remove_if(rows.begin(), rows.end(),
        [seq](RelistLedgerEntry const& row) { return row.seq == seq; }), rows.end());
    if (rows.empty())
        s.relists.erase(mapIt);
    return true;
}

std::vector<RelistLedgerEntry> RelistDeposits(uint32_t botGuidLow)
{
    StoreState& s = State();
    std::lock_guard<std::mutex> lock(s.mutex);
    std::vector<RelistLedgerEntry> due;
    auto const it = s.relists.find(botGuidLow);
    if (it == s.relists.end())
        return due;
    for (RelistLedgerEntry const& row : it->second)
        if (RelistNeedsDeposit(row))
            due.push_back(row);
    return due;
}

namespace
{
// The relist ledger's mail and banker scan cadence: the mail waits in the box
// for a while and a row for days, so five seconds is plenty.
constexpr uint64_t kRelistScanIntervalSec = 5;

std::unordered_map<uint32_t, uint64_t>& RelistScanTimes()
{
    static std::unordered_map<uint32_t, uint64_t> next;
    return next;
}

// The stack a returned relist put back in the bags. An expired listing returns
// the posted stack whole, so the largest stack of that item is the one the bank
// takes; a short one is left to the bot's own leftover handling.
Item* FindRelistBagStack(Player* bot, uint32_t itemId)
{
    Item* best = nullptr;
    auto consider = [&](Item* item)
    {
        if (!item || item->GetEntry() != itemId)
            return;
        if (!best || item->GetCount() > best->GetCount())
            best = item;
    };
    for (uint8_t slot = INVENTORY_SLOT_ITEM_START; slot < TortoiseBots::BackpackSlotEnd(bot); ++slot)
        consider(bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot));
    for (uint8_t bag = INVENTORY_SLOT_BAG_START; bag < INVENTORY_SLOT_BAG_END; ++bag)
        if (Bag* pBag = bot->GetBagByPos(bag))
            for (uint32_t slot = 0; slot < pBag->GetBagSize(); ++slot)
                consider(pBag->GetItemByPos(uint8_t(slot)));
    return best;
}

// One received ledger row paid at the banker: the reserve is written before
// the bank is asked, so a crash between the two loses the value rather than
// paying it twice. Whatever the bank refused goes back on the row.
void PayRelistRow(Player* bot, RelistLedgerEntry const& row, ObjectGuid const& bankerGuid)
{
    uint32_t const botGuidLow = bot->GetGUID().GetCounter();
    if (row.guildId != bot->GetGuildId())
    {
        // The bot left the row's guild: the value is not that guild's any more.
        DeleteRelistRow(botGuidLow, row.seq);
        return;
    }
    uint32_t gold = row.heldGold;
    if (uint64_t(gold) > bot->GetMoney())
        gold = uint32_t(bot->GetMoney());
    Item* stack = row.heldCount ? FindRelistBagStack(bot, row.itemId) : nullptr;
    // Only a whole returned stack is banked here; a short one is the bot's own
    // leftover to hand in with the order.
    uint32_t const items = (stack && stack->GetCount() <= row.heldCount) ? stack->GetCount() : 0;
    if (!gold && !items)
        return;

    RelistLedgerEntry reserved = row;
    reserved.heldGold -= gold;
    reserved.heldCount -= items;
    bool const reservedOk = RelistNeedsDeposit(reserved)
        ? SaveHostRelistRow(reserved) : DeleteRelistRow(botGuidLow, row.seq);
    if (!reservedOk)
        return;

    uint32_t paidGold = 0;
    if (gold)
    {
        uint64_t const before = bot->GetMoney();
        std::string failReason;
        if (tbhost::guild::DepositMoney(bot, bankerGuid, gold, &failReason))
        {
            uint64_t const after = bot->GetMoney();
            if (before > after)
                paidGold = uint32_t(std::min<uint64_t>(before - after, UINT32_MAX));
        }
    }
    uint32_t paidItems = 0;
    if (items && stack)
    {
        for (uint8_t tab = 0; tab < kDeliveryTabCount; ++tab)
        {
            std::string failReason;
            if (tbhost::guild::DepositItem(bot, bankerGuid, tab, stack, &failReason))
            {
                paidItems = items;
                break;
            }
        }
    }
    if (paidGold != gold || paidItems != items)
    {
        RelistLedgerEntry owed = row;
        owed.heldGold -= paidGold;
        owed.heldCount -= paidItems;
        if (RelistNeedsDeposit(owed))
            SaveHostRelistRow(owed);
        else
            DeleteRelistRow(botGuidLow, row.seq);
    }
    TC_LOG_INFO("tortoisebots", "[W9] relist bank bot={} guild={} item={} gold={} items={}",
        botGuidLow, row.guildId, row.itemId, paidGold, paidItems);
}
} // namespace

void TickRelistLedger(Player* bot)
{
    if (!bot || !bot->IsInWorld() || !bot->FindMap() || !bot->GetGuildId())
        return;
    uint32_t const botGuidLow = bot->GetGUID().GetCounter();
    std::vector<RelistLedgerEntry> const rows = RelistEntries(botGuidLow);
    if (rows.empty())
        return;
    if (bot->isDead() || bot->IsInCombat())
        return;
    uint64_t const nowSec = uint64_t(std::time(nullptr));
    uint64_t& nextScan = RelistScanTimes()[botGuidLow];
    if (nowSec < nextScan)
        return;
    nextScan = nowSec + kRelistScanIntervalSec;

    // A sale or an expiry notification is guild-funded value: settle it into
    // the bot's hands where it stands (the read never walks the bot). A row
    // whose mail was taken but not recorded also settles here, without mail.
    if (RelistClaimPending(rows) || !bot->GetMails().empty())
    {
        if (PlayerbotAI* botAI = PlayerbotAIStorage::Instance().GetAI(bot))
            ai::TakeRelistMail(botAI);
    }

    // Paying the guild back is the idle pass's errand: a working order owns the
    // bot's movement, and its own mailbox and banker steps come first.
    if (IsOrderWorking(botGuidLow))
        return;
    std::vector<RelistLedgerEntry> const due = RelistDeposits(botGuidLow);
    if (due.empty())
        return;
    GameObject* banker = tbhost::guild::FindGuildBanker(bot, kW2MaxVisitDistYd);
    if (!banker)
        return;
    if (!bot->GetGameObjectIfCanInteractWith(banker->GetGUID(), GAMEOBJECT_TYPE_GUILD_BANK))
    {
        bot->GetMotionMaster()->MovePoint(0, banker->GetPositionX(), banker->GetPositionY(),
            banker->GetPositionZ());
        return;
    }
    for (RelistLedgerEntry const& row : due)
        PayRelistRow(bot, row, banker->GetGUID());
}

IGatherCraftProvider& GatherCraft() { return *g_gatherCraft; }
IAuctionBuyProvider& AuctionBuy() { return *g_auctionBuy; }
IDeliveryProvider& Delivery() { return *g_delivery; }

void SetGatherCraftProvider(IGatherCraftProvider* provider) { g_gatherCraft = provider ? provider : &g_hostGatherCraft; }
void SetAuctionBuyProvider(IAuctionBuyProvider* provider) { g_auctionBuy = provider ? provider : &g_hostAuctionBuy; }
void SetDeliveryProvider(IDeliveryProvider* provider) { g_delivery = provider ? provider : &g_hostDelivery; }

void SetOrderWorking(uint32_t botGuidLow, bool working)
{
    if (!botGuidLow)
        return;
    {
        StoreState& s = State();
        std::lock_guard<std::mutex> lock(s.mutex);
        if (working)
        {
            s.workingBots.insert(botGuidLow);
            s.tickThrottle.erase(botGuidLow);
        }
        else
        {
            s.workingBots.erase(botGuidLow);
            s.pendingAuctionGold.erase(botGuidLow);
        }
    }
    // An order that starts, stops or is replaced must not keep the previous
    // farm trip's travel target: the new leg plans its own zone.
    if (Player* bot = ObjectAccessor::FindPlayer(ObjectGuid::Create<HighGuid::Player>(botGuidLow)))
        tbhost::guild_order_farm::ClearTrip(bot);
}

void OnBotLogout(uint32_t botGuidLow)
{
    if (!botGuidLow)
        return;
    DisenchantForgetBot(botGuidLow);
    ForgetGuildOrderQueueSession(botGuidLow);
    ForgetEnchantOrder(botGuidLow);
    ForgetBankerLeg(botGuidLow);
    g_hostAuctionBuy.ForgetBot(botGuidLow);
    tbhost::guild_order_farm::ForgetTrip(botGuidLow);
    g_hostGatherCraft.ClearPending(botGuidLow);
    StoreState& s = State();
    std::lock_guard<std::mutex> lock(s.mutex);
    s.workingBots.erase(botGuidLow);
    s.pendingAuctionGold.erase(botGuidLow);
    s.workClocks.erase(botGuidLow);
    s.needCheckMs.erase(botGuidLow);
    s.tickThrottle.erase(botGuidLow);
    s.needLanes.erase(botGuidLow);
}

bool IsOrderWorking(uint32_t botGuidLow)
{
    StoreState& s = State();
    std::lock_guard<std::mutex> lock(s.mutex);
    return s.workingBots.count(botGuidLow) > 0;
}

bool IsItemNeededByGuildOrder(uint64_t guildId, uint32_t itemId)
{
    if (!guildId || !itemId)
        return false;
    auto const orders = ListOrdersForGuild(uint32_t(guildId));
    for (auto const& o : orders)
    {
        if (o.cancelled || o.state == OrderState::Done || o.state == OrderState::Mailed)
            continue;
        if (o.itemId == itemId)
            return true;
        if (o.type == OrderType::Craft && tbhost::prof::IsReagentForItem(o.itemId, itemId))
            return true;
        if (o.type == OrderType::Enchant && IsEnchantReagent(o.itemId, itemId))
            return true;
        for (auto const& ni : o.needItems)
        {
            if (ni.itemId == itemId)
                return true;
        }
    }
    return false;
}

void TickBotOrder(Player* bot)
{
    if (!bot || !bot->IsInWorld() || !bot->FindMap())
        return;
    uint32_t const botGuidLow = bot->GetGUID().GetCounter();
    if (!IsOrderWorking(botGuidLow))
        return;

    uint64_t const nowMs = GameTime::GetGameTimeMS();
    {
        StoreState& s = State();
        std::lock_guard<std::mutex> lock(s.mutex);
        auto const it = s.tickThrottle.find(botGuidLow);
        if (it != s.tickThrottle.end() && !it->second.ShouldRun(nowMs))
            return;
    }

    auto ordOpt = FindOrder(botGuidLow);
    if (!ordOpt || ordOpt->cancelled || IsFinished(ordOpt->state))
    {
        SetOrderWorking(botGuidLow, false);
        return;
    }

    OrderRecord rec = *ordOpt;
    // A leg the previous tick did not use is over: this tick's entry, if any,
    // is a fresh visit. Runs before the source choice so a craft or farm tick
    // ends the auction leg.
    AuctionBuy().NoteAuctionLegLeft(botGuidLow);
    if (rec.type == OrderType::Enchant)
        return; // TickEnchantOrder owns this row: its itemId is a spell
    auto recordTick = [&](bool succeeded, bool inProgress, std::string const& failReason) -> bool
    {
        StoreState& s = State();
        std::lock_guard<std::mutex> lock(s.mutex);
        return s.tickThrottle[botGuidLow].RecordResult(nowMs, succeeded, inProgress, failReason);
    };
    // A parked need row only wakes for a delivery or the policy's slow ladder
    // backstop. The full recipe walk scans nodes and reads the auction house,
    // so it must not run on every idle tick.
    bool const parkedNeed = rec.type == OrderType::Craft && rec.state == OrderState::Waiting &&
        rec.reason == OrderReason::NeedItems && !rec.needItems.empty();
    if (parkedNeed && !NeedLaneShouldRun(botGuidLow, bot, rec, uint32_t(nowMs)))
    {
        recordTick(false, true, "need-items");
        return;
    }
    // The farm time ran out with stock in the bags: hand it in before the
    // row ends cant/timeout. Normal stepping would start sourcing again
    // because the amount is not reached yet.
    if (rec.state == OrderState::Delivering && rec.reason == OrderReason::Timeout)
    {
        uint32_t const inBags = BagItemCount(bot, rec.itemId);
        uint32_t const missing = (rec.amount > rec.delivered) ? (rec.amount - rec.delivered) : 0u;
        if (missing == 0)
        {
            ClearNeedList(rec);
            if (KeepWatchesBank(rec.keep, rec.stockTarget))
                StartKeepWatch(rec, uint32_t(nowMs));
            else
            {
                rec.state = OrderState::Done;
                rec.reason = OrderReason::None;
            }
            GiveOrder(rec);
            SetOrderWorking(botGuidLow, false);
            return;
        }
        if (inBags == 0 && rec.delivered == 0)
        {
            rec.state = OrderState::Cant;
            rec.reason = OrderReason::Timeout;
            DropKeep(rec);
            ClearNeedList(rec);
            GiveOrder(rec);
            SetOrderWorking(botGuidLow, false);
            TC_LOG_INFO("tortoisebots", "[W9] timeout id={} bot={} item={} have={} want={} held=0",
                rec.itemId, bot->GetName(), rec.itemId, rec.delivered, rec.amount);
            return;
        }
        std::string reason;
        bool const ok = Delivery().Deliver(botGuidLow, rec.guildId, rec.giverGuidLow, rec.itemId, missing, reason);
        if (ok)
        {
            uint32_t const inBagsAfter = BagItemCount(bot, rec.itemId);
            uint32_t const moved = (inBags > inBagsAfter) ? (inBags - inBagsAfter) : 0;
            rec.delivered += moved;
            rec.reportedHave = rec.delivered + inBagsAfter;
            if (rec.delivered >= rec.amount)
            {
                ClearNeedList(rec);
                if (reason == "mailed")
                {
                    rec.state = OrderState::Mailed;
                    rec.reason = OrderReason::None;
                    DropKeep(rec);
                }
                else if (KeepWatchesBank(rec.keep, rec.stockTarget))
                {
                    StartKeepWatch(rec, uint32_t(nowMs));
                }
                else
                {
                    rec.state = OrderState::Done;
                    rec.reason = OrderReason::None;
                }
                SetOrderWorking(botGuidLow, false);
            }
            else if (inBagsAfter == 0)
            {
                rec.state = OrderState::Cant;
                rec.reason = OrderReason::Timeout;
                DropKeep(rec);
                ClearNeedList(rec);
                SetOrderWorking(botGuidLow, false);
            }
            GiveOrder(rec);
            TC_LOG_INFO("tortoisebots", "[W9] timeout-deliver id={} bot={} item={} have={} want={} mode={}",
                rec.itemId, bot->GetName(), rec.itemId, rec.delivered, rec.amount, reason);
            return;
        }
        if (reason == "walking")
        {
            recordTick(false, true, reason);
            return;
        }
        recordTick(false, false, reason);
        if (reason == "cannot: travel" || reason == "real-player-mail-refused" ||
            reason == "no-items" || reason == "done")
        {
            rec.state = OrderState::Cant;
            rec.reason = OrderReason::Timeout;
            DropKeep(rec);
            ClearNeedList(rec);
            GiveOrder(rec);
            SetOrderWorking(botGuidLow, false);
            TC_LOG_INFO("tortoisebots", "[W9] timeout id={} bot={} item={} have={} want={} reason={}",
                rec.itemId, bot->GetName(), rec.itemId, rec.delivered, rec.amount, reason);
        }
        return;
    }

    if (rec.type == OrderType::Farm && rec.state != OrderState::Working)
    {
        // A row that came back Delivering (or simply is not working) must not
        // keep a farm trip: its target would fight the banker or mailbox walk.
        tbhost::guild_order_farm::ClearTrip(bot);
    }
    if (rec.type == OrderType::Farm)
        tbhost::fishing::EnsureOrderFishing(bot, rec.itemId);
    uint32_t const inBagsBefore = BagItemCount(bot, rec.itemId);
    // The cap covers the whole order: own gold spent plus guild gold spent
    // (drawn and no longer held). Guild gold still in the purse is not spent.
    uint32_t const capLeft = guild_order_supply::OrderCapRemaining(rec.hasGoldCap, rec.goldCap,
        rec.ahGoldSpent, rec.guildGoldWithdrawn, rec.guildGoldHeld);
    tbhost::guild::OrderGoldBudget const budget{ rec.hasGoldCap, capLeft };

    OrderStepInput in;
    in.type = rec.type;
    in.delivered = rec.delivered;
    in.want = rec.amount;
    in.inBags = inBagsBefore;
    // A farm order only farms: it never crafts, buys or delegates, so the
    // sources it could not use are not even looked up.
    bool const farmOrder = rec.type == OrderType::Farm;
    in.canCraft = !farmOrder && GatherCraft().CanCraft(botGuidLow, rec.itemId);
    in.canGather = farmOrder ? GatherCraft().CanFarm(botGuidLow, rec.itemId)
                             : GatherCraft().CanGather(botGuidLow, rec.itemId);
    in.canBuyAh = (farmOrder || (budget.capped && budget.remainingCopper == 0))
        ? false
        : AuctionBuy().CanBuyOnAuction(botGuidLow, rec.itemId, budget.capped ? budget.remainingCopper : 0);
    in.canDeliverBank = Delivery().CanDeliverToBank(botGuidLow, rec.guildId);
    in.canDeliverMail = Delivery().CanDeliverByMail(botGuidLow, rec.giverGuidLow);
    in.bagsFull = !HasBagRoomForItem(bot, rec.itemId);

    OrderStepDecision const dec = DecideOrderStep(in);
    std::string reason;

    // The surplus an oversized purchase left is bought stock, not supply: the
    // relist trip goes to the counter before the next source step, whatever
    // that step would have been.
    uint32_t relistItemId = 0, relistCount = 0;
    if (AuctionBuy().RelistReady(botGuidLow, relistItemId, relistCount))
    {
        bool const ok = AuctionBuy().StepRelistOnAuction(botGuidLow, reason);
        std::string const res = ok ? reason : (reason.empty() ? "fail" : reason);
        bool const inProgress = !ok && (res == "walking");
        bool const logInfo = ok || recordTick(false, inProgress, res);
        if (ok)
            recordTick(true, false, "");
        if (logInfo)
            TC_LOG_INFO("tortoisebots", "[W9] relist bot={} item={} count={} order={} have={} want={} result={}",
                bot->GetName(), relistItemId, relistCount, rec.itemId,
                rec.delivered + BagItemCount(bot, rec.itemId), rec.amount, res);
        return;
    }

    switch (dec.action)
    {
        case OrderStepAction::Complete:
            ReleaseAuctionGold(botGuidLow);
            tbhost::guild_order_farm::ClearTrip(bot);
            ClearNeedList(rec);
            if (KeepWatchesBank(rec.keep, rec.stockTarget))
            {
                StartKeepWatch(rec, uint32_t(nowMs));
            }
            else
            {
                rec.state = OrderState::Done;
                rec.reason = OrderReason::None;
            }
            GiveOrder(rec);
            SetOrderWorking(botGuidLow, false);
            TC_LOG_INFO("tortoisebots", "[W9] order id={} bot={} item={} have={} want={} state={}",
                rec.itemId, bot->GetName(), rec.itemId, rec.delivered, rec.amount, StateToken(rec.state));
            return;

        case OrderStepAction::DeliverBank:
        case OrderStepAction::DeliverMail:
        {
            ReleaseAuctionGold(botGuidLow);
            // The delivery walk owns the bot now.
            tbhost::guild_order_farm::ClearTrip(bot);
            rec.state = OrderState::Delivering;
            if (std::string(dec.reason) == "bags-full")
                rec.reason = OrderReason::BagsFull;
            uint32_t const missing = (rec.amount > rec.delivered) ? (rec.amount - rec.delivered) : 0u;
            bool const ok = Delivery().Deliver(botGuidLow, rec.guildId, rec.giverGuidLow, rec.itemId, missing, reason);
            if (!ok)
            {
                if (reason == "cannot: travel" || reason == "real-player-mail-refused")
                {
                    rec.state = OrderState::Cant;
                    rec.reason = (reason == "real-player-mail-refused") ? OrderReason::BankDenied : OrderReason::NoBanker;
                    ClearNeedList(rec);
                    DropKeep(rec);
                    GiveOrder(rec);
                    SetOrderWorking(botGuidLow, false);
                    TC_LOG_INFO("tortoisebots", "[W9] refuse id={} bot={} item={} have={} want={} reason={}",
                        rec.itemId, bot->GetName(), rec.itemId, dec.have, rec.amount, reason);
                }
                else
                {
                    bool const inProgress = (reason == "walking");
                    if (recordTick(false, inProgress, reason))
                    {
                        TC_LOG_INFO("tortoisebots", "[W9] deliver id={} bot={} item={} have={} want={} mode=none result={}",
                            rec.itemId, bot->GetName(), rec.itemId, dec.have, rec.amount, reason);
                    }
                    else if (!inProgress)
                    {
                        TC_LOG_DEBUG("tortoisebots", "[W9] deliver id={} bot={} item={} have={} want={} mode=none result={}",
                            rec.itemId, bot->GetName(), rec.itemId, dec.have, rec.amount, reason);
                    }
                }
                return;
            }
            recordTick(true, false, "");
            uint32_t const inBagsAfter = BagItemCount(bot, rec.itemId);
            uint32_t const moved = (inBagsBefore > inBagsAfter) ? (inBagsBefore - inBagsAfter) : 0;
            if (moved > 0)
            {
                rec.delivered += moved;
                rec.reportedHave = rec.delivered + inBagsAfter;
                if (rec.delivered >= rec.amount)
                {
                    ClearNeedList(rec);
                    bool const mailed = reason == "mailed" || reason == "mailed-bank-denied";
                    if (mailed)
                    {
                        // Mailed means no usable bank: the keep goes with it.
                        rec.state = OrderState::Mailed;
                        rec.reason = reason == "mailed-bank-denied" ? OrderReason::BankDenied : OrderReason::None;
                        DropKeep(rec);
                    }
                    else if (KeepWatchesBank(rec.keep, rec.stockTarget))
                    {
                        // The round landed in the bank: watch the stock and
                        // arm the next round when it drops.
                        StartKeepWatch(rec, uint32_t(nowMs));
                    }
                    else
                    {
                        rec.state = OrderState::Done;
                        rec.reason = OrderReason::None;
                    }
                    SetOrderWorking(botGuidLow, false);
                }
                else if (DeliveryLostItsStock(rec.state, rec.reason, rec.delivered, rec.amount, inBagsAfter))
                {
                    // A bags-full delivery handed over what it carried: back to work.
                    rec.state = OrderState::Working;
                    rec.reason = OrderReason::None;
                }
                GiveOrder(rec);
            }
            TC_LOG_INFO("tortoisebots", "[W9] deliver id={} bot={} item={} have={} want={} mode={} result={}",
                rec.itemId, bot->GetName(), rec.itemId, rec.delivered, rec.amount, reason,
                (rec.delivered >= rec.amount) ? "done" : "ok");
            return;
        }

        case OrderStepAction::Craft:
        case OrderStepAction::Gather:
        {
            if (dec.action == OrderStepAction::Gather)
                ReleaseAuctionGold(botGuidLow);
            // A farm order with full bags and none of the item throws out grey
            // or white junk to make room; with nothing to throw out it ends now
            // instead of walking past sources it cannot loot.
            if (in.bagsFull && FullBagsWithoutStock(rec.type, inBagsBefore))
            {
                PlayerbotAI* ai = PlayerbotAIStorage::Instance().GetAI(bot);
                if (!ai::MakeRoomForGuildOrderLoot(ai, bot, rec.itemId, 1))
                {
                    rec.state = OrderState::Cant;
                    rec.reason = OrderReason::BagsFull;
                    ClearNeedList(rec);
                    DropKeep(rec);
                    GiveOrder(rec);
                    SetOrderWorking(botGuidLow, false);
                    TC_LOG_INFO("tortoisebots", "[W9] refuse id={} bot={} item={} have={} want={} reason=bags-full",
                        rec.itemId, bot->GetName(), rec.itemId, inBagsBefore, rec.amount);
                    return;
                }
                TC_LOG_INFO("tortoisebots", "[W9] room id={} bot={} item={} have={} want={}",
                    rec.itemId, bot->GetName(), rec.itemId, inBagsBefore, rec.amount);
                return;
            }
            CraftSupplyReport supplyReport;
            bool const ok = farmOrder
                ? GatherCraft().StepFarm(botGuidLow, rec.itemId, reason)
                : GatherCraft().StepGatherOrCraft(botGuidLow, rec.itemId, dec.remaining, reason,
                    budget.capped, budget.remainingCopper, supplyReport, rec.bringItems);
            // An auction buy inside the leg records its own spend (guild gold
            // first) in the store; take the row back so this tick's write does
            // not undo it.
            if (auto const fresh = FindOrder(botGuidLow))
                rec = *fresh;
            bool const needDirty = !farmOrder && ApplyCraftSupplyReport(rec, supplyReport, bot);
            uint32_t const inBagsAfter = BagItemCount(bot, rec.itemId);
            uint32_t const haveAfter = rec.delivered + inBagsAfter;
            if (ok)
                rec.reportedHave = haveAfter;
            if (ok || needDirty)
                GiveOrder(rec);
            if (supplyReport.evaluated)
            {
                if (rec.state == OrderState::Waiting && rec.reason == OrderReason::NeedItems &&
                    !rec.needItems.empty())
                    NoteNeedLaneCheck(botGuidLow, bot, rec, uint32_t(nowMs));
                else
                    ClearNeedLane(botGuidLow);
            }
            if (needDirty)
                TC_LOG_INFO("tortoisebots", "[W9] need id={} bot={} item={} state={} reason={} list={}",
                    rec.itemId, bot->GetName(), rec.itemId, StateToken(rec.state), ReasonToken(rec.reason),
                    NeedItemsToken(rec.needItems));
            std::string const res = ok ? reason : (reason.empty() ? "fail" : reason);
            bool const inProgress = !ok && (res == "casting" || res == "walking" || res == "gathering" ||
                res == "fishing" || res == "bank-gold" || res == "need-items" || res == "sub-order" ||
                res == "waiting-sub-order" || res == "sub-order-blocked" || res == "sub-collected");
            bool const logInfo = ok || recordTick(false, inProgress, res);
            if (ok)
                recordTick(true, false, "");
            if (logInfo)
            {
                TC_LOG_INFO("tortoisebots", "[W9] step id={} bot={} item={} have={} want={} action={} result={}",
                    rec.itemId, bot->GetName(), rec.itemId, haveAfter, rec.amount,
                    dec.action == OrderStepAction::Craft ? "craft" : "gather", res);
            }
            else
            {
                TC_LOG_DEBUG("tortoisebots", "[W9] step id={} bot={} item={} have={} want={} action={} result={}",
                    rec.itemId, bot->GetName(), rec.itemId, haveAfter, rec.amount,
                    dec.action == OrderStepAction::Craft ? "craft" : "gather", res);
            }
            return;
        }

        case OrderStepAction::BuyAh:
        {
            bool const ok = AuctionBuy().StepBuyOnAuction(
                botGuidLow, rec.itemId, dec.remaining, budget.capped ? budget.remainingCopper : 0, reason);
            // The provider records the purchase (guild gold first) and any
            // banker top-up itself; re-read the row before writing it back.
            if (auto const fresh = FindOrder(botGuidLow))
                rec = *fresh;
            uint32_t const inBagsAfter = BagItemCount(bot, rec.itemId);
            uint32_t const haveAfter = rec.delivered + inBagsAfter;
            std::string const res = ok ? reason : (reason.empty() ? "fail" : reason);
            bool const inProgress = !ok && (res == "walking" || res == "bank-gold");
            bool const logInfo = ok || recordTick(false, inProgress, res);
            if (ok)
                recordTick(true, false, "");
            if (logInfo)
            {
                TC_LOG_INFO("tortoisebots", "[W9] step id={} bot={} item={} have={} want={} action=buy result={}",
                    rec.itemId, bot->GetName(), rec.itemId, haveAfter, rec.amount, res);
            }
            else
            {
                TC_LOG_DEBUG("tortoisebots", "[W9] step id={} bot={} item={} have={} want={} action=buy result={}",
                    rec.itemId, bot->GetName(), rec.itemId, haveAfter, rec.amount, res);
            }
            return;
        }

        case OrderStepAction::DeliverBags:
        {
            ReleaseAuctionGold(botGuidLow);
            tbhost::guild_order_farm::ClearTrip(bot);
            bool const changed = rec.state != OrderState::Delivering ||
                rec.reason != OrderReason::BagsFull || rec.supplyStep != SupplyStep::Deliver ||
                rec.supplyItemId != rec.itemId;
            if (changed)
            {
                rec.state = OrderState::Delivering;
                rec.reason = OrderReason::BagsFull;
                rec.supplyStep = SupplyStep::Deliver;
                rec.supplyItemId = rec.itemId;
                rec.supplyCount = 0;
                rec.supplyGoldCount = 0;
                GiveOrder(rec);
            }
            // Stay working: the row hands its stock over as soon as a bank or
            // mailbox is in reach, and ending the order here was what dropped
            // the bags-full note on the first stationary tick.
            bool const logInfo = recordTick(false, false, "bags-full");
            if (changed || logInfo)
                TC_LOG_INFO("tortoisebots", "[W9] deliver-wait id={} bot={} item={} have={} want={} reason=bags-full",
                    rec.itemId, bot->GetName(), rec.itemId, dec.have, rec.amount);
            return;
        }

        case OrderStepAction::CannotTravel:
        default:
        {
            ReleaseAuctionGold(botGuidLow);
            // A farm order that can neither craft nor gather the item may be a
            // fishing order: the bot brain's fishing path is not built here, so
            // the store reports the verdict the fishing plan itself would give
            // instead of the generic no-source.
            if (rec.type == OrderType::Farm && (in.delivered + inBagsBefore) < rec.amount &&
                !in.canCraft && !in.canGather)
            {
                if (std::optional<OrderReason> const fishReason =
                        tbhost::guild_order_fish::ResolveFarmRefusal(bot, rec.itemId))
                {
                    rec.state = StateForReason(*fishReason);
                    rec.reason = *fishReason;
                    if (IsFinished(rec.state))
                        DropKeep(rec);
                    GiveOrder(rec);
                    SetOrderWorking(botGuidLow, false);
                    TC_LOG_INFO("tortoisebots", "[W9] refuse id={} bot={} item={} have={} want={} reason={} fishing=1",
                        rec.itemId, bot->GetName(), rec.itemId, dec.have, rec.amount, ReasonToken(*fishReason));
                    return;
                }
            }
            rec.state = OrderState::Cant;
            rec.reason = OrderReason::NoSource;
            ClearNeedList(rec);
            DropKeep(rec);
            GiveOrder(rec);
            SetOrderWorking(botGuidLow, false);
            TC_LOG_INFO("tortoisebots", "[W9] refuse id={} bot={} item={} have={} want={} reason=cannot:%20travel",
                rec.itemId, bot->GetName(), rec.itemId, dec.have, rec.amount);
            return;
        }
    }
}

void TickGuildOrderWatches(uint32_t diffMs)
{
    if (!diffMs)
        return;
    StoreState& s = State();
    std::vector<OrderRecord> writes;
    {
        std::lock_guard<std::mutex> lock(s.mutex);
        if (!s.loaded || !s.available)
            return;
        uint32_t const nowMs = uint32_t(GameTime::GetGameTimeMS());
        for (auto& [botGuidLow, rec] : s.orders)
        {
            if (rec.cancelled || rec.type == OrderType::Enchant)
            {
                s.workClocks.erase(botGuidLow);
                continue;
            }
            Player* bot = FindOnlineBot(botGuidLow);
            // The working set is memory only: a restart or a relog re-arms
            // every open row so the per-bot tick picks it up again.
            if (bot && rec.state != OrderState::Stocked && !IsFinished(rec.state) &&
                s.workingBots.count(botGuidLow) == 0)
            {
                s.workingBots.insert(botGuidLow);
                s.tickThrottle.erase(botGuidLow);
            }

            if (rec.state == OrderState::Working)
            {
                // Only time the bot is actually online and alive counts; a
                // row that waits (parked, delivering, stocked) does not.
                if (!bot || !bot->IsAlive())
                {
                    s.workClocks.erase(botGuidLow);
                    continue;
                }
                StoreState::WorkClock& clock = s.workClocks[botGuidLow];
                // A new order or a reassigned row starts its clock again.
                if (clock.createdAt != rec.createdAt || clock.writtenSec > rec.workedTotalSec)
                    clock = StoreState::WorkClock{ rec.createdAt, 0, rec.workedTotalSec };
                rec.workedTotalSec = AddWorkedSeconds(rec.workedTotalSec, clock.carryMs, diffMs);
                if (IsOrderTimeout(rec.workedTotalSec, rec.hours))
                {
                    // The farm time ran out: what the bot holds still goes to
                    // the guild, and the row ends cant/timeout once nothing is
                    // left to hand in. With nothing held it ends at once.
                    if (TimeoutHoldsDelivery(rec.delivered, BagItemCount(bot, rec.itemId)))
                    {
                        rec.state = OrderState::Delivering;
                        rec.reason = OrderReason::Timeout;
                        rec.supplyStep = SupplyStep::Deliver;
                        rec.supplyItemId = rec.itemId;
                        rec.supplyCount = 0;
                        rec.supplyGoldCount = 0;
                    }
                    else
                    {
                        rec.state = OrderState::Cant;
                        rec.reason = OrderReason::Timeout;
                        DropKeep(rec);
                        s.workingBots.erase(botGuidLow);
                        s.pendingAuctionGold.erase(botGuidLow);
                    }
                    writes.push_back(rec);
                    TC_LOG_INFO("tortoisebots", "[W9] timeout id={} bot={} item={} have={} want={} hours={} held={}",
                        rec.itemId, bot->GetName(), rec.itemId, rec.delivered, rec.amount, rec.hours,
                        rec.state == OrderState::Delivering ? 1 : 0);
                }
                else if (rec.workedTotalSec - clock.writtenSec >= 60)
                {
                    // One write a minute keeps the clock across a restart
                    // without turning the pass into a row write per tick.
                    clock.writtenSec = rec.workedTotalSec;
                    writes.push_back(rec);
                }
                continue;
            }
            s.workClocks.erase(botGuidLow);

            if (rec.state == OrderState::Stocked)
            {
                if (!KeepCheckDue(nowMs, rec.lastBankCheckMs))
                    continue;
                uint32_t const bank = GuildBankItemCount(rec.guildId, rec.itemId);
                rec.lastBankCheckMs = nowMs;
                if (KeepRearms(rec.keep, rec.stockTarget, bank))
                {
                    // The bank dropped below the target: one round for the
                    // missing amount, sourced by the normal legs.
                    rec.state = OrderState::Working;
                    rec.reason = OrderReason::None;
                    rec.amount = KeepMissing(rec.stockTarget, bank);
                    rec.delivered = 0;
                    rec.reportedHave = 0;
                    rec.reportedCarry = 0;
                    rec.supplyStep = SupplyStep::None;
                    rec.supplyReturnStep = SupplyStep::None;
                    rec.supplyItemId = 0;
                    rec.supplyCount = 0;
                    rec.supplyGoldCount = 0;
                    s.workClocks[botGuidLow] = StoreState::WorkClock{ rec.createdAt, 0, rec.workedTotalSec };
                    if (bot)
                    {
                        s.workingBots.insert(botGuidLow);
                        s.tickThrottle.erase(botGuidLow);
                    }
                    TC_LOG_INFO("tortoisebots", "[W9] keep-arm id={} bot={} guild={} missing={} bank={}",
                        rec.itemId, bot ? bot->GetName() : std::to_string(botGuidLow), rec.guildId, rec.amount, bank);
                }
                writes.push_back(rec);
                continue;
            }

            // A craft row parked on the giver's bring= materials resumes as
            // soon as the bags and mailbox cover them, and keeps the list
            // current while they do not. Ten seconds is the bags wake, not a
            // per-pass walk.
            if (rec.state == OrderState::Waiting && rec.reason == OrderReason::NeedItems &&
                rec.type == OrderType::Craft && !rec.bringItems.empty() && bot)
            {
                uint32_t& lastCheck = s.needCheckMs[botGuidLow];
                if (lastCheck && nowMs - lastCheck < 10000)
                    continue;
                lastCheck = nowMs;
                std::vector<NeedItem> const need = TickedReagentShortfall(bot, rec);
                if (need.empty())
                {
                    rec.state = OrderState::Working;
                    rec.reason = OrderReason::None;
                    rec.needItems.clear();
                    s.needCheckMs.erase(botGuidLow);
                    s.workingBots.insert(botGuidLow);
                    s.tickThrottle.erase(botGuidLow);
                    writes.push_back(rec);
                }
                else if (!NeedItemsEqual(rec.needItems, need))
                {
                    rec.needItems = need;
                    writes.push_back(rec);
                }
            }
            else
                s.needCheckMs.erase(botGuidLow);
        }
    }
    for (OrderRecord const& rec : writes)
        GiveOrder(rec);
}

GuildBankVisit RunGuildBankVisit(Player* bot)
{
    GuildBankVisit out;
    if (!bot || !bot->IsInWorld() || !bot->FindMap())
    {
        out.reason = "not-in-world";
        return out;
    }
    uint64_t const guildId = bot->GetGuildId();
    if (!guildId)
    {
        out.reason = "no-guild";
        return out;
    }
    GameObject* banker = tbhost::guild::FindGuildBanker(bot, kW2MaxVisitDistYd);
    if (!banker || !bot->GetGameObjectIfCanInteractWith(banker->GetGUID(), GAMEOBJECT_TYPE_GUILD_BANK))
    {
        out.reason = "no-banker";
        return out;
    }

    uint32_t const botGuidLow = bot->GetGUID().GetCounter();
    std::string failReason;
    switch (RunGuildBankRefundAt(bot, banker, out.refundCopper, &failReason))
    {
        case RefundRun::Paid:
            out.refunded = true;
            TC_LOG_INFO("tortoisebots", "[W9] gbank refund bot={} copper={}", botGuidLow, out.refundCopper);
            break;
        case RefundRun::Failed:
            out.reason = failReason.empty() ? "refund-failed" : failReason;
            break;
        case RefundRun::Nothing:
            break;
    }

    std::optional<OrderRecord> order = FindOrder(botGuidLow);
    if (order && order->guildId == guildId && HasBankerLeg(botGuidLow))
    {
        uint32_t const capLeft = guild_order_supply::OrderCapRemaining(order->hasGoldCap, order->goldCap,
            order->ahGoldSpent, order->guildGoldWithdrawn, order->guildGoldHeld);
        BankerLegTick const leg = ResumeBankerLeg(botGuidLow, bot, order->guildGoldHeld, capLeft,
            GameTime::GetGameTimeMS());
        if (leg.result == BankerLegResult::Withdrawn)
        {
            if (NoteGuildGoldWithdrawn(botGuidLow, bot, leg.bankerGuid, leg.copper))
            {
                out.withdrewGuildGold = true;
                out.withdrawnCopper = leg.copper;
                TC_LOG_INFO("tortoisebots", "[W9] gbank withdrew-guild-gold bot={} copper={}",
                    botGuidLow, leg.copper);
            }
            else
                out.reason = "bank-record-failed";
        }
        else if (leg.result == BankerLegResult::GaveUp)
            out.reason = "bank-denied";
    }

    order = FindOrder(botGuidLow);
    if (order && order->guildId == guildId && !order->cancelled && order->type != OrderType::Enchant && order->itemId)
    {
        uint32_t const inBags = BagItemCount(bot, order->itemId);
        bool const bagsFull = !HasBagRoomForItem(bot, order->itemId);
        bool const openOrder = order->state == OrderState::Working || order->state == OrderState::Delivering;
        bool const wantDelivery = openOrder && inBags > 0 &&
            (order->state == OrderState::Delivering || order->delivered + inBags >= order->amount || bagsFull);
        if (wantDelivery)
        {
            ReleaseAuctionGold(botGuidLow);
            OrderRecord rec = *order;
            rec.state = OrderState::Delivering;
            uint32_t const missing = rec.amount > rec.delivered ? rec.amount - rec.delivered : 0u;
            std::string reason;
            // The guild banker above is in reach, so the provider's walk branch stays off: it deposits, or mails
            // when every open tab refuses.
            bool const ok = Delivery().Deliver(botGuidLow, rec.guildId, rec.giverGuidLow, rec.itemId, missing, reason);
            if (ok)
            {
                uint32_t const inBagsAfter = BagItemCount(bot, rec.itemId);
                uint32_t const moved = inBags > inBagsAfter ? inBags - inBagsAfter : 0u;
                if (moved > 0)
                {
                    rec.delivered += moved;
                    rec.reportedHave = rec.delivered + inBagsAfter;
                    if (rec.delivered >= rec.amount)
                    {
                        rec.state = (reason == "mailed") ? OrderState::Mailed : OrderState::Done;
                        rec.reason = OrderReason::None;
                        SetOrderWorking(botGuidLow, false);
                    }
                    else if (DeliveryLostItsStock(rec.state, rec.reason, rec.delivered, rec.amount, inBagsAfter))
                    {
                        rec.state = OrderState::Working;
                        rec.reason = OrderReason::None;
                    }
                    GiveOrder(rec);
                    out.delivered = true;
                    out.deliveredCount = moved;
                    out.itemId = rec.itemId;
                    out.mailed = (reason == "mailed");
                    TC_LOG_INFO("tortoisebots", "[W9] gbank delivered bot={} item={} count={} mode={}",
                        botGuidLow, rec.itemId, moved, reason);
                }
                else
                    out.reason = (reason == "mailed") ? "mailed" : "nothing-moved";
            }
            else
                out.reason = reason.empty() ? "bank-denied" : reason;
        }
    }

    if (!out.AnyWork() && out.reason.empty())
        out.reason = "no-work";
    return out;
}

} // namespace guild_orders
} // namespace tbhost

namespace tbhost
{
namespace guild_orders
{

namespace
{

// The farm leg runs on the world thread inside the order tick, so its row
// updates land with the same synchronous write the tick's own steps use. The
// caller already holds the store lock.
void PersistFarmRowLocked(StoreState& s, TortoiseBots::GuildOrders::OrderRecord& record)
{
    record.updatedAt = uint64_t(std::time(nullptr));
    if (s.available || EnsureSchema(s))
        TbCharStore::Execute(OrderUpsertSql(record));
}

uint64_t FarmFailureKey(uint32_t botGuidLow, uint32_t zoneId)
{
    return (uint64_t(botGuidLow) << 32) | uint64_t(zoneId);
}

} // namespace

void FarmStoreSetZone(uint32_t botGuidLow, uint32_t zoneId, uint8_t chance, uint32_t zoneIndex,
    uint32_t farmItemId)
{
    if (!botGuidLow)
        return;
    StoreState& s = State();
    std::lock_guard<std::mutex> lock(s.mutex);
    auto const it = s.orders.find(botGuidLow);
    if (it == s.orders.end())
        return;
    OrderRecord& record = it->second;
    if (record.farmZoneId == zoneId && record.farmChance == chance &&
        record.zoneIndex == zoneIndex && record.farmItemId == farmItemId &&
        record.searchFailsInZone == 0 && record.deathsInZone == 0)
        return;
    record.farmZoneId = zoneId;
    record.farmChance = chance;
    record.zoneIndex = zoneIndex;
    record.farmItemId = farmItemId;
    record.searchFailsInZone = 0;
    // The clocks belong to the zone that just ended: a fresh zone starts
    // with its own death and no-progress budgets.
    record.deathsInZone = 0;
    record.workedSinceNewItemSec = 0;
    PersistFarmRowLocked(s, record);
}

void FarmStoreNoteSearchFailed(uint32_t botGuidLow, uint32_t zoneId)
{
    if (!botGuidLow || !zoneId)
        return;
    StoreState& s = State();
    std::lock_guard<std::mutex> lock(s.mutex);
    auto const it = s.orders.find(botGuidLow);
    if (it == s.orders.end())
        return;
    OrderRecord& record = it->second;
    if (record.state != OrderState::Working || record.farmZoneId != zoneId)
        return;
    ++record.searchFailsInZone;
    if (SearchFailsMoveZone(record.searchFailsInZone))
    {
        ++record.zoneIndex;
        ++record.searchZoneMoves;
        record.farmZoneId = 0;
        record.farmChance = 0;
        record.searchFailsInZone = 0;
    }
    PersistFarmRowLocked(s, record);
}

void FarmStoreNoteSearchLanded(uint32_t botGuidLow)
{
    if (!botGuidLow)
        return;
    StoreState& s = State();
    std::lock_guard<std::mutex> lock(s.mutex);
    auto const it = s.orders.find(botGuidLow);
    if (it == s.orders.end())
        return;
    OrderRecord& record = it->second;
    if (record.searchFailsInZone == 0 && record.searchZoneMoves == 0)
        return;
    record.searchFailsInZone = 0;
    record.searchZoneMoves = 0;
    PersistFarmRowLocked(s, record);
}

void FarmStoreNoteTargetFailed(uint32_t botGuidLow, uint32_t zoneId, uint32_t mapId, float x, float y, float z)
{
    if (!botGuidLow || !zoneId)
        return;
    StoreState& s = State();
    std::lock_guard<std::mutex> lock(s.mutex);
    auto const it = s.orders.find(botGuidLow);
    if (it == s.orders.end())
        return;
    OrderRecord const& record = it->second;
    if (record.state != OrderState::Working || record.farmZoneId != zoneId)
        return;
    RecordFarmZoneTargetFailure(s.farmZoneFailures[FarmFailureKey(botGuidLow, zoneId)],
        FarmZoneTargetPointAt(mapId, x, y, z), GameTime::GetGameTimeMS());
}

std::vector<FarmZoneTargetFailure> FarmStoreFailures(uint32_t botGuidLow, uint32_t zoneId)
{
    if (!botGuidLow || !zoneId)
        return {};
    StoreState& s = State();
    std::lock_guard<std::mutex> lock(s.mutex);
    auto const found = s.farmZoneFailures.find(FarmFailureKey(botGuidLow, zoneId));
    return found == s.farmZoneFailures.end() ? std::vector<FarmZoneTargetFailure>() : found->second;
}

void FarmStoreNoteDeath(uint32_t botGuidLow)
{
    if (!botGuidLow)
        return;
    StoreState& s = State();
    std::lock_guard<std::mutex> lock(s.mutex);
    auto const it = s.orders.find(botGuidLow);
    if (it == s.orders.end())
        return;
    OrderRecord& record = it->second;
    if (record.state != OrderState::Working || record.type != OrderType::Farm)
        return;
    if (record.deathsInZone < UINT32_MAX)
        ++record.deathsInZone;
    // Memory only: the death happens on the bot's map thread, and the next
    // order tick writes the row.
}

} // namespace guild_orders
} // namespace tbhost

namespace TortoiseBots
{
namespace GuildOrders
{

void SetFarmZone(uint32_t botGuidLow, uint32_t zoneId, uint8_t chance, uint32_t zoneIndex, uint32_t farmItemId)
{
    tbhost::guild_orders::FarmStoreSetZone(botGuidLow, zoneId, chance, zoneIndex, farmItemId);
}

void NoteSearchFailed(uint32_t botGuidLow, uint32_t zoneId)
{
    tbhost::guild_orders::FarmStoreNoteSearchFailed(botGuidLow, zoneId);
}

void NoteSearchLanded(uint32_t botGuidLow)
{
    tbhost::guild_orders::FarmStoreNoteSearchLanded(botGuidLow);
}

void NoteFarmZoneTargetFailed(uint32_t botGuidLow, uint32_t zoneId, uint32_t mapId, float x, float y, float z)
{
    tbhost::guild_orders::FarmStoreNoteTargetFailed(botGuidLow, zoneId, mapId, x, y, z);
}

std::vector<FarmZoneTargetFailure> FarmZoneFailures(uint32_t botGuidLow, uint32_t zoneId)
{
    return tbhost::guild_orders::FarmStoreFailures(botGuidLow, zoneId);
}

void NoteDeath(uint32_t botGuidLow)
{
    tbhost::guild_orders::FarmStoreNoteDeath(botGuidLow);
}

} // namespace GuildOrders
} // namespace TortoiseBots

namespace TortoiseBots
{
namespace h3
{

char const* OrderZoneName(uint32_t zoneId)
{
    if (!zoneId)
        return "-";
    AreaTableEntry const* area = sAreaTableStore.LookupEntry(zoneId);
    char const* name = area ? area->AreaName[LOCALE_enUS] : nullptr;
    return name && *name ? name : "-";
}

bool HandleGuildOrder(ChatHandler* handler, Trinity::ChatCommands::Tail args)
{
    Words const words = Split(std::string_view(args));
    if (words.badToken)
        return Fail(handler, words, "guildorder", "bad-token", "invalid #token");
    if (!RequireBuilt(handler, words, "guildorder"))
        return false;
    if (words.w.empty())
        return Fail(handler, words, "guildorder", "usage", "use: create|list|cancel|status|work|meet|search|who|preview|steps|access|rank|reassign");

    std::string const sub = Lower(words.w[0]);
    Player* sender = SenderPlayer(handler);

    if (guild_read::IsReadVerb(sub))
        return guild_read::Handle(handler, words, sender, sub);

    if (sub == "meet")
        return tbhost::guild_orders::HandleEnchantMeet(handler, words, sender);

    if (sub == "create" && words.w.size() >= 3 && Lower(words.w[2]) == "enchant")
        return tbhost::guild_orders::HandleEnchantCreate(handler, words, sender);

    if (sub == "create")
    {
        if (words.w.size() < 4)
            return Fail(handler, words, "guildorder", "usage", "create <bot> <item_id> <amount> [farm|craft|buy]");
        Player* bot = FindOnline(words.w[1]);
        if (!bot || !IsHostBot(bot))
            return Fail(handler, words, "guildorder", "no-bot", words.w[1]);
        uint64_t const guildId = tbhost::guild::GetGuildId(bot);
        if (!guildId)
            return Fail(handler, words, "guildorder", "not-in-guild", bot->GetName());
        if (sender)
        {
            std::string code, detail;
            if (!tbhost::guild_order_access::MayGiveOrders(static_cast<uint32_t>(guildId), sender, code, detail))
                return Fail(handler, words, "guildorder", code, detail);
        }
        uint32_t const itemId = static_cast<uint32_t>(std::strtoul(words.w[2].c_str(), nullptr, 10));
        uint32_t const amount = static_cast<uint32_t>(std::strtoul(words.w[3].c_str(), nullptr, 10));
        if (!itemId || !sObjectMgr->GetItemTemplate(itemId))
            return Fail(handler, words, "guildorder", "bad-item", words.w[2]);
        if (!amount)
            return Fail(handler, words, "guildorder", "bad-amount", words.w[3]);

        GuildOrders::OrderType orderType = GuildOrders::OrderType::Farm;
        if (words.w.size() >= 5)
        {
            std::string const t = Lower(words.w[4]);
            if (t == "craft")
                orderType = GuildOrders::OrderType::Craft;
            else if (t == "buy")
                orderType = GuildOrders::OrderType::Buy;
            else if (t != "farm")
                return Fail(handler, words, "guildorder", "bad-type", words.w[4]);
        }

        // A farm order never buys, and an item every shop sells without a
        // stock limit has nothing in the wild to farm.
        if (orderType == GuildOrders::OrderType::Farm && tbhost::guild_orders::IsUnlimitedShopItem(itemId))
            return Fail(handler, words, "guildorder", "nosource",
                "Every shop sells that item: a farm order only farms.");

        if (!tbhost::guild_orders::IsOrderStoreAvailable())
            return Fail(handler, words, "guildorder", "store-unavailable", "tortoise_bots_guild_order missing");

        GuildOrders::OrderRecord rec;
        rec.botGuidLow = bot->GetGUID().GetCounter();
        rec.guildId = static_cast<uint32_t>(guildId);
        rec.giverGuidLow = sender ? sender->GetGUID().GetCounter() : rec.botGuidLow;
        rec.rootGiverGuidLow = rec.giverGuidLow;
        rec.giverCanWithdrawGold = tbhost::guild_orders::GiverMayDrawGuildGold(rec.guildId, rec.giverGuidLow);
        rec.type = orderType;
        rec.itemId = itemId;
        rec.amount = amount;
        rec.hours = GuildOrders::kDefaultOrderHours;
        rec.state = GuildOrders::OrderState::Working;
        rec.reason = GuildOrders::OrderReason::None;
        if (!tbhost::guild_orders::GiveOrder(rec))
            return Fail(handler, words, "guildorder", "store-write-failed", bot->GetName());

        TC_LOG_INFO("tortoisebots", "[W9] order id={} bot={} item={} have=0 want={} type={}",
            itemId, bot->GetName(), itemId, amount, GuildOrders::TypeToken(orderType));

        Reply reply(handler, words, "guildorder");
        reply.Begin();
        Rec r("guildorder");
        r.S("op", "create").S("bot", bot->GetName()).N("guild", guildId).N("item", itemId).N("want", amount)
            .S("type", GuildOrders::TypeToken(orderType)).S("state", GuildOrders::StateToken(rec.state));
        reply.Line(r);
        reply.End(Rec("guildorder-end"));
        return true;
    }

    if (sub == "list")
    {
        uint32_t guildId = 0;
        if (words.w.size() >= 2)
        {
            if (Player* bot = FindOnline(words.w[1]))
                guildId = static_cast<uint32_t>(tbhost::guild::GetGuildId(bot));
            else
                guildId = static_cast<uint32_t>(std::strtoul(words.w[1].c_str(), nullptr, 10));
        }
        else if (sender)
            guildId = static_cast<uint32_t>(tbhost::guild::GetGuildId(sender));

        if (!guildId)
            return Fail(handler, words, "guildorder", "no-guild", "specify <bot|guild_id>");

        auto const orders = tbhost::guild_orders::ListOrdersForGuild(guildId);
        Reply reply(handler, words, "guildorder");
        reply.Begin();
        for (auto const& o : orders)
        {
            Rec r("guildorder");
            r.S("op", "list").N("botguid", o.botGuidLow).N("guild", o.guildId).N("item", o.itemId)
                .N("have", o.delivered).N("want", o.amount)
                .N("parent", o.parentBotGuidLow)
                .S("type", GuildOrders::TypeToken(o.type)).S("state", GuildOrders::StateToken(o.state))
                .S("zone", OrderZoneName(o.farmZoneId));
            reply.Line(r);
        }
        Rec end("guildorder-end");
        end.N("guild", guildId);
        reply.End(end);
        return true;
    }

    if (sub == "cancel")
    {
        if (words.w.size() < 2)
            return Fail(handler, words, "guildorder", "usage", "cancel <bot>");
        Player* bot = FindOnline(words.w[1]);
        if (!bot || !IsHostBot(bot))
            return Fail(handler, words, "guildorder", "no-bot", words.w[1]);
        uint64_t const guildId = tbhost::guild::GetGuildId(bot);
        if (sender)
        {
            std::string code, detail;
            if (!tbhost::guild_order_access::MayGiveOrders(static_cast<uint32_t>(guildId), sender, code, detail))
                return Fail(handler, words, "guildorder", code, detail);
        }
        if (!tbhost::guild_orders::CancelOrder(bot->GetGUID().GetCounter()))
            return Fail(handler, words, "guildorder", "not-found", bot->GetName());
        tbhost::guild_orders::SetOrderWorking(bot->GetGUID().GetCounter(), false);

        Reply reply(handler, words, "guildorder");
        reply.Begin();
        Rec r("guildorder");
        r.S("op", "cancel").S("bot", bot->GetName()).S("state", "cancelled");
        reply.Line(r);
        reply.End(Rec("guildorder-end"));
        return true;
    }

    if (sub == "status")
    {
        if (words.w.size() < 2)
            return Fail(handler, words, "guildorder", "usage", "status <bot>");
        Player* bot = FindOnline(words.w[1]);
        if (!bot || !IsHostBot(bot))
            return Fail(handler, words, "guildorder", "no-bot", words.w[1]);
        auto const ord = tbhost::guild_orders::FindOrder(bot->GetGUID().GetCounter());
        Reply reply(handler, words, "guildorder");
        reply.Begin();
        Rec r("guildorder");
        r.S("op", "status").S("bot", bot->GetName());
        if (ord)
        {
            r.N("item", ord->itemId).N("have", ord->delivered).N("want", ord->amount)
                .N("parent", ord->parentBotGuidLow)
                .S("type", GuildOrders::TypeToken(ord->type))
                .S("state", GuildOrders::StateToken(ord->state))
                .S("reason", GuildOrders::ReasonToken(ord->reason))
                .S("hours", GuildOrders::HoursToken(ord->hours))
                .S("keep", GuildOrders::KeepToken(ord->keep))
                .N("stock", ord->stockTarget)
                .S("bring", GuildOrders::BringItemsToken(ord->bringItems))
                .N("worked", ord->workedTotalSec)
                .S("zone", OrderZoneName(ord->farmZoneId));
        }
        else
            r.S("state", "none");
        reply.Line(r);
        reply.End(Rec("guildorder-end"));
        return true;
    }

    if (sub == "work")
    {
        if (words.w.size() < 2)
            return Fail(handler, words, "guildorder", "usage", "work <bot> [id]");
        Player* bot = FindOnline(words.w[1]);
        if (!bot || !IsHostBot(bot))
            return Fail(handler, words, "guildorder", "no-bot", words.w[1]);
        uint64_t const guildId = tbhost::guild::GetGuildId(bot);
        if (sender)
        {
            std::string code, detail;
            if (!tbhost::guild_order_access::MayGiveOrders(static_cast<uint32_t>(guildId), sender, code, detail))
                return Fail(handler, words, "guildorder", code, detail);
        }

        auto const ord = tbhost::guild_orders::FindOrder(bot->GetGUID().GetCounter());
        if (!ord)
            return Fail(handler, words, "guildorder", "not-found", bot->GetName());
        if (ord->type == GuildOrders::OrderType::Enchant)
            return Fail(handler, words, "guildorder", "bad-type",
                "an enchant order runs without work: meet the bot when it is ready");
        if (words.w.size() >= 3)
        {
            uint32_t const reqId = static_cast<uint32_t>(std::strtoul(words.w[2].c_str(), nullptr, 10));
            if (reqId && reqId != ord->itemId)
                return Fail(handler, words, "guildorder", "order-mismatch", words.w[2]);
        }

        tbhost::guild_orders::SetOrderWorking(bot->GetGUID().GetCounter(), true);
        uint32_t const have = ord->delivered + tbhost::guild_orders::BagItemCount(bot, ord->itemId);
        TC_LOG_INFO("tortoisebots", "[W9] order id={} bot={} item={} have={} want={} type={}",
            ord->itemId, bot->GetName(), ord->itemId, have, ord->amount, GuildOrders::TypeToken(ord->type));

        Reply reply(handler, words, "guildorder");
        reply.Begin();
        Rec r("guildorder");
        r.S("op", "work").S("bot", bot->GetName()).N("item", ord->itemId)
            .N("have", have).N("want", ord->amount)
            .S("state", GuildOrders::StateToken(ord->state));
        reply.Line(r);
        reply.End(Rec("guildorder-end"));
        return true;
    }

    if (sub == "access")
    {
        uint32_t guildId = 0;
        if (words.w.size() >= 2)
        {
            if (Player* bot = FindOnline(words.w[1]))
                guildId = static_cast<uint32_t>(tbhost::guild::GetGuildId(bot));
            else
                guildId = static_cast<uint32_t>(std::strtoul(words.w[1].c_str(), nullptr, 10));
        }
        else if (sender)
            guildId = static_cast<uint32_t>(tbhost::guild::GetGuildId(sender));
        if (!guildId)
            return Fail(handler, words, "guildorder", "no-guild", "specify <bot|guild_id>");

        tbhost::guild_order_access::AccessReport report;
        if (!tbhost::guild_order_access::BuildAccessReport(guildId, sender, report))
            return Fail(handler, words, "guildorder", "no-guild", "no such guild");

        Reply reply(handler, words, "guildorder");
        reply.Begin();
        Rec r("guildorder");
        r.S("op", "access").N("guild", guildId);
        if (report.enabled)
            r.N("rank", report.botRank).S("rankname", report.rankName)
                .S("tabs", report.tabsOk).S("denied", report.tabsDenied);
        else
            r.S("rank", "-").S("rankname", "-").S("tabs", "-").S("denied", "-");
        r.B("cansetrank", report.canSetRank).B("canorder", report.canGiveOrders);
        reply.Line(r);
        reply.End(Rec("guildorder-end"));
        return true;
    }

    if (sub == "rank")
    {
        if (words.w.size() < 2)
            return Fail(handler, words, "guildorder", "usage", "rank <rankIndex>");
        uint32_t const guildId = sender ? static_cast<uint32_t>(tbhost::guild::GetGuildId(sender)) : 0;
        if (!sender || !guildId)
            return Fail(handler, words, "guildorder", "not-guild", "You are not in a guild.");
        std::string code, detail;
        if (!tbhost::guild_order_access::MayChangeBotRank(guildId, sender, code, detail))
            return Fail(handler, words, "guildorder", code, detail);

        uint32_t const wanted = static_cast<uint32_t>(std::strtoul(words.w[1].c_str(), nullptr, 10));
        uint32_t moved = 0;
        if (!tbhost::guild_order_access::SetBotRank(guildId, wanted, &code, &detail, &moved))
            return Fail(handler, words, "guildorder", code, detail);

        tbhost::guild_order_access::AccessReport report;
        tbhost::guild_order_access::BuildAccessReport(guildId, sender, report);
        Reply reply(handler, words, "guildorder");
        reply.Begin();
        Rec r("guildorder");
        r.S("op", "rank").N("guild", guildId).N("rank", wanted).N("bots", moved)
            .S("rankname", report.rankName).S("tabs", report.tabsOk).S("denied", report.tabsDenied)
            .B("cansetrank", report.canSetRank).B("canorder", report.canGiveOrders);
        reply.Line(r);
        reply.End(Rec("guildorder-end"));
        return true;
    }

    if (sub == "reassign")
    {
        if (words.w.size() < 3)
            return Fail(handler, words, "guildorder", "usage", "reassign <bot> <newBot>");
        Player* bot = FindOnline(words.w[1]);
        if (!bot || !IsHostBot(bot))
            return Fail(handler, words, "guildorder", "no-bot", words.w[1]);
        Player* newBot = FindOnline(words.w[2]);
        if (!newBot || !IsHostBot(newBot))
            return Fail(handler, words, "guildorder", "no-bot", words.w[2]);
        uint64_t const guildId = tbhost::guild::GetGuildId(bot);
        if (sender)
        {
            std::string code, detail;
            if (!tbhost::guild_order_access::MayGiveOrders(static_cast<uint32_t>(guildId), sender, code, detail))
                return Fail(handler, words, "guildorder", code, detail);
        }

        std::string code, detail;
        if (!tbhost::guild_orders::ReassignOrder(bot->GetGUID().GetCounter(),
                newBot->GetGUID().GetCounter(), code, detail))
            return Fail(handler, words, "guildorder", code, detail);

        Reply reply(handler, words, "guildorder");
        reply.Begin();
        Rec r("guildorder");
        r.S("op", "reassign").S("bot", newBot->GetName()).S("from", bot->GetName());
        if (auto const ord = tbhost::guild_orders::FindOrder(newBot->GetGUID().GetCounter()))
            r.N("item", ord->itemId).N("have", ord->delivered).N("want", ord->amount)
                .S("state", GuildOrders::StateToken(ord->state));
        reply.Line(r);
        reply.End(Rec("guildorder-end"));
        return true;
    }

    return Fail(handler, words, "guildorder", "usage", "use: create|list|cancel|status|work|meet|search|who|preview|steps|access|rank|reassign");
}

bool HandleCraftOrder(ChatHandler* handler, Trinity::ChatCommands::Tail args)
{
    Words const words = Split(std::string_view(args));
    if (words.badToken)
        return Fail(handler, words, "craftorder", "bad-token", "invalid #token");
    if (!RequireBuilt(handler, words, "craftorder"))
        return false;
    if (words.w.empty())
        return Fail(handler, words, "craftorder", "usage", "use: create|status|cancel");

    std::string const sub = Lower(words.w[0]);
    Player* sender = SenderPlayer(handler);

    if (sub == "create")
    {
        if (words.w.size() < 4)
            return Fail(handler, words, "craftorder", "usage", "create <bot> <item_id> <amount>");
        Player* bot = FindOnline(words.w[1]);
        if (!bot || !IsHostBot(bot))
            return Fail(handler, words, "craftorder", "no-bot", words.w[1]);
        uint32_t const itemId = static_cast<uint32_t>(std::strtoul(words.w[2].c_str(), nullptr, 10));
        uint32_t const amount = static_cast<uint32_t>(std::strtoul(words.w[3].c_str(), nullptr, 10));
        if (!itemId || !sObjectMgr->GetItemTemplate(itemId))
            return Fail(handler, words, "craftorder", "bad-item", words.w[2]);
        if (!amount)
            return Fail(handler, words, "craftorder", "bad-amount", words.w[3]);
        if (!tbhost::prof::FindCraftRecipeForItem(bot, itemId))
            return Fail(handler, words, "craftorder", "no-recipe", words.w[2]);
        if (!tbhost::guild_orders::IsOrderStoreAvailable())
            return Fail(handler, words, "craftorder", "store-unavailable", "tortoise_bots_guild_order missing");

        GuildOrders::OrderRecord rec;
        rec.botGuidLow = bot->GetGUID().GetCounter();
        rec.guildId = 0; // personal craft order: deliver by mail to giverGuidLow
        rec.giverGuidLow = sender ? sender->GetGUID().GetCounter() : rec.botGuidLow;
        rec.rootGiverGuidLow = rec.giverGuidLow;
        rec.type = GuildOrders::OrderType::Craft;
        rec.itemId = itemId;
        rec.amount = amount;
        rec.hours = GuildOrders::kDefaultOrderHours;
        rec.state = GuildOrders::OrderState::Working;
        rec.reason = GuildOrders::OrderReason::None;
        if (!tbhost::guild_orders::GiveOrder(rec))
            return Fail(handler, words, "craftorder", "store-write-failed", bot->GetName());

        tbhost::guild_orders::SetOrderWorking(rec.botGuidLow, true);
        TC_LOG_INFO("tortoisebots", "[W9] craftorder id={} bot={} item={} done=0 total={} recipient={}",
            itemId, bot->GetName(), itemId, amount, rec.giverGuidLow);

        Reply reply(handler, words, "craftorder");
        reply.Begin();
        Rec r("craftorder");
        r.S("op", "create").S("bot", bot->GetName()).N("item", itemId).N("done", 0).N("total", amount)
            .S("state", GuildOrders::StateToken(rec.state));
        reply.Line(r);
        reply.End(Rec("craftorder-end"));
        return true;
    }

    if (sub == "status")
    {
        if (words.w.size() < 2)
            return Fail(handler, words, "craftorder", "usage", "status <bot>");
        Player* bot = FindOnline(words.w[1]);
        if (!bot || !IsHostBot(bot))
            return Fail(handler, words, "craftorder", "no-bot", words.w[1]);
        auto const ord = tbhost::guild_orders::FindOrder(bot->GetGUID().GetCounter());
        Reply reply(handler, words, "craftorder");
        reply.Begin();
        Rec r("craftorder");
        r.S("op", "status").S("bot", bot->GetName());
        if (ord)
        {
            r.N("item", ord->itemId).N("done", ord->delivered).N("total", ord->amount)
                .S("state", GuildOrders::StateToken(ord->state))
                .S("reason", GuildOrders::ReasonToken(ord->reason));
        }
        else
            r.S("state", "none");
        reply.Line(r);
        reply.End(Rec("craftorder-end"));
        return true;
    }

    if (sub == "cancel")
    {
        if (words.w.size() < 2)
            return Fail(handler, words, "craftorder", "usage", "cancel <bot>");
        Player* bot = FindOnline(words.w[1]);
        if (!bot || !IsHostBot(bot))
            return Fail(handler, words, "craftorder", "no-bot", words.w[1]);
        if (!tbhost::guild_orders::CancelOrder(bot->GetGUID().GetCounter()))
            return Fail(handler, words, "craftorder", "not-found", bot->GetName());
        tbhost::guild_orders::SetOrderWorking(bot->GetGUID().GetCounter(), false);

        Reply reply(handler, words, "craftorder");
        reply.Begin();
        Rec r("craftorder");
        r.S("op", "cancel").S("bot", bot->GetName()).S("state", "cancelled");
        reply.Line(r);
        reply.End(Rec("craftorder-end"));
        return true;
    }

    return Fail(handler, words, "craftorder", "usage", "use: create|status|cancel");
}

} // namespace h3
} // namespace TortoiseBots
