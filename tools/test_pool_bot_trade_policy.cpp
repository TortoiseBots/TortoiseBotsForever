// Standalone regression test for issue #469: pool-bot trade safety policy.
// Exercises the pure decision rules that must not regress — mode parsing
// (fail closed), the inbound stranger gate, the buy/sell settle gate, the
// trade-channel mention guard, and the excluded-prefix check — without a
// database or a running core.
//
// Build and run:
//   g++ -std=c++17 -Wall -Wextra tools/test_pool_bot_trade_policy.cpp -o /tmp/test_pool_bot_trade
//   /tmp/test_pool_bot_trade

#include "../runtime/PoolBotTradePolicy.h"
#include "../forever/src/host/TbAddonTradePure.h"

#include <cstdlib>
#include <iostream>

#define CHECK(x) do { \
    if (!(x)) { \
        std::cerr << "Assertion failed at line " << __LINE__ << ": " #x "\n"; \
        std::exit(1); \
    } \
} while (0)

using TortoiseBots::PoolBotTradeAllowed;
using TortoiseBots::PoolBotTradeCompletionAllowed;
using TortoiseBots::PoolBotTradeMode;
using TortoiseBots::PoolBotTradeSettleAllowed;
using TortoiseBots::PoolBotTradeWindowAllowed;
using TortoiseBots::ParsePoolBotTradeMode;
using TortoiseBots::TradeTextExcluded;

int main()
{
    std::cout << "Starting TortoiseBots pool-bot trade policy tests...\n";

    // 1. Mode parsing: donor 0-3 plus our open 4; garbage fails closed.
    CHECK(ParsePoolBotTradeMode(0) == PoolBotTradeMode::Off);
    CHECK(ParsePoolBotTradeMode(1) == PoolBotTradeMode::Trusted);
    CHECK(ParsePoolBotTradeMode(2) == PoolBotTradeMode::BuyOnly);
    CHECK(ParsePoolBotTradeMode(3) == PoolBotTradeMode::SellOnly);
    CHECK(ParsePoolBotTradeMode(4) == PoolBotTradeMode::On);
    CHECK(ParsePoolBotTradeMode(-1) == PoolBotTradeMode::Off);
    CHECK(ParsePoolBotTradeMode(99) == PoolBotTradeMode::Off);
    std::cout << "  [PASS] mode parsing fails closed\n";

    // 2. Non-pool (owned/hired) bots never reach the gate: always allowed.
    CHECK(PoolBotTradeAllowed(PoolBotTradeMode::Off, false, false, false, false));
    CHECK(PoolBotTradeSettleAllowed(PoolBotTradeMode::Off, false, true, true));
    std::cout << "  [PASS] owned/hired bots bypass the gates\n";

    // 3. Off/Trusted: strangers refused, master/group/hire-master pass.
    CHECK(!PoolBotTradeAllowed(PoolBotTradeMode::Off, true, false, false, false));
    CHECK(!PoolBotTradeAllowed(PoolBotTradeMode::Trusted, true, false, false, false));
    CHECK(PoolBotTradeAllowed(PoolBotTradeMode::Off, true, true, false, false));
    CHECK(PoolBotTradeAllowed(PoolBotTradeMode::Off, true, false, true, false));
    CHECK(PoolBotTradeAllowed(PoolBotTradeMode::Off, true, false, false, true));
    CHECK(PoolBotTradeAllowed(PoolBotTradeMode::Trusted, true, true, false, false));
    CHECK(PoolBotTradeAllowed(PoolBotTradeMode::Trusted, true, false, true, false));
    CHECK(PoolBotTradeAllowed(PoolBotTradeMode::Trusted, true, false, false, true));
    std::cout << "  [PASS] safe modes keep strangers out, masters in\n";

    // 4. Open modes let strangers open a window (settle gate restricts).
    // Review regression pin: TradeStatusAction reconciles this with the
    // legacy master/group shouldTrade block, so modes 2/3/4 and ungrouped
    // owners/hire-masters actually reach CheckTrade instead of being
    // cancelled by the legacy block.
    CHECK(PoolBotTradeAllowed(PoolBotTradeMode::BuyOnly, true, false, false, false));
    CHECK(PoolBotTradeAllowed(PoolBotTradeMode::SellOnly, true, false, false, false));
    CHECK(PoolBotTradeAllowed(PoolBotTradeMode::On, true, false, false, false));
    std::cout << "  [PASS] open modes admit strangers to the window\n";

    // 5. Settle: Off completes nothing with value; Trusted completes all;
    // BuyOnly takes without giving; SellOnly gives without taking; On all.
    CHECK(!PoolBotTradeSettleAllowed(PoolBotTradeMode::Off, true, true, false));
    CHECK(!PoolBotTradeSettleAllowed(PoolBotTradeMode::Off, true, false, true));
    CHECK(PoolBotTradeSettleAllowed(PoolBotTradeMode::Off, true, false, false));
    CHECK(PoolBotTradeSettleAllowed(PoolBotTradeMode::Trusted, true, true, false));
    CHECK(PoolBotTradeSettleAllowed(PoolBotTradeMode::Trusted, true, false, true));
    CHECK(PoolBotTradeSettleAllowed(PoolBotTradeMode::BuyOnly, true, false, true));
    CHECK(!PoolBotTradeSettleAllowed(PoolBotTradeMode::BuyOnly, true, true, false));
    CHECK(!PoolBotTradeSettleAllowed(PoolBotTradeMode::BuyOnly, true, true, true));
    CHECK(PoolBotTradeSettleAllowed(PoolBotTradeMode::SellOnly, true, true, false));
    CHECK(!PoolBotTradeSettleAllowed(PoolBotTradeMode::SellOnly, true, false, true));
    CHECK(!PoolBotTradeSettleAllowed(PoolBotTradeMode::SellOnly, true, true, true));
    CHECK(PoolBotTradeSettleAllowed(PoolBotTradeMode::On, true, true, true));
    std::cout << "  [PASS] settle gate follows the mode\n";

    // 6. Host gate per mode: non-pool bots keep the ordinary owner rule,
    // a pool bot's master/group always passes, and open modes admit a
    // stranger. Completion follows the same split.
    CHECK(!PoolBotTradeWindowAllowed(PoolBotTradeMode::On, false, false, false));
    CHECK(!PoolBotTradeWindowAllowed(PoolBotTradeMode::On, false, false, true));
    CHECK(!PoolBotTradeCompletionAllowed(PoolBotTradeMode::On, false, false, false, false, true));
    CHECK(!PoolBotTradeCompletionAllowed(PoolBotTradeMode::On, false, false, true, false, true));
    CHECK(PoolBotTradeWindowAllowed(PoolBotTradeMode::Off, false, true, false));
    CHECK(PoolBotTradeCompletionAllowed(PoolBotTradeMode::Off, false, true, false, true, true));

    for (PoolBotTradeMode const mode : { PoolBotTradeMode::Off, PoolBotTradeMode::Trusted,
             PoolBotTradeMode::BuyOnly, PoolBotTradeMode::SellOnly, PoolBotTradeMode::On })
    {
        CHECK(PoolBotTradeWindowAllowed(mode, true, true, false));
        CHECK(PoolBotTradeCompletionAllowed(mode, true, true, false, true, true));
        CHECK(PoolBotTradeWindowAllowed(mode, true, false, true));
        CHECK(PoolBotTradeCompletionAllowed(mode, true, false, true, true, true));
    }

    CHECK(!PoolBotTradeWindowAllowed(PoolBotTradeMode::Off, true, false, false));
    CHECK(!PoolBotTradeWindowAllowed(PoolBotTradeMode::Trusted, true, false, false));
    CHECK(!PoolBotTradeCompletionAllowed(PoolBotTradeMode::Off, true, false, false, true, false));
    CHECK(!PoolBotTradeCompletionAllowed(PoolBotTradeMode::Trusted, true, false, false, false, true));

    CHECK(PoolBotTradeWindowAllowed(PoolBotTradeMode::BuyOnly, true, false, false));
    CHECK(PoolBotTradeCompletionAllowed(PoolBotTradeMode::BuyOnly, true, false, false, false, true));
    CHECK(!PoolBotTradeCompletionAllowed(PoolBotTradeMode::BuyOnly, true, false, false, true, false));
    CHECK(!PoolBotTradeCompletionAllowed(PoolBotTradeMode::BuyOnly, true, false, false, true, true));

    CHECK(PoolBotTradeWindowAllowed(PoolBotTradeMode::SellOnly, true, false, false));
    CHECK(PoolBotTradeCompletionAllowed(PoolBotTradeMode::SellOnly, true, false, false, true, false));
    CHECK(!PoolBotTradeCompletionAllowed(PoolBotTradeMode::SellOnly, true, false, false, false, true));
    CHECK(!PoolBotTradeCompletionAllowed(PoolBotTradeMode::SellOnly, true, false, false, true, true));

    CHECK(PoolBotTradeWindowAllowed(PoolBotTradeMode::On, true, false, false));
    CHECK(PoolBotTradeCompletionAllowed(PoolBotTradeMode::On, true, false, false, true, true));
    CHECK(PoolBotTradeCompletionAllowed(PoolBotTradeMode::BuyOnly, true, false, false, false, false));
    CHECK(PoolBotTradeCompletionAllowed(PoolBotTradeMode::On, true, false, false, false, false));
    CHECK(!PoolBotTradeCompletionAllowed(PoolBotTradeMode::Off, true, false, false, false, false));
    CHECK(!PoolBotTradeCompletionAllowed(PoolBotTradeMode::Trusted, true, false, false, false, false));
    std::cout << "  [PASS] host open/settle gate follows the mode\n";

    // 7. Excluded prefixes: addon chatter never drives the trade action.
    CHECK(TradeTextExcluded("Questie: need [item]", "Questie"));
    CHECK(!TradeTextExcluded("WTS [item]", "Questie"));
    CHECK(!TradeTextExcluded("hi", "Questie: long prefix"));
    CHECK(!TradeTextExcluded("anything", ""));
    std::cout << "  [PASS] excluded prefixes match at the start only\n";

    // 8. The tick acts on the completion gate: a side the mode forbids is
    // cancelled, never accepted.
    {
        TortoiseBots::trade::TradeTickInput in;
        in.hasTrade = true;
        in.hasPartnerTrade = true;
        in.awaitingProposerBusy = true;
        in.traderAllowed = true;
        in.hisAccepted = true;
        in.myAccepted = false;
        in.settleAllowed = false;
        TortoiseBots::trade::TradeTickDecision const refused =
            TortoiseBots::trade::DecideTradeTick(in, TortoiseBots::trade::TradeBotState{});
        CHECK(refused.action == TortoiseBots::trade::TradeTickAction::Cancel);

        in.settleAllowed = true;
        TortoiseBots::trade::TradeTickDecision const accepted =
            TortoiseBots::trade::DecideTradeTick(in, TortoiseBots::trade::TradeBotState{});
        CHECK(accepted.action == TortoiseBots::trade::TradeTickAction::AcceptTrade);
    }
    std::cout << "  [PASS] tick cancels a forbidden completion\n";

    std::cout << "pool-bot trade policy: OK\n";
    return 0;
}
