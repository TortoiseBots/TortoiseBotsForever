#pragma once

#include "AttackAction.h"
#include "MovementActions.h"
#include "playerbot/strategy/Action.h"
#include "playerbot/strategy/Multiplier.h"

namespace ai
{
    // Phase 2 Deep Breath: run to the safe pocket of the breath lane. The lane comes from the cast or the boss facing
    // (OnyxiaAirPolicy.h); the bot never crosses the lane to a pocket when one on its own side is available.
    class OnyxiaBreathSafeZoneAction : public MovementAction
    {
    public:
        OnyxiaBreathSafeZoneAction(PlayerbotAI* ai) : MovementAction(ai, "onyxia breath safe zone") {}
        bool isUseful() override;
        bool Execute(Event& event) override;
    };

    // Phase 2 whelp crew: take the nearest live whelp that does not stand inside an egg's trigger circle.
    class OnyxiaKillWhelpsAction : public AttackAction
    {
    public:
        OnyxiaKillWhelpsAction(PlayerbotAI* ai) : AttackAction(ai, "onyxia kill whelps") {}
        bool Execute(Event& event) override;
    };

    // Leave the trigger circle of an unbroken egg for the nearest cave mouth.
    class OnyxiaAvoidEggsAction : public MovementAction
    {
    public:
        OnyxiaAvoidEggsAction(PlayerbotAI* ai) : MovementAction(ai, "onyxia avoid eggs") {}
        bool Execute(Event& event) override;
    };

    // The keep-attacking-the-boss duty: a ranged damage dealer that is not on the whelp crew puts Onyxia back as its
    // target while she hovers.
    class OnyxiaAttackBossAction : public AttackAction
    {
    public:
        OnyxiaAttackBossAction(PlayerbotAI* ai) : AttackAction(ai, "onyxia attack boss") {}
        bool Execute(Event& event) override;
    };

    // Once on a whelp, the generic assist and AoE re-picks must not swing the bot back to Onyxia.
    class OnyxiaWhelpHoldMultiplier : public Multiplier
    {
    public:
        OnyxiaWhelpHoldMultiplier(PlayerbotAI* ai) : Multiplier(ai, "onyxia whelp hold") {}
        float GetValue(Action* action) override;
    };
}
