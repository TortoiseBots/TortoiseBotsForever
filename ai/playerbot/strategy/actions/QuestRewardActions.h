#pragma once
#include "playerbot/PlayerbotAI.h"
#include "GenericActions.h"

namespace ai
{
    class QuestRewardAction : public ChatCommandAction
    {
    public:
        QuestRewardAction(PlayerbotAI* ai, std::string name = "quest reward") : ChatCommandAction(ai, name) {}
        virtual bool Execute(Event& event) override;
    };
}