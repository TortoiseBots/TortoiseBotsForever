// The join delay a commanded pull or pullback puts on the held party
// (forever/src/host/TbPullJoinPure.h): the configured default for the verb,
// unless the order names its own seconds.
//
// Build and run:
//   g++ -std=c++17 -Wall -Wextra -I. tools/test_pull_join_delay.cpp -o /tmp/test_pull_join_delay
//   /tmp/test_pull_join_delay
#include "../forever/src/host/TbPullJoinPure.h"

#include <cstdlib>
#include <iostream>

#define CHECK(x) do { \
    if (!(x)) { \
        std::cerr << "Assertion failed at line " << __LINE__ << ": " #x "\n"; \
        std::exit(1); \
    } \
} while (0)

int main()
{
    TortoiseBots::h3::PullJoinDefaults const shipped = { 10, 5 };

    // The shipped template: a plain pull waits the forward delay, a pullback
    // its own.
    {
        ai::PullOrderOption option;
        CHECK(TortoiseBots::h3::PullJoinSeconds(false, shipped, option) == 10);
        CHECK(TortoiseBots::h3::PullJoinSeconds(true, shipped, option) == 5);
    }
    std::cout << "  [PASS] a bare pull and pullback take their own configured default\n";

    // A server admin's setting is the default, for either verb.
    {
        TortoiseBots::h3::PullJoinDefaults const changed = { 22, 7 };
        ai::PullOrderOption option;
        CHECK(TortoiseBots::h3::PullJoinSeconds(false, changed, option) == 22);
        CHECK(TortoiseBots::h3::PullJoinSeconds(true, changed, option) == 7);
    }
    std::cout << "  [PASS] the configured delay is the default\n";

    // The order's own seconds win over both defaults, 0 included (join at once).
    {
        ai::PullOrderOption option;
        CHECK(ai::ParsePullOrderOption("0", option));
        CHECK(TortoiseBots::h3::PullJoinSeconds(false, shipped, option) == 0);
        CHECK(TortoiseBots::h3::PullJoinSeconds(true, shipped, option) == 0);
        CHECK(ai::ParsePullOrderOption("45", option));
        CHECK(TortoiseBots::h3::PullJoinSeconds(false, shipped, option) == 45);
        CHECK(TortoiseBots::h3::PullJoinSeconds(true, shipped, option) == 45);
    }
    std::cout << "  [PASS] the order's seconds override the configured default\n";

    // The option words that are not seconds keep the configured default.
    {
        ai::PullOrderOption option;
        CHECK(ai::ParsePullOrderOption("ranged", option));
        CHECK(TortoiseBots::h3::PullJoinSeconds(false, shipped, option) == 10);
        CHECK(ai::ParsePullOrderOption("body", option));
        CHECK(TortoiseBots::h3::PullJoinSeconds(true, shipped, option) == 5);
        CHECK(ai::ParsePullOrderOption("30 ranged", option));
        CHECK(TortoiseBots::h3::PullJoinSeconds(false, shipped, option) == 30);
    }
    std::cout << "  [PASS] ranged/body leave the configured default alone\n";

    std::cout << "test_pull_join_delay: all checks passed\n";
    return 0;
}
