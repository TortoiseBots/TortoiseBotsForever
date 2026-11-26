#!/usr/bin/env python3
"""Wiring pins for the module's ForeverLua bot provider (host/TbLuaBots.{h,cpp}, TbLuaBotsPure.h) and its mapping test.

Run:
  python3 -m unittest forever/tools/test_lua_bots_wiring.py
  python3 forever/tools/test_lua_bots_wiring.py --mutate

The pure mapping is compiled and run from test_lua_bots_check.cpp; the pins below cover what a source test can: the
slice/engine guards, the CMake option, the one registration and the never-unregister rule, every field the engine's
BotProvider.h names, and that the snapshot comes from the host tables (no database, no core header in the pure half).
"""
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
TOOLS = ROOT / "forever" / "tools"
PURE = (ROOT / "forever/src/host/TbLuaBotsPure.h").read_text()
HEADER = (ROOT / "forever/src/host/TbLuaBots.h").read_text()
CPP = (ROOT / "forever/src/host/TbLuaBots.cpp").read_text()
SCRIPTS = (ROOT / "forever/src/TbScripts.cpp").read_text()
CMAKE = (ROOT / "CMakeLists.txt").read_text()
H3 = (ROOT / "forever/src/host/TbH3.h").read_text()
PARTY = (ROOT / "forever/src/host/TbPartyState.cpp").read_text()
BOTMGR = (ROOT / "forever/src/TbBotMgr.h").read_text()
BOTMGR_CPP = (ROOT / "forever/src/TbBotMgr.cpp").read_text()
ORDERS = (ROOT / "forever/src/host/TbOrders.cpp").read_text()
ORDERS_API = (ROOT / "forever/src/host/TbOrdersApi.h").read_text()
RUN_CPP = (ROOT / "forever/src/host/run/TbRun.cpp").read_text()
RUN_H = (ROOT / "forever/src/host/run/TbRun.h").read_text()
RUN_COMMANDS = (ROOT / "forever/src/host/run/TbRunCommands.cpp").read_text()
CC_H = (ROOT / "forever/src/host/TbCc.h").read_text()
PLACE_H = (ROOT / "forever/src/host/cmd/TbPlace.h").read_text()
PLACE_CPP = (ROOT / "forever/src/host/cmd/TbPlace.cpp").read_text()
TACTICS_H = (ROOT / "forever/src/host/TbTactics.h").read_text()
ORDERS_PURE = (ROOT / "forever/src/host/TbLuaBotsOrdersPure.h").read_text()
OUTCOME_PURE = (ROOT / "forever/src/host/TbOrderOutcomePure.h").read_text()
CHECK_CPP = TOOLS / "test_lua_bots_check.cpp"
RING_CPP = TOOLS / "test_order_ring_check.cpp"
RING_H = (ROOT / "forever/src/host/TbOrderRingPure.h").read_text()
ORDERS_CHECK_CPP = TOOLS / "test_lua_bots_orders_check.cpp"
OUTCOME_CHECK_CPP = TOOLS / "test_order_outcome_check.cpp"

GUARD = "#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1 && defined(TBF_WITH_FOREVER_LUA) && TBF_WITH_FOREVER_LUA"


def check_scripts_registration(scripts_src):
    if scripts_src.count("TortoiseBots::luabots::Register();") != 1:
        raise AssertionError("AddSC_tortoisebots must call luabots::Register() exactly once")
    addsc = scripts_src.index("void AddSC_tortoisebots()")
    shutdown_def = scripts_src.index("void OnShutdown() override")
    register = scripts_src.index("TortoiseBots::luabots::Register();")
    if register < addsc:
        raise AssertionError("Register() must be called from AddSC_tortoisebots")
    if shutdown_def > register:
        raise AssertionError("Shutdown() must be in the world script's OnShutdown")
    guarded = scripts_src[max(0, register - 220):register]
    if "TBF_WITH_FOREVER_LUA" not in guarded:
        raise AssertionError("Register() must be inside the engine guard")
    # TBF-B1 third review finding 8: available() follows TortoiseBots.Enable (synced at every config load), and the shutdown call comes
    # after the bots are logged out and updated (available() may not flip before the last snapshot/events of the shutdown).
    if scripts_src.count("TortoiseBots::luabots::SetEnabled(BotMgr::Instance().Enabled());") != 2:
        raise AssertionError("OnConfigLoad and OnWorldInitialized must sync available() from TortoiseBots.Enable")
    on_shutdown = scripts_src[shutdown_def:scripts_src.index("class tortoisebots_unit")]
    call = on_shutdown.index("TortoiseBots::luabots::Shutdown();")
    update = on_shutdown.index("BotMgr::Instance().Update(0);")
    logout = on_shutdown.index("BotMgr::Instance().LogoutAll(")
    if not logout < update < call:
        raise AssertionError("luabots::Shutdown() must run AFTER LogoutAll() and Update(0)")
    guard = on_shutdown.rfind("#if", 0, call)
    if guard < 0 or "TBF_WITH_FOREVER_LUA" not in on_shutdown[guard:call]:
        raise AssertionError("Shutdown() must be inside the engine guard")
    if "#include \"host/TbLuaBots.h\"" not in scripts_src:
        raise AssertionError("TbScripts must include host/TbLuaBots.h")
    # TBF-B1 review finding 1: the cached role/spec words are invalidated on the level and talent hooks.
    invalidate = "TortoiseBots::luabots::Invalidate("
    if scripts_src.count(invalidate) != 3:
        raise AssertionError("OnLevelChanged, OnFreeTalentPointsChanged and OnTalentsReset must each invalidate the bot cache once")
    for hook in ("void OnLevelChanged(", "void OnFreeTalentPointsChanged(", "void OnTalentsReset("):
        at = scripts_src.index(hook)
        end = scripts_src.find("\n    void On", at + 1)
        body = scripts_src[at:end if end > 0 else len(scripts_src)]
        if invalidate not in body:
            raise AssertionError(f"{hook.strip()} must invalidate the cached spec/role")
        call = body.index(invalidate)
        guard = body.rfind("#if", 0, call)
        closed = body.rfind("#endif", 0, call)
        if guard < 0 or guard < closed or "TBF_WITH_FOREVER_LUA" not in body[guard:call]:
            raise AssertionError(f"{hook.strip()} must call Invalidate inside the engine guard")


def check_cmake(cmake_src):
    if not re.search(r'host/\([^)]*TbLuaBots[^)]*\)\\\\\.cpp', cmake_src):
        raise AssertionError("CMakeLists must exclude host/TbLuaBots.cpp from the option-OFF build (the slice-only filter)")
    block = re.search(r"\nif\(BUILD_FOREVER_LUA\)(.*?)\nendif\(\)", cmake_src, re.S)
    if not block:
        raise AssertionError("CMakeLists must have an if(BUILD_FOREVER_LUA) block")
    body = block.group(1)
    if "TBF_WITH_FOREVER_LUA=1" not in body or "forever-lua-engine" not in body:
        raise AssertionError("the BUILD_FOREVER_LUA block must define TBF_WITH_FOREVER_LUA=1 and link forever-lua-engine")
    if "EXISTS" not in body or "BotProvider.h" not in body or "FATAL_ERROR" not in body:
        raise AssertionError("BUILD_FOREVER_LUA must fail at configure when the engine's BotProvider.h is absent")


def check_provider(cpp_src):
    if GUARD not in cpp_src:
        raise AssertionError("TbLuaBots.cpp must be wrapped in the slice+engine guard")
    if '#include "engine/BotProvider.h"' not in cpp_src:
        raise AssertionError("the provider must implement engine/BotProvider.h")
    if '#include "host/TbLuaBotsPure.h"' not in cpp_src:
        raise AssertionError("the provider must map through TbLuaBotsPure.h")
    if "registerBotProvider(nullptr)" in cpp_src or "registerBotProvider(nullptr)" in HEADER:
        raise AssertionError("the provider is never unregistered")
    for token in ("std::atomic<bool> g_available", "bool available() override",
                  "g_available.store(false", "compare_exchange_strong",
                  "fl::registerBotProvider(&Provider())"):
        if token not in cpp_src:
            raise AssertionError(f"provider lost {token}")
    # TBF-B1 third review finding 8: availability follows TortoiseBots.Enable, set from the world thread; Register no longer forces it on.
    if "void SetEnabled(bool enabled)" not in cpp_src or "g_available.store(enabled" not in cpp_src:
        raise AssertionError("available() must follow TortoiseBots.Enable (SetEnabled)")
    if "g_available.store(true" in cpp_src:
        raise AssertionError("Register() must not force available() on before the config is read")
    for token in ("bots.BotGuids()", "bots.SnapshotBot(", "bots.MasterOf(", "h3::CommanderGuid(",
                  "bots.OwnerBnetOf(", "h3::RoleText(", "h3::RoleForced(", "h3::SpecText(", "h3::EngineStateText(",
                  "h3::PollOrderEvent(", "h3::LastOrder(", "run::All()", "run::StateName(", "run::Ended(",
                  "run::SetFlushListener(", "rec.runId", "GetMemberSlots()",
                  "ObjectAccessor::FindPlayer("):
        if token not in cpp_src:
            raise AssertionError(f"provider lost its source {token}")
    for bad in ("CharacterDatabase.", "WorldDatabase.", "LoginDatabase.", "->Query(", "PQuery("):
        if bad in cpp_src:
            raise AssertionError(f"provider must not query the database ({bad})")
    # TBF-B1 review finding 1: the snapshot reads the per-bot role/spec cache, it does not rescan the talents per tick.
    for token in ("SpecRoleCache", "g_specRole", "uint32 const nowMs = getMSTime()",
                  "if (!specRole.Fresh(key, nowMs))", "specRole.Store(", "specRole.Retain(",
                  "state.role = cached.role;", "state.spec = cached.spec;", "void Invalidate(ObjectGuid const& bot)"):
        if token not in cpp_src:
            raise AssertionError(f"provider lost its spec/role cache: {token}")
    for bad in ("state.role = h3::RoleText(", "state.spec = h3::SpecText("):
        if bad in cpp_src:
            raise AssertionError(f"the snapshot must read the cache, not rescan the talents ({bad})")
    # Review finding 5: master comes from the bot's master, never from the commander; a dead member travels alive=false.
    if "state.master = playerAt(bots.MasterOf(guid));" not in cpp_src:
        raise AssertionError("master must come from BotMgr::MasterOf (not from the commander)")
    # TBF-B1 third review finding 4: the commander is the bound one, resolved one hop through a bot binding, and a handle without a
    # place (offline / out of the world) is empty (the pure PlayerHandle).
    if "state.commander = playerAt(commanderGuid(guid));" not in cpp_src:
        raise AssertionError("commander must be resolved one hop (commanderGuid)")
    if "if (bound.IsEmpty() || !BotMgr::Instance().IsBot(bound))" not in cpp_src or \
            "return h3::CommanderGuid(bound);" not in cpp_src:
        raise AssertionError("a bot's bound commander must resolve to its own commander (one hop)")
    if "return PlayerHandle(halves(guid), player != nullptr, player && player->IsInWorld()" not in cpp_src:
        raise AssertionError("an offline or out-of-world player handle must be empty (PlayerHandle)")
    # TBF-B1 third review finding 2: the snapshot takes one unread order transition per tick, then the record's newest word.
    if "if (!h3::PollOrderEvent(guid, order))" not in cpp_src:
        raise AssertionError("the order the snapshot reports must come from the transition ring")
    # Issue #317: a record whose newest event is already read costs one keyed lookup, ended or not; a removed record's unread
    # rows go to the bounded stream only while the provider may keep rows.
    if "if (_cursor.Seen(key.leader, key.runId) == rec->eventSeq)" not in cpp_src:
        raise AssertionError("a record whose newest event is already read must not be walked")
    if "void Flush(run::RunRec const& rec)" not in cpp_src or \
            "if (!KeepFlushed(available(), g_shutdown.load(std::memory_order_relaxed)))" not in cpp_src or \
            "        PushRecord(rec);" not in cpp_src:
        raise AssertionError("the flush listener must keep a removed record's unread rows only while the stream may")
    if "RunEventStream _stream;" not in cpp_src or "kMaxPendingFlush" in cpp_src or re.search(r"\b_pending\b", cpp_src):
        raise AssertionError("the provider must hold one bounded RunEventStream, not an unbounded pending list")
    # Final check of TBF-B1 (PR 264): the level/talent hooks can fire on a map worker (MapUpdate.Threads > 1), so Invalidate only
    # queues the guid under a mutex and the world thread's snapshot applies the queue; it never touches g_specRole itself.
    if "std::mutex g_invalidMutex;" not in cpp_src or "g_invalid.insert(halves(bot));" not in cpp_src or \
            "queued.swap(g_invalid);" not in cpp_src or "specRole.Invalidate(key);" not in cpp_src:
        raise AssertionError("Invalidate must queue under a mutex and the snapshot must apply the queue")
    if "g_specRole.Invalidate(" in cpp_src:
        raise AssertionError("Invalidate must not touch the world thread's cache from a hook thread")
    if "run::SetFlushListener(&FlushRun);" not in cpp_src:
        raise AssertionError("the provider must install its run flush listener")
    # TBF-B1 third review finding 7: an ended run is not reported as active.
    if "!run::Ended(*runRec->second)" not in cpp_src:
        raise AssertionError("readSnapshot must not report an ended run as active")
    if "MemberFrom(halves(slot.guid), bots.IsBot(slot.guid), online != nullptr," not in cpp_src or \
            "online && online->IsInWorld(), online && online->IsAlive()" not in cpp_src:
        raise AssertionError("a group member's alive flag must be its real state (a dead member must report alive=false)")
    # Every field of BotProvider.h's BotInfo/RunInfo/OrderInfo/RunEventInfo is assigned by the .cpp.
    body = cpp_src[cpp_src.index("void toEngine(BotRow const& in"):cpp_src.index("void toEngine(GroupRow const& in")]
    for field in ("player", "name", "level", "cls", "role", "roleForced", "spec", "hasEngine", "engineState",
                  "alive", "inCombat", "master", "commander", "group", "owner", "lastOrder", "hasRun", "run"):
        if f"out.{field} = " not in body and f"out.{field})" not in body and f"out.{field}," not in body:
            raise AssertionError(f"BotInfo.{field} is not copied")
    order = cpp_src[cpp_src.index("void toEngine(OrderRow const& in"):cpp_src.index("void toEngine(RunRow const& in")]
    for field in ("seq", "verb", "result", "state", "code", "message"):
        if f"out.{field} = " not in order:
            raise AssertionError(f"OrderInfo.{field} is not copied")
    run = cpp_src[cpp_src.index("void toEngine(RunRow const& in"):cpp_src.index("void toEngine(BotRow const& in")]
    for field in ("leader", "plan", "state", "step", "steps", "why"):
        if f"out.{field} = " not in run:
            raise AssertionError(f"RunInfo.{field} is not copied")
    members = cpp_src[cpp_src.index("void toEngine(GroupRow const& in"):cpp_src.index("SnapshotRows readSnapshot(")]
    for field in ("guid", "isBot", "alive", "inWorld"):
        if f"info.{field} = " not in members:
            raise AssertionError(f"GroupMemberInfo.{field} is not copied")
    events = cpp_src[cpp_src.index("void toEngine(RunEventRow const& in"):cpp_src.index("void toEngine(GroupRow const& in")]
    for field in ("kind", "leader", "plan", "step", "leg", "why", "lost"):
        if f"out.{field} = " not in events:
            raise AssertionError(f"RunEventInfo.{field} is not copied")


def check_run_stream(pure_src, cpp_src):
    """Issue #317: the bounded run stream, its take mode and the shutdown's final take."""
    if "static_assert(fl::kBotApiVersion == 2" not in cpp_src:
        raise AssertionError("the provider must assert the engine's bot interface version 2")
    if "RunKindLost == static_cast<int>(fl::RunEventKind::Lost)" not in cpp_src:
        raise AssertionError("RunKindLost must be asserted against the engine's Lost kind")
    for token in ("enum class RunTake", "constexpr size_t kMaxPendingRunEvents = 4096;",
                  "inline RunTake TakeMode(bool available, bool shutdown) { return (available || shutdown) ? RunTake::Walk : RunTake::Discard; }",
                  "inline bool KeepFlushed(bool available, bool shutdown) { return available || shutdown; }",
                  "class RunEventStream"):
        if token not in pure_src:
            raise AssertionError(f"the run stream lost {token}")
    take = cpp_src[cpp_src.index("void takeRunEvents"):cpp_src.index("private:\n    // Pushes the record")]
    if "TakeMode(available(), g_shutdown.load(std::memory_order_relaxed)) == RunTake::Discard" not in take:
        raise AssertionError("takeRunEvents must decide from availability and the shutdown flag")
    if "        _stream.Clear();" not in take:
        raise AssertionError("a discarded take must clear the stream")
    if "_cursor.Prune(live);" not in take:
        raise AssertionError("takeRunEvents must prune the cursor table once per take")
    if "for (RunEventRow const& row : rows)\n            toEngine(row, out.emplace_back());" not in take:
        raise AssertionError("takeRunEvents must map every taken row, the Lost row included")
    if "_pending" in take:
        raise AssertionError("takeRunEvents must not keep a pending list")
    shutdown = cpp_src[cpp_src.index("void Shutdown()"):]
    if "Provider().Pending()" not in shutdown:
        raise AssertionError("Shutdown() must log the run events still held")
    if shutdown.index("g_shutdown.store(true") > shutdown.index("g_available.store(false"):
        raise AssertionError("Shutdown() must store g_shutdown before g_available")


def body_of(src, signature):
    at = src.index(signature)
    return src[at:src.index("\n}\n", at)]


def check_b2_provider(cpp_src):
    """TBF-B2: each route reaches its entry point once, with the arguments the `.tb` command hands it."""
    submit = body_of(cpp_src, "void submit(std::vector<fl::OrderRequest> const& orders")
    if "verdicts.emplace_back();" not in submit or "verdict.ticket = order.ticket;" not in submit:
        raise AssertionError("submit() must answer exactly one verdict per request, carrying its ticket")
    if "submitOne(order, verdict);" not in submit:
        raise AssertionError("submit() must route each request through submitOne")
    outcomes = body_of(cpp_src, "void outcomes(std::vector<uint32_t> const& seqs")
    if "results.push_back(luabots::OutcomeText(known, word));" not in outcomes or \
            "bool const known = h3::OrderOutcome(seq, word);" not in outcomes:
        raise AssertionError("outcomes() must answer one OutcomeText per seq, in the order asked")
    one = body_of(cpp_src, "void submitOne(fl::OrderRequest const& order")
    # The kill switch first (`disabled`), then the pure plan's checks, then the route.
    def at(body, token):
        if token not in body:
            raise AssertionError(f"submitOne lost {token}")
        return body.index(token)

    enabled = at(one, "tactics::Enabled()")
    plan = at(one, "luabots::PlanOrder(")
    switch = at(one, "switch (plan.route)")
    if not enabled < plan < switch:
        raise AssertionError("submitOne must check tactics::Enabled() first, then plan the argument, then dispatch")
    for route in ("Queue", "Interrupt", "CrowdControl", "CrowdControlClear", "Place", "RunStart", "RunStop", "RunPause", "RunResume"):
        if f"case luabots::OrderRoute::{route}:" not in one:
            raise AssertionError(f"the route {route} has no branch in submitOne")
    # Pause and resume share one branch: the route names the operation through the pure mapping (no boolean written at a call site).
    if "luabots::RunStateOpFor(plan.route, op)" not in one:
        raise AssertionError("submitOne must take `.tb run pause|resume` through luabots::RunStateOpFor")
    if "submitRunState(order, verdict, true)" in cpp_src or "submitRunState(order, verdict, false)" in cpp_src:
        raise AssertionError("the pause/resume choice must not be a boolean at the call site")
    # One entry point per route, and the same one the `.tb` command uses.
    entries = {
        "void submitQueue(fl::OrderRequest const& order": ["h3::OrderSpec spec;", "h3::QueueOrder(bot, spec, code, detail, seq)",
                                                          "h3::AfterOrderQueued(bot, spec.verb, spec.unit);",
                                                          "spec.who = memberGuid;", "spec.arg = h3::Lower(member->GetName());",
                                                          "spec.map = bot->GetMapId();"],
        "void submitInterrupt(fl::OrderRequest const& order": ["tactics::PickInterruptBot(bots, target, action, reasons)",
                                                              "h3::QueueOrder(picked, spec, code, detail, seq)",
                                                              "verdict.bot = botHandle(picked->GetGUID(), picked);"],
        "void submitCrowdControl(fl::OrderRequest const& order": ["h8::ApplyCcOrder(partyLeaderOf(bot), bot, mark, unit, family, code, &detail)"],
        "void submitCrowdControlClear(fl::OrderRequest const& order": ["h8::ClearCcOrder(partyLeaderOf(bot), bot, std::string(), ObjectGuid(), code, &detail)"],
        "void submitPlace(fl::OrderRequest const& order": ["place::Refusal refused;",
                                                          "place::HandleChat(player, plan.arg, nullptr, &refused)",
                                                          "refuseVerdict(verdict, refused.code, refused.detail);"],
        "void submitRunStart(fl::OrderRequest const& order": ["run::PreflightStart(",
                                                             "run::StartRun(leader, check.plan, GameTime::GetGameTimeMS(), check.fromStep)",
                                                             "refuseVerdict(verdict, check.code, check.detail);"],
        "void submitRunStop(fl::OrderRequest const& order": ["run::Find(coreGuid(order.bot.guid))",
                                                             "run::PreflightRunControl(nullptr, rec, runLabel(order.bot.guid), code, detail)",
                                                             "run::StopRun(*rec, GameTime::GetGameTimeMS(), luabots::ScriptStopReason(order.arg))",
                                                             "if (stopped.pending)\n        return pendingStopVerdict(verdict, rec->leader);"],
        "void submitRunState(fl::OrderRequest const& order": ["run::Find(coreGuid(order.bot.guid))",
                                                             "run::PreflightRunControl(nullptr, rec, runLabel(order.bot.guid), code, detail)",
                                                             "luabots::ApplyRunState(op, *rec, GameTime::GetGameTimeMS(), run::PauseRun, run::ResumeRun)"],
    }
    for signature, tokens in entries.items():
        body = body_of(cpp_src, signature)
        for token in tokens:
            if token not in body:
                raise AssertionError(f"{signature.split('(')[0]} lost its entry point call: {token}")
    # A stop asked in a fight has NOT happened: the ticket stays open and only the sweep's word ends it `ok`.
    stop = body_of(cpp_src, "void submitRunStop(fl::OrderRequest const& order")
    if not stop.index("pendingStopVerdict(verdict, rec->leader)") < stop.index("syncVerdict(verdict)"):
        raise AssertionError("the pending branch must answer before the synchronous one")
    if "h3::ReserveOrderSeq()" not in cpp_src or "void pendingStopVerdict(fl::OrderVerdict& verdict, ObjectGuid const& leader)" not in cpp_src:
        raise AssertionError("a pending stop needs a sequence from the queue's counter")
    if "g_pendingStops.push_back(PendingStop{leader, seq});" not in cpp_src:
        raise AssertionError("a pending stop must be remembered for the sweep")
    sweep = body_of(cpp_src, "void sweepPendingStops()")
    if "run::Find(it->leader)" not in sweep or "rec && !run::Ended(*rec)" not in sweep or \
            "h3::PublishOrderOutcome(it->leader, it->seq, \"stoprun\", \"ok\");" not in sweep:
        raise AssertionError("the sweep must publish `ok` once the run has ended")
    if "sweepPendingStops();" not in outcomes or \
            outcomes.index("sweepPendingStops();") > outcomes.index("h3::OrderOutcome(seq, word)"):
        raise AssertionError("outcomes() must sweep the pending stops before it reads the ring")
    # The member a follow/assist names passes the party rule through the pure helper, and the group lookup is the same one `.tb order` makes.
    if "inGroup = group->IsMember(member->GetGUID());" not in cpp_src:
        raise AssertionError("memberOf must resolve the bot's party membership")
    if "luabots::MemberEligible(member != nullptr, member && member->IsInWorld(), inGroup, member == bot)" not in cpp_src:
        raise AssertionError("memberOf must ask luabots::MemberEligible with every fact")
    # The refusals travel unchanged; a synchronous verb answers seq 0, a queued one the queue's seq.
    if "verdict.seq = 0;" not in body_of(cpp_src, "void syncVerdict(fl::OrderVerdict& verdict)"):
        raise AssertionError("a synchronous verb must answer seq 0")
    if "verdict.seq = int64_t(seq);" not in body_of(cpp_src, "void queuedVerdict(fl::OrderVerdict& verdict, uint32 seq)"):
        raise AssertionError("a queued verb must answer the queue's sequence number")
    for token in ("verdict.code = code.empty() ? \"failed\" : code;",
                  "verdict.accepted = false;", "verdict.accepted = true;",
                  "refuseVerdict(verdict, \"disabled\", \"TortoiseBots.Orders.Tactical is 0\")",
                  "refuseVerdict(verdict, \"not-a-bot\"", "refuseVerdict(verdict, \"not-in-group\"",
                  "refuseVerdict(verdict, \"nothing-to-assist\"", "refuseVerdict(verdict, \"no-target\"",
                  "refuseVerdict(verdict, \"dead-target\"", "refuseVerdict(verdict, \"not-casting\"",
                  "refuseVerdict(verdict, \"no-interrupt\"", "refuseVerdict(verdict, \"too-far\""):
        if token not in cpp_src:
            raise AssertionError(f"the provider lost a refusal: {token}")
    # The console's own codes, not the provider's earlier words.
    for wrong in ("refuseVerdict(verdict, \"no-plan\", \"the dungeon plans are not loaded",
                  "refuseVerdict(verdict, \"not-running\""):
        if wrong in cpp_src:
            raise AssertionError(f"the provider answers a code the console does not use: {wrong}")


def check_b2_orders_api(orders_src, orders_api, run_h, run_commands):
    """TBF-B2's two module additions: the per-order outcome ring, the shared after-queue hook and the exported plan lookup."""
    if "OrderOutcomeRing& Outcomes()" not in orders_src:
        raise AssertionError("TbOrders.cpp must own one bounded outcome ring")
    # Every site that writes an order's result also writes the ring: queued, the run's word, a cancel, and the interrupt paths through the
    # one helper that writes both rings.
    for push in ("Outcomes().Push(order.seq, \"queued\");", "Outcomes().Push(order.seq, result);",
                 "Outcomes().Push(rec->second.seq, errandResult);",
                 "PushOrderOutcome(bot, order.seq, order.verb, \"fail:cancelled\");",
                 "PushOrderOutcome(guid, order.seq, order.verb, \"fail:logged-out\");"):
        if push not in orders_src:
            raise AssertionError(f"an order result site does not write the outcome ring: {push}")
    if "void PushOrderOutcome(ObjectGuid bot, uint32 seq, std::string const& verb, std::string const& result)" not in orders_src or \
            "Outcomes().Push(seq, result);" not in orders_src:
        raise AssertionError("PushOrderOutcome must write an order's word to the outcome ring by its own sequence")
    # The interrupt paths publish by sequence, never behind the bot's newest-order gate: a landed interrupt a later order outran must not read `lost`.
    hook = body_of(orders_src, "void BeforeEngineTick(Player* bot, PlayerbotAI* ai)")
    if "if (luabots::PublishesInterruptTerminal(pendingResult))" not in hook or \
            "PushOrderOutcome(guid, pendingSeq, \"interrupt\", pendingResult);" not in hook:
        raise AssertionError("a polled interrupt must publish its terminal word by its own sequence")
    if "pendingRec->second.ring.Push(pendingSeq" in orders_src:
        raise AssertionError("a polled interrupt's outcome must not be gated on the bot's newest order")
    for token in ("uint32 const droppedInterrupt =",
                  "tactics::PendingInterruptSeq(bot)",
                  "tactics::CancelPendingInterrupt(bot)",
                  "luabots::InterruptDropPushes(order.verb, droppedInterrupt, interruptDrops);",
                  "PushOrderOutcome(guid, drop.seq, \"interrupt\", drop.word);"):
        if token not in hook:
            raise AssertionError(f"the dequeue loop does not end a dropped interrupt's ticket: {token}")
    # The shared post-queue hook: the console and the provider call the same function, and the console's own body uses it.
    if "void AfterOrderQueued(Player* bot, std::string const& verb, ObjectGuid unit)" not in orders_src:
        raise AssertionError("TbOrders.cpp must define h3::AfterOrderQueued")
    if "onyxia::ForgetGround(bot->GetGUID());" not in body_of(orders_src, "void AfterOrderQueued(Player* bot"):
        raise AssertionError("AfterOrderQueued must drop the Onyxia ground watch")
    if "AfterOrderQueued(bot, verb, queuedUnit);" not in orders_src or \
            "if (!ownPull)\n            onyxia::ForgetGround(bot->GetGUID());" in orders_src:
        raise AssertionError("`.tb order` must use the shared AfterOrderQueued, not keep its own copy")
    if "bool OrderOutcome(uint32 seq, std::string& result)" not in orders_src or \
            "return Outcomes().Find(seq, result);" not in orders_src:
        raise AssertionError("h3::OrderOutcome(seq) must read the ring")
    if "bool OrderOutcome(uint32 seq, std::string& result);" not in orders_api:
        raise AssertionError("TbOrdersApi.h must declare h3::OrderOutcome")
    # A multi-tick order outside the queue (a pending run stop) gets its number from the queue's counter and publishes its own terminal word.
    if "uint32 ReserveOrderSeq();" not in orders_api or "uint32 ReserveOrderSeq()" not in body_of(orders_src, "uint32 ReserveOrderSeq()"):
        raise AssertionError("TbOrdersApi.h must declare h3::ReserveOrderSeq")
    if "return ++SeqCounter();" not in body_of(orders_src, "uint32 ReserveOrderSeq()"):
        raise AssertionError("h3::ReserveOrderSeq must take the queue's own counter")
    if "void PublishOrderOutcome(ObjectGuid bot, uint32 seq, std::string const& verb, std::string const& result);" not in orders_api:
        raise AssertionError("TbOrdersApi.h must declare h3::PublishOrderOutcome")
    if "PushOrderOutcome(bot, seq, verb, result);" not in body_of(orders_src, "void PublishOrderOutcome("):
        raise AssertionError("h3::PublishOrderOutcome must write both rings through the one helper")
    if "void AfterOrderQueued(Player* bot, std::string const& verb, ObjectGuid unit);" not in orders_api:
        raise AssertionError("TbOrdersApi.h must declare the shared after-queue hook")
    # The B2 verbs QueueOrder could not reach before: `free` (no action of its own) and `assist` (the member's victim).
    if 'verb == "hold" || verb == "free"' not in orders_src:
        raise AssertionError("PreflightOrder must accept `free` (the B2 table's verb)")
    if 'if (verb == "assist")\n        return need("attack rti target");' not in orders_src:
        raise AssertionError("PreflightOrder must accept `assist`")
    if "order.who = spec.who;" not in orders_src:
        raise AssertionError("QueueOrder must carry the assist member into the queued order")
    if "ObjectGuid who;" not in orders_api:
        raise AssertionError("OrderSpec must carry the assist member")
    if "ai::DungeonPlan const* FindPlan(ai::DungeonPlanTable const& table, std::string const& typed);" not in run_h:
        raise AssertionError("TbRun.h must export run::FindPlan")
    if "ai::DungeonPlan const* FindPlan(ai::DungeonPlanTable const& table, std::string const& typed)" not in run_commands:
        raise AssertionError("run::FindPlan must be defined outside the anonymous namespace")
    if "ai::DungeonPlan const* FindPlan(" not in run_commands:
        raise AssertionError("run::FindPlan must be defined")
    if run_commands.index("ai::DungeonPlan const* FindPlan(") < run_commands.index("namespace\n{\n"):
        raise AssertionError("run::FindPlan must be the exported definition, not the anonymous one")


def check_b2_place(place_h, place_cpp):
    """A place order from a script: the console's refusal code travels back, and the cursor anchor (which waits for a player's ping) is refused."""
    for token in ("struct Refusal", "bool Handle(ChatHandler* handler, h3::Words const& args, Refusal* refusal = nullptr);",
                  "bool HandleChat(Player* sender, std::string const& text, Group* group = nullptr, Refusal* refusal = nullptr);"):
        if token not in place_h:
            raise AssertionError(f"TbPlace.h lost {token}")
    if "bool FailRefusal(ChatHandler* handler, h3::Words const& args, Refusal* refusal" not in place_cpp or \
            "return h3::Fail(handler, args, \"cmd\", code, detail);" not in body_of(place_cpp, "bool FailRefusal("):
        raise AssertionError("one helper must carry a refusal to both the chat line and the caller")
    if "if (refusal && command.anchor == Anchor::Cursor)" not in place_cpp or '"cursor-needs-ping"' not in place_cpp:
        raise AssertionError("a script's cursor placement must be refused before it is parked")
    handle = body_of(place_cpp, "bool Handle(ChatHandler* handler, h3::Words const& args, Refusal* refusal)")
    if "return Handle(&handler, args, refusal);" not in body_of(place_cpp, "bool HandleChat(Player* sender"):
        raise AssertionError("HandleChat must pass its refusal through")
    for call in ("HandlePlace(handler, args, commander, binding, command, refusal)",
                 "HandleRally(handler, args, commander, binding, command, refusal)",
                 "HandleFallback(handler, args, commander, binding, command, refusal)",
                 "HandleResume(handler, args, commander, binding, refusal)"):
        if call not in handle:
            raise AssertionError(f"the dispatcher loses the refusal: {call}")
    for signature in ("bool HandlePlace(ChatHandler* handler, h3::Words const& args, Player* commander, Binding const& binding, Command const& command,\n    Refusal* refusal)",
                      "bool HandleFallback(ChatHandler* handler, h3::Words const& args, Player* commander, Binding const& binding, Command const& command,\n    Refusal* refusal)",
                      "bool HandleRally(ChatHandler* handler, h3::Words const& args, Player* commander, Binding const& binding, Command const& command,\n    Refusal* refusal)",
                      "bool HandleResume(ChatHandler* handler, h3::Words const& args, Player* commander, Binding const& binding, Refusal* refusal)"):
        if signature not in place_cpp:
            raise AssertionError("a place handler lost its refusal parameter: " + signature.split("(")[0])
    for call in ("RunPlaceFollow(handler, args, commander, binding, command.who, refusal)",
                 "RunPlace(handler, args, commander, binding, command, facts, AnchorWord(command.anchor), anchorBot, refusal)"):
        if call not in place_cpp:
            raise AssertionError(f"a nested place call loses the refusal: {call}")


def check_b2_pure(orders_pure, outcome_pure):
    """The two new pure headers stay game-free and engine-free (only std and the module's own pure policy headers)."""
    for name, text in (("TbLuaBotsOrdersPure.h", orders_pure), ("TbOrderOutcomePure.h", outcome_pure)):
        for line in text.splitlines():
            stripped = line.strip()
            if stripped.startswith("#include") and not re.match(
                    r'#include (<(cstddef|cstdint|cstdlib|map|set|string|utility|vector)>|"(ai/playerbot/[\w/]+\.h|TbTacticsPure\.h|run/TbRunOrdersPure\.h)")',
                    stripped):
                raise AssertionError(f"{name} must stay game-free and engine-free: {stripped}")
    for token in ("enum class OrderRoute", "VerbTable()", "RouteOf(", "IsSynchronous(", "IsGuidText(", "ParsePoint(",
                  "ParseStep(", "JoinWords(", "OrderPlan PlanOrder(", "OutcomeText(", "enum class RunStateOp",
                  "RunStateOpFor(", "ApplyRunState(", "ScriptStopReason(", "PublishesInterruptTerminal(",
                  "DroppedInterruptResult(", "InterruptDropPushes(", "MemberEligible("):
        if token not in orders_pure:
            raise AssertionError(f"TbLuaBotsOrdersPure.h lost {token}")
    for verb in ("follow", "stay", "come", "attack", "pull", "endpull", "hold", "free", "assist", "release", "stop", "flee",
                 "guard", "stance", "engage", "rebuff", "aoe", "autocc", "sap", "loot", "corpserun", "interrupt", "cc",
                 "cc-clear", "place", "startrun", "stoprun", "pauserun", "resumerun"):
        if f'{{"{verb}",' not in orders_pure:
            raise AssertionError(f"the verb table lost `{verb}`")
    for token in ("kCapacity = 4096", "kEvictedCapacity", 'kEvictedResult = "fail:evicted"',
                  "void Push(uint32_t seq, std::string result)", "bool Find(uint32_t seq, std::string& result)"):
        if token not in outcome_pure:
            raise AssertionError(f"TbOrderOutcomePure.h lost {token}")
    if "_evicted.insert(_rows.begin()->first);" not in outcome_pure or "result = kEvictedResult;" not in outcome_pure:
        raise AssertionError("a dropped order's ticket must end `fail:evicted`, not a silent engine timeout")


def check_pure_purity(pure_src, ring_src=None):
    for line in pure_src.splitlines():
        stripped = line.strip()
        if stripped.startswith("#include") and not re.match(r'#include <(cstddef|cstdint|map|set|string|utility|vector)>', stripped):
            raise AssertionError(f"TbLuaBotsPure.h must stay game-free and engine-free: {stripped}")
    for line in (ring_src or "").splitlines():
        stripped = line.strip()
        if stripped.startswith("#include") and not re.match(r'#include <(cstddef|cstdint|map|set|string|utility|vector)>', stripped):
            raise AssertionError(f"TbOrderRingPure.h must stay game-free and engine-free: {stripped}")


def check_exports(h3_src, party_src, botmgr_src):
    for name in ("RoleText", "RoleForced", "SpecText", "EngineStateText"):
        if name not in h3_src:
            raise AssertionError(f"TbH3.h must declare h3::{name}")
        if f"std::string {name}(" not in party_src and f"bool {name}(" not in party_src:
            raise AssertionError(f"TbPartyState.cpp must define h3::{name}")
    if "OwnerBnetOf" not in botmgr_src:
        raise AssertionError("BotMgr must expose OwnerBnetOf (the memoised Battle.net owner)")
    # TBF-B1 third review finding 5: `owner` is the character's own game account's Battle.net id, cached from its session at login.
    if "bot.characterBnet = bot.session->GetBattlenetAccountId();" not in BOTMGR_CPP:
        raise AssertionError("Login must cache the character's own Battle.net id from its session")
    if "return itr == _bots.end() ? 0 : itr->second.characterBnet;" not in botmgr_src:
        raise AssertionError("OwnerBnetOf must answer the character's own Battle.net id")
    # TBF-B1 third review finding 6: the role word is never empty (RoleWord; no 'none' fall-through).
    if "luabots::RoleWord(PlayerbotAI::IsTank(bot, true), PlayerbotAI::IsHeal(bot, true))" not in party_src:
        raise AssertionError("RoleOf must read the role without an AI object and fall back to dps")
    if "? \"dps\" : \"none\"" in party_src:
        raise AssertionError("RoleOf must never answer an empty role")
    # Review finding 4: the four words are engine-only; a slice build without ForeverLua carries none of their code.
    if not re.search(r'#if defined\(TBF_WITH_FOREVER_LUA\) && TBF_WITH_FOREVER_LUA\s*\nstd::string RoleText\(.*?\n#endif',
                     party_src, re.S):
        raise AssertionError("the four h3 bot-API definitions must sit inside the TBF_WITH_FOREVER_LUA guard")
    if not re.search(r'#if defined\(TBF_WITH_FOREVER_LUA\) && TBF_WITH_FOREVER_LUA\s*\nstd::string RoleText\(.*?\n#endif',
                     h3_src, re.S):
        raise AssertionError("the four h3 bot-API declarations must sit inside the TBF_WITH_FOREVER_LUA guard")

def check_order_and_run(orders_src, orders_api, run_src, botmgr_cpp):
    # TBF-B1 third review finding 2: the order record carries the transition ring, every transition site pushes, the provider polls it,
    # and the record (ring included) is erased at logout.
    if "OrderTransitionRing ring;" not in orders_src:
        raise AssertionError("BotRec must carry the order transition ring")
    for push in ("rec.ring.Push(order.seq, order.verb, \"queued\");",
                 "rec->second.ring.Push(order.seq, order.verb, result);"):
        if push not in orders_src:
            raise AssertionError(f"the order transitions must be pushed: {push}")
    if "bool PollOrderEvent(ObjectGuid bot, OrderStatus& out)" not in orders_src:
        raise AssertionError("the provider's transition poll must be defined")
    if "void ForgetBotRecords(Player* bot)" not in orders_src or "Recs().erase(guid);" not in orders_src:
        raise AssertionError("the per-bot order record must be erased at logout")
    if "void ForgetBotRecords(Player* bot);" not in orders_api:
        raise AssertionError("TbOrdersApi.h must declare ForgetBotRecords")
    if "h3::ForgetBotRecords(player);" not in botmgr_cpp or "run::OnBotLogout(leaving);" not in botmgr_cpp:
        raise AssertionError("BotMgr::OnPlayerLogout must erase the order record and the ended run record")
    # TBF-B1 third review finding 3: a monotonic run id, the flush listener called before the record dies.
    if "rec->runId = NextRunId();" not in run_src:
        raise AssertionError("Create must assign a monotonic runId")
    remove_at = run_src.index("bool Remove(ObjectGuid leader)")
    remove_body = run_src[remove_at:run_src.index("std::vector<RunRec*> All()")]
    flush = remove_body.index("FlushHook(*it->second);")
    erase = remove_body.index("Table().erase(it);")
    if not flush < erase:
        raise AssertionError("Remove must flush the record's unread events BEFORE the record dies")
    # TBF-B1 third review finding 7: an ended run record of a logged-out leader is removed.
    if "void OnBotLogout(ObjectGuid leader)" not in run_src or "if (rec && Ended(*rec))" not in run_src:
        raise AssertionError("an ended run record must be removed at its leader's logout")


class LuaBotsWiring(unittest.TestCase):
    def test_scripts_wiring(self):
        check_scripts_registration(SCRIPTS)

    def test_cmake_guard(self):
        check_cmake(CMAKE)

    def test_provider_mapping(self):
        check_provider(CPP)

    def test_run_stream(self):
        check_run_stream(PURE, CPP)

    def test_pure_header_is_game_free(self):
        check_pure_purity(PURE, RING_H)

    def test_word_exports(self):
        check_exports(H3, PARTY, BOTMGR)

    def test_order_and_run(self):
        check_order_and_run(ORDERS, ORDERS_API, RUN_CPP, BOTMGR_CPP)

    def test_b2_provider_orders(self):
        check_b2_provider(CPP)

    def test_b2_orders_api(self):
        check_b2_orders_api(ORDERS, ORDERS_API, RUN_H, RUN_COMMANDS)

    def test_b2_pure_headers(self):
        check_b2_pure(ORDERS_PURE, OUTCOME_PURE)

    def test_b2_place_contract(self):
        check_b2_place(PLACE_H, PLACE_CPP)

    def run_cpp_check(self, source):
        gxx = shutil.which("g++") or shutil.which("c++")
        if not gxx:
            self.skipTest("no C++ compiler")
        with tempfile.TemporaryDirectory() as tmp:
            exe = pathlib.Path(tmp) / source.stem
            build = subprocess.run([gxx, "-std=c++17", "-O1", "-Wall", "-Wextra", "-I", str(ROOT), str(source), "-o", str(exe)],
                                   capture_output=True, text=True)
            if build.returncode != 0:
                self.fail(source.name + " does not compile:\n" + build.stderr[-3000:])
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            if run.returncode != 0 or "0 failed" not in run.stdout:
                self.fail(source.name + " failed:\n" + run.stdout + run.stderr)

    def test_b2_order_table_runs(self):
        self.run_cpp_check(ORDERS_CHECK_CPP)

    def test_order_outcome_ring_runs(self):
        self.run_cpp_check(OUTCOME_CHECK_CPP)

    def test_order_ring_runs(self):
        gxx = shutil.which("g++") or shutil.which("c++")
        if not gxx:
            self.skipTest("no C++ compiler")
        with tempfile.TemporaryDirectory() as tmp:
            exe = pathlib.Path(tmp) / "test_order_ring_check"
            build = subprocess.run([gxx, "-std=c++17", "-O1", "-Wall", "-Wextra", "-I", str(ROOT), str(RING_CPP), "-o", str(exe)],
                                   capture_output=True, text=True)
            if build.returncode != 0:
                self.fail("test_order_ring_check.cpp does not compile:\n" + build.stderr[-3000:])
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            if run.returncode != 0 or "0 failed" not in run.stdout:
                self.fail("order ring test failed:\n" + run.stdout + run.stderr)

    def test_pure_mapping_runs(self):
        gxx = shutil.which("g++") or shutil.which("c++")
        if not gxx:
            self.skipTest("no C++ compiler")
        with tempfile.TemporaryDirectory() as tmp:
            exe = pathlib.Path(tmp) / "test_lua_bots_check"
            build = subprocess.run([gxx, "-std=c++17", "-O1", "-Wall", "-Wextra", "-I", str(ROOT), str(CHECK_CPP), "-o", str(exe)],
                                   capture_output=True, text=True)
            if build.returncode != 0:
                self.fail("test_lua_bots_check.cpp does not compile:\n" + build.stderr[-3000:])
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            if run.returncode != 0 or "0 failed" not in run.stdout:
                self.fail("pure mapping test failed:\n" + run.stdout + run.stderr)


if __name__ == "__main__":
    if "--mutate" in sys.argv:
        mutations = [
            ("register-once", lambda: check_scripts_registration(SCRIPTS.replace("TortoiseBots::luabots::Register();", ""))),
            ("cmake-slice-filter", lambda: check_cmake(CMAKE.replace("|TbLuaBots", ""))),
            ("atomic-available", lambda: check_provider(CPP.replace("std::atomic<bool> g_available", "bool g_available"))),
            ("owner-copy", lambda: check_provider(CPP.replace("out.owner = in.owner;", ""))),
            ("pure-include", lambda: check_pure_purity(PURE + '\n#include "Player.h"\n')),
            ("master-from-commander", lambda: check_provider(CPP.replace(
                "state.master = playerAt(bots.MasterOf(guid));",
                "state.master = playerAt(h3::CommanderGuid(guid));"))),
            ("member-alive-true", lambda: check_provider(CPP.replace(
                "online && online->IsInWorld(), online && online->IsAlive()",
                "online && online->IsInWorld(), true"))),
            ("spec-uncached", lambda: check_provider(CPP.replace("state.spec = cached.spec;", "state.spec = h3::SpecText(bot);"))),
            ("no-invalidate", lambda: check_scripts_registration(SCRIPTS.replace(
                "TortoiseBots::luabots::Invalidate(player->GetGUID());", "// removed", 1))),
            ("invalidate-unsafe", lambda: check_provider(CPP.replace(
                "g_invalid.insert(halves(bot));", "g_specRole.Invalidate(halves(bot));"))),
            ("no-cmake-guard", lambda: check_cmake(CMAKE.replace('if(NOT EXISTS "${TB_ENGINE_BOT_PROVIDER}")', 'if(FALSE)'))),
            ("b2-no-kill-switch", lambda: check_b2_provider(CPP.replace(
                'if (!tactics::Enabled())\n        return refuseVerdict(verdict, "disabled", "TortoiseBots.Orders.Tactical is 0");',
                '// removed'))),
            ("b2-outcome-word", lambda: check_b2_provider(CPP.replace(
                "results.push_back(luabots::OutcomeText(known, word));", "results.push_back(word);"))),
            ("b2-no-who", lambda: check_b2_orders_api(ORDERS.replace("order.who = spec.who;", ""), ORDERS_API, RUN_H, RUN_COMMANDS)),
            ("b2-no-result-push", lambda: check_b2_orders_api(ORDERS.replace("Outcomes().Push(order.seq, result);", ""), ORDERS_API, RUN_H, RUN_COMMANDS)),
            ("b2-table-verb", lambda: check_b2_pure(ORDERS_PURE.replace('{"free", OrderRoute::Queue},', "{}"), OUTCOME_PURE)),
            ("b2-sync-seq", lambda: check_b2_provider(CPP.replace(
                "    verdict.accepted = true;\n    verdict.seq = 0;   // a synchronous verb", "    verdict.accepted = true;\n    verdict.seq = 1;   // a synchronous verb"))),
            ("b2-state-swap", lambda: check_b2_provider(CPP.replace("run::PauseRun, run::ResumeRun", "run::ResumeRun, run::PauseRun"))),
            ("b2-raw-start", lambda: check_b2_provider(CPP.replace(
                "run::PreflightStart(\n        nullptr, leader, runLabel(order.bot.guid), order.arg,",
                "run::StartPreflight check; // no preflight\n    if (false) (void)("))),
            ("b2-empty-stop-reason", lambda: check_b2_provider(CPP.replace("luabots::ScriptStopReason(order.arg)", "order.arg"))),
            ("b2-no-after-queue", lambda: check_b2_provider(CPP.replace(
                "h3::AfterOrderQueued(bot, spec.verb, spec.unit);", "// removed"))),
            ("b2-gated-interrupt", lambda: check_b2_orders_api(ORDERS.replace(
                "if (luabots::PublishesInterruptTerminal(pendingResult))\n                PushOrderOutcome(guid, pendingSeq, \"interrupt\", pendingResult);",
                "if (pendingRec != Recs().end() && pendingRec->second.seq == pendingSeq)\n                PushOrderOutcome(guid, pendingSeq, \"interrupt\", pendingResult);"),
                ORDERS_API, RUN_H, RUN_COMMANDS)),
            ("b2-cancelled-lost", lambda: check_b2_orders_api(ORDERS.replace(
                "PushOrderOutcome(guid, drop.seq, \"interrupt\", drop.word);", "// removed"),
                ORDERS_API, RUN_H, RUN_COMMANDS)),
            ("b2-own-ground-copy", lambda: check_b2_orders_api(ORDERS.replace(
                "AfterOrderQueued(bot, verb, queuedUnit);",
                "bool const ownPull = verb == \"pull\" && onyxia::GroundBoss(bot->GetGUID()) == queuedUnit;\n        if (!ownPull)\n            onyxia::ForgetGround(bot->GetGUID());"),
                ORDERS_API, RUN_H, RUN_COMMANDS)),
            ("b2-place-cursor", lambda: check_b2_place(PLACE_H, PLACE_CPP.replace(
                "if (refusal && command.anchor == Anchor::Cursor)", "if (false)"))),
            ("b2-place-flat-code", lambda: check_b2_provider(CPP.replace(
                "return refuseVerdict(verdict, refused.code, refused.detail);",
                "return refuseVerdict(verdict, \"bad-argument\", refused.detail);"))),
            ("b2-member-party", lambda: check_b2_provider(CPP.replace(
                "inGroup = group->IsMember(member->GetGUID());", "inGroup = true;"))),
            ("b2-stop-sync", lambda: check_b2_provider(CPP.replace(
                "if (stopped.pending)\n        return pendingStopVerdict(verdict, rec->leader);", ""))),
            ("b2-evicted-silent", lambda: check_b2_pure(ORDERS_PURE, OUTCOME_PURE.replace(
                "result = kEvictedResult;", "return false;"))),
            ("b2-no-reserve", lambda: check_b2_orders_api(
                ORDERS.replace("return ++SeqCounter();", "return 0;"), ORDERS_API, RUN_H, RUN_COMMANDS)),
            ("take-discards-after-shutdown", lambda: check_run_stream(PURE.replace(
                "(available || shutdown) ? RunTake::Walk : RunTake::Discard",
                "(!available && shutdown) ? RunTake::Discard : RunTake::Walk"), CPP)),
            ("lost-row-dropped", lambda: check_run_stream(PURE, CPP.replace(
                "for (RunEventRow const& row : rows)\n            toEngine(row, out.emplace_back());",
                "for (RunEventRow const& row : rows)\n            if (row.kind != RunKindLost)\n                toEngine(row, out.emplace_back());"))),
        ]
        failed = False
        for name, mutate in mutations:
            try:
                mutate()
            except AssertionError:
                print(f"MUTATION CAUGHT: {name}")
            else:
                print(f"ERROR: mutation survived: {name}", file=sys.stderr)
                failed = True
        sys.exit(1 if failed else 0)
    else:
        unittest.main(argv=[sys.argv[0]])
