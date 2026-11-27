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
} // namespace

int main()
{
    TestAFreeBotWithAnAffordableRankGoes();
    TestOnlyFreePoolBotsGo();
    TestTheParkAndNothingToLearnStayHome();
    TestTheVisitsMoneyDecidesNotThePurse();
    TestRankFitsPurse();
    std::printf("test_trainer_trip_plan: %d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
