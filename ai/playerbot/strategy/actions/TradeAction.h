#pragma once
#include "playerbot/PlayerbotAI.h"
#include "GenericActions.h"

namespace ai
{
    // The `t` / `nt` whisper word: opens a trade with the requester (or the named/linked player) and hands over the
    // named items and money, as TortoiseBots does.
    class TradeAction : public ChatCommandAction
    {
    public:
        TradeAction(PlayerbotAI* ai) : ChatCommandAction(ai, "trade") {}
        virtual bool Execute(Event& event) override;

    private:
        bool TradeItem(const Item& item, int8 slot);
    };
}
