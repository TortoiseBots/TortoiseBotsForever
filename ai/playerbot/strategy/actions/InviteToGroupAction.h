#pragma once
#include "playerbot/PlayerbotAI.h"
#include "GenericActions.h"

namespace ai
{
    // The `invite` whisper word: asks the named player (or the one who asked) into the bot's party.
    class InviteToGroupAction : public ChatCommandAction
    {
    public:
        InviteToGroupAction(PlayerbotAI* ai) : ChatCommandAction(ai, "invite") {}
        virtual bool Execute(Event& event) override;
    };

    // The `join` whisper word: accepts a standing party invitation.
    class JoinGroupAction : public ChatCommandAction
    {
    public:
        JoinGroupAction(PlayerbotAI* ai) : ChatCommandAction(ai, "join") {}
        virtual bool Execute(Event& event) override;
    };
}
