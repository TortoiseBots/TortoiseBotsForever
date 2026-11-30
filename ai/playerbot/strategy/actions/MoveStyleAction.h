#pragma once
#include "playerbot/PlayerbotAI.h"
#include "GenericActions.h"

namespace ai
{
    // The `move style` whisper word: shows or sets the bot's walking style.
    class MoveStyleAction : public ChatCommandAction
    {
    public:
        MoveStyleAction(PlayerbotAI* ai) : ChatCommandAction(ai, "move style") {}
        virtual bool Execute(Event& event) override;
        virtual bool isUsefulWhenStunned() override { return true; }
    };
}
