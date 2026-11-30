#pragma once
#include "playerbot/PlayerbotAI.h"
#include "GenericActions.h"

namespace ai
{
    class FactionAction : public ChatCommandAction
    {
    public:
        FactionAction(PlayerbotAI* ai) : ChatCommandAction(ai, "faction") {}
        virtual bool Execute(Event& event) override;
        virtual bool isUsefulWhenStunned() override { return true; }
    };
}
