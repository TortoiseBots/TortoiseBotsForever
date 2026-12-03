// Pure unit tests for the guild-order money rules in
// forever/src/host/TbHostGuildOrderSupplyPure.h plus the auction decision the
// host feeds (ai::DecideAhBuy): guild gold needs the giver's withdraw-gold
// right, an uncapped order still walks away from an absurd listing, and a COD
// mail never supplies an order.
// Build & run from repo root:
//   g++ -std=c++17 -O1 -Wall -Wextra -I . forever/tools/test_guild_order_money.cpp
//       -o /tmp/test_guild_order_money && /tmp/test_guild_order_money

#include "ai/playerbot/policy/ah/AhBuyPolicy.h"
#include "forever/src/host/TbHostGuildOrderSupplyPure.h"

#include <cstdio>
#include <cstdint>
#include <limits>
#include <string>

namespace
{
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

} // namespace

int main()
{
    using namespace tbhost::guild_order_supply;

    // 1. Guild bank gold funds an order only when its giver held the guild
    //    withdraw-gold right when the order was given, still holds it at the
    //    banker visit, and the order carries a `gold=` cap that bounds the
    //    guild's exposure. A row written before the right was recorded keeps
    //    the false default: own gold only.
    {
        CHECK(!GuildGoldFundsOrder(true, false, true, true));
        CHECK(!GuildGoldFundsOrder(false, true, true, true));
        CHECK(!GuildGoldFundsOrder(true, true, false, true));   // demoted or left
        CHECK(!GuildGoldFundsOrder(true, true, true, false));   // no gold= cap
        CHECK(GuildGoldFundsOrder(true, true, true, true));
    }

    // 2. What a banker visit could add: nothing without the right (now or at
    //    creation), nothing without a cap, nothing at the cap, never more than
    //    the bank holds.
    {
        CHECK(GuildGoldDrawableAmount(false, true, true, 1000, 0, 500000) == 0);
        CHECK(GuildGoldDrawableAmount(true, false, true, 1000, 0, 500000) == 0);
        CHECK(GuildGoldDrawableAmount(true, true, false, 1000, 0, 500000) == 0);
        CHECK(GuildGoldDrawableAmount(true, true, true, 1000, 0, 500000) == 1000);
        CHECK(GuildGoldDrawableAmount(true, true, true, 1000, 400, 500000) == 600);
        CHECK(GuildGoldDrawableAmount(true, true, true, 0, 0, 500000) == 0);
        CHECK(GuildGoldDrawableAmount(true, true, true, 1000, 0, 0) == 0);
        CHECK(GuildGoldDrawableAmount(true, true, true, 1000, 0, 5) == 5);
        CHECK(GuildGoldDrawableAmount(true, true, true, 1000, 1200, 500000) == 0);
    }

    // 3. The price ceiling the buy loop sets: 3x the item's market unit value,
    //    so an order with no `gold=` cap (an unlimited budget) still refuses a
    //    listing far above the reference.
    {
        std::uint64_t const unitValue = 100;   // 1 silver per unit
        std::uint64_t const ceiling = ai::AhComputeMaxUnitPrice(unitValue, 0, 0);
        CHECK(ceiling == 300);

        ai::AhBuyInput in;
        in.auctionId = 1;
        in.itemId = 2770; // Copper Ore
        in.isCommodity = true;
        in.isNeededMatOrExplicit = true;
        in.count = 20;
        in.budgetCopper = std::numeric_limits<std::uint64_t>::max(); // no gold= cap
        in.maxUnitPrice = ceiling;

        in.buyoutOrUnitPrice = 500000; // 5000 gold per unit: an absurd listing
        ai::AhBuyDecision const absurd = ai::DecideAhBuy(in);
        CHECK(!absurd.shouldBuy);
        CHECK(std::string(absurd.reason) == "over-price-ceiling");

        in.buyoutOrUnitPrice = 300; // at the reference: allowed
        ai::AhBuyDecision const fair = ai::DecideAhBuy(in);
        CHECK(fair.shouldBuy);
        CHECK(std::string(fair.reason) == "ok");

        // A single (non-commodity) item is judged by its per-unit buyout.
        in.isCommodity = false;
        in.count = 1;
        in.buyoutOrUnitPrice = 500000;
        CHECK(!ai::DecideAhBuy(in).shouldBuy);
        in.buyoutOrUnitPrice = ceiling;
        CHECK(ai::DecideAhBuy(in).shouldBuy);

        // Vendor prices are the fallback reference when no market value exists.
        CHECK(ai::AhComputeMaxUnitPrice(0, 250, 0) == 1000);
        CHECK(ai::AhComputeMaxUnitPrice(0, 0, 25) == 250);
        CHECK(ai::AhComputeMaxUnitPrice(0, 0, 0) == 10000);
    }

    // 4. Cash-on-delivery mail is never an order's supply: taking it charges
    //    the bot the sender's price, which is not an order purchase.
    {
        CHECK(MailOffersOrderItem(0, 0, 2770, 2770));
        CHECK(!MailOffersOrderItem(0, 5000, 2770, 2770)); // COD
        CHECK(!MailOffersOrderItem(2, 0, 2770, 2770));    // deleted
        CHECK(!MailOffersOrderItem(0, 0, 2771, 2770));    // another item
    }

    // 5. The switch is the order-level gate: on, the guild pays first; off, the
    //    order spends only the bot's own gold. An empty bank or a spent cap
    //    leaves nothing to draw, so the same purchase falls back to the purse.
    {
        CHECK(GuildGoldFundsOrder(true, true, true, true));
        CHECK(!GuildGoldFundsOrder(false, true, true, true));

        // A bank with no copper and a cap with no room both draw nothing.
        CHECK(GuildGoldDrawableAmount(true, true, true, 500, 0, 0) == 0);
        CHECK(GuildGoldDrawableAmount(true, true, true, 0, 0, 500000) == 0);
        CHECK(GuildGoldDrawableAmount(true, true, true, 500, 500, 500000) == 0);

        // Held guild gold already covers the price: no banker trip.
        CHECK(GuildGoldWithdrawPlan(300, 300, 500) == 0);
        // The daily limit is the core's; the cap still bounds the plan here.
        CHECK(GuildGoldWithdrawPlan(500, 0, 200) == 200);
    }

    // 6. A refused withdrawal is not retried for the same listing: the leg
    //    gives up after its bounded trips, the bank stays off that listing for
    //    the cooldown, and the buy falls back to the bot's own gold instead of
    //    stalling at the banker.
    {
        CHECK(GuildGoldTopUpAllowed(42, 0, 100, true));
        CHECK(!GuildGoldTopUpAllowed(42, 42, 100, true)); // same listing, already tried
        CHECK(!GuildGoldTopUpAllowed(42, 0, 100, false)); // switch off
        CHECK(!GuildGoldTopUpAllowed(42, 0, 0, true));    // nothing to withdraw
        CHECK(BankTopUpCoolingDown(1000, 999));
        CHECK(!BankTopUpCoolingDown(1000 + kBankTopUpCooldownMs, 1000));
        CHECK(!BankerTopUpGivesUp(kBankerTopUpTrips - 1));
        CHECK(BankerTopUpGivesUp(kBankerTopUpTrips));
        CHECK(BankerWalkOutOfTime(kBankerTopUpWalkMs, 0) == false); // unset clock
        CHECK(BankerWalkOutOfTime(1 + kBankerTopUpWalkMs, 1));
    }

    if (g_failures == 0)
        std::printf("PASS: test_guild_order_money\n");
    else
        std::printf("FAIL: test_guild_order_money (%d failed)\n", g_failures);
    return g_failures ? 1 : 0;
}
