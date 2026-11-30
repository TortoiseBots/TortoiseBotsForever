#pragma once
#include "playerbot/PlayerbotAI.h"
#include "GenericActions.h"

namespace ai
{
    // The `talk` whisper word: greets the requester's target NPC and lists (or picks) its gossip options.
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
