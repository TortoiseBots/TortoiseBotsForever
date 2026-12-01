#pragma once
#include "playerbot/PlayerbotAI.h"
#include "playerbot/LootObjectStack.h"
#include "GenericActions.h"

namespace ai
{
    // The `ll` whisper word: shows and edits the loot strategy and the always/skip lists.
    class LootStrategyAction : public ChatCommandAction
    {
    public:
        LootStrategyAction(PlayerbotAI* ai) : ChatCommandAction(ai, "ll") {}
        virtual bool Execute(Event& event) override;
        virtual bool isUsefulWhenStunned() override { return true; }

    private:
        void TellLootList(Player* requester, const std::string& name);
        void TellGoList(Player* requester, const std::string& name);
    };
}
