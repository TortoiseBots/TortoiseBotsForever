#pragma once
#include "playerbot/PlayerbotAI.h"
#include "GenericActions.h"

namespace ai
{
    // The `taxi` whisper word: lists the flight paths at a nearby flight master and takes the chosen one.
    class TaxiAction : public ChatCommandAction
    {
    public:
        TaxiAction(PlayerbotAI* ai) : ChatCommandAction(ai, "taxi") {}
        virtual bool Execute(Event& event) override;
    };
}
