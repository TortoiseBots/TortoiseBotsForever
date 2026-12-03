// Pure unit tests for the all-flight-paths login unlock: which taxi nodes a team may use.
// Build & run from repo root:
//   g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_allflights_policy.cpp -o /tmp/test_allflights_policy && /tmp/test_allflights_policy

#include "ai/playerbot/policy/travel/AllFlightNodesPolicy.h"

#include <cassert>
#include <iostream>

int main()
{
    int passed = 0;

    // A classic-continent node with the team's mount is learned by that team.
    assert(ai::TeamMayUseNode(2, 0, /*allianceMount=*/true, /*hordeMount=*/false, /*alliance=*/true));
    assert(ai::TeamMayUseNode(23, 1, /*allianceMount=*/false, /*hordeMount=*/true, /*alliance=*/false));
    ++passed;

    // The other faction's node, and a node with no mount at all, are not learned.
    assert(!ai::TeamMayUseNode(2, 0, true, false, false));
    assert(!ai::TeamMayUseNode(23, 1, false, true, true));
    assert(!ai::TeamMayUseNode(999, 0, false, false, true));
    assert(!ai::TeamMayUseNode(999, 0, false, false, false));
    ++passed;

    // The travel code's own map rule: a node off the classic continents is never flown, so never learned.
    assert(!ai::TeamMayUseNode(1000, 530, true, true, true));
    assert(!ai::TeamMayUseNode(1001, 571, true, true, false));
    ++passed;

    // Node 0 is not a node.
    assert(!ai::TeamMayUseNode(0, 0, true, true, true));
    ++passed;

    // A neutral master's node carries both teams' mounts, so both learn it.
    assert(ai::TeamMayUseNode(50, 0, true, true, true));
    assert(ai::TeamMayUseNode(50, 0, true, true, false));
    ++passed;

    std::cout << "allflights policy: " << passed << " checks passed\n";
    return 0;
}
