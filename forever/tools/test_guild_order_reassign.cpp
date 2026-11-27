// Behavioural checks of forever/src/host/TbHostGuildOrderReassign.cpp against
// forever/tools/guild_order_reassign_fakes: the store below keeps the real
// GiveOrder's replacement accounting (a replacement of a row holding guild gold
// needs the refund ledger) so a rollback that went through GiveOrder would move
// the source's held gold into the ledger a second time.
// Build & run from repo root:
//   g++ -std=c++17 -O1 -Wall -Wextra -I forever/tools/guild_order_reassign_fakes
//       -I forever/src -I . forever/tools/test_guild_order_reassign.cpp
//       forever/src/host/TbHostGuildOrderReassign.cpp -o /tmp/test_guild_order_reassign
//   /tmp/test_guild_order_reassign

#include "ObjectAccessor.h"
#include "Player.h"
#include "host/TbHostGuildOrderAccess.h"
#include "host/TbHostGuildOrderReassign.h"
#include "host/TbHostGuildOrders.h"
#include "host/TbHostGuildOrderSupplyPure.h"

#include <cstdio>
#include <optional>
#include <unordered_map>

namespace
{
using namespace TortoiseBots::GuildOrders;

int g_failures = 0;
#define CHECK(cond)                                                                 \
    do                                                                              \
    {                                                                               \
        if (!(cond))                                                                \
        {                                                                           \
            ++g_failures;                                                           \
            std::printf("FAIL: %s (line %d)\n", #cond, __LINE__);                   \
        }                                                                           \
    } while (0)

struct FakeStore
{
    std::unordered_map<uint32_t, OrderRecord> orders;
    std::unordered_map<uint32_t, bool> working;
    std::unordered_map<uint64_t, uint32_t> refunds; // (bot << 32) | guild -> gold_owed
    bool refundAvailable = true;
    uint32_t failNextGive = 0;
    int gives = 0;
    int cancels = 0;
    int restores = 0;

    void Reset()
    {
        orders.clear();
        working.clear();
        refunds.clear();
        refundAvailable = true;
        failNextGive = 0;
        gives = cancels = restores = 0;
    }
};

FakeStore& Store()
{
    static FakeStore s;
    return s;
}

uint64_t RefundKey(uint32_t botGuidLow, uint32_t guildId)
{
    return (uint64_t(botGuidLow) << 32) | guildId;
}

std::unordered_map<uint32_t, Player*>& Players()
{
    static std::unordered_map<uint32_t, Player*> players;
    return players;
}
} // namespace

namespace ObjectAccessor
{
Player* FindPlayer(ObjectGuid const& guid)
{
    auto const it = Players().find(guid.GetCounter());
    return it != Players().end() ? it->second : nullptr;
}
} // namespace ObjectAccessor

namespace tbhost
{
namespace guild_order_access
{
bool IsOrderBot(uint32_t guidLow)
{
    return guidLow == 200;
}
} // namespace guild_order_access

namespace guild_orders
{

std::optional<OrderRecord> FindOrder(uint32_t botGuidLow)
{
    auto const it = Store().orders.find(botGuidLow);
    if (it == Store().orders.end())
        return std::nullopt;
    return it->second;
}

bool GiveOrder(OrderRecord record)
{
    ++Store().gives;
    if (Store().failNextGive == record.botGuidLow)
    {
        Store().failNextGive = 0;
        return false;
    }
    auto const it = Store().orders.find(record.botGuidLow);
    if (it != Store().orders.end())
    {
        OrderRecord const& existing = it->second;
        bool const replacing = guild_order_supply::IsOrderReplacement(
            existing.createdAt, existing.itemId, uint8_t(existing.type), existing.guildId, existing.cancelled,
            record.createdAt, record.itemId, uint8_t(record.type), record.guildId, record.cancelled);
        // The real store parks the replaced row's unspent gold in the refund
        // ledger, and refuses the write when that table is missing.
        if (replacing && existing.guildGoldHeld > 0)
        {
            if (!Store().refundAvailable)
                return false;
            Store().refunds[RefundKey(record.botGuidLow, existing.guildId)] += existing.guildGoldHeld;
        }
    }
    Store().orders[record.botGuidLow] = record;
    return true;
}

bool RestoreOrderRow(OrderRecord const& record)
{
    ++Store().restores;
    Store().orders[record.botGuidLow] = record;
    return true;
}

bool CancelOrder(uint32_t botGuidLow)
{
    ++Store().cancels;
    auto const it = Store().orders.find(botGuidLow);
    if (it == Store().orders.end())
        return false;
    Store().orders.erase(it);
    return true;
}

std::vector<OrderRecord> ListOrdersForGuild(uint32_t guildId)
{
    std::vector<OrderRecord> out;
    for (auto const& [_, rec] : Store().orders)
    {
        if (rec.guildId == guildId && !rec.cancelled)
            out.push_back(rec);
    }
    return out;
}

bool IsOrderWorking(uint32_t botGuidLow)
{
    auto const it = Store().working.find(botGuidLow);
    return it != Store().working.end() && it->second;
}

void SetOrderWorking(uint32_t botGuidLow, bool working)
{
    Store().working[botGuidLow] = working;
}

bool OrderRefundStoreAvailable()
{
    return Store().refundAvailable;
}

} // namespace guild_orders
} // namespace tbhost

namespace
{
using namespace tbhost::guild_orders;

OrderRecord SourceOrder()
{
    OrderRecord rec;
    rec.botGuidLow = 100;
    rec.guildId = 7;
    rec.giverGuidLow = 9;
    rec.rootGiverGuidLow = 9;
    rec.type = OrderType::Farm;
    rec.itemId = 1;
    rec.amount = 5;
    rec.hours = 1;
    rec.state = OrderState::Working;
    rec.reason = OrderReason::None;
    rec.createdAt = 111;
    rec.updatedAt = 112;
    return rec;
}

void SetupTarget()
{
    static Player target;
    target.guid = ObjectGuid::Create<HighGuid::Player>(200);
    target.guildId = 7;
    Players()[200] = &target;
}

// A successful move parks the source's held gold as a refund stub and gives the
// target the order without the held gold.
void TestSuccessKeepsHeldGoldWithTheSource()
{
    Store().Reset();
    SetupTarget();
    OrderRecord source = SourceOrder();
    source.guildGoldHeld = 500;
    source.guildGoldWithdrawn = 800;
    Store().orders[100] = source;

    std::string code, detail;
    CHECK(ReassignOrder(100, 200, code, detail));
    CHECK(Store().refunds.empty());
    CHECK(Store().orders.count(100) == 1);
    if (Store().orders.count(100))
    {
        OrderRecord const& stub = Store().orders[100];
        CHECK(stub.cancelled);
        CHECK(stub.guildGoldHeld == 500);
    }
    CHECK(Store().orders.count(200) == 1);
    if (Store().orders.count(200))
    {
        OrderRecord const& moved = Store().orders[200];
        CHECK(moved.guildGoldHeld == 0);
        CHECK(moved.guildGoldWithdrawn == 300);
        CHECK(!moved.cancelled);
    }
}

// The moved row cannot be stored: the source row comes back exactly as it was
// (not cancelled, held gold still on it) and nothing reaches the refund ledger.
void TestFailedMoveRestoresTheSourceRow()
{
    Store().Reset();
    SetupTarget();
    OrderRecord source = SourceOrder();
    source.guildGoldHeld = 500;
    source.guildGoldWithdrawn = 800;
    Store().orders[100] = source;
    Store().failNextGive = 200;

    std::string code, detail;
    CHECK(!ReassignOrder(100, 200, code, detail));
    CHECK(code == "store-write-failed");
    CHECK(Store().restores == 1);
    CHECK(Store().refunds.empty());
    CHECK(Store().orders.count(200) == 0);
    CHECK(Store().orders.count(100) == 1);
    if (Store().orders.count(100))
    {
        OrderRecord const& restored = Store().orders[100];
        CHECK(!restored.cancelled);
        CHECK(restored.guildGoldHeld == 500);
        CHECK(restored.guildGoldWithdrawn == 800);
        CHECK(restored.state == OrderState::Working);
        CHECK(restored.itemId == 1);
        CHECK(restored.createdAt == 111);
    }
}

// Without held gold the source is removed first and restored on failure the
// same way.
void TestFailedMoveRestoresARowWithoutHeldGold()
{
    Store().Reset();
    SetupTarget();
    OrderRecord source = SourceOrder();
    source.guildGoldWithdrawn = 300;
    Store().orders[100] = source;
    Store().failNextGive = 200;

    std::string code, detail;
    CHECK(!ReassignOrder(100, 200, code, detail));
    CHECK(Store().cancels == 1);
    CHECK(Store().restores == 1);
    CHECK(Store().refunds.empty());
    CHECK(Store().orders.count(200) == 0);
    CHECK(Store().orders.count(100) == 1);
    if (Store().orders.count(100))
    {
        OrderRecord const& restored = Store().orders[100];
        CHECK(!restored.cancelled);
        CHECK(restored.guildGoldHeld == 0);
        CHECK(restored.guildGoldWithdrawn == 300);
    }
}

// A source row holding guild gold with no refund ledger behind it is left alone
// before the first write: no stub, no moved row, no loss.
void TestMissingRefundSchemaWritesNothing()
{
    Store().Reset();
    SetupTarget();
    OrderRecord source = SourceOrder();
    source.guildGoldHeld = 500;
    source.guildGoldWithdrawn = 800;
    Store().orders[100] = source;
    Store().refundAvailable = false;

    std::string code, detail;
    CHECK(!ReassignOrder(100, 200, code, detail));
    CHECK(code == "store-write-failed");
    CHECK(Store().gives == 0);
    CHECK(Store().cancels == 0);
    CHECK(Store().restores == 0);
    CHECK(Store().orders.count(200) == 0);
    CHECK(Store().orders.count(100) == 1);
    if (Store().orders.count(100))
    {
        OrderRecord const& kept = Store().orders[100];
        CHECK(!kept.cancelled);
        CHECK(kept.guildGoldHeld == 500);
        CHECK(kept.guildGoldWithdrawn == 800);
    }
}
} // namespace

int main()
{
    TestSuccessKeepsHeldGoldWithTheSource();
    TestFailedMoveRestoresTheSourceRow();
    TestFailedMoveRestoresARowWithoutHeldGold();
    TestMissingRefundSchemaWritesNothing();

    if (g_failures == 0)
        std::printf("PASS: test_guild_order_reassign\n");
    else
        std::printf("FAIL: test_guild_order_reassign (%d failed)\n", g_failures);
    return g_failures ? 1 : 0;
}
