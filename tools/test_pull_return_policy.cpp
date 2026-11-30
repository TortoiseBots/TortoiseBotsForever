#include "../ai/playerbot/policy/pull/PullReturnPolicy.h"

#include <cstdlib>
#include <iostream>

// The return leg is the "return to pull position" row of the "pull back"
// strategy. A protection warrior, protection paladin and bear druid carry that
// strategy in their combat kit, so their automatic dungeon pull returns to the
// party; a damage kit does not.
#define CHECK(x) do { \
    if (!(x)) { \
        std::cerr << "Assertion failed at line " << __LINE__ << ": " #x "\n"; \
        std::exit(1); \
    } \
} while (0)

using ai::PullBackAfterPull;
using ai::PullBackRestore;
using ai::PullReturnFacts;
using ai::PullReturnsToParty;

namespace
{
PullReturnFacts Automatic(bool tankHasPullBack)
{
    PullReturnFacts facts;
    facts.commandActive = false;
    facts.hasPullBack = tankHasPullBack;
    return facts;
}

PullReturnFacts Command(bool pullback, bool tankHasPullBack)
{
    PullReturnFacts facts;
    facts.commandActive = true;
    facts.commandPullback = pullback;
    facts.hasPullBack = tankHasPullBack;
    return facts;
}
} // namespace

static void TestAutomaticPull()
{
    // An automatic pull by a tank kit returns to the party.
    CHECK(PullReturnsToParty(Automatic(true)));
    // The same pull from a kit without the strategy (a damage bot) holds where it stands.
    CHECK(!PullReturnsToParty(Automatic(false)));

    // A stale commandPullback bit without a command cannot force a return on a
    // kit that has none: an automatic pull reads only the kit.
    PullReturnFacts staleCommand = Automatic(false);
    staleCommand.commandPullback = true;
    CHECK(!PullReturnsToParty(staleCommand));
}

static void TestCommandPull()
{
    // A pullback order returns even on a bot whose kit does not carry the strategy.
    CHECK(PullReturnsToParty(Command(true, false)));
    // A plain ranged/body pull stays a plain pull, whatever the kit carries: the
    // command owns this pull and does not ask for the return.
    CHECK(!PullReturnsToParty(Command(false, true)));
    CHECK(!PullReturnsToParty(Command(false, false)));

    // A plain pull order with no ranged/body word keeps the tank's automatic
    // opening but suppresses the kit's return (PullStrategy::SuppressReturn), so
    // it is delivered as an automatic pull with no strategy present.
    PullReturnFacts orderedPlain = Automatic(true);
    orderedPlain.hasPullBack = false;
    CHECK(!PullReturnsToParty(orderedPlain));
}

static void TestNoDuplicateReturnAtPullEnd()
{
    // A manual pullback on a tank kit that already carries "pull back" must not
    // remove it at the pull end: the next automatic pull would lose its return.
    PullBackRestore const kitTank = PullBackAfterPull(true, true, true);
    CHECK(!kitTank.change);
    CHECK(!kitTank.enable);

    // A manual pullback that added the strategy takes it off again.
    PullBackRestore const added = PullBackAfterPull(true, true, false);
    CHECK(added.change);
    CHECK(!added.enable);

    // A plain command pull puts the kit's default back.
    PullBackRestore const restored = PullBackAfterPull(true, false, true);
    CHECK(restored.change);
    CHECK(restored.enable);

    // No command and no change: an automatic pull never toggles the strategy.
    PullBackRestore const automatic = PullBackAfterPull(false, false, true);
    CHECK(!automatic.change);
    CHECK(!automatic.enable);
}

static void TestManualThenAutomatic()
{
    // The manual pullback on a kit tank leaves the strategy in place, so the
    // next automatic pull still returns, and each pull carries one intent.
    CHECK(PullReturnsToParty(Command(true, true)));
    PullBackRestore const end = PullBackAfterPull(true, true, true);
    CHECK(!end.change);
    CHECK(PullReturnsToParty(Automatic(true)));
}

int main()
{
    TestAutomaticPull();
    TestCommandPull();
    TestNoDuplicateReturnAtPullEnd();
    TestManualThenAutomatic();
    std::cout << "RESULT: PASS (pull return policy)\n";
    return 0;
}
