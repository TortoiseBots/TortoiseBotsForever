#pragma once
#include "playerbot/PlayerbotAI.h"
#include "GenericActions.h"

namespace ai
{
    // TB's failed-equip whisper: the core's InventoryResult picks the line the bot's master reads.
    class InventoryChangeFailureAction : public Action
    {
    public:
        InventoryChangeFailureAction(PlayerbotAI* ai) : Action(ai, "inventory change failure") {}
        virtual bool Execute(Event& event) override;
    };
}
