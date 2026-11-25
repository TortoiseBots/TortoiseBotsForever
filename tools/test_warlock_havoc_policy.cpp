#include "../ai/playerbot/policy/class/WarlockHavocPolicy.h"

#include <cstdlib>
#include <iostream>

#define CHECK(x) do { \
    if (!(x)) { \
        std::cerr << "Assertion failed at line " << __LINE__ << ": " #x "\n"; \
        std::exit(1); \
    } \
} while (0)

using namespace ai;

namespace
{
HavocInputs Good()
{
    HavocInputs in;
    in.attackersInRange = 2;
    in.primaryHealthPct = 100;
    in.candidate = true;
    in.candidateHealthPct = 100;
    return in;
}

// One attacker in range, so there is no second target to copy damage onto.
void one_attacker()
{
    HavocInputs in = Good();
    in.attackersInRange = 1;
    CHECK(!ShouldCastBaneOfHavoc(in));
    std::cout << "  [PASS] one attacker -> no Bane of Havoc\n";
}

// A Bane is already ticking; a second cast only replaces it.
void havoc_already_up()
{
    HavocInputs in = Good();
    in.havocActiveSomewhere = true;
    CHECK(!ShouldCastBaneOfHavoc(in));
    std::cout << "  [PASS] Havoc already up -> no cast\n";
}

// The primary is in execute range: the copy does not repay the GCD.
void primary_below_thirty()
{
    HavocInputs in = Good();
    in.primaryHealthPct = 29;
    CHECK(!ShouldCastBaneOfHavoc(in));
    std::cout << "  [PASS] primary at 29% -> no cast\n";
}

// The second target would die before the copied damage adds up.
void candidate_below_forty()
{
    HavocInputs in = Good();
    in.candidateHealthPct = 39;
    CHECK(!ShouldCastBaneOfHavoc(in));
    std::cout << "  [PASS] candidate at 39% -> no cast\n";
}

// A sheeped second target would break the moment the curse lands.
void candidate_under_cc()
{
    HavocInputs in = Good();
    in.candidateCcBlocked = true;
    CHECK(!ShouldCastBaneOfHavoc(in));
    std::cout << "  [PASS] candidate under CC -> no cast\n";
}

// Agony or Doom already owns the curse slot on that target.
void candidate_has_own_curse()
{
    HavocInputs in = Good();
    in.candidateHasOwnBane = true;
    CHECK(!ShouldCastBaneOfHavoc(in));
    std::cout << "  [PASS] candidate carries own Agony/Doom -> no cast\n";
}

// Every condition met.
void all_good()
{
    CHECK(ShouldCastBaneOfHavoc(Good()));
    std::cout << "  [PASS] a second healthy mob and no Bane -> cast\n";
}

// The 30% / 40% lines are inclusive.
void boundaries_inclusive()
{
    HavocInputs in = Good();
    in.primaryHealthPct = HAVOC_PRIMARY_MIN_HEALTH_PCT;
    in.candidateHealthPct = HAVOC_CANDIDATE_MIN_HEALTH_PCT;
    CHECK(ShouldCastBaneOfHavoc(in));
    CHECK(HAVOC_MIN_ATTACKERS == 2);
    std::cout << "  [PASS] the 30% and 40% boundaries cast\n";
}
}

int main()
{
    std::cout << "Starting TortoiseBots warlock Bane of Havoc policy tests...\n";
    one_attacker();
    havoc_already_up();
    primary_below_thirty();
    candidate_below_forty();
    candidate_under_cc();
    candidate_has_own_curse();
    all_good();
    boundaries_inclusive();
    std::cout << "All TortoiseBots warlock Bane of Havoc policy tests passed.\n";
    return 0;
}
