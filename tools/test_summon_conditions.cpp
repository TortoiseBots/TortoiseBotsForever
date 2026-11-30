// Standalone test of the summon condition gates (behavior/SummonConditionPolicy.h): the six donor dials
// (AiPlayerbot.OwnedBotSummonWhenGroup and its five companions) decide whether a summon may start, whether a dead bot is
// raised, and whether it is repaired.
//
//   g++ -std=c++17 -Wall -Wextra tools/test_summon_conditions.cpp -o /tmp/test_summon_conditions && /tmp/test_summon_conditions

#include "../behavior/SummonConditionPolicy.h"

#include <cstdlib>
#include <iostream>

#define CHECK(x) do { \
    if (!(x)) { \
        std::cerr << "Assertion failed at line " << __LINE__ << ": " #x "\n"; \
        std::exit(1); \
    } \
} while (0)

using namespace TortoiseBots;

namespace
{
SummonConditionFacts Alive()
{
    SummonConditionFacts facts;
    facts.masterAlive = true;
    facts.botAlive = true;
    return facts;
}
} // namespace

int main()
{
    std::cout << "Starting TortoiseBots summon condition tests...\n";

    // Defaults: everything off. A plain, alive, out-of-combat pair is allowed; nothing is raised or repaired.
    {
        SummonConditions conditions;
        SummonConditionPlan plan = PlanSummon(Alive(), conditions);
        CHECK(plan.allowed());
        CHECK(!plan.revive);
        CHECK(!plan.repair);
        std::cout << "  [PASS] defaults allow a plain summon\n";

        SummonConditionFacts facts = Alive();
        facts.botInCombat = true;
        CHECK(PlanSummon(facts, conditions).gate == SummonGate::InCombat);
        facts = Alive();
        facts.masterAlive = false;
        CHECK(PlanSummon(facts, conditions).gate == SummonGate::MasterDead);
        facts = Alive();
        facts.botAlive = false;
        CHECK(PlanSummon(facts, conditions).gate == SummonGate::BotDead);
        std::cout << "  [PASS] each default gate refuses\n";
    }

    // Combat: either side's fight refuses unless the switch is on.
    {
        SummonConditions conditions;
        conditions.allowInCombat = true;
        SummonConditionFacts facts = Alive();
        facts.masterInCombat = true;
        CHECK(PlanSummon(facts, conditions).allowed());
        facts = Alive();
        facts.botInCombat = true;
        CHECK(PlanSummon(facts, conditions).allowed());
        std::cout << "  [PASS] allowInCombat opens both sides\n";
    }

    // A dead master: refused until allowMasterDead, and never revived (the bot is raised, not the master).
    {
        SummonConditions conditions;
        conditions.allowMasterDead = true;
        SummonConditionFacts facts = Alive();
        facts.masterAlive = false;
        SummonConditionPlan plan = PlanSummon(facts, conditions);
        CHECK(plan.allowed());
        CHECK(!plan.revive);
        std::cout << "  [PASS] allowMasterDead permits a dead master and never raises it\n";
    }

    // A dead bot: allowBotDead alone is not enough; revive is the second key.
    {
        SummonConditions conditions;
        conditions.allowBotDead = true;
        SummonConditionFacts facts = Alive();
        facts.botAlive = false;
        CHECK(PlanSummon(facts, conditions).gate == SummonGate::NotRevivable);
        conditions.revive = true;
        SummonConditionPlan plan = PlanSummon(facts, conditions);
        CHECK(plan.allowed());
        CHECK(plan.revive);
        std::cout << "  [PASS] a dead bot needs allowBotDead and revive\n";
    }

    // A combat summon is a reposition, never a free rez: revive does not open the fight by itself.
    {
        SummonConditions conditions;
        conditions.allowBotDead = true;
        conditions.revive = true;
        SummonConditionFacts facts = Alive();
        facts.botAlive = false;
        facts.botInCombat = true;
        CHECK(PlanSummon(facts, conditions).gate == SummonGate::InCombat);
        conditions.allowInCombat = true;
        CHECK(PlanSummon(facts, conditions).allowed());
        std::cout << "  [PASS] revive never opens combat on its own\n";
    }

    // Repair: after a successful summon, only out of combat unless the fight switch opened it.
    {
        SummonConditions conditions;
        conditions.repair = true;
        CHECK(PlanSummon(Alive(), conditions).repair);
        SummonConditionFacts facts = Alive();
        facts.botInCombat = true;
        CHECK(PlanSummon(facts, conditions).gate == SummonGate::InCombat);
        conditions.allowInCombat = true;
        CHECK(PlanSummon(facts, conditions).repair);
        std::cout << "  [PASS] repair follows the combat gates\n";
    }

    // The wait comes before the dead-bot gate, so a refused bot spends nothing.
    {
        SummonConditions conditions;
        conditions.cooldown = 300;
        conditions.allowBotDead = true;
        conditions.revive = true;
        SummonConditionFacts facts = Alive();
        facts.botAlive = false;
        facts.cooldownActive = true;
        CHECK(PlanSummon(facts, conditions).gate == SummonGate::Cooldown);
        facts.cooldownActive = false;
        CHECK(PlanSummon(facts, conditions).allowed());
        std::cout << "  [PASS] the per-bot wait is checked before the bot is raised\n";
    }

    std::cout << "All summon condition checks PASSED!\n";
    return 0;
}
