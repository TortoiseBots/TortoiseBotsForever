// Standalone test of the won-roll pickup policy (ai/playerbot/policy/loot/LootRollPolicy.h):
//   g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_loot_won_pickup_policy.cpp -o /tmp/test_loot_won_pickup_policy && /tmp/test_loot_won_pickup_policy
//
// What it pins:
// - a won item left on the corpse is chased for the same 180 s the loot stack keeps a corpse, and an entry
//   without a start time is already expired (never chased, never resurrected);
// - only grey/white junk whose usage is vendor-like may be thrown out for a won item, and never an item that
//   does not even fit the bag slot holding it, a quest item, a tool, ammo, a reagent in use, a key, a bag or
//   the guild's order stock;
// - grey beats white, the cheapest stack goes first, and an autonomous alt may throw out nothing at all.
#include "ai/playerbot/policy/loot/LootRollPolicy.h"

#include <cstdint>
#include <cstdio>
#include <vector>

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

namespace
{
    // Raw ItemUsage values (ItemUsageValue.h): 0 NONE, 9 AH, 10 BROKEN_AH, 12 VENDOR are vendor-like.
    constexpr std::uint8_t kUsageNone = 0;
    constexpr std::uint8_t kUsageEquip = 1;
    constexpr std::uint8_t kUsageQuest = 4;
    constexpr std::uint8_t kUsageSkill = 5;
    constexpr std::uint8_t kUsageKeep = 11;
    constexpr std::uint8_t kUsageVendor = 12;

    ai::WonLootReliefCandidate Junk(std::uint32_t itemId, std::uint32_t quality, std::uint32_t sellValue,
        std::uint8_t usage = kUsageVendor)
    {
        ai::WonLootReliefCandidate c;
        c.itemId = itemId;
        c.quality = quality;
        c.stackSellValue = sellValue;
        c.usage = usage;
        return c;
    }

    int Pick(std::vector<ai::WonLootReliefCandidate> const& candidates, bool autonomousAlt = false)
    {
        return ai::SelectWonLootReliefIndex(candidates.data(), candidates.size(), autonomousAlt);
    }
}

static void pending_window_is_the_loot_stack_window()
{
    CHECK(ai::kWonLootPendingTimeoutSec == 180);
    constexpr std::int64_t now = 1000000;
    CHECK(!ai::WonLootPendingExpired(now, now));
    CHECK(!ai::WonLootPendingExpired(now - 179, now));
    CHECK(ai::WonLootPendingExpired(now - 180, now));
    CHECK(ai::WonLootPendingExpired(now - 5000, now));
    // No start time (0 or negative) is never a live pending entry.
    CHECK(ai::WonLootPendingExpired(0, now));
    CHECK(ai::WonLootPendingExpired(-5, now));
}

static void vendor_like_usage_is_disposable()
{
    CHECK(ai::IsWonLootDisposableUsage(kUsageNone));
    CHECK(ai::IsWonLootDisposableUsage(9));   // AH
    CHECK(ai::IsWonLootDisposableUsage(10));  // BROKEN_AH
    CHECK(ai::IsWonLootDisposableUsage(kUsageVendor));
    CHECK(!ai::IsWonLootDisposableUsage(kUsageEquip));
    CHECK(!ai::IsWonLootDisposableUsage(kUsageQuest));
    CHECK(!ai::IsWonLootDisposableUsage(kUsageSkill));
    CHECK(!ai::IsWonLootDisposableUsage(kUsageKeep));
}

static void eligibility_protects_what_the_bot_needs()
{
    CHECK(ai::IsWonLootReliefEligible(Junk(100, 0, 10), false));

    ai::WonLootReliefCandidate c = Junk(100, 0, 10);
    c.bagFitsWonItem = false;
    CHECK(!ai::IsWonLootReliefEligible(c, false));  // the slot could not take the won item anyway

    c = Junk(0, 0, 10);
    CHECK(!ai::IsWonLootReliefEligible(c, false));  // no item id

    c = Junk(100, 1, 10);
    c.isQuestItem = true;
    CHECK(!ai::IsWonLootReliefEligible(c, false));

    c = Junk(100, 0, 10);
    c.isProfessionTool = true;
    CHECK(!ai::IsWonLootReliefEligible(c, false));

    c = Junk(100, 0, 10);
    c.isGuildOrderStock = true;
    CHECK(!ai::IsWonLootReliefEligible(c, false));

    c = Junk(100, 0, 10);
    c.hasForceUsage = true;
    CHECK(!ai::IsWonLootReliefEligible(c, false));

    CHECK(!ai::IsWonLootReliefEligible(Junk(100, 0, 10), true));  // an autonomous alt throws out nothing
}

static void grey_goes_first_then_the_cheapest()
{
    // White, green and blue are never candidates by their own quality, but a cheap white loses to a grey.
    std::vector<ai::WonLootReliefCandidate> list = {
        Junk(1, 2, 1),        // green, 1 copper
        Junk(2, 0, 900),      // grey, 9 silver
        Junk(3, 1, 5),        // white, 5 copper
        Junk(4, 0, 100),      // grey, 1 silver
    };
    CHECK(Pick(list) == 3);  // cheapest grey

    list[3].stackSellValue = 1000;
    CHECK(Pick(list) == 1);  // the other grey

    list[1].stackSellValue = 0;
    CHECK(Pick(list) == 1);  // a free grey still beats every white

    std::vector<ai::WonLootReliefCandidate> whites = {
        Junk(10, 1, 400),
        Junk(11, 1, 4),
    };
    CHECK(Pick(whites) == 1);
    CHECK(Pick(whites, true) == -1);  // nothing may go for an autonomous alt
    CHECK(ai::SelectWonLootReliefIndex(nullptr, 0, false) == -1);
}

static void read_only_capacity_respects_eligibility_and_autonomous_alts()
{
    std::vector<ai::WonLootReliefCandidate> list = {
        Junk(1, 0, 10, kUsageKeep),   // protected
        Junk(2, 0, 20, kUsageVendor), // disposable
        Junk(3, 1, 30, kUsageVendor), // disposable
    };
    CHECK(ai::HasWonLootReliefCapacity(nullptr, 0, 0, true));
    CHECK(!ai::HasWonLootReliefCapacity(list.data(), list.size(), 1, true));
    CHECK(ai::HasWonLootReliefCapacity(list.data(), list.size(), 1, false));
    CHECK(ai::HasWonLootReliefCapacity(list.data(), list.size(), 2, false));
    CHECK(!ai::HasWonLootReliefCapacity(list.data(), list.size(), 3, false));
}

static void pickup_checks_guard_inventory_and_two_pending_wins()
{
    // Unreachable / invalid slot: makeRoom and autostore are never called, bags stay intact.
    int destroyed = 0;
    int stored = 0;
    CHECK(ai::AttemptWonLootSlotPickup(
        false,
        [&]() { ++destroyed; return true; },
        [&]() { ++stored; },
        [&]() { return true; }) == ai::WonLootPickupStatus::SlotInvalid);
    CHECK(destroyed == 0);
    CHECK(stored == 0);

    // Full bags (no disposable junk): autostore is never called.
    CHECK(ai::AttemptWonLootSlotPickup(
        true,
        [&]() { return false; },
        [&]() { ++stored; },
        [&]() { return true; }) == ai::WonLootPickupStatus::FullBags);
    CHECK(stored == 0);

    // Autostore did not consume the slot: caller must not clear the pending entry.
    CHECK(ai::AttemptWonLootSlotPickup(
        true,
        [&]() { ++destroyed; return true; },
        [&]() { ++stored; },
        [&]() { return false; }) == ai::WonLootPickupStatus::StoreFailed);
    CHECK(destroyed == 1);
    CHECK(stored == 1);

    // Reachable source with two pending wins and only one disposable stack:
    // win 1 frees 1 stack and succeeds; win 2 stops at FullBags without freeing anything else.
    int junkStacks = 1;
    int freeSlots = 0;
    struct Pending { unsigned slot; bool looted; };
    std::vector<Pending> wins = { {0, false}, {1, false} };
    for (Pending& win : wins)
    {
        ai::WonLootPickupStatus const st = ai::AttemptWonLootSlotPickup(
            true,
            [&]()
            {
                if (freeSlots > 0)
                    return true;
                if (junkStacks <= 0)
                    return false;
                --junkStacks;
                ++freeSlots;
                return true;
            },
            [&]()
            {
                if (freeSlots > 0)
                {
                    --freeSlots;
                    win.looted = true;
                }
            },
            [&]() { return win.looted; });
        if (win.slot == 0)
            CHECK(st == ai::WonLootPickupStatus::Taken);
        else
            CHECK(st == ai::WonLootPickupStatus::FullBags);
    }
    CHECK(junkStacks == 0);
    CHECK(freeSlots == 0);
    CHECK(wins[0].looted);
    CHECK(!wins[1].looted);
}

int main()
{
    pending_window_is_the_loot_stack_window();
    vendor_like_usage_is_disposable();
    eligibility_protects_what_the_bot_needs();
    grey_goes_first_then_the_cheapest();
    read_only_capacity_respects_eligibility_and_autonomous_alts();
    pickup_checks_guard_inventory_and_two_pending_wins();
    std::printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
