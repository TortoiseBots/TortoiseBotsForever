#pragma once
#include "playerbot/PlayerbotAI.h"
#include "GenericActions.h"

namespace ai
{
    // Handles both the `talk` whisper word (greet target NPC and list/pick gossip options) and the rpg gossip step
    // (when triggered with a creature GUID packet, opens the menu through the core's hello path without selecting).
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
