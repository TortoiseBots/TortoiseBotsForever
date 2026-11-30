// Standalone check for ai/playerbot/DungeonPlanDataCheck.h and DungeonPlanTable::RemovePlan (TBF #546):
//   g++ -std=c++17 -Wall -Wextra tools/test_plan_data_check.cpp -o /tmp/test_plan_data_check
//   /tmp/test_plan_data_check
// The supports are a fixed table, so the test proves the rule the loader applies: a plan whose map, creature, game object,
// item or area trigger this world does not have is refused whole, and a unit row is refused only when its entry does have
// spawns on the map but none within 15 yd of where the row puts it (a summoned creature has no spawn at all and passes).
#include "../ai/playerbot/DungeonPlanDataCheck.h"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <set>
#include <string>
#include <vector>

using namespace ai;

#define CHECK(x) do { \
    if (!(x)) { \
        std::cerr << "Assertion failed at line " << __LINE__ << ": " #x "\n"; \
        std::exit(1); \
    } \
} while (0)

namespace
{
PlanStep Step(std::uint8_t leg, std::uint16_t seq, PlanStepKind kind, std::uint32_t entry = 0,
    std::vector<std::uint32_t> entries = {})
{
    PlanStep step;
    step.leg = leg;
    step.seq = seq;
    step.kind = kind;
    step.entry = entry;
    step.x = 10.0f;
    step.y = 20.0f;
    step.z = 30.0f;
    step.entries = std::move(entries);
    return step;
}

PlanDataSupports World()
{
    PlanDataSupports world;
    world.hasMap = [](std::uint32_t map) { return map == 1 || map == 70; };
    world.hasCreature = [](std::uint32_t entry) { return entry == 100 || entry == 101 || entry == 102; };
    world.hasGameObject = [](std::uint32_t entry) { return entry == 200 || entry == 201; };
    world.hasItem = [](std::uint32_t entry) { return entry == 300; };
    world.hasAreaTrigger = [](std::uint32_t entry) { return entry == 400; };
    // 101 and 200 spawn on map 1; 102 is summed (no spawn at all).
    world.hasSpawnOnMap = [](std::uint32_t map, std::uint32_t entry)
    {
        return map == 1 && (entry == 101 || entry == 200);
    };
    world.hasSpawnNear = [](std::uint32_t map, std::uint32_t entry, float x, float y, float z)
    {
        return map == 1 && entry == 101 && std::fabs(x - 10.0f) < 1.0f && std::fabs(y - 20.0f) < 1.0f &&
            std::fabs(z - 30.0f) < 1.0f;
    };
    return world;
}

DungeonPlan Plan(std::uint32_t map = 1)
{
    DungeonPlan plan;
    plan.name = "test";
    plan.map = map;
    return plan;
}

std::string Refuse(DungeonPlan const& plan, std::vector<PlanUnitRow> const& units = {})
{
    static PlanDataSupports const world = World();
    return CheckPlanData(plan, units, world);
}
}

static void TestCleanPlan()
{
    DungeonPlan plan = Plan();
    plan.steps.push_back(Step(0, 0, PlanStepKind::Move));
    plan.steps.push_back(Step(0, 1, PlanStepKind::Pull, 0, {100}));
    plan.steps.push_back(Step(0, 2, PlanStepKind::Boss, 101, {100}));
    plan.steps.push_back(Step(0, 3, PlanStepKind::Open, 200));
    plan.steps.push_back(Step(0, 4, PlanStepKind::WaitObject, 201));
    plan.steps.push_back(Step(0, 5, PlanStepKind::Loot, 101));
    plan.steps.push_back(Step(0, 6, PlanStepKind::UseItem, 300));
    plan.steps.push_back(Step(0, 7, PlanStepKind::Gossip, 100));
    plan.steps.push_back(Step(0, 8, PlanStepKind::MoveDirect, 400));
    plan.steps.push_back(Step(0, 9, PlanStepKind::MoveDirect, 400));
    plan.steps.push_back(Step(0, 10, PlanStepKind::UseOn, 200));
    plan.steps[10].item = 300;
    plan.steps.push_back(Step(0, 11, PlanStepKind::Ritual, 200));
    plan.steps.push_back(Step(0, 12, PlanStepKind::Hold, 7));
    plan.steps.push_back(Step(0, 13, PlanStepKind::WaitClear));
    plan.steps.push_back(Step(0, 14, PlanStepKind::Rest));
    CHECK(Refuse(plan).empty());
}

static void TestShape()
{
    DungeonPlan empty = Plan();
    CHECK(Refuse(empty) == "no step rows");

    DungeonPlan late = Plan();
    late.steps.push_back(Step(1, 0, PlanStepKind::Move));
    CHECK(Refuse(late).find("not leg 0 seq 0") != std::string::npos);

    DungeonPlan gap = Plan();
    gap.steps.push_back(Step(0, 1, PlanStepKind::Move));
    CHECK(Refuse(gap).find("not leg 0 seq 0") != std::string::npos);

    DungeonPlan nan = Plan();
    nan.steps.push_back(Step(0, 0, PlanStepKind::Move));
    nan.steps[0].x = std::nanf("");
    CHECK(Refuse(nan).find("non-finite") != std::string::npos);
}

static void TestWorldIds()
{
    DungeonPlan map = Plan(999);
    map.steps.push_back(Step(0, 0, PlanStepKind::Move));
    CHECK(Refuse(map) == "map 999 does not exist");

    DungeonPlan creature = Plan();
    creature.steps.push_back(Step(0, 0, PlanStepKind::Move));
    creature.steps.push_back(Step(0, 1, PlanStepKind::Pull, 0, {777}));
    CHECK(Refuse(creature).find("creature 777") != std::string::npos);

    DungeonPlan boss = Plan();
    boss.steps.push_back(Step(0, 0, PlanStepKind::Move));
    boss.steps.push_back(Step(0, 1, PlanStepKind::Boss, 778));
    CHECK(Refuse(boss).find("creature 778") != std::string::npos);

    DungeonPlan gossip = Plan();
    gossip.steps.push_back(Step(0, 0, PlanStepKind::Move));
    gossip.steps.push_back(Step(0, 1, PlanStepKind::Gossip, 779));
    CHECK(Refuse(gossip).find("creature 779") != std::string::npos);

    DungeonPlan object = Plan();
    object.steps.push_back(Step(0, 0, PlanStepKind::Move));
    object.steps.push_back(Step(0, 1, PlanStepKind::Open, 888));
    CHECK(Refuse(object).find("game object 888") != std::string::npos);

    DungeonPlan item = Plan();
    item.steps.push_back(Step(0, 0, PlanStepKind::Move));
    item.steps.push_back(Step(0, 1, PlanStepKind::UseItem, 999));
    CHECK(Refuse(item).find("item 999") != std::string::npos);

    // a pull's `item` is its bodies ceiling, not an item (flag 8192's stand pull): no item lookup for it
    DungeonPlan bodies = Plan();
    bodies.steps.push_back(Step(0, 0, PlanStepKind::Move));
    bodies.steps.push_back(Step(0, 1, PlanStepKind::Pull, 0, {100}));
    bodies.steps[1].item = 14;
    CHECK(Refuse(bodies).empty());

    DungeonPlan lootItem = Plan();
    lootItem.steps.push_back(Step(0, 0, PlanStepKind::Move));
    lootItem.steps.push_back(Step(0, 1, PlanStepKind::Loot, 101));
    lootItem.steps[1].item = 998;
    CHECK(Refuse(lootItem).find("looted item 998") != std::string::npos);

    DungeonPlan trigger = Plan();
    trigger.steps.push_back(Step(0, 0, PlanStepKind::Move));
    trigger.steps.push_back(Step(0, 1, PlanStepKind::Move, 777));
    CHECK(Refuse(trigger).find("area trigger 777") != std::string::npos);

    // loot of a corpse (creature) and of a chest (game object) both pass; an object id that is neither fails.
    DungeonPlan loot = Plan();
    loot.steps.push_back(Step(0, 0, PlanStepKind::Move));
    loot.steps.push_back(Step(0, 1, PlanStepKind::Loot, 101));
    loot.steps.push_back(Step(0, 2, PlanStepKind::Loot, 200));
    CHECK(Refuse(loot).empty());
    loot.steps.push_back(Step(0, 3, PlanStepKind::Loot, 777));
    CHECK(Refuse(loot).find("loot object 777") != std::string::npos);

    // an open_proof's proof is a creature with flag 2048, else a game object.
    DungeonPlan proof = Plan();
    proof.steps.push_back(Step(0, 0, PlanStepKind::Move));
    proof.steps.push_back(Step(0, 1, PlanStepKind::Open, 200));
    proof.steps[1].openProof = true;
    proof.steps[1].entries = {101};
    CHECK(Refuse(proof).find("proof creature 101") == std::string::npos);
    proof.steps[1].entries = {200};
    CHECK(Refuse(proof).find("proof object 200") == std::string::npos);
    proof.steps[1].entries = {777};
    CHECK(Refuse(proof).find("proof object 777") != std::string::npos);
    proof.steps[1].entries = {101};
    proof.steps[1].flags = 2048;
    CHECK(Refuse(proof).empty());
}

static void TestUnitRows()
{
    DungeonPlan plan = Plan();
    plan.steps.push_back(Step(0, 0, PlanStepKind::Move));
    plan.steps.push_back(Step(0, 1, PlanStepKind::Pull, 0, {101}));

    PlanUnitRow near;
    near.leg = 0;
    near.seq = 1;
    near.entry = 101;
    near.x = 10.5f;
    near.y = 20.0f;
    near.z = 30.0f;
    CHECK(Refuse(plan, {near}).empty());

    PlanUnitRow far = near;
    far.x = 40.0f;
    CHECK(Refuse(plan, {far}).find("stands at no spawn") != std::string::npos);

    PlanUnitRow summoned = near;
    summoned.entry = 102; // no spawn on the map at all
    CHECK(Refuse(plan, {summoned}).empty());

    PlanUnitRow unknown = near;
    unknown.entry = 777;
    CHECK(Refuse(plan, {unknown}).find("unit entry 777") != std::string::npos);

    PlanUnitRow noStep = near;
    noStep.seq = 9;
    CHECK(Refuse(plan, {noStep}).find("has no step") != std::string::npos);
}

static void TestRemovePlan()
{
    DungeonPlanTable table;
    CHECK(table.AddPlan("keep", 1));
    CHECK(table.AddPlan("refuse", 1));
    PlanStep keep = Step(0, 0, PlanStepKind::Move);
    PlanStep gone = Step(0, 0, PlanStepKind::Move);
    CHECK(table.AddStep("keep", keep) == PlanStepRefusal::None);
    CHECK(table.AddStep("refuse", gone) == PlanStepRefusal::None);
    CHECK(table.StepCount() == 2);
    CHECK(table.UnsealedPlans().size() == 2);
    CHECK(table.RemovePlan("refuse"));
    CHECK(table.StepCount() == 1);
    CHECK(table.UnsealedPlans().size() == 1);
    CHECK(!table.RemovePlan("refuse"));
    table.Seal();
    CHECK(!table.RemovePlan("keep"));
    CHECK(table.Find("keep") != nullptr);
    CHECK(table.Find("refuse") == nullptr);
    CHECK(table.UnsealedPlans().empty());
}

int main()
{
    TestCleanPlan();
    TestShape();
    TestWorldIds();
    TestUnitRows();
    TestRemovePlan();
    std::cout << "plan data check: PASS\n";
    return 0;
}
