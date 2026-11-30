#pragma once
#include "playerbot/PlayerbotAI.h"
#include "GenericActions.h"

namespace ai
{
    // `trade <money>`: opens a trade window with the master (or uses the one already open) and puts that copper on
    // the bot's side through the core's trade-gold handler. The window work is host/TbAddonTrade.h.
    class TradeGoldAction : public ChatCommandAction
    {
    public:
        TradeGoldAction(PlayerbotAI* ai) : ChatCommandAction(ai, "trade") {}
        bool Execute(Event& event) override;
    };
}
