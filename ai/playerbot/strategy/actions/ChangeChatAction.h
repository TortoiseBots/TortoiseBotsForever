#pragma once
#include "playerbot/PlayerbotAI.h"
#include "GenericActions.h"

namespace ai
{
    // The `chat` whisper word: shows or sets the channel the bot chats in.
    class ChangeChatAction : public ChatCommandAction
    {
    public:
        ChangeChatAction(PlayerbotAI* ai) : ChatCommandAction(ai, "chat") {}
        virtual bool Execute(Event& event) override;
        virtual bool isUsefulWhenStunned() override { return true; }
    };
}
