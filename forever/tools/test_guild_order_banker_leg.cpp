// Behavioural check of forever/src/host/TbHostGuildOrderBankerLeg.cpp against
// forever/tools/guild_order_banker_leg_fakes: the leg survives the ticks the
// auctioneer is out of reach, withdraws only what the plan still needs, and
// gives up after a bounded number of trips that moved nothing instead of
// walking banker -> auctioneer forever.
// Build & run from repo root:
//   g++ -std=c++17 -O1 -Wall -Wextra -I forever/tools/guild_order_banker_leg_fakes
//       -I forever/src forever/tools/test_guild_order_banker_leg.cpp
//       forever/src/host/TbHostGuildOrderBankerLeg.cpp -o /tmp/test_guild_order_banker_leg
//   /tmp/test_guild_order_banker_leg

#include "GameObject.h"
#include "Player.h"
#include "host/TbHostGuild.h"
#include "host/TbHostGuildOrderBankerLeg.h"

#include <cstdio>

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

using namespace tbhost::guild_orders;
using namespace tbhost::guild_order_supply;

ObjectGuid const kBankerGuid(9001);
uint64_t const kTickMs = 100;  // one server tick between two leg calls

void ResetWorld(Player& bot)
{
    tbhost::guild::BankState() = tbhost::guild::FakeBankState{};
    bot = Player{};
    bot.guid = ObjectGuid(101);
}

} // namespace

int main()
{
    GameObject banker;
    banker.guid = kBankerGuid;
    banker.x = 10.0f;
    banker.y = 20.0f;
    banker.z = 30.0f;

    // 1. A leg out of the banker's reach keeps walking across ticks: the walk
    //    is not dropped (and the auctioneer check has to wait for it).
    {
        Player bot;
        ResetWorld(bot);
        tbhost::guild::BankState().banker = &banker;
        tbhost::guild::BankState().withdrawable = 1000;
        bot.canInteractBanker = false;

        BankerLegTick first = StartBankerLeg(101, &bot, 42, 500, 0, 1000, 1000);
        CHECK(first.result == BankerLegResult::Walking);
        CHECK(first.auctionId == 42);
        CHECK(HasBankerLeg(101));
        CHECK(BankerLegAuctionId(101) == 42);
        CHECK(bot.motion.moveCount == 1);
        CHECK(bot.motion.lastX == banker.x && bot.motion.lastY == banker.y && bot.motion.lastZ == banker.z);

        BankerLegTick second = ResumeBankerLeg(101, &bot, 0, 1000, 1000 + kTickMs);
        CHECK(second.result == BankerLegResult::Walking);
        CHECK(second.failedTrips == 0);
        CHECK(HasBankerLeg(101));
        CHECK(bot.motion.moveCount == 2);
    }

    // 2. In reach the leg withdraws only the part of the price the bot does
    //    not hold, within the cap, and the leg ends with the copper moved.
    {
        Player bot;
        ResetWorld(bot);
        tbhost::guild::BankState().banker = &banker;
        tbhost::guild::BankState().withdrawable = 1000;

        // price 500, held 100, cap left 300: withdraw 200, not 400.
        BankerLegTick tick = StartBankerLeg(102, &bot, 42, 500, 100, 300, 1000);
        CHECK(tick.result == BankerLegResult::Withdrawn);
        CHECK(tick.copper == 200);
        // The host puts an unrecorded draw back at this banker.
        CHECK(tick.bankerGuid == kBankerGuid);
        CHECK(bot.money == 200);
        CHECK(tbhost::guild::BankState().withdrawals.size() == 1);
        CHECK(tbhost::guild::BankState().withdrawals[0] == 200);
        CHECK(!HasBankerLeg(102));
        CHECK(bot.motion.moveCount == 0);
    }

    // 3. Nothing left to withdraw: no leg is left behind.
    {
        Player bot;
        ResetWorld(bot);
        tbhost::guild::BankState().banker = &banker;
        tbhost::guild::BankState().withdrawable = 1000;

        BankerLegTick tick = StartBankerLeg(103, &bot, 42, 500, 500, 1000, 1000);
        CHECK(tick.result == BankerLegResult::NoLeg);
        CHECK(!HasBankerLeg(103));
        CHECK(tbhost::guild::BankState().withdrawals.empty());
    }

    // 4. A bank that refuses the withdrawal (rank right, daily limit, empty
    //    bank) is tried a bounded number of times and then given up: the bot
    //    does not walk there forever.
    {
        Player bot;
        ResetWorld(bot);
        tbhost::guild::BankState().banker = &banker;
        tbhost::guild::BankState().refuseWithdraw = true;

        BankerLegTick first = StartBankerLeg(104, &bot, 42, 500, 0, 1000, 1000);
        CHECK(first.result == BankerLegResult::Walking);
        CHECK(first.failedTrips == 1);
        CHECK(HasBankerLeg(104));

        BankerLegTick second = ResumeBankerLeg(104, &bot, 0, 1000, 1000 + kTickMs);
        CHECK(second.result == BankerLegResult::Walking);
        CHECK(second.failedTrips == 2);

        BankerLegTick third = ResumeBankerLeg(104, &bot, 0, 1000, 1000 + 2 * kTickMs);
        CHECK(third.result == BankerLegResult::GaveUp);
        CHECK(third.failedTrips == kBankerTopUpTrips);
        CHECK(third.auctionId == 42);
        CHECK(!HasBankerLeg(104));
        CHECK(bot.motion.moveCount == 0);
    }

    // 5. A banker the bot cannot path to is a trip that never arrives: each
    //    walk budget spent counts one trip, and the leg gives up at the limit.
    {
        Player bot;
        ResetWorld(bot);
        tbhost::guild::BankState().banker = &banker;
        tbhost::guild::BankState().withdrawable = 1000;
        bot.canInteractBanker = false;

        uint64_t now = 5000;
        BankerLegTick tick = StartBankerLeg(105, &bot, 42, 500, 0, 1000, now);
        CHECK(tick.result == BankerLegResult::Walking && tick.failedTrips == 0);
        for (uint32_t trip = 1; trip < kBankerTopUpTrips; ++trip)
        {
            now += kBankerTopUpWalkMs;
            tick = ResumeBankerLeg(105, &bot, 0, 1000, now);
            CHECK(tick.result == BankerLegResult::Walking);
            CHECK(tick.failedTrips == trip);
            CHECK(HasBankerLeg(105));
        }
        now += kBankerTopUpWalkMs;
        tick = ResumeBankerLeg(105, &bot, 0, 1000, now);
        CHECK(tick.result == BankerLegResult::GaveUp);
        CHECK(tick.failedTrips == kBankerTopUpTrips);
        CHECK(!HasBankerLeg(105));
        // One walk per trip, never a move back to the auctioneer.
        CHECK(bot.motion.moveCount == kBankerTopUpTrips);
        CHECK(tbhost::guild::BankState().withdrawals.empty());
    }

    // 6. No banker at all counts the same way.
    {
        Player bot;
        ResetWorld(bot);
        tbhost::guild::BankState().withdrawable = 1000;

        BankerLegTick tick = StartBankerLeg(106, &bot, 42, 500, 0, 1000, 1000);
        CHECK(tick.result == BankerLegResult::Walking && tick.failedTrips == 1);
        CHECK(bot.motion.moveCount == 0);  // nowhere to walk
        tick = ResumeBankerLeg(106, &bot, 0, 1000, 1000 + kTickMs);
        CHECK(tick.result == BankerLegResult::Walking && tick.failedTrips == 2);
        tick = ResumeBankerLeg(106, &bot, 0, 1000, 1000 + 2 * kTickMs);
        CHECK(tick.result == BankerLegResult::GaveUp && tick.failedTrips == kBankerTopUpTrips);
        CHECK(!HasBankerLeg(106));
    }

    // 7. A new listing restarts the trip count; the trip budget is per listing.
    {
        Player bot;
        ResetWorld(bot);
        tbhost::guild::BankState().banker = &banker;
        tbhost::guild::BankState().refuseWithdraw = true;

        StartBankerLeg(107, &bot, 42, 500, 0, 1000, 1000);
        BankerLegTick tick = ResumeBankerLeg(107, &bot, 0, 1000, 1000 + kTickMs);
        CHECK(tick.failedTrips == 2);

        tick = StartBankerLeg(107, &bot, 43, 500, 0, 1000, 1000 + 2 * kTickMs);
        CHECK(tick.auctionId == 43);
        CHECK(tick.failedTrips == 1);
        CHECK(BankerLegAuctionId(107) == 43);
    }

    // 8. The leg can be dropped when the order goes away.
    {
        Player bot;
        ResetWorld(bot);
        tbhost::guild::BankState().banker = &banker;
        tbhost::guild::BankState().withdrawable = 1000;
        bot.canInteractBanker = false;

        StartBankerLeg(108, &bot, 42, 500, 0, 1000, 1000);
        CHECK(HasBankerLeg(108));
        ForgetBankerLeg(108);
        CHECK(!HasBankerLeg(108));
        CHECK(ResumeBankerLeg(108, &bot, 0, 1000, 1000 + kTickMs).result == BankerLegResult::NoLeg);
    }

    if (g_failures == 0)
        std::printf("PASS: test_guild_order_banker_leg\n");
    else
        std::printf("FAIL: test_guild_order_banker_leg (%d failed)\n", g_failures);
    return g_failures ? 1 : 0;
}
