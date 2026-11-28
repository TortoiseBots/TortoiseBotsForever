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

    // 2. Only a spawned vendor's gold-priced, unconditioned row makes an item
    //    a shop item: currency rows, gated rows and non-item rows do not.
    {
        assert(VendorRowSellsForGold(true, 0, 0));
        assert(!VendorRowSellsForGold(true, 35, 0));   // currency-only shelf
        assert(!VendorRowSellsForGold(true, 0, 42));   // reputation/class gated
        assert(!VendorRowSellsForGold(true, 35, 42));
        assert(!VendorRowSellsForGold(false, 0, 0));   // not an item row
        ++passed;
    }

    // 3. A farm order defers to mail only when the attachment has arrived and
    //    a mailbox is in reach; mail in transit must not park the order.
    {
        assert(FarmDefersToMail(true, true));
        assert(!FarmDefersToMail(false, true));  // still in transit: gather instead
        assert(!FarmDefersToMail(true, false));  // arrived but no mailbox in reach
        assert(!FarmDefersToMail(false, false));
        ++passed;
    }

    // 4. The order's remaining spend: own gold spent plus guild gold spent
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

    // 5. Guild gold pays first: the price up to what the bot holds, own gold the rest.
    {
        assert(GuildGoldShare(100, 0) == 0);
        assert(GuildGoldShare(100, 40) == 40);
        assert(GuildGoldShare(100, 300) == 100);
        ++passed;
    }

    // 6. What to withdraw before a planned buy: the gap between the price and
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

    // 7. One top-up per listing: a failed one is not retried until another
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

    // 8. A banker leg that moved nothing waits out the cooldown instead of
    //    walking again on the next listing.
    {
        assert(!BankTopUpCoolingDown(1000, 0));
        assert(BankTopUpCoolingDown(1000, 1));
        assert(BankTopUpCoolingDown(kBankTopUpCooldownMs, 1));
        assert(!BankTopUpCoolingDown(kBankTopUpCooldownMs + 1, 1));
        ++passed;
    }

    // 9. Purchases and refunds stay distinct in the cap ledger: refunding
    //    unspent guild gold reduces both held and withdrawn without counting as
    //    purchase spending.
    {
        uint32_t withdrawn = 500;
        uint32_t held = 500;
        uint32_t ownSpent = 0;
        ApplyOrderPurchase(300, held, ownSpent);
        assert(held == 200);
        assert(ownSpent == 0);
        assert(OrderCapRemaining(true, 1000, ownSpent, withdrawn, held) == 700);
        ApplyGuildGoldRefund(200, withdrawn, held);
        assert(held == 0);
        assert(withdrawn == 300);
        assert(OrderCapRemaining(true, 1000, ownSpent, withdrawn, held) == 700);
        // Full refund of unspent withdrawal leaves full budget intact.
        uint32_t fullWithdrawn = 400;
        uint32_t fullHeld = 400;
        ApplyGuildGoldRefund(400, fullWithdrawn, fullHeld);
        assert(fullWithdrawn == 0 && fullHeld == 0);
        assert(OrderCapRemaining(true, 1000, 0, fullWithdrawn, fullHeld) == 1000);
        ++passed;
    }

    // 10. Active pending-buy reservation blocks early refund; released,
    //    finished, or cancelled rows allow it, and available refund cash
    //    never dips into reserved held gold.
    {
        assert(!RefundAllowedForOrder(true, false, false, true, true));
        assert(RefundAllowedForOrder(true, false, false, true, false));
        assert(RefundAllowedForOrder(true, false, false, false, true));
        assert(RefundAllowedForOrder(true, true, false, true, true));
        assert(RefundAllowedForOrder(true, false, true, true, true));
        assert(!RefundAllowedForOrder(false, false, false, false, false));
        assert(AvailableRefundCash(900, 300) == 600);
        assert(AvailableRefundCash(300, 300) == 0);
        assert(AvailableRefundCash(200, 300) == 0);
        ++passed;
    }

    // 11. Replacement detection distinguishes in-place updates from new orders
    //    or clearing a cancelled stub.
    {
        assert(!IsOrderReplacement(100, 2840, 1, 7, false, 100, 2840, 1, 7, false));
        assert(!IsOrderReplacement(100, 2840, 1, 7, false, 100, 2840, 1, 7, true)); // CancelOrder stub
        assert(!IsOrderReplacement(100, 2840, 1, 7, true, 100, 2840, 1, 7, true));  // stub partial refund
        assert(IsOrderReplacement(100, 2840, 1, 7, false, 0, 2840, 1, 7, false));   // fresh create
        assert(IsOrderReplacement(100, 2840, 1, 7, false, 101, 2840, 1, 7, false)); // different order
        assert(IsOrderReplacement(100, 2840, 1, 7, true, 100, 2840, 1, 7, false));  // un-cancelling stub
        ++passed;
    }

    // 12. A banker leg is bounded: after a few trips that moved nothing the
    //     listing is refused the bank instead of walking banker -> auction
    //     forever, and a walk that outruns its budget counts as a failed trip.
    {
        assert(kBankerTopUpTrips >= 2);
        assert(!BankerTopUpGivesUp(0));
        assert(!BankerTopUpGivesUp(kBankerTopUpTrips - 1));
        assert(BankerTopUpGivesUp(kBankerTopUpTrips));
        assert(BankerTopUpGivesUp(kBankerTopUpTrips + 1));
        assert(!BankerWalkOutOfTime(1000, 0)); // never started
        assert(!BankerWalkOutOfTime(1000 + kBankerTopUpWalkMs - 1, 1000));
        assert(BankerWalkOutOfTime(1000 + kBankerTopUpWalkMs, 1000));
        ++passed;
    }

    std::cout << "PASS: test_guild_order_supply (" << passed << " checks, 0 failed)\n";
    return 0;
}
