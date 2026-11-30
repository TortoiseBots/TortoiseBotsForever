#include "../ai/playerbot/policy/class/CatStealthOpenerPolicy.h"

#include <cstdlib>
#include <iostream>

#define CHECK(x) do { \
    if (!(x)) { \
        std::cerr << "Assertion failed at line " << __LINE__ << ": " #x "\n"; \
        std::exit(1); \
    } \
} while (0)

using namespace ai;

int main()
{
    std::cout << "Starting TortoiseBots cat stealth opener policy tests...\n";

    // Prowl's own range gates (DruidTriggers::StealthTrigger before the split):
    // 30 yd, minus 10 when the mob already fights, minus another 10 when it runs
    // while fighting; battlegrounds add 20.
    ProwlFacts base;
    base.hasFightTarget = true;
    base.distance = 29.0f;
    CHECK(ProwlRange(base) == 30.0f);
    CHECK(ProwlTargetInRange(base));

    ProwlFacts victim = base;
    victim.targetHasVictim = true;
    CHECK(ProwlRange(victim) == 20.0f);
    CHECK(!ProwlTargetInRange(victim));

    ProwlFacts running = victim;
    running.targetMoving = true;
    CHECK(ProwlRange(running) == 10.0f);
    CHECK(!ProwlTargetInRange(running));

    ProwlFacts battleground = base;
    battleground.inBattleground = true;
    CHECK(ProwlRange(battleground) == 50.0f);

    // No target, or a target out of range, never prowls.
    ProwlFacts none = base;
    none.hasFightTarget = false;
    none.distance = 0.0f;
    CHECK(!ProwlTargetInRange(none));
    ProwlFacts far = base;
    far.distance = 30.0f;
    CHECK(!ProwlTargetInRange(far));

    // ShouldProwl refuses an aura, combat and a cooldown before the range.
    ProwlFacts ready = base;
    ready.spellReady = true;
    CHECK(ShouldProwl(ready));
    ProwlFacts stealthed = ready;
    stealthed.hasAura = true;
    CHECK(!ShouldProwl(stealthed));
    ProwlFacts fighting = ready;
    fighting.inCombat = true;
    CHECK(!ShouldProwl(fighting));
    ProwlFacts cooling = ready;
    cooling.spellReady = false;
    CHECK(!ShouldProwl(cooling));

    // The swing is held exactly while the prowl is still to come: the kit is
    // armed, the spell is known and ready, no aura yet, not in combat, and a
    // fight target exists. Any other state lets the auto-attack arm, so a cat
    // that cannot prowl (no spell, cooldown, already fighting) never stalls.
    StealthOpenerFacts opener;
    opener.hasStealthKit = true;
    opener.hasProwlSpell = true;
    opener.spellReady = true;
    opener.hasFightTarget = true;
    CHECK(HoldsSwingForStealth(opener));

    StealthOpenerFacts noKit = opener;
    noKit.hasStealthKit = false;
    CHECK(!HoldsSwingForStealth(noKit));
    StealthOpenerFacts noSpell = opener;
    noSpell.hasProwlSpell = false;
    CHECK(!HoldsSwingForStealth(noSpell));
    StealthOpenerFacts cooling2 = opener;
    cooling2.spellReady = false;
    CHECK(!HoldsSwingForStealth(cooling2));
    StealthOpenerFacts stealthed2 = opener;
    stealthed2.hasAura = true;
    CHECK(!HoldsSwingForStealth(stealthed2));
    StealthOpenerFacts fighting2 = opener;
    fighting2.inCombat = true;
    CHECK(!HoldsSwingForStealth(fighting2));
    StealthOpenerFacts noTarget = opener;
    noTarget.hasFightTarget = false;
    CHECK(!HoldsSwingForStealth(noTarget));

    std::cout << "All cat stealth opener policy tests passed.\n";
    return 0;
}
