// Behavioural check of forever/src/host/TbHostGuildOrderGold.cpp against
// forever/tools/guild_order_gold_fakes: a guild-bank withdrawal the core has
// already committed is never lost when the order row cannot record the debt.
// The copper goes back into the bank at the same banker, and only when that
// deposit also fails does the refund ledger carry it.
// Build & run from repo root:
//   g++ -std=c++17 -O1 -Wall -Wextra -I forever/tools/guild_order_gold_fakes
//       -I forever/src -I . forever/tools/test_guild_order_gold.cpp
//       forever/src/host/TbHostGuildOrderGold.cpp -o /tmp/test_guild_order_gold
//   /tmp/test_guild_order_gold

#include "Player.h"
#include "host/TbHostGuild.h"
#include "host/TbHostGuildOrders.h"

#include <cstdint>
#include <cstdio>
#include <optional>
#include <set>
#include <unordered_map>

namespace
{
using namespace TortoiseBots::GuildOrders;

struct FakeStore
{
    std::unordered_map<uint32_t, OrderRecord> orders;
    std::unordered_map<uint64_t, uint32_t> parked; // (bot << 32) | guild -> copper
    std::set<uint32_t> reserved;
    uint32_t failNextGive = 0;
    bool failPark = false;
    int gives = 0;

    void Reset()
    {
        orders.clear();
        parked.clear();
        reserved.clear();
        failNextGive = 0;
        failPark = false;
        gives = 0;
    }
};

FakeStore& Store()
{
    static FakeStore s;
    return s;
}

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

OrderRecord Order()
{
    OrderRecord rec;
    rec.botGuidLow = 101;
    rec.guildId = 7;
    rec.itemId = 1;
    rec.amount = 1;
    rec.state = OrderState::Working;
    rec.reason = OrderReason::None;
    return rec;
}
} // namespace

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

bool GiveOrder(OrderRecord record)
{
    ++Store().gives;
    if (Store().failNextGive == record.botGuidLow)
    {
        Store().failNextGive = 0;
        return false;
    }
    Store().orders[record.botGuidLow] = record;
    return true;
}

bool ParkGuildGoldRefund(uint32_t botGuidLow, uint32_t guildId, uint32_t copper)
{
    if (Store().failPark)
        return false;
    Store().parked[(uint64_t(botGuidLow) << 32) | guildId] += copper;
    return true;
}

void ReserveGuildGoldForPurchase(uint32_t botGuidLow)
{
    Store().reserved.insert(botGuidLow);
}

} // namespace guild_orders
} // namespace tbhost

namespace
{
using namespace tbhost::guild_orders;

void ResetWorld()
{
    Store().Reset();
    tbhost::guild::BankState() = tbhost::guild::FakeBankState{};
}

void TestRecordedDrawStaysHeld()
{
    ResetWorld();
    Store().orders[101] = Order();
    Player bot;
    bot.guildId = 7;
    bot.money = 1000;

    CHECK(NoteGuildGoldWithdrawn(101, &bot, ObjectGuid(9001), 500));
    CHECK(Store().gives == 1);
    CHECK(Store().orders[101].guildGoldWithdrawn == 500);
    CHECK(Store().orders[101].guildGoldHeld == 500);
    CHECK(Store().reserved.count(101) == 1);
    CHECK(tbhost::guild::BankState().deposits.empty());
    CHECK(Store().parked.empty());
}

// The order row could not take the debt: the transfer is undone at the same
// banker, so the guild's copper is not left in the bot's purse.
void TestFailedRecordPutsTheCopperBack()
{
    ResetWorld();
    Store().orders[101] = Order();
    Store().failNextGive = 101;
    Player bot;
    bot.guildId = 7;
    bot.money = 1000;

    CHECK(!NoteGuildGoldWithdrawn(101, &bot, ObjectGuid(9001), 500));
    CHECK(Store().orders[101].guildGoldHeld == 0);
    CHECK(tbhost::guild::BankState().deposits.size() == 1);
    CHECK(!tbhost::guild::BankState().deposits.empty() &&
          tbhost::guild::BankState().deposits[0] == 500);
    CHECK(Store().parked.empty());
    CHECK(Store().reserved.empty());
}

// The row write failed and the refund deposit also failed: the copper still
// sits in the bot's purse, so the refund ledger carries it instead of the
// withdrawal vanishing.
void TestFailedUndoParksTheDebt()
{
    ResetWorld();
    Store().orders[101] = Order();
    Store().failNextGive = 101;
    tbhost::guild::BankState().refuseDeposit = true;
    Player bot;
    bot.guildId = 7;
    bot.money = 1000;

    CHECK(!NoteGuildGoldWithdrawn(101, &bot, ObjectGuid(9001), 500));
    CHECK(Store().parked[(uint64_t(101) << 32) | 7] == 500);
    CHECK(Store().orders[101].guildGoldHeld == 0);
    CHECK(tbhost::guild::BankState().deposits.empty());
}

// A row that went away during the walk takes the same path.
void TestMissingRowReturnsTheCopper()
{
    ResetWorld();
    Player bot;
    bot.guildId = 7;
    bot.money = 1000;

    CHECK(!NoteGuildGoldWithdrawn(101, &bot, ObjectGuid(9001), 500));
    CHECK(Store().gives == 0);
    CHECK(tbhost::guild::BankState().deposits.size() == 1);
    CHECK(Store().parked.empty());
}

} // namespace

int main()
{
    TestRecordedDrawStaysHeld();
    TestFailedRecordPutsTheCopperBack();
    TestFailedUndoParksTheDebt();
    TestMissingRowReturnsTheCopper();

    if (g_failures == 0)
        std::printf("PASS: test_guild_order_gold\n");
    else
        std::printf("FAIL: test_guild_order_gold (%d failed)\n", g_failures);
    return g_failures ? 1 : 0;
}
