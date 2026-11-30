#pragma once
#include "playerbot/PlayerbotAI.h"
#include "GenericActions.h"

namespace ai
{
    // The `talents [reset]` whisper: spend the bot's free talent points along its build, or with `reset` wipe the combat
    // config and re-spend the whole build (a respec). The build table and the trait writes are host code (host/TbTalents.h),
    // shared with `.tb talents` and `.bot talents`.
    class ChangeTalentsAction : public ChatCommandAction
    {
    public:
        ChangeTalentsAction(PlayerbotAI* ai) : ChatCommandAction(ai, "talents") {}

        bool Execute(Event& event) override;
        bool isUsefulWhenStunned() override { return true; }
    };
}
