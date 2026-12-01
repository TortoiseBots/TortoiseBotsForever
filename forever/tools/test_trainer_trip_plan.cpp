// Behaviour test of the trainer trip rule (issue #302, forever/src/host/travel/TbTrainerTripPlan.h): who walks to a class
// trainer, and with which money. Pure: no core header.
//   g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_trainer_trip_plan.cpp -o /tmp/test_trainer_trip_plan && /tmp/test_trainer_trip_plan
#include "forever/src/host/travel/TbTrainerTripPlan.h"

#include <cstdint>
#include <cstdio>

namespace T = tbhost::travel;

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

namespace
{
T::TrainerTripFacts Ready()
{
    T::TrainerTripFacts f;
    f.freeBot = true;
    f.anyLearnable = true;
    f.cheapestRank = 100;
    f.spendable = 500;
    f.trainerInReach = true;
    return f;
}

void TestAFreeBotWithAnAffordableRankGoes()
{
    CHECK(T::TrainerTripNeeded(Ready()));
}

void TestOnlyFreePoolBotsGo()
{
    T::TrainerTripFacts f = Ready();
    f.freeBot = false; // a hired or owned bot (review: the chooser asks IsFreeBot, the need must too)
    CHECK(!T::TrainerTripNeeded(f));
    f = Ready();
    f.realPlayerMaster = true;
    CHECK(!T::TrainerTripNeeded(f));
}

void TestTheParkAndNothingToLearnStayHome()
{
    T::TrainerTripFacts f = Ready();
    f.parked = true;
    CHECK(!T::TrainerTripNeeded(f));
    f = Ready();
    f.anyLearnable = false;
    f.cheapestRank = 0; // ignored without a learnable rank
    CHECK(!T::TrainerTripNeeded(f));
}

void TestTheVisitsMoneyDecidesNotThePurse()
{
    // The purse holds 10 g but the reserves leave 50 s for spells: a 1 g rank is not worth the walk.
    T::TrainerTripFacts f = Ready();
    f.cheapestRank = 10000;
    f.spendable = 5000;
    CHECK(!T::TrainerTripNeeded(f));
    f.spendable = 10000; // exactly enough
    CHECK(T::TrainerTripNeeded(f));
    // Free training (TrainerSpendableMoney answers UINT32_MAX): any rank fits.
    f.cheapestRank = 4000000000u;
    f.spendable = UINT32_MAX;
    CHECK(T::TrainerTripNeeded(f));
}

void TestRankFitsPurse()
{
    CHECK(T::RankFitsPurse(0, 0));
    CHECK(T::RankFitsPurse(99, 100));
    CHECK(T::RankFitsPurse(100, 100));
    CHECK(!T::RankFitsPurse(101, 100));
}

// Live failure of Nov 27: a riding row (Apprentice Riding, 100 s) and a profession row (Tailoring, 10 c) sat in trainers
// with Trainer::Type::None and the all-classes mask, so a fully trained priest "could learn" them and walked off.
T::TrainerRowFacts RidingRow() { T::TrainerRowFacts r; r.cost = 10000; r.ownClassLine = false; r.learnableNow = true; return r; }
T::TrainerRowFacts ProfessionRow() { T::TrainerRowFacts r; r.cost = 10; r.ownClassLine = false; r.learnableNow = true; return r; }
T::TrainerRowFacts ClassRow(uint32_t cost, bool learnable) { T::TrainerRowFacts r; r.cost = cost; r.ownClassLine = true; r.learnableNow = learnable; return r; }

T::TrainerTripFacts FreeBot(uint32_t spendable)
{
    T::TrainerTripFacts f;
    f.freeBot = true;
    f.spendable = spendable;
    f.trainerInReach = true;
    return f;
}

void TestRidingAndProfessionRowsNeverCount()
{
    CHECK(!T::RowCountsForClassTrip(RidingRow()));
    CHECK(!T::RowCountsForClassTrip(ProfessionRow()));
    CHECK(T::RowCountsForClassTrip(ClassRow(100, true)));
    CHECK(!T::RowCountsForClassTrip(ClassRow(100, false)));   // own class, but known / too low / prerequisite missing
}

void TestNothingLearnableStaysHomeEvenWithRidingAndProfessionRows()
{
    // The fully trained priest: only the riding and the profession rows are learnable.
    T::TrainerTripFacts f = FreeBot(500000);
    T::FoldTrainerRow(f, ProfessionRow());
    T::FoldTrainerRow(f, RidingRow());
    T::FoldTrainerRow(f, ClassRow(400, false));
    CHECK(!f.anyLearnable);
    CHECK(!T::TrainerTripNeeded(f));
}

void TestTooLittleMoneyStaysHomeEvenWithACheapProfessionRow()
{
    // The rogue with 13 s to spend: its class ranks cost 29 s and 30 s; a 10 c profession row must not make it go.
    T::TrainerTripFacts f = FreeBot(1392);
    T::FoldTrainerRow(f, ProfessionRow());
    T::FoldTrainerRow(f, ClassRow(3000, true));
    T::FoldTrainerRow(f, ClassRow(2900, true));
    CHECK(f.anyLearnable);
    CHECK(f.cheapestRank == 2900);
    CHECK(!T::TrainerTripNeeded(f));
    f.spendable = 2900;  // exactly the cheapest class rank
    CHECK(T::TrainerTripNeeded(f));
}

void TestTheCheapestCountedRankWins()
{
    // The mage: a 1 s and a 40 s class rank, plus a 10 c profession row that is not counted.
    T::TrainerTripFacts f = FreeBot(50);
    T::FoldTrainerRow(f, ClassRow(4000, true));
    T::FoldTrainerRow(f, ProfessionRow());
    T::FoldTrainerRow(f, ClassRow(100, true));
    CHECK(f.cheapestRank == 100);
    CHECK(!T::TrainerTripNeeded(f));
    f.spendable = 100;
    CHECK(T::TrainerTripNeeded(f));
}

// Review of 1da79fe7b (medium 1): a bot with a learnable, payable rank but no active trainer inside the search window must
// not ask (the search finds nothing and parks a minute, every minute). The probe only runs when everything else holds.
void TestNoTrainerInReachStaysHome()
{
    T::TrainerTripFacts f = Ready();
    f.trainerInReach = false;
    CHECK(T::TrainerTripWorthProbing(f));
    CHECK(!T::TrainerTripNeeded(f));
    f.trainerInReach = true;
    CHECK(T::TrainerTripNeeded(f));
    // Nothing to learn or no money: not even worth the probe.
    f = Ready();
    f.anyLearnable = false;
    CHECK(!T::TrainerTripWorthProbing(f));
    f = Ready();
    f.spendable = 50;
    CHECK(!T::TrainerTripWorthProbing(f));
}

// Review of 1da79fe7b (medium 2): the per-bot learnable list is rebuilt only when the level, the known spell count or the
// required skills move; money is compared on every ask, so it is not in the key.
void TestTrainerStateKeyDecidesTheRebuild()
{
    T::TrainerStateKey had;
    had.level = 32;
    had.knownSpells = {100, 200};
    had.requiredSkills = 0;
    CHECK(T::TrainerStateStale(false, had, had));          // nothing cached yet
    CHECK(!T::TrainerStateStale(true, had, had));          // same state: reuse
    T::TrainerStateKey now = had;
    now.level = 33;                                        // level-up
    CHECK(T::TrainerStateStale(true, had, now));
    now = had;
    now.knownSpells = {100, 200, 300};                                 // a spell learned
    CHECK(T::TrainerStateStale(true, had, now));
    now = had;
    now.knownSpells = {100};                                 // a spell lost (unlearn, talent reset)
    CHECK(T::TrainerStateStale(true, had, now));
    now = had;
    now.requiredSkills = 7;                                // a required skill moved
    CHECK(T::TrainerStateStale(true, had, now));
}
void TestDiscountAndSpellStateChanges()
{
    CHECK(T::TrainerTripPrice(1000, .8f) == 800);
    CHECK(T::RankFitsPurse(T::TrainerTripPrice(1000, .8f), 800));
    CHECK(!T::RankFitsPurse(T::TrainerTripPrice(1000, 1.0f), 800));
    CHECK(T::TrainerTripPrice(101, .95f) == 95);
    CHECK(T::TrainerTripPrice(1000, .95f) == 950);       // the core's float product, not double's 949
    CHECK(!T::RankFitsPurse(T::TrainerTripPrice(1000, .95f), 949));
    CHECK(!T::RankFitsPurse(T::TrainerTripPrice(1000, .8f), 799));
    // The map still has both IDs: removed/disabled entries change HasSpell, not its size.
    std::vector<uint32_t> relevant = {100, 200};
    T::TrainerStateKey had;
    had.knownSpells = T::TrainerSpellKnowledge(relevant, [](uint32_t id) { return id == 100; });
    T::TrainerStateKey now = had;
    now.knownSpells = T::TrainerSpellKnowledge(relevant, [](uint32_t id) { return id == 200; });
    CHECK(had.knownSpells.size() == now.knownSpells.size());
    CHECK(T::TrainerStateStale(true, had, now));
    now.knownSpells = T::TrainerSpellKnowledge(relevant, [](uint32_t) { return false; });
    CHECK(T::TrainerStateStale(true, had, now));
    now.knownSpells = T::TrainerSpellKnowledge(relevant, [](uint32_t id) { return id == 100; });
    CHECK(!T::TrainerStateStale(true, had, now));
}
// PR #723 review (hypeerAI): the need probe must not start route work. The host verdict reads the route cache only and
// says Cold when nothing is cached; the probe then answers yes and stops, so the sliced chooser does the search.
void TestReachProbeHandsColdRoutesToTheChooser()
{
    using V = T::TrainerPointVerdict;
    std::vector<int> const points = {0, 1, 2, 3, 4, 5};
    auto active = [](int) { return true; };
    int asked = 0;

    // Nearest point cold: yes after one look, nothing past it is touched.
    std::vector<V> verdicts = {V::Cold, V::Accept, V::Accept, V::Accept, V::Accept, V::Accept};
    CHECK(T::TrainerReachProbe(points, active, [&](int i) { ++asked; return verdicts[i]; }));
    CHECK(asked == 1);

    // A cached reject, then a cold one: yes, two looks.
    asked = 0;
    verdicts = {V::Reject, V::Cold, V::Reject, V::Reject, V::Reject, V::Reject};
    CHECK(T::TrainerReachProbe(points, active, [&](int i) { ++asked; return verdicts[i]; }));
    CHECK(asked == 2);

    // Every point cached and rejected, fewer than the budget: no.
    asked = 0;
    std::vector<int> const three = {0, 1, 2};
    verdicts = {V::Reject, V::Reject, V::Reject};
    CHECK(!T::TrainerReachProbe(three, active, [&](int i) { ++asked; return verdicts[i]; }));
    CHECK(asked == 3);

    // More active points than the budget, all rejected so far: yes after the budget, the rest left to the chooser.
    asked = 0;
    verdicts = {V::Reject, V::Reject, V::Reject, V::Reject, V::Accept, V::Accept};
    CHECK(T::TrainerReachProbe(points, active, [&](int i) { ++asked; return verdicts[i]; }));
    CHECK(asked == T::kTrainerProbeGateBudget);

    // Inactive points cost no verdict and no budget.
    asked = 0;
    verdicts = {V::Accept, V::Accept, V::Accept, V::Accept, V::Accept, V::Accept};
    CHECK(!T::TrainerReachProbe(points, [](int) { return false; }, [&](int i) { ++asked; return verdicts[i]; }));
    CHECK(asked == 0);

    // An empty search: no.
    CHECK(!T::TrainerReachProbe(std::vector<int>(), active, [&](int) { return V::Accept; }));
}
} // namespace

int main()
{
    TestReachProbeHandsColdRoutesToTheChooser();
    TestDiscountAndSpellStateChanges();
    TestAFreeBotWithAnAffordableRankGoes();
    TestOnlyFreePoolBotsGo();
    TestTheParkAndNothingToLearnStayHome();
    TestTheVisitsMoneyDecidesNotThePurse();
    TestRankFitsPurse();
    TestRidingAndProfessionRowsNeverCount();
    TestNothingLearnableStaysHomeEvenWithRidingAndProfessionRows();
    TestTooLittleMoneyStaysHomeEvenWithACheapProfessionRow();
    TestTheCheapestCountedRankWins();
    TestNoTrainerInReachStaysHome();
    TestTrainerStateKeyDecidesTheRebuild();
    std::printf("test_trainer_trip_plan: %d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
