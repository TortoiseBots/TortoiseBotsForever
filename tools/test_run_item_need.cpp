// Standalone tests for the run's item-leg skip policy (runtime/RunItemNeedPolicy.h, RunItemNeedFacts.h): which items a start needs,
// the bot-only refusal, the warning with a real player, the give orders, the per-tick give ledger and the leg facts the door gates read.
//
// Build and run:
//   g++ -std=c++17 -Wall -Wextra -I. tools/test_run_item_need.cpp -o /tmp/test_run_item_need

#include "runtime/RunItemNeedFacts.h"
#include "runtime/RunItemNeedPolicy.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace TortoiseBots;
using namespace TortoiseBots::RunItemNeed;
using TortoiseBots::DungeonRun::Facts;
using TortoiseBots::DungeonRun::Run;

static int checks = 0;
#define CHECK(cond) do { \
    ++checks; \
    if (!(cond)) { \
        std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        std::exit(1); \
    } \
} while (0)

// A plan with two legs: leg 1 has a door need (a key, Lockpicking 100) and its area, leg 2 has a blocking need (an altar item) and
// an open step whose item no need row covers (a derived blocking need).
static ai::DungeonPlan MakePlan()
{
    ai::DungeonPlan plan;
    plan.name = "item_plan";
    plan.map = 389;
    plan.legs = { ai::PlanLeg{1, "gate"}, ai::PlanLeg{2, "altar"} };
    ai::PlanLegNeed door;
    door.leg = 1;
    door.item = 5397;
    door.mode = ai::LegNeedMode::Door;
    door.pick = 100;
    door.object = 75296;
    door.name = "Gate Key";
    door.how = "the guard by the gate";
    plan.needs.push_back(door);
    ai::PlanLegNeed altar;
    altar.leg = 2;
    altar.item = 5533;
    altar.mode = ai::LegNeedMode::Blocking;
    altar.name = "Altar Stone";
    plan.needs.push_back(altar);
    auto step = [&plan](ai::PlanStepKind kind, std::uint8_t leg, std::uint32_t item)
    {
        ai::PlanStep s;
        s.leg = leg;
        s.seq = std::uint16_t(plan.steps.size());
        s.kind = kind;
        s.item = item;
        plan.steps.push_back(s);
    };
    step(ai::PlanStepKind::Move, 1, 0);
    step(ai::PlanStepKind::Open, 1, 5397);
    step(ai::PlanStepKind::Move, 2, 0);
    step(ai::PlanStepKind::UseItem, 2, 5533);
    step(ai::PlanStepKind::Open, 2, 7001);   // derived: no need row covers 7001 and no earlier step makes it
    return plan;
}

static Member Bot(std::string name, std::vector<std::uint32_t> carries)
{
    Member m;
    m.name = std::move(name);
    m.bot = true;
    m.carries = std::move(carries);
    return m;
}

static Member Player(std::string name, std::vector<std::uint32_t> carries, std::uint32_t lockpick = 0)
{
    Member m;
    m.name = std::move(name);
    m.bot = false;
    m.carries = std::move(carries);
    m.lockpick = lockpick;
    return m;
}

static void TestNeedsFrom()
{
    ai::DungeonPlan const plan = MakePlan();
    std::vector<NeedItem> const needs = NeedsFrom(plan, 0);
    // The two rows plus the derived blocking need of the open step (7001); the use_item step is made by nothing earlier, but its
    // item 5533 is covered by the row of its leg.
    CHECK(needs.size() == 3);
    CHECK(needs[0].item == 5397 && needs[0].mode == ai::LegNeedMode::Door && needs[0].firstStep == 0);
    CHECK(needs[1].item == 5533 && needs[1].mode == ai::LegNeedMode::Blocking && needs[1].firstStep == 2);
    CHECK(needs[2].item == 7001 && needs[2].mode == ai::LegNeedMode::Blocking && needs[2].firstStep == 4);
    CHECK(needs[0].where == "leg gate");
    CHECK(needs[2].where == "step 5");
    // From the second leg the first leg's row is not needed.
    std::vector<NeedItem> const later = NeedsFrom(plan, 2);
    for (NeedItem const& n : later)
        CHECK(n.item != 5397);
    std::vector<std::uint32_t> const items = PlanNeedItems(plan, 0);
    CHECK(items == (std::vector<std::uint32_t>{5397, 5533, 7001}));
}

static void TestBotOnlyRefusal()
{
    ai::DungeonPlan const plan = MakePlan();
    // GiveItems off, a blocking need nobody carries: refused, naming the item and where it is needed.
    std::vector<Member> const party = { Bot("tank", {}), Bot("healer", {}) };
    StartVerdict const v = CheckStart(plan, 0, party, false);
    CHECK(v.refuse);
    CHECK(v.text.find("Gate Key") != std::string::npos);   // the first need (leg gate), named with its item
    CHECK(v.text.find("5397") != std::string::npos);
    CHECK(v.text.find("leg gate") != std::string::npos);
    // Carrying the key but not the altar stone: the blocking need is what refuses then.
    StartVerdict const noAltar = CheckStart(plan, 0, { Bot("tank", {5397}) }, false);
    CHECK(noAltar.refuse);
    CHECK(noAltar.text.find("Altar Stone") != std::string::npos);
    CHECK(noAltar.text.find("5533") != std::string::npos);
    CHECK(noAltar.text.find("leg altar") != std::string::npos);
    // A missing DOOR key is refused too: no bot picks a lock (the key has to be carried); the message names it.
    StartVerdict const noKey = CheckStart(plan, 0, { Bot("tank", {5533, 7001}) }, false);
    CHECK(noKey.refuse);
    CHECK(noKey.text.find("Gate Key") != std::string::npos);
    CHECK(noKey.text.find("5397") != std::string::npos);
    CHECK(noKey.text.find("pick the lock") != std::string::npos);
    // Every need carried: not refused.
    StartVerdict const carried = CheckStart(plan, 0, { Bot("tank", {5533, 7001, 5397}) }, false);
    CHECK(!carried.refuse);
    CHECK(carried.warn.empty());
    StartVerdict const firstLegOnly = CheckStart(plan, 0, { Bot("tank", {5397, 5533, 7001}) }, false);
    CHECK(!firstLegOnly.refuse);
}

static void TestBotOnlyGive()
{
    ai::DungeonPlan const plan = MakePlan();
    std::vector<Member> const party = { Bot("tank", {}), Bot("healer", {5533}) };
    StartVerdict const v = CheckStart(plan, 0, party, true);
    CHECK(!v.refuse);
    // Both bots get what they lack: tank none of the three, healer 5397 and 7001 (it already holds 5533).
    CHECK(v.give.size() == 5);
    int tank = 0, healer = 0;
    for (GiveOrder const& order : v.give)
        (order.bot == "tank" ? tank : healer)++;
    CHECK(tank == 3 && healer == 2);
    StartPlan const planStart = PlanStart(plan, 0, party, true, false);
    CHECK(planStart.giveRun);
    CHECK(!planStart.refuse);
}

static void TestPlayerWarn()
{
    ai::DungeonPlan const plan = MakePlan();
    // A real player without the key or Lockpicking: warned, never refused; the door hold carries the warning.
    StartVerdict const v = CheckStart(plan, 0, { Bot("tank", {}), Player("lead", {}) }, false);
    CHECK(!v.refuse);
    CHECK(v.warn.find("Gate Key") != std::string::npos);
    CHECK(v.warn.find("locked") != std::string::npos);
    CHECK(v.warn.find("Altar Stone") != std::string::npos);
    // The player's own key: no door warning; the altar stone is still uncarried.
    StartVerdict const keyed = CheckStart(plan, 0, { Bot("tank", {}), Player("lead", {5397}) }, false);
    CHECK(!keyed.refuse);
    CHECK(keyed.warn.find("Gate Key") == std::string::npos);
    CHECK(keyed.warn.find("Altar Stone") != std::string::npos);
    // A rogue's Lockpicking >= the row's pick opens it instead, never a bot's.
    StartVerdict const rogue = CheckStart(plan, 0, { Bot("tank", {5533}), Player("lead", {}, 100) }, false);
    CHECK(rogue.warn.find("Gate Key") == std::string::npos);
    // Rule 5 (DungeonRunBotKeysForPlayers = 1): the bot-only branch runs for a party with a player, so giveOn hands items out
    // and nothing warns.
    StartVerdict const rule5 = CheckStart(plan, 0, { Bot("tank", {}), Player("lead", {}) }, true, true);
    CHECK(!rule5.refuse);
    CHECK(rule5.warn.empty());
    CHECK(!rule5.give.empty());
    for (GiveOrder const& order : rule5.give)
        CHECK(order.bot == "tank");
}

static void TestGiveTick()
{
    GiveTickIn in;
    in.giveRun = true;
    in.running = true;
    in.givenBots = {1, 2};
    in.groupBots = {1, 2, 3};
    GiveTickPlan plan = DecideGiveTick(in);
    CHECK(!plan.takeAll && plan.takeBots.empty() && !plan.giveAgain);
    // A given bot left the party: taken back from that bot only.
    in.groupBots = {1, 3};
    plan = DecideGiveTick(in);
    CHECK(plan.takeBots == std::vector<std::uint64_t>{2});
    CHECK(!plan.takeAll);
    // A real player joins (key off): everything is taken back and the run pauses.
    in.groupBots = {1, 2, 3};
    in.realPlayer = true;
    plan = DecideGiveTick(in);
    CHECK(plan.takeAll);
    CHECK(plan.pauseForPlayer);
    // With the key on the player's party keeps the bot keys: nothing is taken back.
    in.botKeys = true;
    plan = DecideGiveTick(in);
    CHECK(!plan.takeAll && plan.takeBots.empty());
    // The run ends: everything goes back.
    in.done = true;
    plan = DecideGiveTick(in);
    CHECK(plan.takeAll);
    // Nothing held any more and the party is bots only again: given again.
    GiveTickIn again;
    again.giveRun = true;
    again.running = true;
    again.groupBots = {1, 2};
    plan = DecideGiveTick(again);
    CHECK(plan.giveAgain);
}

static void TestLegFacts()
{
    ai::DungeonPlan const plan = MakePlan();
    Run run = DungeonRun::Start(&plan, 1);   // the open step of leg 1
    std::vector<Member> const party = { Bot("tank", {5397}), Player("lead", {}, 120) };
    Facts f;
    FillLegNeedFacts(run, party, f);
    CHECK(f.legNeedRead);
    CHECK(f.doorNeedLockpick == 120);
    // Door: a REAL player's key opens it first; here the bot carries it, so the holder is the bot and the carrier is the bot.
    CHECK(f.legNeedHolders.size() == 1);
    CHECK(f.legNeedHolders[0].first == 5397);
    CHECK(f.legNeedHolders[0].second == "tank");
    CHECK(f.doorNeedCarrier == "tank");
    std::vector<std::uint32_t> const items = LegNeedItems(run);
    CHECK(items == (std::vector<std::uint32_t>{5397}));
}

int main()
{
    TestNeedsFrom();
    TestBotOnlyRefusal();
    TestBotOnlyGive();
    TestPlayerWarn();
    TestGiveTick();
    TestLegFacts();
    std::printf("test_run_item_need: %d checks OK\n", checks);
    return 0;
}
