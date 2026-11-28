#pragma once
#include "playerbot/strategy/Strategy.h"

namespace ai
{
    // The four generic say rows of the Turtle build (critical health, low health, low mana, crowd of attackers). The
    // action refuses and the factory does not add the strategy while TortoiseBots.Chat.Say is 0, so the rows are opt-in.
    class SayStrategy : public Strategy
    {
    public:
        SayStrategy(PlayerbotAI* ai) : Strategy(ai) {}
        std::string getName() override { return "say"; }
#ifdef GenerateBotHelp
        virtual std::string GetHelpName() { return "say"; }
        virtual std::string GetHelpDescription() {
            return "This strategy will make the bot call out low health, low mana and a crowd of attackers in say.";
        }
        virtual std::vector<std::string> GetRelatedStrategies() { return {}; }
#endif
    private:
        void InitCombatTriggers(std::list<TriggerNode*> &triggers) override;
    };
}
