// Behavioural checks of forever/src/host/TbHostGuildOrderSubOrderStore.cpp:
// the child queue, the branch rules, the delivery hand-over, the need-list
// fallback and the cancel branch. A fake store supplies the order rows, the
// bag counts and the cancel/session hooks, so the real bookkeeping runs
// unchanged.
// Build & run from repo root:
//   g++ -std=c++17 -O1 -Wall -Wextra -I forever/tools/guild_order_reassign_fakes
//       -I forever/src -I . forever/tools/test_guild_order_sub_orders.cpp
//       forever/src/host/TbHostGuildOrderSubOrderStore.cpp -o /tmp/test_guild_order_sub_orders
//   /tmp/test_guild_order_sub_orders

#include "host/TbHostGuildOrderSubOrderPure.h"
#include "host/TbHostGuildOrderSubOrderStore.h"
#include "host/TbHostGuildOrders.h"

#include "ObjectAccessor.h"
#include "Player.h"

#include <cstdio>
#include <optional>
#include <unordered_map>
#include <vector>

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
    std::unordered_map<uint32_t, std::unordered_map<uint32_t, uint32_t>> bags;
    std::unordered_map<uint32_t, bool> working;
    std::vector<uint32_t> cancelled;

    void Reset()
    {
        orders.clear();
        bags.clear();
        working.clear();
        cancelled.clear();
    }
};

FakeStore& Store()
{
    static FakeStore s;
    return s;
}

std::unordered_map<uint32_t, Player*>& Players()
{
    static std::unordered_map<uint32_t, Player*> players;
    return players;
}

OrderRecord MakeOrder(uint32_t bot, uint32_t item, uint32_t amount, uint32_t parent = 0)
{
    OrderRecord row;
    row.botGuidLow = bot;
    row.guildId = 7;
    row.giverGuidLow = 9;
    row.parentBotGuidLow = parent;
    row.type = OrderType::Farm;
    row.itemId = item;
    row.amount = amount;
    row.state = OrderState::Working;
    return row;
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
namespace guild_orders
{

std::optional<OrderRecord> FindOrder(uint32_t botGuidLow)
{
    auto const it = Store().orders.find(botGuidLow);
    if (it == Store().orders.end())
        return std::nullopt;
    return it->second;
}

std::vector<OrderRecord> AllOrders()
{
    std::vector<OrderRecord> out;
    for (auto const& [_, row] : Store().orders)
        out.push_back(row);
    return out;
}

std::vector<OrderRecord> ChildOrders()
{
    std::vector<OrderRecord> out;
    for (auto const& [_, row] : Store().orders)
        if (row.parentBotGuidLow)
            out.push_back(row);
    return out;
}

bool GiveOrder(OrderRecord record)
{
    Store().orders[record.botGuidLow] = record;
    return true;
}

bool CancelOrder(uint32_t botGuidLow)
{
    if (!Store().orders.count(botGuidLow))
        return false;
    // The real CancelOrder takes the child's own branch with it.
    guild_order_sub::CancelBranch(botGuidLow);
    Store().cancelled.push_back(botGuidLow);
    Store().orders.erase(botGuidLow);
    return true;
}

void SetOrderWorking(uint32_t botGuidLow, bool working)
{
    Store().working[botGuidLow] = working;
}

uint32_t BotBagItemCount(Player* bot, uint32_t itemId)
{
    if (!bot)
        return 0;
    auto const row = Store().bags.find(bot->GetGUID().GetCounter());
    if (row == Store().bags.end())
        return 0;
    auto const item = row->second.find(itemId);
    return item != row->second.end() ? item->second : 0;
}

} // namespace guild_orders
} // namespace tbhost

namespace
{
using namespace tbhost::guild_order_sub;
using namespace tbhost::guild_orders;

void SetupPlayers()
{
    static Player parent;
    parent.guid = ObjectGuid::Create<HighGuid::Player>(100);
    parent.guildId = 7;
    Players()[100] = &parent;

    static Player carrier;
    carrier.guid = ObjectGuid::Create<HighGuid::Player>(300);
    carrier.guildId = 7;
    Players()[300] = &carrier;

    static Player maker;
    maker.guid = ObjectGuid::Create<HighGuid::Player>(200);
    maker.guildId = 7;
    Players()[200] = &maker;
}

void TestRequestQueuesAndDedupes()
{
    Store().Reset();
    SetupPlayers();
    Store().orders[100] = MakeOrder(100, 10, 5);

    CHECK(RequestSubOrder(100, 20, 4, true, 3, 1000) == RequestResult::Queued);
    CHECK(RequestSubOrder(100, 20, 2, true, 3, 1100) == RequestResult::Queued);
    std::vector<QueuedSubOrder> due = TakeDueQueuedSubOrders(1000);
    CHECK(due.size() == 1);
    if (!due.empty())
    {
        // One parent holds one request per item; a larger need wins and the
        // queue time stays the one that started the clock.
        CHECK(due[0].itemId == 20);
        CHECK(due[0].count == 4);
        CHECK(due[0].queuedAtMs == 1000);
    }

    QueuedSubOrder retry = due.empty() ? QueuedSubOrder{} : due[0];
    retry.nextTryMs = 2000;
    RetryQueuedSubOrder(retry);
    CHECK(TakeDueQueuedSubOrders(1999).empty());
    CHECK(TakeDueQueuedSubOrders(2000).size() == 1);
}

void TestRequestRefusals()
{
    Store().Reset();
    SetupPlayers();
    Store().orders[100] = MakeOrder(100, 10, 5);
    Store().orders[200] = MakeOrder(200, 11, 5, 100);
    Store().orders[300] = MakeOrder(300, 12, 5, 200);

    CHECK(RequestSubOrder(100, 20, 1, false, 3, 1) == RequestResult::Disabled);
    CHECK(RequestSubOrder(100, 20, 1, true, 3, 1) == RequestResult::Queued);
    ClearQueuedSubOrders(100);

    // The item already up the branch would farm its own reagent forever.
    CHECK(RequestSubOrder(200, 11, 1, true, 4, 1) == RequestResult::Loop);
    // Three levels is the limit: a request under a depth-3 row would be four.
    CHECK(RequestSubOrder(300, 40, 1, true, 3, 1) == RequestResult::DepthLimit);
    CHECK(RequestSubOrder(200, 40, 1, true, 3, 1) == RequestResult::Queued);
    ClearQueuedSubOrders(200);

    // A running child for the item already answers the request.
    OrderRecord child = MakeOrder(220, 21, 2, 100);
    Store().orders[220] = child;
    CHECK(RequestSubOrder(100, 21, 2, true, 3, 1) == RequestResult::Covered);

    // A finished child no longer covers it: the next shortage runs again.
    Store().orders[220].state = OrderState::Done;
    Store().orders[220].handedOver = true;
    CHECK(RequestSubOrder(100, 21, 2, true, 3, 1) == RequestResult::Queued);
    ClearQueuedSubOrders(100);
}

void TestChildRecord()
{
    Store().Reset();
    OrderRecord parent = MakeOrder(100, 10, 5);
    parent.rootGiverGuidLow = 77;
    OrderRecord const craft = BuildSubOrderRecord(parent, 200, 20, 3, true);
    CHECK(craft.botGuidLow == 200);
    CHECK(craft.guildId == 7);
    CHECK(craft.giverGuidLow == 100);
    CHECK(craft.parentBotGuidLow == 100);
    CHECK(craft.rootGiverGuidLow == 77);
    CHECK(craft.type == OrderType::Craft);
    CHECK(craft.itemId == 20);
    CHECK(craft.amount == 3);
    CHECK(craft.state == OrderState::Working);

    parent.rootGiverGuidLow = 0;
    OrderRecord const farm = BuildSubOrderRecord(parent, 201, 21, 2, false);
    CHECK(farm.rootGiverGuidLow == parent.giverGuidLow);
    CHECK(farm.type == OrderType::Farm);
}

void TestFailureGoesToTheNeedListOnce()
{
    Store().Reset();
    SetupPlayers();
    Store().orders[100] = MakeOrder(100, 10, 5);
    Store().orders[500] = MakeOrder(500, 30, 5, 100);
    Store().orders[500].state = OrderState::Cant;
    Store().orders[500].delivered = 2;

    SweepFinishedChildren();
    auto const parent = FindOrder(100);
    CHECK(parent.has_value());
    if (parent)
    {
        CHECK(parent->needItems.size() == 1);
        if (!parent->needItems.empty())
        {
            CHECK(parent->needItems[0].itemId == 30);
            CHECK(parent->needItems[0].count == 3);
        }
        CHECK(parent->state == OrderState::Working);
    }
    CHECK(FindOrder(500)->handedOver);

    // The sweep is idempotent: a second pass does not double the need.
    SweepFinishedChildren();
    if (auto const again = FindOrder(100))
    {
        CHECK(again->needItems.size() == 1);
        if (!again->needItems.empty())
            CHECK(again->needItems[0].count == 3);
    }
}

void TestDeliveredHandOver()
{
    Store().Reset();
    SetupPlayers();
    Store().orders[100] = MakeOrder(100, 10, 5);
    Store().orders[300] = MakeOrder(300, 20, 4, 100);
    Store().orders[300].state = OrderState::Done;
    Store().orders[300].delivered = 4;

    std::vector<ChildDelivery> const deliveries = CollectableChildDeliveries(100);
    CHECK(deliveries.size() == 1);
    if (!deliveries.empty())
    {
        CHECK(deliveries[0].botGuidLow == 300);
        CHECK(deliveries[0].count == 4);
    }
    CHECK(CoveredSubOrderItems(100, 1000).size() == 1);
    CHECK(MarkChildDelivered(300));
    CHECK(CollectableChildDeliveries(100).empty());
    CHECK(CoveredSubOrderItems(100, 1000).empty());
}

void TestCancelBranchDetachesCarrier()
{
    Store().Reset();
    SetupPlayers();
    Store().orders[100] = MakeOrder(100, 10, 5);
    Store().orders[300] = MakeOrder(300, 20, 4, 100);
    Store().bags[300][20] = 4;
    Store().orders[301] = MakeOrder(301, 21, 2, 100);
    Store().orders[400] = MakeOrder(400, 22, 1, 301);

    CancelBranch(100);
    CHECK(Store().orders.count(300) == 1);
    if (Store().orders.count(300))
    {
        OrderRecord const& detached = Store().orders[300];
        CHECK(detached.parentBotGuidLow == 0);
        CHECK(detached.state == OrderState::Delivering);
        CHECK(detached.reason == OrderReason::None);
        CHECK(detached.supplyStep == SupplyStep::Deliver);
        CHECK(detached.supplyItemId == 20);
        CHECK(!detached.cancelled);
    }
    CHECK(Store().working[300]);
    CHECK(Store().orders.count(301) == 0);
    CHECK(Store().orders.count(400) == 0);
    CHECK(Store().working[301] == false);
}

} // namespace

int main()
{
    TestRequestQueuesAndDedupes();
    TestRequestRefusals();
    TestChildRecord();
    TestFailureGoesToTheNeedListOnce();
    TestDeliveredHandOver();
    TestCancelBranchDetachesCarrier();
    if (g_failures)
    {
        std::printf("%d failure(s)\n", g_failures);
        return 1;
    }
    std::printf("test_guild_order_sub_orders ok\n");
    return 0;
}
