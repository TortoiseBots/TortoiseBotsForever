#pragma once

#include "playerbot/PlayerbotAI.h"
#include "playerbot/strategy/Action.h"

namespace ai
{
    // The milestone gear table (AiPlayerbot.GearProgressionSystem.Enable, off by
    // default): a level-60 pool bot grouped with a real player wears the set for
    // its class/spec and the band the master's gear falls into. Pure gate and
    // band rules: runtime/policy/gear/GearProgressionPolicy.h. Runs from the
    // maintenance "equipment audit" row.
    class UpdateGearAction : public Action
    {
    public:
        UpdateGearAction(PlayerbotAI* ai) : Action(ai, "update gear") {}
        virtual bool Execute(Event& event) override;
        virtual bool isUseful() override;

    private:
        uint8 GetProgressionLevel(uint32 itemLevel);
        uint8 GetMasterAverageProgressionLevel();
        uint8 GetMasterItemProgressionLevel(uint8 slot, uint8 avgProgressionLevel);
    };
}
