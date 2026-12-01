#pragma once

#include <algorithm>
#include <cmath>

// Feral cat prowl: how the prowling cat takes the target's back on the way in.
// Pure decision logic; unit-tested in tools/test_cat_stealth_opener_policy.cpp.
// The swing-hold rule the approach feeds lives in policy/combat/StealthOpenerPolicy.h.

namespace ai
{
    struct ProwlFacts
    {
        bool hasAura = false;
        bool inCombat = false;
        bool spellReady = false;
        bool hasFightTarget = false;
        float distance = 0.0f;
        bool targetHasVictim = false;
        bool targetMoving = false;
        bool inBattleground = false;
    };

    // Prowl's own range gates: 30 yd, minus its margins when the mob is already
    // fighting or running, plus the battleground extension.
    inline float ProwlRange(ProwlFacts const& facts)
    {
        float range = 30.0f;
        if (facts.targetHasVictim)
            range -= 10.0f;
        if (facts.targetMoving && facts.targetHasVictim)
            range -= 10.0f;
        if (facts.inBattleground)
            range += 20.0f;
        return range;
    }

    inline bool ProwlTargetInRange(ProwlFacts const& facts)
    {
        return facts.hasFightTarget && facts.distance < ProwlRange(facts);
    }

    inline bool ShouldProwl(ProwlFacts const& facts)
    {
        if (facts.hasAura || facts.inCombat || !facts.spellReady)
            return false;
        return ProwlTargetInRange(facts);
    }

    // Taking the target's back on the way in. Every cat opener needs it: this
    // core marks Shred, Ravage and Pounce SPELL_ATTR0_CU_REQ_CASTER_BEHIND_TARGET
    // (SpellMgr, family mask 0x38000), and a mob that has noticed the cat turns
    // with it, so the rear has to be reached while the cat is still unseen.
    // While the cat is still in the target's front arc it circles at a safe
    // radius instead of walking through the mob; once the core itself says
    // "behind" (!target->HasInArc(pi, bot)) it walks straight in.
    struct ProwlApproachFacts
    {
        float targetX = 0.0f;
        float targetY = 0.0f;
        float targetOrientation = 0.0f;
        float botX = 0.0f;
        float botY = 0.0f;
        bool behind = false;      // the core's own test: !target->HasInArc(pi, bot)
        bool inMelee = false;     // bot->IsWithinMeleeRange(target): the openers may cast
        float meetDistance = 0.0f;  // target centre -> rear meet point (inside melee)
        float orbitDistance = 0.0f; // radius kept while circling towards the rear
        float stepRadians = 0.0f;   // most the circling may turn per step
    };

    struct ProwlApproachPoint
    {
        float x = 0.0f;
        float y = 0.0f;
    };

    constexpr float kCatStealthPi = 3.14159265358979323846f;

    inline float NormalizeRadians(float angle)
    {
        while (angle > kCatStealthPi)
            angle -= 2.0f * kCatStealthPi;
        while (angle <= -kCatStealthPi)
            angle += 2.0f * kCatStealthPi;
        return angle;
    }

    // The approach is over the moment the openers may cast from the rear.
    inline bool ProwlApproachDone(ProwlApproachFacts const& facts)
    {
        return facts.behind && facts.inMelee;
    }

    inline ProwlApproachPoint ProwlApproachStep(ProwlApproachFacts const& facts)
    {
        float const rear = facts.targetOrientation + kCatStealthPi;
        ProwlApproachPoint const rearPoint = {
            facts.targetX + cosf(rear) * facts.meetDistance,
            facts.targetY + sinf(rear) * facts.meetDistance };

        // Already at the target's back: walk straight in to the opener's reach.
        if (facts.behind)
            return rearPoint;

        float const dx = facts.botX - facts.targetX;
        float const dy = facts.botY - facts.targetY;
        float const distance = sqrtf(dx * dx + dy * dy);
        if (distance < 0.05f || facts.orbitDistance <= 0.0f)
            return rearPoint;

        float const botAngle = atan2f(dy, dx);
        float const error = NormalizeRadians(rear - botAngle);
        if (fabsf(error) <= facts.stepRadians)
            return rearPoint;

        // Circle at the orbit radius (never wider than where the cat already
        // stands, never inside the meet ring) until the rear arc is reached.
        float const step = error > 0.0f ? facts.stepRadians : -facts.stepRadians;
        float radius = std::min(distance, facts.orbitDistance);
        radius = std::max(radius, facts.meetDistance);
        return { facts.targetX + cosf(botAngle + step) * radius,
                 facts.targetY + sinf(botAngle + step) * radius };
    }
} // namespace ai
