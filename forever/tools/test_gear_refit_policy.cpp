// Gear-mode refit policy, the pure half (runtime/policy/gear/GearRefitPolicy.h).
// Build: g++ -std=c++20 -I. forever/tools/test_gear_refit_policy.cpp -o /tmp/t && /tmp/t
// Every case fails against a plausible wrong rule: a no-mode bot re-geared when it was never geared, or a recorded tier
// dropped for a pool pass.
#include "runtime/policy/gear/GearRefitPolicy.h"

#include <iostream>

namespace
{

int failures = 0;

void Check(bool ok, char const* what)
{
    if (!ok)
    {
        ++failures;
        std::cout << "FAIL: " << what << "\n";
    }
}

using TortoiseBots::DecideGearRefit;
using TortoiseBots::GearMode;
using TortoiseBots::GearRefit;

void Decisions()
{
    GearMode const pool;
    GearMode const capped{ 0, 240 };
    GearMode const kit{ 4, 0 };
    GearMode const cappedKit{ 4, 240 };

    Check(DecideGearRefit(false, true, false, pool) == GearRefit::None, "an autonomous change never refits");
    Check(DecideGearRefit(false, true, true, kit) == GearRefit::None, "an autonomous change never refits a kit");

    Check(DecideGearRefit(true, false, false, pool) == GearRefit::None,
        "an explicit change on a bot that was never geared keeps what it wears");
    Check(DecideGearRefit(true, true, false, pool) == GearRefit::Pool,
        "a random-pool bot re-scores its gear as before");

    Check(DecideGearRefit(true, false, true, pool) == GearRefit::Pool, "a recorded pool pass refits the pool");
    Check(DecideGearRefit(true, false, true, capped) == GearRefit::PoolWithCap, "the recorded cap is kept");
    Check(DecideGearRefit(true, false, true, kit) == GearRefit::Kit, "the recorded tier kit is refitted");
    Check(DecideGearRefit(true, false, true, cappedKit) == GearRefit::Kit, "a kit with a cap stays a kit");

    Check(DecideGearRefit(true, true, true, kit) == GearRefit::Kit, "a pool bot with a kit record refits the kit");
}

} // namespace

int main()
{
    Decisions();
    if (failures)
    {
        std::cout << failures << " checks failed\n";
        return 1;
    }
    std::cout << "PASS: gear refit policy\n";
    return 0;
}
