// Standalone test of the module's B2 order table (forever/src/host/TbLuaBotsOrdersPure.h):
//   g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_lua_bots_orders_check.cpp -o /tmp/test_lua_bots_orders_check && /tmp/test_lua_bots_orders_check
// The table is SPEC-forever-lua-bot-api.md section 3's B2 row: every Lua order maps to the module entry point that runs it, every
// synchronous verb has no sequence, and the argument shapes the entry points take as plain data are refused before the world is read.
// Which route calls which entry point, and that it does so once with the right arguments, is pinned in test_lua_bots_wiring.py.
#include "forever/src/host/TbLuaBotsOrdersPure.h"
#include "forever/src/host/TbOrderOutcomePure.h"

#include <cstdio>
#include <string>
#include <vector>

namespace lb = TortoiseBots::luabots;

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

int main()
{
    TestVerbTable();
    TestGuidText();
    TestPoint();
    TestStep();
    TestShapes();
    TestOutcomeText();
    TestTicketWalk();
    std::printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
