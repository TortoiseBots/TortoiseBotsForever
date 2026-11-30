#pragma once

#include "playerbot/strategy/Trigger.h"

namespace ai
{
    // Phase 2 Deep Breath warning: Onyxia hovers, stands still and has no target (the 5 s cast), or her current cast
    // is one of the eight breath spells. The movement itself is "onyxia breath safe zone".
    class OnyxiaDeepBreathTrigger : public Trigger
    {
    public:
        OnyxiaDeepBreathTrigger(PlayerbotAI* ai) : Trigger(ai, "onyxia deep breath", 1) {}
        bool IsActive() override;
    };

    // Phase 2 whelp duty: this bot is on the AoE-capable ranged crew, she is airborne, no explicit order is out, the
    // bot is not on a whelp yet and a pickable whelp is near.
    class OnyxiaWhelpsTrigger : public Trigger
    {
    public:
        OnyxiaWhelpsTrigger(PlayerbotAI* ai) : Trigger(ai, "onyxia whelps", 2) {}
        bool IsActive() override;
    };

    // This bot stands inside the trigger circle of an unbroken Onyxia Egg.
    class OnyxiaEggsNearTrigger : public Trigger
    {
    public:
        OnyxiaEggsNearTrigger(PlayerbotAI* ai) : Trigger(ai, "onyxia eggs near", 2) {}
        bool IsActive() override;
    };

    // The keep-attacking-the-boss duty: she is airborne and this ranged damage dealer (not on the whelp crew) is not
    // attacking her.
    class OnyxiaAirborneTrigger : public Trigger
    {
    public:
        OnyxiaAirborneTrigger(PlayerbotAI* ai) : Trigger(ai, "onyxia airborne", 1) {}
        bool IsActive() override;
    };
}
