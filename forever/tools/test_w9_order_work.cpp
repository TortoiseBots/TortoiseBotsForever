// Pure unit tests for W9 guild order work step-choice policy (GuildOrderWorkPolicy.h).
// Build & run from repo root:
//   g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_w9_order_work.cpp -o /tmp/test_w9_order_work && /tmp/test_w9_order_work

#include "runtime/GuildOrderWorkPolicy.h"

#include <cassert>
#include <iostream>
#include <string>

int main()
{
    using namespace TortoiseBots::GuildOrders;
    int passed = 0;

    // 1. Failing case first: when no local craft/gather/AH source is in reach (no W4 travel),
    //    DecideOrderStep MUST return CannotTravel ("cannot: travel"), never Complete.
    {
        OrderStepInput in;
        in.type = OrderType::Craft;
        in.delivered = 0;
        in.want = 10;
        in.inBags = 0;
        OrderStepDecision const d = DecideOrderStep(in);
        assert(d.action == OrderStepAction::CannotTravel);
        assert(d.action != OrderStepAction::Complete);
        assert(std::string(d.reason) == "cannot: travel");
        ++passed;
    }

    // 2. Source priority for Craft order: craft > AH buy > gather. A craft
    //    order's own farm is the last resort, and a farm order never crafts
    //    or buys however able the bot is.
    {
        OrderStepInput in;
        in.type = OrderType::Craft;
        in.want = 10;
        in.canCraft = true;
        in.canGather = true;
        in.canBuyAh = true;
        assert(DecideOrderStep(in).action == OrderStepAction::Craft);

        in.canCraft = false;
        assert(DecideOrderStep(in).action == OrderStepAction::BuyAh);

        in.canBuyAh = false;
        assert(DecideOrderStep(in).action == OrderStepAction::Gather);
        ++passed;
    }

    // 2b. A farm order only farms: no craft and no AH buy, even when both are
    //     in reach, and gathering is the one source it uses.
    {
        OrderStepInput in;
        in.type = OrderType::Farm;
        in.want = 5;
        in.canCraft = true;
        in.canBuyAh = true;
        in.canGather = true;
        assert(DecideOrderStep(in).action == OrderStepAction::Gather);

        in.canGather = false;
        assert(DecideOrderStep(in).action == OrderStepAction::CannotTravel);
        ++passed;
    }

    // 3. OrderType::Buy honours sources policy (does not craft or gather).
    {
        OrderStepInput in;
        in.type = OrderType::Buy;
        in.want = 5;
        in.canCraft = true;
        in.canGather = true;
        in.canBuyAh = false;
        assert(DecideOrderStep(in).action == OrderStepAction::CannotTravel);

        in.canBuyAh = true;
        assert(DecideOrderStep(in).action == OrderStepAction::BuyAh);
        ++passed;
    }

    // 4. OrderType::Farm honours sources policy (gathers, does not buy on AH).
    {
        OrderStepInput in;
        in.type = OrderType::Farm;
        in.want = 5;
        in.canBuyAh = true;
        in.canGather = false;
        assert(DecideOrderStep(in).action == OrderStepAction::CannotTravel);

        in.canGather = true;
        assert(DecideOrderStep(in).action == OrderStepAction::Gather);
        ++passed;
    }

    // 5. Bags count toward have; when have >= want, deliver bank first, else
    //    mail. With both out of reach the delivery leg still owns the row:
    //    a farm spot in the wild must not end no-source with the stock held.
    {
        OrderStepInput in;
        in.type = OrderType::Craft;
        in.delivered = 4;
        in.inBags = 6;
        in.want = 10;
        in.canCraft = true;
        in.canDeliverBank = true;
        in.canDeliverMail = true;
        OrderStepDecision const dBank = DecideOrderStep(in);
        assert(dBank.have == 10);
        assert(dBank.action == OrderStepAction::DeliverBank);

        in.canDeliverBank = false;
        assert(DecideOrderStep(in).action == OrderStepAction::DeliverMail);

        in.canDeliverMail = false;
        OrderStepDecision const away = DecideOrderStep(in);
        assert(away.action == OrderStepAction::DeliverBags);
        assert(std::string(away.reason) == "deliver-away");
        assert(away.remaining == 0);
        ++passed;
    }

    // 6. Complete when delivered >= want and bags have 0 left to deliver.
    {
        OrderStepInput in;
        in.type = OrderType::Craft;
        in.delivered = 10;
        in.inBags = 0;
        in.want = 10;
        assert(DecideOrderStep(in).action == OrderStepAction::Complete);
        ++passed;
    }

    // 7. Live item 10: a personal craft order with everything crafted delivers by
    // mail (no guild bank exists); a reachable mailbox must decide DeliverMail.
    {
        OrderStepInput in;
        in.type = OrderType::Craft;
        in.delivered = 0;
        in.inBags = 2;
        in.want = 2;
        in.canCraft = true;
        in.canDeliverBank = false;
        in.canDeliverMail = true;
        OrderStepDecision const d = DecideOrderStep(in);
        assert(d.have == 2);
        assert(d.action == OrderStepAction::DeliverMail);
        ++passed;
    }

    // 8. Full bags with some stock deliver now; without stock the source
    //    ladder stays (a farm order still needs its junk-room pass first).
    {
        OrderStepInput in;
        in.type = OrderType::Farm;
        in.delivered = 0;
        in.inBags = 3;
        in.want = 10;
        in.canGather = true;
        in.canDeliverBank = true;
        in.bagsFull = true;
        OrderStepDecision const d = DecideOrderStep(in);
        assert(d.action == OrderStepAction::DeliverBank);
        assert(std::string(d.reason) == "bags-full");

        // No endpoint in reach: the carried stock still goes to delivery and
        // the row waits as delivering, never "cannot: travel".
        in.canDeliverBank = false;
        in.canDeliverMail = false;
        OrderStepDecision const waiting = DecideOrderStep(in);
        assert(waiting.action == OrderStepAction::DeliverBags);
        assert(std::string(waiting.reason) == "bags-full");

        // Without stock the source ladder still runs: the tick's room-making
        // pass owns that case.
        in.inBags = 0;
        assert(DecideOrderStep(in).action == OrderStepAction::Gather);

        in.inBags = 3;
        in.bagsFull = false;
        in.canDeliverBank = true;
        OrderStepDecision const before = DecideOrderStep(in);
        assert(before.action == OrderStepAction::Gather);
        ++passed;
    }

    std::cout << "PASS: test_w9_order_work (" << passed << " checks, 0 failed)\n";
    return 0;
}
