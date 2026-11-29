// Standalone policy test for the login / level-up mount grant
// (forever/src/host/TbMountShopPure.h, used by TbMountShop.cpp).
//
// Build and run from the repo root:
//   g++ -std=c++17 -Wall -Wextra tools/test_mount_grant.cpp -o /tmp/test_mount_grant
//   /tmp/test_mount_grant
#include "../forever/src/host/TbMountShopPure.h"

#include <cstdio>
#include <cstdlib>

namespace
{
    int checks = 0;

    void Check(bool ok, const char* expr, int line)
    {
        ++checks;
        if (!ok)
        {
            std::fprintf(stderr, "FAIL line %d: %s\n", line, expr);
            std::exit(1);
        }
    }
}

#define CHECK(expr) Check((expr), #expr, __LINE__)

int main()
{
    using namespace tbhost::mountshop;

    // The riding ladder: nothing below 40, Apprentice at 40, Journeyman at 60.
    CHECK(RidingTargetForLevel(1) == 0);
    CHECK(RidingTargetForLevel(39) == 0);
    CHECK(RidingTargetForLevel(40) == 75);
    CHECK(RidingTargetForLevel(59) == 75);
    CHECK(RidingTargetForLevel(60) == 150);
    std::printf("  [PASS] riding target by level\n");

    // The grant's gate: the switch, a free pool bot, and a level at a gate.
    CHECK(MountGrantApplies(true, true, 40));
    CHECK(MountGrantApplies(true, true, 60));
    CHECK(!MountGrantApplies(true, true, 39));
    CHECK(!MountGrantApplies(false, true, 40));    // AiPlayerbot.LevelUpMounts = 0
    CHECK(!MountGrantApplies(false, true, 60));
    CHECK(!MountGrantApplies(true, false, 60));    // a hire, an owned alt or a player
    std::printf("  [PASS] grant applies to free pool bots at the gates only\n");

    // The riding write is a raise only, never a downgrade or a repeat.
    CHECK(ShouldRaiseRiding(0, 75));
    CHECK(ShouldRaiseRiding(75, 150));
    CHECK(!ShouldRaiseRiding(75, 75));
    CHECK(!ShouldRaiseRiding(150, 150));
    std::printf("  [PASS] riding is raised, never lowered\n");

    // Per-tier idempotence: one normal at 40, one epic at 60, none once owned.
    CHECK(ShouldLearnTierMount(40, false, false));
    CHECK(ShouldLearnTierMount(40, false, true) == false);
    CHECK(!ShouldLearnTierMount(39, false, false));
    CHECK(!ShouldLearnTierMount(40, true, false));   // the epic waits for 60
    CHECK(ShouldLearnTierMount(60, true, false));
    CHECK(!ShouldLearnTierMount(60, true, true));    // a relog or a second ding adds nothing
    std::printf("  [PASS] one mount per tier\n");

    // The purchase fallback keeps its old decisions.
    CHECK(PickNeed(40, 0, false, false) == Need::TrainRiding);
    CHECK(PickNeed(40, 75, false, false) == Need::BuyMount);
    CHECK(PickNeed(40, 75, true, false) == Need::None);
    CHECK(PickNeed(60, 75, true, false) == Need::TrainRiding);
    CHECK(PickNeed(60, 150, true, false) == Need::BuyMount);
    CHECK(PickNeed(60, 150, true, true) == Need::None);
    CHECK(PickNeed(39, 0, false, false) == Need::None);
    std::printf("  [PASS] purchase fallback unchanged\n");

    // A level-40 free pool bot arrives on foot: riding 75 and the normal tier.
    CHECK(MountGrantApplies(true, true, 40));
    CHECK(ShouldRaiseRiding(0, RidingTargetForLevel(40)));
    CHECK(ShouldLearnTierMount(40, false, false));
    CHECK(!ShouldLearnTierMount(40, true, false));

    // A level-60 free pool bot already has the normal mount: only the epic.
    CHECK(ShouldRaiseRiding(150, RidingTargetForLevel(60)) == false);
    CHECK(!ShouldLearnTierMount(60, false, true));
    CHECK(ShouldLearnTierMount(60, true, false));
    std::printf("  [PASS] level-40 and level-60 entry states\n");

    std::printf("PASS test_mount_grant: %d checks\n", checks);
    return 0;
}
