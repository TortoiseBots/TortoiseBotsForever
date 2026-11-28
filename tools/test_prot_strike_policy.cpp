// Protection paladin strike slot: when the hammer row is offered to the engine
// and when the Holy Strike fallback stands down
// (runtime/policy/class/ProtStrikePolicy.h). The live case this pins: a level 60
// Protection paladin with Hammer of the Righteous learned, tanking a target in
// melee, must offer the hammer - the row used to ask the full cast probe, and a
// tick the probe disliked left the slot empty. The same slot's fallback must be
// dark from the moment the hammer is learned: the two share the client's
// cooldown category, so a ready Holy Strike would spend it.
//
// Build and run:
//   g++ -std=c++17 -Wall -Wextra tools/test_prot_strike_policy.cpp -o /tmp/test_prot_strike
//   /tmp/test_prot_strike

#include "../runtime/policy/class/ProtStrikePolicy.h"

#include <cstdio>
#include <cstdlib>

using namespace TortoiseBots::protstrike;

#define CHECK(x) do { \
    if (!(x)) { \
        std::fprintf(stderr, "Assertion failed at line %d: %s\n", __LINE__, #x); \
        std::exit(1); \
    } \
} while (0)

static HammerRowInput TankInMelee()
{
    HammerRowInput in;
    in.resolvable = true;
    in.inMelee = true;
    in.manaPct = 100;
    in.manaFloor = 15;
    return in;
}

static void TestTankInMeleeGetsTheHammer()
{
    CHECK(OffersHammer(TankInMelee()));

    // The mana floor: at the floor the row still fires, one percent under it does not.
    {
        auto in = TankInMelee();
        in.manaPct = 15;
        CHECK(OffersHammer(in));
        in.manaPct = 14;
        CHECK(!OffersHammer(in));
    }

    // A target out of melee reach keeps the row dark: the hammer is a melee strike.
    {
        auto in = TankInMelee();
        in.inMelee = false;
        CHECK(!OffersHammer(in));
    }

    // An unknown spell (or one on cooldown) keeps the row dark too.
    {
        auto in = TankInMelee();
        in.resolvable = false;
        CHECK(!OffersHammer(in));
    }
}

static void TestLowFloorKeepsTheRowUp()
{
    // A tank that cannot pay for the spell is refused by the action's own power
    // check; this rule only keeps the row from being offered below the configured floor.
    auto in = TankInMelee();
    in.manaFloor = 0;
    in.manaPct = 0;
    CHECK(OffersHammer(in));
}

static void TestHammerOwnsTheSharedStrikeSlotOnceLearned()
{
    // Holy Strike covers the slot until the class line teaches the hammer.
    CHECK(OffersHolyStrikeFallback(false, true));
    CHECK(!OffersHolyStrikeFallback(false, false));

    // Once the hammer is known the fallback must stand down even while Holy
    // Strike itself is ready: the two share the client's category cooldown, so
    // a Holy Strike cast at a moment the hammer row is dark (mana under the
    // floor, target out of reach) would spend the cooldown the hammer needs as
    // soon as that moment passes.
    CHECK(!OffersHolyStrikeFallback(true, true));
    CHECK(!OffersHolyStrikeFallback(true, false));
}

int main()
{
    TestTankInMeleeGetsTheHammer();
    TestLowFloorKeepsTheRowUp();
    TestHammerOwnsTheSharedStrikeSlotOnceLearned();
    std::printf("prot strike policy: OK\n");
    return 0;
}
