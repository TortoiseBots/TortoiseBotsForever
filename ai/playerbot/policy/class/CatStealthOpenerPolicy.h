#pragma once

// Feral cat stealth opener (#561): when the cat prowls, and when a pull has to
// hold its first auto-attack so the prowl lands before the swing breaks it.
// Pure decision logic; unit-tested in tools/test_cat_stealth_opener_policy.cpp.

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

    struct StealthOpenerFacts
    {
        bool hasStealthKit = false;
        bool hasProwlSpell = false;
        bool spellReady = false;
        bool hasAura = false;
        bool inCombat = false;
        bool hasFightTarget = false;
    };

    // An attack order on a cat whose prowl is still to come must not arm the
    // auto-attack: the first swing breaks stealth and the Pounce/Ravage rows
    // lose the only tick they get. The idle "melee" action re-arms the swing
    // once the aura is gone, so a pull that cannot prowl (already in combat,
    // no spell, cooldown) is never held.
    inline bool HoldsSwingForStealth(StealthOpenerFacts const& facts)
    {
        return facts.hasStealthKit && facts.hasProwlSpell && facts.spellReady &&
            !facts.hasAura && !facts.inCombat && facts.hasFightTarget;
    }
} // namespace ai
