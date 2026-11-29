#pragma once
#include "playerbot/strategy/Trigger.h"

namespace ai
{
    // The map switch of the raid strategy family (RaidStrategyPolicy.h).
    class RaidDungeonEnterTrigger : public Trigger
    {
    public:
        RaidDungeonEnterTrigger(PlayerbotAI* ai) : Trigger(ai, "enter raid dungeon", 5) {}
        bool IsActive() override;
    };

    class RaidDungeonLeaveTrigger : public Trigger
    {
    public:
        RaidDungeonLeaveTrigger(PlayerbotAI* ai) : Trigger(ai, "leave raid dungeon", 5) {}
        bool IsActive() override;
    };

    // Armed while an engaged boss on the raid map carries live rule rows, dropped when no such boss is engaged.
    class RaidBossFightStartTrigger : public Trigger
    {
    public:
        RaidBossFightStartTrigger(PlayerbotAI* ai) : Trigger(ai, "raid boss fight start", 1) {}
        bool IsActive() override;
    };

    class RaidBossFightEndTrigger : public Trigger
    {
    public:
        RaidBossFightEndTrigger(PlayerbotAI* ai) : Trigger(ai, "raid boss fight end", 5) {}
        bool IsActive() override;
    };
}
