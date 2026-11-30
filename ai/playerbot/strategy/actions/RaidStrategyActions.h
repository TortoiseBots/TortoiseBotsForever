#pragma once
#include "playerbot/strategy/Action.h"

namespace ai
{
    // The map switch of the raid strategy family (RaidStrategyPolicy.h): the enter action arms the current map's raid
    // strategy, the leave action drops any raid strategy whose map the bot is no longer on.
    class RaidDungeonEnterStrategyAction : public Action
    {
    public:
        RaidDungeonEnterStrategyAction(PlayerbotAI* ai) : Action(ai, "enable raid dungeon strategy") {}
        bool Execute(Event& event) override;
    };

    class RaidDungeonLeaveStrategyAction : public Action
    {
    public:
        RaidDungeonLeaveStrategyAction(PlayerbotAI* ai) : Action(ai, "disable raid dungeon strategy") {}
        bool Execute(Event& event) override;
    };

    // The per-encounter fight switch shared by every raid strategy.
    class RaidBossFightEnableStrategyAction : public Action
    {
    public:
        RaidBossFightEnableStrategyAction(PlayerbotAI* ai) : Action(ai, "enable raid boss fight strategy") {}
        bool Execute(Event& event) override;
    };

    class RaidBossFightDisableStrategyAction : public Action
    {
    public:
        RaidBossFightDisableStrategyAction(PlayerbotAI* ai) : Action(ai, "disable raid boss fight strategy") {}
        bool Execute(Event& event) override;
    };
}
