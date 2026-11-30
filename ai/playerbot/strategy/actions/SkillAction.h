#pragma once
#include "playerbot/PlayerbotAI.h"
#include "GenericActions.h"

namespace ai
{
    // The `skill` whisper word: lists the bot's skills and their levels.
    class SkillAction : public ChatCommandAction
    {
    public:
        SkillAction(PlayerbotAI* ai) : ChatCommandAction(ai, "skill") {}
        virtual bool Execute(Event& event) override;
        virtual bool isUsefulWhenStunned() override { return true; }
    };
}
