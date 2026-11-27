// Pure unit tests for the guild-order host supply rules (TbHostGuildOrderSupplyPure.h):
// the farm-order shop refusal, the order's spend cap and the guild-gold-first funding.
// Build & run from repo root:
//   g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_guild_order_supply.cpp -o /tmp/test_guild_order_supply && /tmp/test_guild_order_supply

#include "forever/src/host/TbHostGuildOrderSupplyPure.h"

#include <cassert>
#include <cstdint>
#include <iostream>
#include <limits>

int main()
{
    using namespace tbhost::guild_order_supply;
    int passed = 0;

    // 1. A farm order is refused for an item a shop sells without a stock limit.
    {
        assert(RefuseFarmShopItem(true, false));    // every shop row is unlimited
        assert(!RefuseFarmShopItem(true, true));    // a limited-stock vendor makes it farmable
        assert(!RefuseFarmShopItem(false, false));  // no shop sells it: the wild is the source
        assert(!RefuseFarmShopItem(false, true));
        ++passed;
    }

    // 2. The order's remaining spend: own gold spent plus guild gold spent
    //    (withdrawn and no longer in hand), never negative.
    {
        assert(OrderCapRemaining(false, 0, 500, 300, 100) == std::numeric_limits<uint32_t>::max());
        assert(OrderCapRemaining(true, 1000, 200, 300, 100) == 600); // 200 own + 200 guild spent
        assert(OrderCapRemaining(true, 1000, 0, 0, 400) == 1000);   // held gold is not spent yet
        assert(OrderCapRemaining(true, 1000, 1000, 0, 0) == 0);
        assert(OrderCapRemaining(true, 1000, 5000, 500, 0) == 0);    // saturates, never wraps
        assert(OrderCapRemaining(true, 0, 0, 0, 0) == 0);            // gold=0: nothing to spend
        ++passed;
    }

    // 3. Guild gold pays first: the price up to what the bot holds, own gold the rest.
    {
        assert(GuildGoldShare(100, 0) == 0);
        assert(GuildGoldShare(100, 40) == 40);
        assert(GuildGoldShare(100, 300) == 100);
        ++passed;
    }

    // 4. What to withdraw before a planned buy: the gap between the price and
    //    the guild gold in hand, never past what the cap could still consume.
    {
        assert(GuildGoldWithdrawPlan(500, 100, 1000) == 400);
        assert(GuildGoldWithdrawPlan(500, 0, 1000) == 500);
        assert(GuildGoldWithdrawPlan(500, 600, 1000) == 0);
        assert(GuildGoldWithdrawPlan(500, 0, 0) == 0);
        assert(GuildGoldWithdrawPlan(500, 0, 300) == 300);   // cap smaller than the price
        assert(GuildGoldWithdrawPlan(500, 200, 300) == 100); // only the cap's gap
        assert(GuildGoldWithdrawPlan(500, 0, std::numeric_limits<uint32_t>::max()) == 500);
        ++passed;
    }

    // 5. One top-up per listing: a failed one is not retried until another
    //    listing shows, and the switch off means the bot's own gold only.
    {
        assert(GuildGoldTopUpAllowed(7, 0, 400, true));
        assert(!GuildGoldTopUpAllowed(7, 7, 400, true));
        assert(GuildGoldTopUpAllowed(8, 7, 400, true));
        assert(!GuildGoldTopUpAllowed(7, 0, 0, true));
        assert(!GuildGoldTopUpAllowed(7, 0, 400, false));
        assert(!GuildGoldTopUpAllowed(0, 0, 400, true));
        ++passed;
    }

    // 6. A banker leg that moved nothing waits out the cooldown instead of
    //    walking again on the next listing.
    {
        assert(!BankTopUpCoolingDown(1000, 0));
        assert(BankTopUpCoolingDown(1000, 1));
        assert(BankTopUpCoolingDown(kBankTopUpCooldownMs, 1));
        assert(!BankTopUpCoolingDown(kBankTopUpCooldownMs + 1, 1));
        ++passed;
    }

    std::cout << "PASS: test_guild_order_supply (" << passed << " checks, 0 failed)\n";
    return 0;
}
