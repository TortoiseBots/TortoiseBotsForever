// Compiled behavioral check of forever/src/host/TbHostGuildOrderQueues.cpp
// against forever/tools/guild_order_queues_fakes.
#include "GameObject.h"
#include "Player.h"
#include "host/TbHostGuild.h"
#include "host/TbHostGuildOrderQueues.h"
#include "host/TbHostGuildOrders.h"
#include "host/TbHostGuildOrderSupplyPure.h"

#include <cstdio>
#include <unordered_map>

namespace
{
using namespace TortoiseBots::GuildOrders;

struct FakeOrderStore
{
    std::unordered_map<uint32_t, OrderRecord> orders;
    std::unordered_map<uint32_t, bool> working;
    std::unordered_map<uint32_t, bool> pendingAuctionGold;
    std::unordered_map<uint32_t, uint32_t> refundDebt; // botGuidLow -> gold_owed (for same guild)
    std::unordered_map<uint32_t, uint32_t> refundGuild;
};

FakeOrderStore& Store()
{
    static FakeOrderStore s;
    return s;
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
    Store().orders[record.botGuidLow] = record;
    return true;
}

bool CancelOrder(uint32_t botGuidLow, bool* outDeliveryKept)
{
    if (outDeliveryKept)
        *outDeliveryKept = false;
    auto const it = Store().orders.find(botGuidLow);
    if (it == Store().orders.end())
        return false;
    Store().orders.erase(it);
    return true;
}

bool IsOrderWorking(uint32_t botGuidLow)
{
    auto const it = Store().working.find(botGuidLow);
    return it != Store().working.end() && it->second;
}

bool CanRefundOrderHeldGold(uint32_t botGuidLow)
{
    auto const it = Store().orders.find(botGuidLow);
    if (it == Store().orders.end())
        return false;
    OrderRecord const& ord = it->second;
    bool const working = IsOrderWorking(botGuidLow);
    bool const pendingAh = Store().pendingAuctionGold.count(botGuidLow) && Store().pendingAuctionGold[botGuidLow];
    return tbhost::guild_order_supply::RefundAllowedForOrder(
        true, ord.cancelled, IsFinished(ord.state), working, pendingAh);
}

uint32_t PendingGuildGoldRefund(uint32_t botGuidLow, uint32_t guildId)
{
    auto const git = Store().refundGuild.find(botGuidLow);
    if (git == Store().refundGuild.end() || git->second != guildId)
        return 0;
    auto const it = Store().refundDebt.find(botGuidLow);
    return it != Store().refundDebt.end() ? it->second : 0;
}

bool RecordGuildGoldRefunded(uint32_t botGuidLow, uint32_t guildId, uint32_t moved)
{
    if (!moved || PendingGuildGoldRefund(botGuidLow, guildId) == 0)
        return false;
    uint32_t& owed = Store().refundDebt[botGuidLow];
    owed = moved >= owed ? 0 : (owed - moved);
    if (owed == 0)
    {
        Store().refundDebt.erase(botGuidLow);
        Store().refundGuild.erase(botGuidLow);
    }
    return true;
}

} // namespace guild_orders
} // namespace tbhost

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

int main()
{
    using namespace TortoiseBots::GuildOrders;
    using namespace tbhost::guild_orders;
    using tbhost::guild::BankState;

    GameObject banker;
    banker.guid = ObjectGuid(9001);

    // 1. Finding 1a: Freshly withdrawn auction gold on an active working order
    //    must stay reserved while the auction purchase is pending, even when
    //    TickGuildOrderQueues runs immediately afterwards at the banker.
    {
        Store() = FakeOrderStore{};
        BankState() = tbhost::guild::FakeBankState{};
        BankState().banker = &banker;
        ForgetGuildOrderQueueSession(101);

        Player bot;
        bot.guid = ObjectGuid(101);
        bot.guildId = 7;
        bot.money = 500;
        bot.canInteractBanker = true;

        OrderRecord ord;
        ord.botGuidLow = 101;
        ord.guildId = 7;
        ord.type = OrderType::Craft;
        ord.itemId = 2840;
        ord.amount = 1;
        ord.hasGoldCap = true;
        ord.goldCap = 1000;
        ord.guildGoldWithdrawn = 500;
        ord.guildGoldHeld = 500;
        ord.state = OrderState::Working;
        ord.cancelled = false;
        Store().orders[101] = ord;
        Store().working[101] = true;
        Store().pendingAuctionGold[101] = true;

        TickGuildOrderQueues(&bot);

        CHECK(BankState().deposits.empty());
        CHECK(bot.money == 500);
        auto after = FindOrder(101);
        CHECK(after && after->guildGoldHeld == 500);
    }

    // 2. Finding 1b: When unspent guild gold IS refunded (e.g., stub or released
    //    order), the refund must not count as AH spending against the cap.
    {
        Store() = FakeOrderStore{};
        BankState() = tbhost::guild::FakeBankState{};
        BankState().banker = &banker;
        ForgetGuildOrderQueueSession(102);

        Player bot;
        bot.guid = ObjectGuid(102);
        bot.guildId = 7;
        bot.money = 500;
        bot.canInteractBanker = true;

        OrderRecord ord;
        ord.botGuidLow = 102;
        ord.guildId = 7;
        ord.type = OrderType::Craft;
        ord.itemId = 2840;
        ord.amount = 1;
        ord.hasGoldCap = true;
        ord.goldCap = 1000;
        ord.guildGoldWithdrawn = 500;
        ord.guildGoldHeld = 500;
        ord.ahGoldSpent = 0;
        ord.state = OrderState::Working;
        ord.cancelled = false; // active order that released its auction reservation
        Store().orders[102] = ord;
        Store().working[102] = true;
        Store().pendingAuctionGold[102] = false;

        TickGuildOrderQueues(&bot);

        CHECK(BankState().deposits.size() == 1);
        CHECK(!BankState().deposits.empty() && BankState().deposits[0] == 500);
        auto after = FindOrder(102);
        CHECK(after && after->guildGoldHeld == 0);
        CHECK(after && after->guildGoldWithdrawn == 0);
        if (after)
        {
            uint32_t const capLeft = tbhost::guild_order_supply::OrderCapRemaining(
                after->hasGoldCap, after->goldCap, after->ahGoldSpent,
                after->guildGoldWithdrawn, after->guildGoldHeld);
            CHECK(capLeft == 1000);
        }
    }

    // 3. Finding 1b (partial spend + refund): withdrawing 500, spending 300,
    //    and refunding the remaining 200 leaves 700 of a 1000 cap.
    {
        Store() = FakeOrderStore{};
        BankState() = tbhost::guild::FakeBankState{};
        BankState().banker = &banker;
        ForgetGuildOrderQueueSession(103);

        Player bot;
        bot.guid = ObjectGuid(103);
        bot.guildId = 7;
        bot.money = 200;
        bot.canInteractBanker = true;

        OrderRecord ord;
        ord.botGuidLow = 103;
        ord.guildId = 7;
        ord.type = OrderType::Craft;
        ord.itemId = 2840;
        ord.amount = 1;
        ord.hasGoldCap = true;
        ord.goldCap = 1000;
        ord.guildGoldWithdrawn = 500;
        ord.guildGoldHeld = 500;
        ord.ahGoldSpent = 0;
        tbhost::guild_order_supply::ApplyOrderPurchase(300, ord.guildGoldHeld, ord.ahGoldSpent);
        ord.state = OrderState::Done;
        ord.cancelled = true;
        Store().orders[103] = ord;

        TickGuildOrderQueues(&bot);

        CHECK(BankState().deposits.size() == 1);
        CHECK(!BankState().deposits.empty() && BankState().deposits[0] == 200);
        CHECK(!FindOrder(103).has_value()); // repaid stub removed
        uint32_t const capLeft = tbhost::guild_order_supply::OrderCapRemaining(
            true, 1000, ord.ahGoldSpent, ord.guildGoldWithdrawn - 200, 0);
        CHECK(capLeft == 700);
    }

    // 4. Finding 2: A prior order's preserved debt in the separate refund
    //    ledger is repaid without touching guild gold reserved for the bot's
    //    new active order.
    {
        Store() = FakeOrderStore{};
        BankState() = tbhost::guild::FakeBankState{};
        BankState().banker = &banker;
        ForgetGuildOrderQueueSession(104);

        Player bot;
        bot.guid = ObjectGuid(104);
        bot.guildId = 7;
        bot.money = 900; // 600 owed from replaced order + 300 reserved for new order
        bot.canInteractBanker = true;

        Store().refundDebt[104] = 600;
        Store().refundGuild[104] = 7;

        OrderRecord ord;
        ord.botGuidLow = 104;
        ord.guildId = 7;
        ord.type = OrderType::Craft;
        ord.itemId = 2840;
        ord.amount = 1;
        ord.guildGoldWithdrawn = 300;
        ord.guildGoldHeld = 300;
        ord.state = OrderState::Working;
        ord.cancelled = false;
        Store().orders[104] = ord;
        Store().working[104] = true;
        Store().pendingAuctionGold[104] = true;

        TickGuildOrderQueues(&bot);

        CHECK(BankState().deposits.size() == 1);
        CHECK(!BankState().deposits.empty() && BankState().deposits[0] == 600);
        CHECK(bot.money == 300);
        CHECK(PendingGuildGoldRefund(104, 7) == 0);
        auto after = FindOrder(104);
        CHECK(after && after->guildGoldHeld == 300);
    }

    std::printf("test_guild_order_queues: %d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
