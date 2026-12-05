#include "../ai/playerbot/MainTankPolicy.h"
#include "../ai/playerbot/TankAddPickupPolicy.h"
#include "../ai/playerbot/policy/combat/AttackerOfNonTankPolicy.h"
#include "../ai/playerbot/policy/combat/DpsTargetPolicy.h"

#include <cstdlib>
#include <iostream>

#define CHECK(x) do { \
    if (!(x)) { \
        std::cerr << "Assertion failed at line " << __LINE__ << ": " #x "\n"; \
        std::exit(1); \
    } \
} while (0)

using ai::MainTankSticksToCurrent;
using ai::OffTankPeelsToAdds;
using ai::TankHoldsCurrentTarget;
using ai::TankPeelsToLooseAdd;

int main()
{
    std::cout << "Starting TortoiseBots tank add-pickup tests...\n";

    // (1) Holding follows the donor multi-tank rule: own mob is held, and —
    // anyone but the explicit main tank — so is a mob on another tank.
    {
        // Own mob: held, whoever the tank is.
        CHECK(TankHoldsCurrentTarget(true, false, false));
        CHECK(TankHoldsCurrentTarget(true, false, true));
        // Off-tank parked on the main tank's skull: still holding it.
        CHECK(TankHoldsCurrentTarget(false, true, false));
        // Explicit main tank: only its own mob counts.
        CHECK(!TankHoldsCurrentTarget(false, true, true));
        // Loose add on a healer: nobody holds it.
        CHECK(!TankHoldsCurrentTarget(false, false, false));
        CHECK(!TankHoldsCurrentTarget(false, false, true));
        std::cout << "  [PASS] off-tank on the MT skull counts as holding, MT needs its own mob\n";
    }

    // (2) Peel only while holding, and finish a held mob at LowHealth first.
    {
        // Not holding: no peel (stays on the skull, no ping-pong).
        CHECK(!TankPeelsToLooseAdd(false, 100.0f, 50.0f));
        // Holding, healthy: peel to the loose add.
        CHECK(TankPeelsToLooseAdd(true, 100.0f, 50.0f));
        CHECK(TankPeelsToLooseAdd(true, 51.0f, 50.0f));
        // Holding, at or below LowHealth: finish it first.
        CHECK(!TankPeelsToLooseAdd(true, 50.0f, 50.0f));
        CHECK(!TankPeelsToLooseAdd(true, 10.0f, 50.0f));
        std::cout << "  [PASS] peel while holding, finish a low held mob first\n";
    }

    // (3) Explicit main tank pins to its mob only with 2+ tanks; anyone else
    // peels. Explicit-only: no raid Main Tank flag, no pin, no split.
    {
        // Lone tank (or solo): normal tournament, no stick, no split.
        CHECK(!MainTankSticksToCurrent(true, 1));
        CHECK(!MainTankSticksToCurrent(true, 0));
        CHECK(!OffTankPeelsToAdds(true, 1));
        CHECK(!OffTankPeelsToAdds(true, 0));
        // Off-tank in a 2-tank group: peels to loose adds, never sticks.
        CHECK(!MainTankSticksToCurrent(false, 2));
        CHECK(OffTankPeelsToAdds(false, 2));
        CHECK(OffTankPeelsToAdds(false, 3));
        // Explicit main tank with an off-tank beside it: sticks, never peels.
        CHECK(MainTankSticksToCurrent(true, 2));
        CHECK(MainTankSticksToCurrent(true, 3));
        CHECK(!OffTankPeelsToAdds(true, 2));
        CHECK(!OffTankPeelsToAdds(true, 3));
        std::cout << "  [PASS] explicit MT sticks, off-tanks peel, lone tank unchanged\n";
    }

    // (4) #847 review: an add lands after the tank reached the pull's anchor. The tank holds the pulled mob (it is
    // coming for the tank), so it peels to the loose add (TankAssistTrigger), the healer's add before a damage
    // dealer's; the anchor then lets go (PullAnchorDoneTrigger: the tank's current target is not moving, pinned in
    // forever/tools/test_846_run_hold_wiring.py), and the damage bots follow the tank's target: the run's skull on the
    // pulled mob steps aside (SkullYieldsToTank).
    {
        bool const holds = TankHoldsCurrentTarget(true, false, false); // the pulled mob's victim is the tank
        CHECK(holds);
        CHECK(TankPeelsToLooseAdd(holds, 90.0f, 25.0f));
        CHECK(!TankPeelsToLooseAdd(holds, 20.0f, 25.0f)); // a pulled mob nearly dead is finished first
        int const onHealer = ai::TankLooseAddVictimRank(true, true);
        int const onDamage = ai::TankLooseAddVictimRank(true, false);
        CHECK(ai::TankLooseAddBetter(onHealer, 20.0f, onDamage, 5.0f));
        CHECK(!ai::TankLooseAddBetter(onDamage, 5.0f, onHealer, 20.0f));
        // The tank's target is now the add, not the skulled pulled mob: damage assists the tank.
        CHECK(ai::SkullYieldsToTank(true, true, false));
        std::cout << "  [PASS] add after the anchor: the tank peels to it, the damage follows the tank\n";
    }

    std::cout << "All tank add-pickup checks PASSED!\n";
    return 0;
}
