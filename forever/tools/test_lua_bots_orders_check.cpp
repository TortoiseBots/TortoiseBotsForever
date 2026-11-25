// Standalone test of the module's B2 order surface (forever/src/host/TbLuaBotsOrdersPure.h and the pure run/facts header it defers to):
//   g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_lua_bots_orders_check.cpp -o /tmp/test_lua_bots_orders_check && /tmp/test_lua_bots_orders_check
// The table is SPEC-forever-lua-bot-api.md section 3's B2 row: every Lua order maps to the module entry point that runs it, every
// synchronous verb has no sequence, and the argument shapes the entry points take as plain data are refused before the world is read.
// The DECISIONS the provider leaves to these headers run here: the start step's resolution (a start on an event's hold moves back to the
// ritual), pause/resume (route -> operation -> the policy's own state change), and the interrupt ticket's one terminal word (landed,
// superseded, cancelled). Which route sets up which world state is pinned in test_lua_bots_wiring.py.
#include "forever/src/host/TbLuaBotsOrdersPure.h"
#include "forever/src/host/TbOrderOutcomePure.h"
#include "forever/src/host/run/TbRunFactsPure.h"

#include <cstdio>
#include <string>
#include <vector>

namespace lb = TortoiseBots::luabots;
namespace fs = TortoiseBots::run::facts;
namespace DR = TortoiseBots::DungeonRun;

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static char const kGuid[] = "0000000000000001000000000000002a";   // hi 1, lo 42: a bot, member or unit
static char const kOther[] = "0000000000000001000000000000002b";

static void TestVerbTable()
{
    // The spec's whole B2 surface (section 3's table plus the two party-level globals), verb by verb.
    struct Expected
    {
        char const* verb;
        lb::OrderRoute route;
        bool synchronous;
    };
    Expected const expected[] = {
        {"follow", lb::OrderRoute::Queue, false},      {"stay", lb::OrderRoute::Queue, false},
        {"come", lb::OrderRoute::Queue, false},        {"attack", lb::OrderRoute::Queue, false},
        {"pull", lb::OrderRoute::Queue, false},        {"endpull", lb::OrderRoute::Queue, false},
        {"hold", lb::OrderRoute::Queue, false},        {"free", lb::OrderRoute::Queue, false},
        {"assist", lb::OrderRoute::Queue, false},      {"release", lb::OrderRoute::Queue, false},
        {"stop", lb::OrderRoute::Queue, false},        {"flee", lb::OrderRoute::Queue, false},
        {"guard", lb::OrderRoute::Queue, false},       {"stance", lb::OrderRoute::Queue, false},
        {"engage", lb::OrderRoute::Queue, false},      {"rebuff", lb::OrderRoute::Queue, false},
        {"aoe", lb::OrderRoute::Queue, false},         {"autocc", lb::OrderRoute::Queue, false},
        {"sap", lb::OrderRoute::Queue, false},         {"loot", lb::OrderRoute::Queue, false},
        {"corpserun", lb::OrderRoute::Queue, false},   {"interrupt", lb::OrderRoute::Interrupt, false},
        {"cc", lb::OrderRoute::CrowdControl, true},    {"cc-clear", lb::OrderRoute::CrowdControlClear, true},
        {"place", lb::OrderRoute::Place, true},        {"startrun", lb::OrderRoute::RunStart, true},
        {"stoprun", lb::OrderRoute::RunStop, true},    {"pauserun", lb::OrderRoute::RunPause, true},
        {"resumerun", lb::OrderRoute::RunResume, true},
    };
    CHECK(lb::VerbTable().size() == sizeof(expected) / sizeof(expected[0]));
    for (Expected const& row : expected)
    {
        lb::OrderRoute const route = lb::RouteOf(row.verb);
        CHECK(route == row.route);
        CHECK(lb::IsSynchronous(route) == row.synchronous);
    }
    // The table has no duplicate verb.
    for (size_t i = 0; i < lb::VerbTable().size(); ++i)
        for (size_t j = i + 1; j < lb::VerbTable().size(); ++j)
            CHECK(std::string(lb::VerbTable()[i].verb) != lb::VerbTable()[j].verb);

    // The verbs a script may NOT give: the run executor's own, the trade verbs, co/nc and the `.tb order end` alias.
    for (char const* verb : { "co", "nc", "move-direct", "pullback", "focus", "rest", "sell", "buy", "repair", "train", "mail", "ah",
                              "gather", "craft", "taxi-learn", "fly", "ride", "tame", "end", "role", "rekit", "spec", "" })
    {
        CHECK(lb::RouteOf(verb) == lb::OrderRoute::Unknown);
        lb::OrderPlan const refused = lb::PlanOrder(verb, std::string(), {});
        CHECK(refused.refusalCode == "unknown-verb");
    }
}

static void TestGuidText()
{
    CHECK(lb::IsGuidText(kGuid));
    CHECK(lb::IsGuidText(std::string("0x") + kGuid));
    CHECK(lb::IsGuidText("0000000000000001000000000000002A"));   // the module's parser takes upper-case hex too
    CHECK(!lb::IsGuidText(""));
    CHECK(!lb::IsGuidText("00000000000000000000000000000000"));   // the empty guid is no guid
    CHECK(!lb::IsGuidText("0000000000000001000000000000002"));    // 31 digits
    CHECK(!lb::IsGuidText("0000000000000001000000000000002aa"));  // 33 digits
    CHECK(!lb::IsGuidText("0000000000000001000000000000002g"));
    CHECK(!lb::IsGuidText("Mjolnir"));
}

static void TestPoint()
{
    float x = 0, y = 0, z = 0;
    CHECK(lb::ParsePoint("1.500,2.250,3.000", x, y, z) && x > 1.49f && x < 1.51f && y > 2.24f && y < 2.26f && z > 2.99f && z < 3.01f);
    CHECK(lb::ParsePoint("-12.500,0.000,45.125", x, y, z) && x < -12.4f && x > -12.6f && z > 45.1f && z < 45.2f);
    CHECK(!lb::ParsePoint("1,2", x, y, z));
    CHECK(!lb::ParsePoint("1,2,3,4", x, y, z));
    CHECK(!lb::ParsePoint("1,,3", x, y, z));
    CHECK(!lb::ParsePoint("a,2,3", x, y, z));
    CHECK(!lb::ParsePoint(" 1,2,3", x, y, z));
    CHECK(!lb::ParsePoint("1,2,", x, y, z));
    CHECK(!lb::ParsePoint("", x, y, z));
    // A come with a point the parser refuses is a bad argument, never a point at 0,0,0.
    lb::OrderPlan const refused = lb::PlanOrder("come", "0,0", {});
    CHECK(refused.refusalCode == "bad-argument");
    lb::OrderPlan const accepted = lb::PlanOrder("come", "1.000,2.000,3.000", {});
    CHECK(accepted.refusalCode.empty() && accepted.hasPoint && accepted.arg.empty());
}

static void TestStep()
{
    uint32_t step = 0;
    bool present = false;
    CHECK(lb::ParseStep({}, step, present) && !present && step == 0);
    CHECK(lb::ParseStep({"3"}, step, present) && present && step == 3);
    CHECK(lb::ParseStep({"0"}, step, present) && present && step == 0);
    CHECK(!lb::ParseStep({"-1"}, step, present));
    CHECK(!lb::ParseStep({"x"}, step, present));
    CHECK(!lb::ParseStep({"3.0"}, step, present));
    CHECK(!lb::ParseStep({"1", "2"}, step, present));
    CHECK(lb::PlanOrder("startrun", "deadmines", {"4"}).fromStep == 4);
    CHECK(!lb::PlanOrder("startrun", "deadmines", {"4"}).hasPoint);   // the two fields never share a verb
    CHECK(lb::PlanOrder("startrun", "deadmines", {"z"}).refusalCode == "bad-argument");
    CHECK(lb::PlanOrder("startrun", "", {}).refusalCode == "bad-argument");   // no plan name
}

static void TestShapes()
{
    // follow: a member guid or nothing (the master); assist: a member guid; attack/pull: a target guid.
    CHECK(lb::PlanOrder("follow", "", {}).refusalCode.empty());
    CHECK(lb::PlanOrder("follow", kGuid, {}).refusalCode.empty());
    CHECK(lb::PlanOrder("follow", "Mtank", {}).refusalCode == "bad-argument");
    CHECK(lb::PlanOrder("assist", "", {}).refusalCode == "bad-argument");
    CHECK(lb::PlanOrder("assist", kGuid, {}).refusalCode.empty());
    CHECK(lb::PlanOrder("attack", kGuid, {}).refusalCode.empty());
    CHECK(lb::PlanOrder("attack", "my", {}).refusalCode == "bad-argument");
    CHECK(lb::PlanOrder("pull", kGuid, {"5", "ranged"}).refusalCode.empty());
    CHECK(lb::PlanOrder("pull", kGuid, {"5", "ranged"}).arg == "5 ranged");   // the canonical option text the entry point parses
    CHECK(lb::PlanOrder("pull", kGuid, {"body"}).arg == "body");
    CHECK(lb::PlanOrder("pull", kGuid, {"61"}).refusalCode == "bad-argument");
    CHECK(lb::PlanOrder("pull", kGuid, {"ranged", "body"}).refusalCode == "bad-argument");
    CHECK(lb::PlanOrder("pull", kGuid, {}).arg.empty());
    // stance: the canonical word; engage: 0..60 or nothing; toggles: on/off only (a `status` read is not an order).
    CHECK(lb::PlanOrder("stance", "Turn", {}).arg == "turnback");
    CHECK(lb::PlanOrder("stance", "Behind", {}).arg == "behind");
    CHECK(lb::PlanOrder("stance", "sideways", {}).refusalCode == "bad-argument");
    CHECK(lb::PlanOrder("engage", "", {}).refusalCode.empty());
    CHECK(lb::PlanOrder("engage", "60", {}).refusalCode.empty());
    CHECK(lb::PlanOrder("engage", "61", {}).refusalCode == "bad-argument");
    CHECK(lb::PlanOrder("aoe", "on", {}).refusalCode.empty());
    CHECK(lb::PlanOrder("aoe", "status", {}).refusalCode == "bad-argument");
    CHECK(lb::PlanOrder("loot", "maybe", {}).refusalCode == "bad-argument");
    // interrupt: a target guid and at least one candidate bot guid.
    CHECK(lb::PlanOrder("interrupt", kGuid, {kOther}).refusalCode.empty());
    CHECK(lb::PlanOrder("interrupt", kGuid, {}).refusalCode == "bad-argument");
    CHECK(lb::PlanOrder("interrupt", "skull", {kOther}).refusalCode == "bad-argument");
    CHECK(lb::PlanOrder("interrupt", kGuid, {kOther, "Mtank"}).refusalCode == "bad-argument");
    // cc: a target guid, a mark, an optional family.
    CHECK(lb::PlanOrder("cc", kGuid, {"moon"}).refusalCode.empty());
    CHECK(lb::PlanOrder("cc", kGuid, {"moon", "polymorph"}).refusalCode.empty());
    CHECK(lb::PlanOrder("cc", kGuid, {}).refusalCode == "bad-argument");
    CHECK(lb::PlanOrder("cc", kGuid, {"moon", "polymorph", "extra"}).refusalCode == "bad-argument");
    CHECK(lb::PlanOrder("cc", "skull", {"moon"}).refusalCode == "bad-argument");
    // place: the chat words, joined by one space.
    CHECK(lb::PlanOrder("place", kGuid, {"place", "horns", "here"}).arg == "place horns here");
    CHECK(lb::PlanOrder("place", kGuid, {}).refusalCode == "bad-argument");
    // The no-argument verbs take what they are given; the world decides (a run that is not there is `not-running`).
    CHECK(lb::PlanOrder("stoprun", "wipe", {}).refusalCode.empty());
    CHECK(lb::PlanOrder("pauserun", "", {}).refusalCode.empty());
    CHECK(lb::PlanOrder("resumerun", "", {}).refusalCode.empty());
    CHECK(lb::PlanOrder("cc-clear", "", {}).refusalCode.empty());
}

static void TestOutcomeText()
{
    // queued / pending are still running; ok and fail:<code>[ msg] are the two ends.
    CHECK(lb::OutcomeText(false, "ok").empty());                    // an unknown seq is never invented
    CHECK(lb::OutcomeText(true, "queued").empty());
    CHECK(lb::OutcomeText(true, "pending:interrupt").empty());
    CHECK(lb::OutcomeText(true, "").empty());
    CHECK(lb::OutcomeText(true, "ok") == "ok");
    CHECK(lb::OutcomeText(true, "fail:no-engine") == "fail:no-engine");
    CHECK(lb::OutcomeText(true, "fail:too-far the target is 60 yd away") == "fail:too-far the target is 60 yd away");
    CHECK(lb::OutcomeText(true, "failed-somehow").empty());
}

// The ticket path outcomes() answers: the ring's word per seq, through OutcomeText.
static void TestTicketWalk()
{
    TortoiseBots::h3::OrderOutcomeRing ring;
    auto outcome = [&ring](uint32_t seq) {
        std::string word;
        bool const known = ring.Find(seq, word);
        return lb::OutcomeText(known, word);
    };

    // An unknown sequence is never invented: still running (the engine's own 30 s deadline is what ends such a ticket).
    CHECK(outcome(77).empty());

    // A short order: queued -> ok.
    ring.Push(4, "queued");
    CHECK(outcome(4).empty());
    ring.Push(4, "ok");
    CHECK(outcome(4) == "ok");

    // A short order: queued -> fail:<code> with the module's detail.
    ring.Push(5, "queued");
    CHECK(outcome(5).empty());
    ring.Push(5, "fail:not-in-group X is not another member of the bot's party");
    CHECK(outcome(5) == "fail:not-in-group X is not another member of the bot's party");

    // A long order (follow/stay/hold/guard): the executor writes `ok` at the tick that APPLIED it, so the ticket ends inside the
    // 30 s deadline although the bot keeps obeying the order. Its last word is what a later poll reads.
    ring.Push(6, "queued");
    CHECK(outcome(6).empty());
    ring.Push(6, "ok");
    CHECK(outcome(6) == "ok");
    CHECK(outcome(6) == "ok");

    // An interrupt: pending retries are still running, then the one end.
    ring.Push(7, "pending:interrupt");
    CHECK(outcome(7).empty());
    ring.Push(7, "fail:no-interrupt");
    CHECK(outcome(7) == "fail:no-interrupt");
}

// A plan with a scripted event: gossip 1 starts it, a move at 2 leads into the hold at 3.
static ai::DungeonPlan EventPlan()
{
    ai::DungeonPlan plan;
    plan.name = "b2_event_plan";
    plan.map = 389;
    plan.legs = { { 0, "tunnel" }, { 1, "event" } };
    auto add = [&plan](ai::PlanStepKind kind, std::uint8_t leg, std::uint32_t entry)
    {
        ai::PlanStep step;
        step.leg = leg;
        step.seq = std::uint16_t(plan.steps.size());
        step.kind = kind;
        step.entry = entry;
        plan.steps.push_back(std::move(step));
    };
    add(ai::PlanStepKind::Move, 0, 0);        // 0
    add(ai::PlanStepKind::Gossip, 0, 9000);   // 1: the event's ritual
    add(ai::PlanStepKind::Move, 0, 0);        // 2: the moves into the hold
    add(ai::PlanStepKind::Hold, 1, 0);        // 3
    add(ai::PlanStepKind::Move, 1, 0);        // 4
    return plan;
}

// `startrun(plan, fromStep)` resolves exactly as `.tb run start ... from step N` does (the provider calls the command's own
// `run::PreflightStart`): a start on the hold, or on the moves into it, goes back to the step that sends the ritual (otherwise the run
// starts on the hold and waits for a ritual nobody sends).
static void TestStartStep()
{
    ai::DungeonPlan const plan = EventPlan();
    auto const resolve = [&plan](std::uint32_t fromStep, std::size_t& step)
    {
        return fs::ResolvePlacedStart(plan, DR::StartFrom::Step, std::to_string(fromStep), step) == DR::FromResult::Ok;
    };
    std::size_t step = 99;
    CHECK(resolve(3, step));   // the hold itself
    CHECK(step == 1);
    CHECK(resolve(2, step));   // a move into the hold
    CHECK(step == 1);
    CHECK(resolve(1, step));   // the ritual
    CHECK(step == 1);
    CHECK(resolve(0, step));   // an ordinary step stays put
    CHECK(step == 0);
    CHECK(resolve(4, step));   // the move out of the event is not a hold's start
    CHECK(step == 4);
    CHECK(!resolve(5, step));  // past the plan: the provider refuses no-step
}

// `.tb run pause` pauses and `.tb run resume` resumes: the route picks the operation, and the operation runs the policy's own state change
// (DungeonRun::PausePlayer / Resume). Neither layer has a boolean a branch could swap.
static void TestRunStateOps()
{
    ai::DungeonPlan const plan = EventPlan();

    // The operation a route means, and that it calls only its own function.
    lb::RunStateOp op = lb::RunStateOp::Resume;
    CHECK(lb::RunStateOpFor(lb::OrderRoute::RunPause, op) && op == lb::RunStateOp::Pause);
    CHECK(lb::RunStateOpFor(lb::OrderRoute::RunResume, op) && op == lb::RunStateOp::Resume);
    CHECK(!lb::RunStateOpFor(lb::OrderRoute::RunStart, op));
    CHECK(!lb::RunStateOpFor(lb::OrderRoute::Unknown, op));

    int pauses = 0, resumes = 0;
    int rec = 0;
    auto countPause = [&](int&, std::uint32_t) { ++pauses; return 1; };
    auto countResume = [&](int&, std::uint32_t) { ++resumes; return 2; };
    CHECK(lb::ApplyRunState(lb::RunStateOp::Pause, rec, 0, countPause, countResume) == 1);
    CHECK(pauses == 1 && resumes == 0);
    CHECK(lb::ApplyRunState(lb::RunStateOp::Resume, rec, 0, countPause, countResume) == 2);
    CHECK(pauses == 1 && resumes == 1);

    // The real policy: a pause really pauses the run, a resume really starts it again.
    DR::Run run = DR::Start(&plan);
    CHECK(run.state == DR::State::Running);
    auto policyPause = [](DR::Run& r, std::uint32_t) { DR::PausePlayer(r, "paused by .tb run pause"); return true; };
    auto policyResume = [](DR::Run& r, std::uint32_t) { return DR::Resume(r); };
    CHECK(lb::RunStateOpFor(lb::OrderRoute::RunPause, op));
    CHECK(lb::ApplyRunState(op, run, 0, policyPause, policyResume));
    CHECK(run.state == DR::State::Paused);
    CHECK(run.pausedByPlayer);
    CHECK(lb::RunStateOpFor(lb::OrderRoute::RunResume, op));
    CHECK(lb::ApplyRunState(op, run, 0, policyPause, policyResume));
    CHECK(run.state == DR::State::Running);

    // A stop with no reason still names who stopped the run.
    CHECK(lb::ScriptStopReason("") == "by script");
    CHECK(lb::ScriptStopReason("wipe") == "wipe");
}

// Every interrupt sequence gets one terminal word, by its own sequence: the landed cast is published by the interrupt's seq even when the bot
// has taken a newer order since, and a dropped attempt ends `superseded` (a newer interrupt) or `cancelled` (any other order).
static void TestInterruptTickets()
{
    using TortoiseBots::h3::OrderOutcomeRing;
    auto outcome = [](OrderOutcomeRing const& ring, std::uint32_t seq) {
        std::string word;
        bool const known = ring.Find(seq, word);
        return lb::OutcomeText(known, word);
    };

    CHECK(lb::PublishesInterruptTerminal("ok"));
    CHECK(lb::PublishesInterruptTerminal("fail:no-target"));
    CHECK(lb::PublishesInterruptTerminal("fail:interrupt"));
    CHECK(!lb::PublishesInterruptTerminal("pending:interrupt"));
    CHECK(!lb::PublishesInterruptTerminal("queued"));
    CHECK(lb::DroppedInterruptResult(false) == "fail:cancelled");
    CHECK(lb::DroppedInterruptResult(true) == "fail:superseded");

    std::vector<lb::OutcomePush> pushes;
    lb::InterruptDropPushes("flee", 0, pushes);              // nothing pending: nothing to publish
    CHECK(pushes.empty());
    lb::InterruptDropPushes("flee", 11, pushes);
    CHECK(pushes.size() == 1 && pushes[0].seq == 11 && pushes[0].word == "fail:cancelled");
    pushes.clear();
    lb::InterruptDropPushes("interrupt", 12, pushes);
    CHECK(pushes.size() == 1 && pushes[0].seq == 12 && pushes[0].word == "fail:superseded");

    // The review's scenario: an interrupt (11) lands while a later order (12) has taken the bot's newest slot. The landed word goes to 11's
    // ticket; 12 stays running. The old gate (publish only while 11 was the newest) left 11 pending for the engine's `lost`.
    OrderOutcomeRing ring;
    ring.Push(11, "queued");
    ring.Push(11, "pending:interrupt");
    CHECK(outcome(ring, 11).empty());
    ring.Push(12, "queued");
    if (lb::PublishesInterruptTerminal("ok"))
        ring.Push(11, "ok");
    CHECK(outcome(ring, 11) == "ok");
    CHECK(outcome(ring, 12).empty());

    // A dropped attempt ends once, by its own sequence.
    ring.Push(21, "pending:interrupt");
    pushes.clear();
    lb::InterruptDropPushes("flee", 21, pushes);
    for (lb::OutcomePush const& push : pushes)
        ring.Push(push.seq, push.word);
    CHECK(outcome(ring, 21) == "fail:cancelled");
    pushes.clear();
    lb::InterruptDropPushes("flee", 0, pushes);              // the pending entry is gone: no second terminal word
    CHECK(pushes.empty());

    // A newer interrupt supersedes the older attempt without cancelling it.
    ring.Push(31, "pending:interrupt");
    pushes.clear();
    lb::InterruptDropPushes("interrupt", 31, pushes);
    for (lb::OutcomePush const& push : pushes)
        ring.Push(push.seq, push.word);
    CHECK(outcome(ring, 31) == "fail:superseded");
}

// The member a follow/assist names: the `.tb order` rule, asked with the facts the provider resolves (found, in the world, in the bot's
// party, the bot itself). Dropping any one check makes the rule accept a character a bot must not follow or assist.
static void TestMemberRule()
{
    CHECK(lb::MemberEligible(true, true, true, false));
    CHECK(!lb::MemberEligible(false, false, false, false));   // no such character
    CHECK(!lb::MemberEligible(true, false, true, false));     // offline or out of the world
    CHECK(!lb::MemberEligible(true, true, false, false));     // another player's character, another party
    CHECK(!lb::MemberEligible(true, true, true, true));       // the bot itself
    CHECK(!lb::MemberEligible(false, true, true, false));     // a guid that resolves to nobody is never in a group
}

int main()
{
    TestVerbTable();
    TestGuidText();
    TestPoint();
    TestStep();
    TestShapes();
    TestStartStep();
    TestRunStateOps();
    TestInterruptTickets();
    TestMemberRule();
    TestOutcomeText();
    TestTicketWalk();
    std::printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
