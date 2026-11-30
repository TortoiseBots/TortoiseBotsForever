#pragma once
#include "playerbot/strategy/Trigger.h"

namespace ai
{
    // The guild kit's tabard row fires when the bot is guilded, in a capital, has the price and owns no tabard yet.
    class BuyTabardTrigger : public Trigger
    {
    public:
        BuyTabardTrigger(PlayerbotAI* ai) : Trigger(ai, "buy tabard trigger", 5) {}
        bool IsActive() override;
    };
}
