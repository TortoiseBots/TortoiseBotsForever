#pragma once
#include "playerbot/PlayerbotAI.h"
#include "GenericActions.h"

namespace ai
{
    // The rpg gossip step. A bot has no client, so the action opens the NPC's menu through the core's own hello path
    // and selects nothing: the row only wants the bot to talk. Quests, taxis and vendor lines are their own rpg actions.
    class GossipHelloAction : public ChatCommandAction
    {
    public:
        GossipHelloAction(PlayerbotAI* ai) : ChatCommandAction(ai, "gossip hello") {}
        virtual bool Execute(Event& event) override;
    };
}
