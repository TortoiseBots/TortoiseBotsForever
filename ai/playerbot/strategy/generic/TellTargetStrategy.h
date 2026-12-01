#pragma once
#include "playerbot/strategy/Strategy.h"

namespace ai
{
    // The opt-in `+tell target` strategy: a bot in combat whispers its master "Attacking <mob>" whenever its combat
    // target changes.
    class TellTargetStrategy : public Strategy
    {
    public:
        TellTargetStrategy(PlayerbotAI* ai) : Strategy(ai) {}
        std::string getName() override { return "tell target"; }
    private:
        void InitCombatTriggers(std::list<TriggerNode*> &triggers) override;
    };
}
