#pragma once

#include "runtime/GuildOrderContract.h"

#include <cstdint>

namespace TortoiseBots
{
namespace GuildOrders
{

enum class OrderStepAction : uint8_t
{
    Complete = 0,
    DeliverBank = 1,
    DeliverMail = 2,
    Craft = 3,
    Gather = 4,
    BuyAh = 5,
    CannotTravel = 6,
    // Carried stock goes to delivery but no bank or mailbox is in reach yet:
    // the order waits as a delivering row instead of ending the source ladder.
    DeliverBags = 7,
};

struct OrderStepInput
{
    OrderType type = OrderType::Farm;
    uint32_t delivered = 0;
    uint32_t want = 0;
    uint32_t inBags = 0;
    bool canCraft = false;
    bool canGather = false;
    bool canBuyAh = false;
    bool canDeliverBank = false;
    bool canDeliverMail = false;
    // No room for one more of the order item (a new stack cannot start).
    bool bagsFull = false;
};

struct OrderStepDecision
{
    OrderStepAction action = OrderStepAction::CannotTravel;
    uint32_t have = 0;
    uint32_t remaining = 0;
    char const* reason = "cannot: travel";
};

// Pure step-choice policy for an active guild order:
// 1. Count have = delivered + inBags against want.
// 2. When have >= want, deliver (guild bank in reach first, else mail); with
//    neither in reach the delivery leg walks to the nearest one.
// 3. Otherwise acquire by source order, honouring the order's type: a craft
//    order makes the item, then buys it, then farms it (its own farm is the
//    last resort); a farm order only gathers (or fishes); a buy order only
//    uses the auction house. Without W4 travel, missing local sources or
//    delivery endpoints answer "cannot: travel" (less).
inline OrderStepDecision DecideOrderStep(OrderStepInput const& in)
{
    OrderStepDecision out;
    out.have = in.delivered + in.inBags;
    out.remaining = (out.have >= in.want) ? 0u : (in.want - out.have);

    if (in.want == 0 || (in.delivered >= in.want && in.inBags == 0))
    {
        out.action = OrderStepAction::Complete;
        out.reason = "done";
        return out;
    }

    if (out.have >= in.want)
    {
        if (in.canDeliverBank)
        {
            out.action = OrderStepAction::DeliverBank;
            out.reason = "deliver-bank";
            return out;
        }
        if (in.canDeliverMail)
        {
            out.action = OrderStepAction::DeliverMail;
            out.reason = "deliver-mail";
            return out;
        }
        // Both carriers are out of the 300-yard reach here, which is the
        // normal case for stock gathered in the wild: the order keeps the
        // delivery leg, and the host walks it to the nearest bank or mailbox
        // instead of ending no-source with the stock still in the bags.
        out.action = OrderStepAction::DeliverBags;
        out.reason = "deliver-away";
        return out;
    }

    // Full bags stop a farm order from looting: deliver what it carries now
    // instead of walking past sources it cannot take. With no delivery
    // endpoint in reach the stock still goes to delivery (the row waits as
    // delivering): the source ladder would end "cannot: travel" on the first
    // tick and drop the row out of Working before it could ever hand in.
    if (in.bagsFull && in.inBags > 0)
    {
        if (in.canDeliverBank)
        {
            out.action = OrderStepAction::DeliverBank;
            out.reason = "bags-full";
            return out;
        }
        if (in.canDeliverMail)
        {
            out.action = OrderStepAction::DeliverMail;
            out.reason = "bags-full";
            return out;
        }
        out.action = OrderStepAction::DeliverBags;
        out.reason = "bags-full";
        return out;
    }

    if (in.type == OrderType::Craft)
    {
        if (in.canCraft)
        {
            out.action = OrderStepAction::Craft;
            out.reason = "craft";
            return out;
        }
        if (in.canBuyAh)
        {
            out.action = OrderStepAction::BuyAh;
            out.reason = "buy-ah";
            return out;
        }
        if (in.canGather)
        {
            out.action = OrderStepAction::Gather;
            out.reason = "gather";
            return out;
        }
    }
    else if (in.type == OrderType::Farm)
    {
        if (in.canGather)
        {
            out.action = OrderStepAction::Gather;
            out.reason = "gather";
            return out;
        }
    }
    else if (in.type == OrderType::Buy)
    {
        if (in.canBuyAh)
        {
            out.action = OrderStepAction::BuyAh;
            out.reason = "buy-ah";
            return out;
        }
    }

    out.action = OrderStepAction::CannotTravel;
    out.reason = "cannot: travel";
    return out;
}

// A bot bound to a real player whose movement kit will not leave (a stay, a
// guard, a wander leash) never walks an order leg: the give is refused up
// front instead of storing a row that only ever answers "cannot: travel".
inline bool OrderTravelBlockedByMaster(bool hasRealPlayerMaster, bool canDriveTrip)
{
    return hasRealPlayerMaster && !canDriveTrip;
}

// What a tick does when the step choice found no source for the shortfall.
enum class SourceFailureAction : uint8_t
{
    NeedList = 0, // park the row and ask the giver for the missing item
    Retry = 1,    // the bot cannot act yet (the engine is still attaching): try again
    Refuse = 2,   // nothing can source it: end the row with its refusal
};

// The first ticks after a login run before the bot's engine (PlayerbotAI)
// exists, so a source verdict taken then names a bot that cannot act yet.
// The wait gives the brain time to attach before the row is judged.
inline constexpr uint32_t kSourceWaitAfterLoginMs = 30 * 1000;

// A farm order's one source is the bot's own gathering. Its item must never
// reach the need list: the giver was asked for what the bot was ordered to
// farm, and the row parked on it until the slow ladder recheck. Anything else
// missing can still be brought by the giver. A bot still waiting for its
// engine retries instead of ending the order on a plan it could not read.
inline SourceFailureAction DecideSourceFailure(OrderType type, uint32_t remaining, bool engineWaiting)
{
    if (remaining == 0)
        return SourceFailureAction::Refuse;
    if (engineWaiting)
        return SourceFailureAction::Retry;
    if (type == OrderType::Farm)
        return SourceFailureAction::Refuse;
    return SourceFailureAction::NeedList;
}

} // namespace GuildOrders
} // namespace TortoiseBots
