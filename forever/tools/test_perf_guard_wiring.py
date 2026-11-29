#!/usr/bin/env python3
"""Wiring pins for the stall attribution in the module pass.

The rules themselves are forever/src/host/TbPerfGuardPure.h, exercised by
forever/tools/test_perf_guard_pure.cpp, which this file builds and runs. These pins prove the host half:

  * both keys are read once with the shipped defaults (250 and 5000), 0 turns the feature off, and the
    module's template carries the same values;
  * the marker is a plain-store seqlock (TbPerfGuardPure.h) and the hot path takes no lock and builds no
    string: a line is formatted only where it is logged;
  * every bot update starts a StepScope, and the phases name the work: session/login, master-away, entry,
    think, errands, engine (values, triggers, check, action), pathfind, travel, movement;
  * the watchdog is a module-owned thread started before the update loop and joined on shutdown, reads only
    the published mark, and re-reads its threshold on a config reload;
  * the manual page and the template name both lines and both keys.

Run: python3 -m unittest forever/tools/test_perf_guard_wiring.py
"""
import os
import pathlib
import re
import shutil
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]

GUARD_CPP = ROOT / "forever/src/host/TbPerfGuard.cpp"
GUARD_H = ROOT / "forever/src/host/TbPerfGuard.h"
PURE_H = ROOT / "forever/src/host/TbPerfGuardPure.h"
TEST_CPP = ROOT / "forever/tools/test_perf_guard_pure.cpp"
SCRIPTS = ROOT / "forever/src/TbScripts.cpp"
BOTMGR = ROOT / "forever/src/TbBotMgr.cpp"
SESSION = ROOT / "forever/src/TbBotSession.cpp"
ENGINE = ROOT / "ai/playerbot/strategy/Engine.cpp"
ENGINE_TICK = ROOT / "forever/src/host/TbEngineBrain.cpp"
WORLDPOS = ROOT / "ai/playerbot/WorldPosition.cpp"
TRAVEL = ROOT / "ai/playerbot/TravelNode.cpp"
MOVEMENT = ROOT / "ai/playerbot/strategy/actions/MovementActions.cpp"
TEMPLATE = ROOT / "forever/conf/tortoisebots.conf.dist"
MANUAL = ROOT / "docs/server/settings/performance.md"


def read(path):
    return path.read_text()


def body(text, signature):
    i = text.index(signature)
    depth = 0
    for k in range(text.index("{", i), len(text)):
        if text[k] == "{":
            depth += 1
        elif text[k] == "}":
            depth -= 1
            if depth == 0:
                return text[i:k + 1]
    raise AssertionError(signature)


_pure_run = {}


def setUpModule():
    if shutil.which("g++") is None:
        raise unittest.SkipTest("no g++: the behavioural half is skipped")
    with tempfile.TemporaryDirectory() as tmp:
        binary = os.path.join(tmp, "test_perf_guard_pure")
        built = subprocess.run(["g++", "-std=c++17", "-O1", "-Wall", "-Wextra", "-I", str(ROOT),
                                "-o", binary, str(TEST_CPP)],
                               capture_output=True, text=True)
        if built.returncode != 0:
            raise AssertionError("compile failed:\n" + built.stdout + built.stderr)
        ran = subprocess.run([binary], capture_output=True, text=True)
    _pure_run["code"] = ran.returncode
    _pure_run["out"] = ran.stdout + ran.stderr


class PerfGuardWiring(unittest.TestCase):
    def test_pure_rules_run(self):
        self.assertEqual(_pure_run["code"], 0, _pure_run["out"])
        self.assertIn("RESULT: PASS (test_perf_guard_pure)", _pure_run["out"])
        for name in ("the marker records the step", "the marker clears after the step",
                     "the slow-step rule fires above, rate-limits and stops at 0",
                     "a slow piece of work is named before a later cheap one",
                     "the step's long tail and summed pieces still write one line",
                     "a quick nested call leaves the caller's slow span to be named",
                     "the summed step is labelled as a total, not as the last phase",
                     "a slow nested call names itself and keeps the enclosing span",
                     "a nested pop without a push does not steal the step's span",
                     "closed segments inside a nested scope count toward the enclosing span",
                     "a nested scope's closed segments count toward its own line",
                     "a long step names each slow span it is allowed to",
                     "a rate-limited slow piece keeps the step silent",
                     "the watchdog reports after the threshold, repeats every 5 s and stops at 0"):
            self.assertIn("[PASS] " + name, _pure_run["out"])

    def test_keys_read_and_shipped(self):
        cpp = read(GUARD_CPP)
        self.assertIn('sConfigMgr->GetIntDefault(key, fallback)', cpp)
        load = body(cpp, "void LoadConfig()")
        self.assertIn('ConfigMs("AiPlayerbot.PerfSlowStepMs", 250)', load)
        self.assertIn('ConfigMs("AiPlayerbot.PerfWatchdogMs", 5000)', load)
        self.assertIn("g_slowStepMs.load() != 0 || g_watchdogMs.load() != 0", load)
        self.assertIn("if (!record)", load)
        conf = read(TEMPLATE)
        self.assertIn("\nAiPlayerbot.PerfSlowStepMs = 250\n", conf)
        self.assertIn("\nAiPlayerbot.PerfWatchdogMs = 5000\n", conf)
        self.assertIn("AiPlayerbot.` names although they live in", conf)
        # The code fallback and the shipped template must not drift apart.
        self.assertIn('"AiPlayerbot.PerfSlowStepMs", 250', cpp)
        self.assertIn('"AiPlayerbot.PerfWatchdogMs", 5000', cpp)

    def test_marker_hot_path(self):
        pure = read(PURE_H)
        publish = body(pure, "inline void Publish(Cell& cell")
        self.assertIn("std::atomic_thread_fence", publish)
        self.assertIn("cell.seq.store", publish)
        self.assertNotIn("mutex", publish)
        self.assertNotIn("new ", publish)
        cpp = read(GUARD_CPP)
        work = body(cpp, "void Work(char const* phase")
        self.assertIn("if (!t_inPass || !Recording())", work)   # off/other thread: loads and a return
        self.assertIn("CloseSpan(NowMs());", work)               # the span that ends is named before the new one
        self.assertIn("thread_local bool t_inPass", cpp)         # a background path query never writes the world thread's mark
        self.assertIn("t_inPass = true;", body(cpp, "PassScope::PassScope()"))
        self.assertIn("t_inPass = false;", body(cpp, "PassScope::~PassScope()"))
        self.assertIn("CopyField", work)
        self.assertNotIn("lock", work)
        self.assertNotIn("std::string", work)          # no line is formatted unless it is logged
        self.assertIn("SlowStepTracker g_tracker;", cpp)
        self.assertIn("std::int64_t* g_lastSlowLogMs", cpp)
        close = body(cpp, "void CloseSpan(std::int64_t nowMs)")
        self.assertIn("g_tracker.CloseSpan", close)
        self.assertIn('Line("BOTSLOW", g_mark, ms)', close)
        self.assertNotIn("lock", close)
        scoped = body(cpp, "ScopedStep::ScopedStep(char const* step)")
        self.assertIn("std::memcpy(_step, g_mark.step, kStepLen);", scoped)   # the caller's step is kept
        self.assertIn("SetStepNow(step);", scoped)                           # the name changes without closing the span
        restore = body(cpp, "ScopedStep::~ScopedStep()")
        self.assertIn("SetStepNow(_step);", restore)                         # ... and restored on every return
        self.assertIn("class ScopedStep", read(GUARD_H))
        step = body(cpp, "StepScope::StepScope(")
        self.assertNotIn("lock", step)
        self.assertIn("g_tracker.Begin(", step)
        self.assertIn("g_lastSlowLogMs = &_lastSlowLogMs;", step)
        end = body(cpp, "StepScope::~StepScope()")
        self.assertIn("g_tracker.End(now, _lastSlowLogMs, ms, total)", end)
        self.assertIn("TC_LOG_INFO", end)
        self.assertIn("g_lastSlowLogMs = nullptr;", end)
        # Only the watchdog's wait uses a mutex; the world thread never waits on it.
        self.assertNotIn("g_waitMutex", work)

    def test_candidate_marked_before_its_checks(self):
        engine = read(ENGINE)
        loop = body(engine, "bool Engine::DoNextAction(")
        check = 'TortoiseBots::perfguard::Work("engine", "check"'
        self.assertIn(check, loop)
        # The candidate is marked before its usefulness check: isUseful(), the multipliers and the
        # prerequisites all belong to it, not to the action the loop ran before.
        self.assertLess(loop.index(check), loop.index("action->isUseful()"))
        self.assertIn('"check", actionNode->getName()', loop)
        # One marker per candidate: the old one just before isPossible only split it in two.
        self.assertEqual(loop.count(check), 1)

    def test_names_not_built_when_off(self):
        # getName() returns a std::string by value, so the copy happens before Work() runs. With both keys
        # off every such call must be behind the recording check, or the hot path still pays the copy.
        engine = read(ENGINE)
        for hit in re.finditer(r"perfguard::(?:Work|ScopedWork)\([^;]*getName\(\)", engine):
            prefix = engine[max(0, hit.start() - 140):hit.start()]
            self.assertIn("Recording()", prefix, hit.group(0))
        self.assertIn("inline bool Recording()", read(PURE_H))

    def test_nested_scope_keeps_the_enclosing_span(self):
        cpp = read(GUARD_CPP)
        scoped = body(cpp, "ScopedStep::ScopedStep(char const* step)")
        self.assertIn("g_tracker.Push(", scoped)
        self.assertNotIn("CloseSpan", scoped)      # a nested scope must not cut the enclosing span in two
        restore = body(cpp, "ScopedStep::~ScopedStep()")
        self.assertIn("PopSpan(NowMs());", restore)   # the nested work is named, then the caller resumes
        self.assertIn("g_tracker.Pop(", body(cpp, "void PopSpan(std::int64_t nowMs)"))
        pure = read(PURE_H)
        self.assertIn("bool Push(std::int64_t nowMs)", pure)
        self.assertIn("bool Pop(std::int64_t nowMs", pure)
        self.assertIn("inline Mark TotalMark(", pure)
        end = body(cpp, "StepScope::~StepScope()")
        self.assertIn("TotalMark(g_mark)", end)    # the summed-pieces line is labelled as the step's total, not the last phase
        # An explicit action is a nested scope too: the caller's marker comes back when it returns.
        execute = body(read(ENGINE), "ActionResult Engine::ExecuteAction(")
        self.assertIn("TortoiseBots::perfguard::ScopedWork perfWork(", execute)
        self.assertIn("name.c_str()", execute)

    def test_watchdog_thread(self):
        cpp = read(GUARD_CPP)
        loop = body(cpp, "void WatchdogLoop()")
        self.assertIn("Snapshot(g_cell)", loop)
        self.assertIn("g_passActive.load", loop)
        self.assertIn("g_passStartMs.load", loop)
        self.assertIn('Line("BOTHANG"', loop)
        self.assertIn("rule.ShouldReport", loop)
        # The mark must belong to the pass whose time is reported: one counter bumps on begin and on end.
        self.assertIn("if (passElapsedMs > rule.thresholdMs)", loop)
        self.assertIn("if (g_passEpoch.load(std::memory_order_acquire) != epoch)", loop)
        self.assertLess(loop.index("Snapshot(g_cell)"), loop.index("g_passEpoch.load(std::memory_order_acquire) != epoch"))
        self.assertIn("g_passEpoch.fetch_add(1, std::memory_order_release);", body(cpp, "PassScope::PassScope()"))
        self.assertIn("g_passEpoch.fetch_add(1, std::memory_order_release);", body(cpp, "PassScope::~PassScope()"))
        start = body(cpp, "void Start()")
        self.assertIn("std::thread(WatchdogLoop)", start)
        stop = body(cpp, "void Stop()")
        self.assertIn("g_thread.join()", stop)
        self.assertIn("g_wait.notify_all()", stop)
        scripts = read(SCRIPTS)
        self.assertIn("TortoiseBots::perfguard::Start();", body(scripts, "void OnStartup()"))
        # A startup that fails after the world is up returns from main without OnShutdown: a thread started in
        # OnWorldInitialized would be left joinable and terminate the process at static destruction.
        self.assertNotIn("perfguard::Start()", body(scripts, "void OnWorldInitialized()"))
        self.assertIn("TortoiseBots::perfguard::Stop();", body(scripts, "void OnShutdown()"))
        self.assertIn("TortoiseBots::perfguard::LoadConfig();", body(scripts, "void OnConfigLoad(bool reload)"))

    def test_pass_and_step_wiring(self):
        scripts = read(SCRIPTS)
        update = body(scripts, "void OnBeforeMapsUpdate(uint32 diff)")
        self.assertIn("TortoiseBots::perfguard::PassScope perfPass;", update)
        self.assertIn("BotMgr::Instance().Update(diff);", update)
        self.assertLess(update.index("PassScope perfPass;"), update.index("BotMgr::Instance().Update(diff);"))
        self.assertIn('TortoiseBots::perfguard::Work("pass", "services", "");', update)

        botmgr = read(BOTMGR)
        one = body(botmgr, "auto updateOne = ")
        self.assertIn("perfguard::StepScope perfStep(", one)
        self.assertIn("bot.lastSlowLogMs", one)
        self.assertIn("perfStep.NoteBot(", one)
        for phase in ('Work("master-away", "grace", "")', 'Work("entry", "walk"',
                      'Work("think", "think", "")', 'Work("errands", "tick", "")',
                      'Work("errands", "post", "")'):
            self.assertIn(phase, one)
        self.assertIn("std::int64_t lastSlowLogMs = 0;", read(ROOT / "forever/src/TbBotMgr.h"))

        self.assertIn('perfguard::Work(_loginPending || !GetPlayer() ? "login" : "session", "session", "tick");',
                      read(SESSION))

        engine = read(ENGINE)
        self.assertIn('TortoiseBots::perfguard::Work("engine", "tick", BotStateName(state));', engine)
        self.assertIn('TortoiseBots::perfguard::Work("engine", "values", "");', engine)
        self.assertIn('TortoiseBots::perfguard::Work("engine", "triggers", "");', engine)
        self.assertIn('TortoiseBots::perfguard::Work("engine", "check", actionNode->getName().c_str());', engine)
        execute = body(engine, "bool Engine::ListenAndExecute(Action* action, Event& event)")
        self.assertIn('TortoiseBots::perfguard::Work("engine", "action", action->getName().c_str());', execute)
        self.assertLess(execute.index('perfguard::Work("engine", "action"'), execute.index("Action* prevExecutedAction"))

        tick = body(read(ENGINE_TICK), "void Tick(Brain* brain, uint32 diff)")
        self.assertIn('TortoiseBots::perfguard::Work("engine", "deliver", "");', tick)
        self.assertIn('TortoiseBots::perfguard::Work("engine", "ai", "");', tick)
        self.assertLess(tick.index('perfguard::Work("engine", "ai"'), tick.index("UpdateAI(diff, false)"))

        # Each nested subsystem is a scope: a quick query cannot leave its name behind for the caller.
        self.assertIn('TortoiseBots::perfguard::ScopedStep perfWork("pathfind");',
                      body(read(WORLDPOS), "WorldPosition::getPathStepFrom(const WorldPosition& startPos, std::unique_ptr<PathGenerator>"))
        self.assertIn('TortoiseBots::perfguard::ScopedStep perfWork("travel");',
                      body(read(TRAVEL), "TravelNode::getNodeMap("))
        self.assertIn('TortoiseBots::perfguard::ScopedStep perfWork("travel");',
                      body(read(TRAVEL), "TravelPath TravelNodeMap::getFullPath("))
        self.assertIn('TortoiseBots::perfguard::ScopedStep perfWork("movement");',
                      body(read(MOVEMENT), "bool MovementAction::MoveTo(uint32 mapId"))

    def test_both_builds(self):
        # The guard is compiled in both builds: its TU may not reach a legacy or Turtle header.
        cpp = read(GUARD_CPP) + read(GUARD_H) + read(PURE_H)
        for forbidden in ('playerbot/', "TbCoreGlue", "ai/botpch", "compat/"):
            self.assertNotIn(forbidden, cpp)
        self.assertNotIn("#if defined(TORTOISEBOTS_SLICE1)", read(GUARD_CPP))

    def test_manual_names_the_lines(self):
        manual = read(MANUAL)
        self.assertIn("BOTSLOW", manual)
        self.assertIn("BOTHANG", manual)
        self.assertIn("AiPlayerbot.PerfSlowStepMs", manual)
        self.assertIn("AiPlayerbot.PerfWatchdogMs", manual)


if __name__ == "__main__":
    unittest.main()
