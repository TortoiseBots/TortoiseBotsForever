#include "../ai/playerbot/policy/combat/CombatStuckPolicy.h"

#include <cstdint>
#include <cstdlib>
#include <iostream>

#define CHECK(x) do { \
    if (!(x)) { \
        std::cerr << "Assertion failed at line " << __LINE__ << ": " #x "\n"; \
        std::exit(1); \
    } \
} while (0)

using ai::CombatStuckBlacklistExpiry;
using ai::COMBAT_STUCK_BLACKLIST_MS;
using ai::COMBAT_STUCK_NO_DAMAGE_MS;
using ai::COMBAT_STUCK_NO_DAMAGE_POLL_GAP_MS;
using ai::CombatStuckNoDamageClockRestarts;
using ai::CombatStuckNoDamageElapsed;
using ai::CombatStuckGiveUpReason;
using ai::ShouldBlacklistCombatStuckEntry;
using ai::ShouldGiveUpCombatStuckTarget;

int main()
{
    std::cout << "Starting TortoiseBots combat-stuck policy tests...\n";

    // The give-up window mirrors the reach action's five minutes, so a wedged
    // mob stays blacklisted exactly as long and the next grind pick walks on.
    CHECK(COMBAT_STUCK_BLACKLIST_MS == 5u * 60u * 1000u);
    CHECK(CombatStuckBlacklistExpiry(1000u) == 1000u + 5u * 60u * 1000u);
    CHECK(CombatStuckBlacklistExpiry(0u) == COMBAT_STUCK_BLACKLIST_MS);
    std::cout << "  [PASS] blacklist window is five minutes\n";

    // A live hostile is given up on; nothing, a corpse (looted, not
    // blacklisted), or the bot itself never is.
    CHECK(ShouldGiveUpCombatStuckTarget(true, true, false, false));
    CHECK(!ShouldGiveUpCombatStuckTarget(false, true, false, false));
    CHECK(!ShouldGiveUpCombatStuckTarget(false, false, false, false));
    CHECK(!ShouldGiveUpCombatStuckTarget(true, false, false, false));
    CHECK(!ShouldGiveUpCombatStuckTarget(true, true, true, false));
    CHECK(!ShouldGiveUpCombatStuckTarget(true, true, false, true));
    std::cout << "  [PASS] give-up needs a live non-self target\n";

    // A target that has taken no damage at all in the whole combat-stuck
    // window (still at full health) is given up even while it hits the bot:
    // the bot cannot damage it, and a healer only has the damage rows being
    // refused. The live healer standoff (shields only, target at 100 %,
    // 42 minutes, no give-up) is exactly this case.
    CHECK(ShouldGiveUpCombatStuckTarget(true, true, false, true, true));
    CHECK(ShouldGiveUpCombatStuckTarget(true, true, false, false, true));
    CHECK(!ShouldGiveUpCombatStuckTarget(true, true, false, true, false));
    CHECK(!ShouldGiveUpCombatStuckTarget(true, false, false, true, true));
    CHECK(!ShouldGiveUpCombatStuckTarget(true, true, true, true, true));
    // The default keeps the old behaviour for callers that do not measure it.
    CHECK(!ShouldGiveUpCombatStuckTarget(true, true, false, true));
    std::cout << "  [PASS] an unhurt attacker is a standoff, not a fight\n";

    // The no-damage window: five minutes with the target at full health in a fight the bot is in. It is the guard that
    // the wedged-reach trace could not reach (a prerequisite always outranks its own cast), so the trigger polls it.
    CHECK(COMBAT_STUCK_NO_DAMAGE_MS == 5u * 60u * 1000u);
    CHECK(CombatStuckNoDamageElapsed(true, false, true, true, COMBAT_STUCK_NO_DAMAGE_MS));
    CHECK(!CombatStuckNoDamageElapsed(true, false, true, true, COMBAT_STUCK_NO_DAMAGE_MS - 1));
    CHECK(!CombatStuckNoDamageElapsed(true, false, true, false, 10u * 60u * 1000u));  // it took damage: a real fight
    CHECK(!CombatStuckNoDamageElapsed(true, false, false, true, 10u * 60u * 1000u));  // out of combat: nothing to give up
    CHECK(!CombatStuckNoDamageElapsed(false, false, true, true, 10u * 60u * 1000u));  // corpse: loot it
    CHECK(!CombatStuckNoDamageElapsed(true, true, true, true, 10u * 60u * 1000u));     // never the bot itself
    std::cout << "  [PASS] no damage for five minutes ends the standoff\n";

    // The no-damage window follows the fight, not one creature: a carousel of
    // untouched targets must not restart it, but real damage, a player fight,
    // a fight that ended between polls, or a fresh bot must.
    CHECK(COMBAT_STUCK_NO_DAMAGE_POLL_GAP_MS == 30u * 1000u);
    CHECK(!CombatStuckNoDamageClockRestarts(true, true, true, true, 5000u));
    CHECK(!CombatStuckNoDamageClockRestarts(true, false, false, false, 5000u));  // target cleared between picks
    CHECK(CombatStuckNoDamageClockRestarts(true, true, true, false, 5000u));     // the bot hurt it: a real fight
    CHECK(CombatStuckNoDamageClockRestarts(true, true, false, false, 5000u));    // player target: not a wedge
    CHECK(CombatStuckNoDamageClockRestarts(false, true, true, true, 0u));        // fight over
    CHECK(CombatStuckNoDamageClockRestarts(true, true, true, true, COMBAT_STUCK_NO_DAMAGE_POLL_GAP_MS + 1u));
    CHECK(!CombatStuckNoDamageClockRestarts(true, true, true, true, COMBAT_STUCK_NO_DAMAGE_POLL_GAP_MS));
    std::cout << "  [PASS] the clock follows the fight across target switches\n";

    // Only creature kinds are blacklisted: the entry list is keyed by
    // creature entry and drops grind destinations.
    CHECK(!ShouldBlacklistCombatStuckEntry(true));
    CHECK(!ShouldBlacklistCombatStuckEntry(false));
    std::cout << "  [PASS] entry blacklist is creatures only\n";

    // ReachGiveUp funnel: same event the dashboard already counts, separable
    // by reason from the reach action's own rows.
    CHECK(CombatStuckGiveUpReason() == "combat-stuck");
    std::cout << "  [PASS] give-up logs under ReachGiveUp\n";

    std::cout << "combat-stuck policy: OK\n";
    return 0;
}
