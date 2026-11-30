#pragma once
#include "playerbot/PlayerbotAI.h"
#include "GenericActions.h"

namespace ai
{
    // The `q` whisper word: one quest's status and objective progress.
    class QueryQuestAction : public ChatCommandAction
    {
    public:
        QueryQuestAction(PlayerbotAI* ai) : ChatCommandAction(ai, "query quest") {}

    private:
        bool Execute(Event& event) override;
        void TellObjectives(Player* requester, uint32 questId);
        void TellObjective(Player* requester, const std::string& name, int available, int required);
    };
}
