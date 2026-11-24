// Standalone test of the module's bot-provider mapping (forever/src/host/TbLuaBotsPure.h):
//   g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_lua_bots_check.cpp -o /tmp/test_lua_bots_check && /tmp/test_lua_bots_check
// The mapping is SPEC-forever-lua-bot-api.md sections 3 and 5 as the engine's BotProvider.h names it; the edge rules
// themselves (BOT_ADDED/REMOVED/DIED/WIPE) are the engine's hub and are pinned by its own test_bots.cpp.
#include "forever/src/host/TbLuaBotsPure.h"

#include <cstdio>
#include <string>
#include <vector>

namespace lb = TortoiseBots::luabots;

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static lb::GuidHalves G(uint64_t hi, uint64_t lo) { return lb::GuidHalves{hi, lo}; }

static lb::BotFacts Bot(uint64_t lo, char const* name)
{
    lb::BotFacts b;
    b.player = lb::HandleRow{G(1, lo), 1, 7};
    b.name = name;
    b.level = 30;
    b.cls = 1;
    b.role = "tank";
    b.roleForced = true;
    b.spec = "Protection";
    b.hasEngine = true;
    b.engineState = "combat";
    b.alive = true;
    b.inCombat = true;
    b.master = lb::HandleRow{G(2, 100), 1, 7};
    b.commander = lb::HandleRow{G(2, 200), 1, 7};
    b.group = lb::HandleRow{G(3, 300), 0, 0};
    b.owner = 12;
    return b;
}

static void TestReadOrder()
{
    lb::OrderView const none = lb::ReadOrder(0, "none");
    CHECK(none.state == lb::OrderWord::None && none.result.empty() && none.code.empty() && none.message.empty());

    lb::OrderView const queued = lb::ReadOrder(7, "queued");
    CHECK(queued.state == lb::OrderWord::Pending && queued.result.empty() && queued.code.empty());

    lb::OrderView const walking = lb::ReadOrder(8, "pending:walking");
    CHECK(walking.state == lb::OrderWord::Pending && walking.result.empty());

    lb::OrderView const unknown = lb::ReadOrder(9, "something-new");
    CHECK(unknown.state == lb::OrderWord::Pending && unknown.result.empty());   // never guessed as success or failure

    lb::OrderView const ok = lb::ReadOrder(10, "ok");
    CHECK(ok.state == lb::OrderWord::Done && ok.result == "ok" && ok.code.empty() && ok.message.empty());

    lb::OrderView const failed = lb::ReadOrder(11, "fail:expired");
    CHECK(failed.state == lb::OrderWord::Failed && failed.code == "expired");
    CHECK(failed.result == "fail:expired" && failed.message == "fail:expired");

    lb::OrderView const bare = lb::ReadOrder(12, "fail:");
    CHECK(bare.state == lb::OrderWord::Failed && bare.code == "failed");
}

static void TestWords()
{
    CHECK(lb::RunWhy("stopped", "outside-order", "pull") == "outside-order");
    CHECK(lb::RunWhy("paused", "ignored", "outside-order") == "outside-order");
    CHECK(lb::RunWhy("running", "ignored", "started").empty());
    CHECK(lb::RunWhy("done", "ignored", "done").empty());
}

static void TestBotMapping()
{
    lb::BotFacts state = Bot(11, "Stank");
    state.orderSeq = 42;
    state.orderVerb = "attack";
    state.orderResult = "fail:expired";
    state.hasRun = true;
    state.run.leader = lb::HandleRow{G(1, 11), 1, 7};
    state.run.plan = "ragefire_chasm";
    state.run.state = "paused";
    state.run.step = 4;
    state.run.steps = 78;
    state.run.stopReason = "unused";
    state.run.note = "outside-order";

    lb::SnapshotRows const rows = lb::BuildSnapshot({state}, {});
    CHECK(rows.bots.size() == 1);
    lb::BotRow const& bot = rows.bots[0];
    CHECK(bot.player.guid == G(1, 11) && bot.player.mapId == 1 && bot.player.instanceId == 7);
    CHECK(bot.name == "Stank" && bot.level == 30 && bot.cls == 1);
    CHECK(bot.role == "tank" && bot.roleForced);
    CHECK(bot.spec == "Protection" && bot.hasEngine && bot.engineState == "combat");
    CHECK(bot.alive && bot.inCombat);
    CHECK(bot.master.guid == G(2, 100) && bot.commander.guid == G(2, 200) && bot.group.guid == G(3, 300));
    CHECK(bot.owner == 12);
    CHECK(bot.lastOrder.seq == 42 && bot.lastOrder.verb == "attack");
    CHECK(bot.lastOrder.state == lb::OrderWord::Failed && bot.lastOrder.code == "expired" &&
          bot.lastOrder.message == "fail:expired" && bot.lastOrder.result == "fail:expired");
    CHECK(bot.hasRun);
    CHECK(bot.run.leader.guid == G(1, 11) && bot.run.plan == "ragefire_chasm" && bot.run.state == "paused");
    CHECK(bot.run.step == 4 && bot.run.steps == 78 && bot.run.why == "outside-order");

    // No order: seq 0, and the module's "none" defaults never reach the engine.
    lb::BotFacts fresh = Bot(12, "Spri");
    fresh.orderSeq = 0;
    fresh.orderVerb = "none";
    fresh.orderResult = "none";
    lb::SnapshotRows const noOrderRows = lb::BuildSnapshot({fresh}, {});
    lb::BotRow const& noOrder = noOrderRows.bots.at(0);
    CHECK(noOrder.lastOrder.state == lb::OrderWord::None);
    CHECK(noOrder.lastOrder.seq == 0 && noOrder.lastOrder.verb.empty() && noOrder.lastOrder.result.empty());
    CHECK(!noOrder.hasRun && noOrder.run.leader.empty());

    // A bot with no engine: the module's word (h3::EngineStateText) travels unchanged.
    fresh.hasEngine = false;
    fresh.engineState = "non-combat";
    fresh.inCombat = false;
    lb::SnapshotRows const noEngineRows = lb::BuildSnapshot({fresh}, {});
    lb::BotRow const& noEngine = noEngineRows.bots.at(0);
    CHECK(!noEngine.hasEngine && noEngine.engineState == "non-combat" && noEngine.role == "tank");

    // A bot that is already dead at its first sight: alive=false and the dead word. The provider invents no event.
    fresh.alive = false;
    fresh.engineState = "dead";
    lb::SnapshotRows const deadRows = lb::BuildSnapshot({fresh}, {});
    lb::BotRow const& dead = deadRows.bots.at(0);
    CHECK(!dead.alive && dead.engineState == "dead");
    CHECK(lb::RunKind("death") == lb::RunKindSkip);   // the snapshot carries the state; the hub owns the edge, no event here
}

static void TestGroupsAndWipeShape()
{
    lb::GroupState group;
    group.guid = G(3, 300);
    group.members.push_back(lb::MemberState{G(1, 11), true, true, true});
    group.members.push_back(lb::MemberState{G(2, 400), false, true, true});   // the human still alive: no wipe

    lb::GroupState wiped;
    wiped.guid = G(3, 301);
    wiped.members.push_back(lb::MemberState{G(1, 12), true, false, true});
    wiped.members.push_back(lb::MemberState{G(2, 401), false, false, true});  // every in-world member dead
    wiped.members.push_back(lb::MemberState{G(2, 402), false, false, false}); // out of the world: not counted

    lb::GroupState noBot;   // a group with no bot is not needed by any B1 global
    noBot.guid = G(3, 302);
    noBot.members.push_back(lb::MemberState{G(2, 500), false, true, true});

    lb::SnapshotRows const rows = lb::BuildSnapshot({}, {group, wiped, noBot});
    CHECK(rows.groups.size() == 2);
    lb::GroupRow const& live = rows.groups[0];
    CHECK(live.group.guid == G(3, 300) && live.members.size() == 2);
    CHECK(live.members[0].isBot && live.members[0].alive && live.members[0].inWorld);
    CHECK(!live.members[1].isBot && live.members[1].alive && live.members[1].inWorld);

    lb::GroupRow const& dead = rows.groups[1];
    CHECK(dead.group.guid == G(3, 301) && dead.members.size() == 3);
    bool anyInWorldAlive = false, anyInWorld = false, anyBot = false;
    for (lb::MemberRow const& member : dead.members)
    {
        if (member.isBot)
            anyBot = true;
        if (!member.inWorld)
            continue;
        anyInWorld = true;
        if (member.alive)
            anyInWorldAlive = true;
    }
    CHECK(anyBot && anyInWorld);
    CHECK(!anyInWorldAlive);   // the flags the engine's WIPE edge reads: all in-world members dead
    CHECK(!dead.members[2].inWorld && !dead.members[2].alive);
}

static void TestRunKinds()
{
    CHECK(lb::RunKind("step") == lb::RunKindStep);
    CHECK(lb::RunKind("done") == lb::RunKindDone);
    CHECK(lb::RunKind("stop") == lb::RunKindStop);
    CHECK(lb::RunKind("start") == lb::RunKindSkip);
    CHECK(lb::RunKind("pause") == lb::RunKindSkip);
    CHECK(lb::RunKind("") == lb::RunKindSkip);
}

static void TestRunCursor()
{
    lb::GuidHalves const leader = G(1, 11);
    lb::RunCursor cursor;
    CHECK(cursor.Seen(leader) == 0);
    CHECK(cursor.Admit(leader, 1000, 1, 5));   // start
    CHECK(cursor.Admit(leader, 1000, 2, 5));   // step
    CHECK(cursor.Admit(leader, 1000, 3, 5));   // pull: skipped by kind but the cursor still advances
    CHECK(cursor.Admit(leader, 1000, 4, 5));
    CHECK(!cursor.Admit(leader, 1000, 2, 5));  // a replay of an old entry is refused
    CHECK(!cursor.Admit(leader, 1000, 1, 5));
    CHECK(cursor.Admit(leader, 1000, 5, 5));   // done
    CHECK(cursor.Seen(leader) == 5);
    CHECK(!cursor.Admit(leader, 1000, 5, 5));
    for (int i = 0; i < 3; ++i)                 // the whole ring is walked every tick: old entries stay refused
        CHECK(!cursor.Admit(leader, 1000, 5, 5));

    // A new run for the same leader: a new start clock admits its events from the start.
    CHECK(cursor.Admit(leader, 2000, 1, 1));
    CHECK(cursor.Seen(leader) == 1);
    CHECK(cursor.Admit(leader, 2000, 2, 2));

    // A ring that went backwards is a re-created run, even on the same clock.
    CHECK(cursor.Admit(leader, 2000, 1, 1));
    CHECK(cursor.Seen(leader) == 1);

    // A second leader keeps its own cursor.
    lb::GuidHalves const other = G(1, 12);
    CHECK(cursor.Admit(other, 1000, 1, 1));
    CHECK(cursor.Seen(other) == 1 && cursor.Seen(leader) == 1);

    // Prune keeps the live runs and drops the rest.
    cursor.Prune({{leader, 2000}});
    CHECK(cursor.Seen(leader) == 1);
    CHECK(cursor.Seen(other) == 0);

    cursor.Clear();
    CHECK(cursor.Seen(leader) == 0);
}

int main()
{
    TestReadOrder();
    TestWords();
    TestBotMapping();
    TestGroupsAndWipeShape();
    TestRunKinds();
    TestRunCursor();
    std::printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail == 0 ? 0 : 1;
}
