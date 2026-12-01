#pragma once

// When a stealth opener's approach is still to come, the first auto-attack has
// to wait: a swing at contact breaks the stealth before the opener rows get a
// tick. Pure decision logic; unit-tested in tools/test_cat_stealth_opener_policy.cpp.

namespace ai
{
    struct StealthOpenerFacts
    {
        bool hasStealthKit = false;
        bool hasProwlSpell = false;
        bool spellReady = false;
        bool hasAura = false;
        bool inCombat = false;
        bool hasFightTarget = false;
        bool prowlBlocked = false;  // the action refuses the cast (a carried battleground flag)
    };

    // The idle "melee" action re-arms the swing once the aura is gone, so a pull
    // that cannot prowl (already in combat, no spell, cooldown, a refused cast)
    // is never held.
    inline bool HoldsSwingForStealth(StealthOpenerFacts const& facts)
    {
        return facts.hasStealthKit && facts.hasProwlSpell && facts.spellReady &&
            !facts.hasAura && !facts.inCombat && facts.hasFightTarget && !facts.prowlBlocked;
    }
} // namespace ai
