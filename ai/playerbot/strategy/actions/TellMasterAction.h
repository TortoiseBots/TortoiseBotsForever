#pragma once
#include "playerbot/PlayerbotAI.h"
#include "GenericActions.h"

#include <string>
#include <utility>

namespace ai
{
    // TB's fixed-line whisper to the bot's master (the failed-buy tells): the line is the action's whole behaviour.
    class TellMasterAction : public Action
    {
    public:
        TellMasterAction(PlayerbotAI* ai, std::string text) : Action(ai, "tell master"), text(std::move(text)) {}

        virtual bool Execute(Event& event) override
        {
            // TellError, not TellPlayer: the line is an error, so one reason is not repeated for AiPlayerbot.ErrorRepeatDelay
            // while the bot keeps retrying (30 s by default), and the engine's `silent` strategy holds it back.
            ai->TellError(GetMaster(), text);
            return true;
        }

        virtual bool isUsefulWhenStunned() override { return true; }

    private:
        std::string text;
    };
}
