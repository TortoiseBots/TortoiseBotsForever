#pragma once
#include "playerbot/PlayerbotAI.h"
#include "MovementActions.h"

namespace ai
{
    // The `home` whisper word: binds the bot's hearthstone at the selected or a nearby innkeeper.
    class SetHomeAction : public MovementAction
    {
    public:
        SetHomeAction(PlayerbotAI* ai) : MovementAction(ai, "home") {}
        virtual bool Execute(Event& event) override;
    };
}
