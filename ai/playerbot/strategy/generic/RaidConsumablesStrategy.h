// Raid consumables for bots (issue #22 round 2): the non-combat strategy that keeps a raiding bot's buffs up. One row: the
// due trigger fires the one action, and both ask the host (forever/src/host/TbRaidConsumables.cpp) which category is due and
// who pays. Non-combat only on purpose: the feature is out of combat by rule (never mid-fight, never mid-cast), so the combat
// engine gets no row. Off by default: the slice factory adds the strategy only when TortoiseBots.RaidConsumables is not 0.
//
// Turtle twin: the compat helpers answer mode 0 there, so the strategy can be added and never does anything.
#pragma once
#include "playerbot/strategy/Strategy.h"

namespace ai
{
    class RaidConsumablesStrategy : public Strategy
    {
    public:
        RaidConsumablesStrategy(PlayerbotAI* ai) : Strategy(ai) {}
        std::string getName() override { return "raid consumables"; }

#ifdef GenerateBotHelp
        virtual std::string GetHelpName() { return "raid consumables"; } //Must equal iternal name
        virtual std::string GetHelpDescription() {
            return "In a raid map, out of combat, keeps up the role's flask or elixirs, food buff and weapon stone or oil from "
                   "the bags (TortoiseBots.RaidConsumables = 1) or as a free cast (2), only in a group with a real player.";
        }
#endif
    private:
        void InitNonCombatTriggers(std::list<TriggerNode*>& triggers) override;
    };
}
