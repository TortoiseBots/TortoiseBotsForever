#pragma once
#include "playerbot/PlayerbotAI.h"
#include "GenericActions.h"

namespace ai
{
    // The `talk` whisper word (greets the requester's target NPC and lists or picks its gossip options) and the rpg
    // gossip step. Either way the menu is opened through the core's own hello path; only the whisper word selects an
    // option, so the rpg row can never accept a quest or start a service the bot did not walk there for.
    class GossipHelloAction : public ChatCommandAction
    {
    public:
        GossipHelloAction(PlayerbotAI* ai) : ChatCommandAction(ai, "gossip hello") {}
        virtual bool Execute(Event& event) override;

    private:
        void TellGossipMenus(Player* requester);
        bool ProcessGossip(Player* requester, ObjectGuid creatureGuid, int menuToSelect);
    };
}
