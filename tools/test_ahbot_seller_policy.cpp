// Standalone policy test for the offline auction-house seller's ForeverCore rules
// (forever/src/host/TbHostAhBotPure.h): houses, coexistence with the organic bot market and the
// core-AHBot guard.
// Build and run:
//   g++ -std=c++17 -Wall -Wextra tools/test_ahbot_seller_policy.cpp -o /tmp/test_ahbot_seller_policy && /tmp/test_ahbot_seller_policy

#include "../forever/src/host/TbHostAhBotPure.h"

#include <cstdio>
#include <cstdlib>

namespace
{
int checks = 0;
#define CHECK(cond) do { \
    ++checks; \
    if (!(cond)) { \
        std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        std::exit(1); \
    } \
} while (0)
} // namespace

int main()
{
    using namespace tbhost::ahbot;

    // ForeverCore's house ids, not the 1.12 ids TB's AhBotServicePolicy uses.
    {
        CHECK(kHouseNeutral == 1);
        CHECK(kHouseAlliance == 2);
        CHECK(kHouseHorde == 6);
    }

    // Two-side interaction folds the faction houses into the neutral one; otherwise all three.
    {
        auto merged = EnabledHouses(true);
        CHECK(merged.size() == 1 && merged[0] == kHouseNeutral);

        auto normal = EnabledHouses(false);
        CHECK(normal.size() == 3);
        CHECK(normal[0] == kHouseAlliance);
        CHECK(normal[1] == kHouseHorde);
        CHECK(normal[2] == kHouseNeutral);
    }

    {
        CHECK(FactionOfHouse(kHouseAlliance) == HouseFaction::Alliance);
        CHECK(FactionOfHouse(kHouseHorde) == HouseFaction::Horde);
        CHECK(FactionOfHouse(kHouseNeutral) == HouseFaction::Neutral);
        // The goblin house is not a seller house.
        CHECK(FactionOfHouse(7) == HouseFaction::Neutral);
    }

    // A seller posts only in its own faction house and in the neutral one.
    {
        CHECK(HouseTakesSeller(true, kHouseAlliance));
        CHECK(!HouseTakesSeller(true, kHouseHorde));
        CHECK(HouseTakesSeller(false, kHouseHorde));
        CHECK(!HouseTakesSeller(false, kHouseAlliance));
        CHECK(HouseTakesSeller(true, kHouseNeutral));
        CHECK(HouseTakesSeller(false, kHouseNeutral));
    }

    // Coexistence caps: three per item, one beside a foreign listing.
    {
        CHECK(SellerMayListItem(0, 0));
        CHECK(SellerMayListItem(2, 0));
        CHECK(!SellerMayListItem(3, 0));
        CHECK(SellerMayListItem(0, 5));
        CHECK(!SellerMayListItem(1, 1));
        CHECK(!SellerMayListItem(2, 1));
    }

    // Price beside bot listings: TB price when no foreign listing, vendor floor, five-times cap.
    {
        CHECK(CoexistUnitPrice(100, 0, 0) == 100);
        CHECK(CoexistUnitPrice(0, 0, 0) == 1);
        // Never under the vendor.
        CHECK(CoexistUnitPrice(5, 0, 40) == 40);
        // Far above the bot market: capped at five times the cheapest foreign unit price.
        CHECK(CoexistUnitPrice(1000, 10, 1) == 50);
        CHECK(CoexistUnitPrice(1000, 200, 1) == 1000);
        // The cap never drops below the vendor floor (5 x 10 is above 40, so the cap holds).
        CHECK(CoexistUnitPrice(1000, 10, 40) == 50);
        // A cap that would fall under the vendor keeps the vendor price.
        CHECK(CoexistUnitPrice(1000, 2, 40) == 40);
        // TB price below the foreign price is kept: undercutting the bots is allowed.
        CHECK(CoexistUnitPrice(7, 10, 1) == 7);
    }

    // A commodity stores the unit price; a total of zero count cannot divide.
    {
        CHECK(UnitPriceFromTotal(1000, 4) == 250);
        CHECK(UnitPriceFromTotal(3, 4) == 1);
        CHECK(UnitPriceFromTotal(0, 0) == 1);
    }

    // A job that cannot place a listing stops after the pick budget instead of spinning.
    {
        CHECK(!PickAttemptsExhausted(0));
        CHECK(!PickAttemptsExhausted(kPickAttemptsPerListing - 1));
        CHECK(PickAttemptsExhausted(kPickAttemptsPerListing));
        CHECK(PickAttemptsExhausted(kPickAttemptsPerListing + 3));
    }

    // The core AHBot guard: either of its halves running keeps the module seller off.
    {
        CHECK(!CoreAhBotRuns(false, false));
        CHECK(CoreAhBotRuns(true, false));
        CHECK(CoreAhBotRuns(false, true));
        CHECK(CoreAhBotRuns(true, true));
    }

    std::printf("PASS: %d checks\n", checks);
    return 0;
}
