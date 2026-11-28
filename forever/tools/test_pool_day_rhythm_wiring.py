"""Wiring pins for the pool's day rhythm (forever/src/host/pool/TbPoolDayRhythm.*, the scheduler and the shipped keys).

The behaviour is forever/tools/test_pool_day_rhythm_policy.cpp, compiled and run here; the mutation (DAYRHYTHM_MUTATE=1)
drops the departing-bot skip from a temporary copy of the policy and must make case 1 fail.
"""
import os
import pathlib
import shutil
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
TOOLS = ROOT / "forever" / "tools"
POLICY = (ROOT / "ai/playerbot/policy/world/PoolDayRhythmPolicy.h").read_text()
SCHEDULE_POLICY = (ROOT / "ai/playerbot/policy/world/PoolSchedulePolicy.h").read_text()
SCHED = (ROOT / "forever/src/host/pool/TbPoolScheduler.cpp").read_text()
SCHED_H = (ROOT / "forever/src/host/pool/TbPoolScheduler.h").read_text()
DAY_H = (ROOT / "forever/src/host/pool/TbPoolDayRhythm.h").read_text()
DAY = (ROOT / "forever/src/host/pool/TbPoolDayRhythm.cpp").read_text()
MGR_CPP = (ROOT / "forever/src/TbBotMgr.cpp").read_text()
SCRIPTS = (ROOT / "forever/src/TbScripts.cpp").read_text()
CONF = (ROOT / "forever/conf/tortoisebots.conf.dist").read_text()
TEST_CPP = (ROOT / "forever/tools/test_pool_day_rhythm_policy.cpp").read_text()

KEYS = {
    "AiPlayerbot.WorldDayRhythm": "0",
    "AiPlayerbot.WorldDayRhythm.MinOnline": "5",
    "AiPlayerbot.WorldDayRhythm.RampPerMinute": "3",
    "AiPlayerbot.WorldDayRhythm.WalkSeconds": "90",
    "AiPlayerbot.WorldDayRhythm.MaxWalking": "10",
    "AiPlayerbot.WorldDayRhythm.WatchYards": "100",
    "AiPlayerbot.WorldDayRhythm.InnYards": "200",
}
CURVE = "55,45,35,30,30,30,35,45,55,60,65,70,75,75,75,80,85,90,95,100,100,100,90,70"


def func(text, signature):
    """The text of the function whose definition line contains `signature` (up to its closing brace)."""
    i = text.index(signature)
    j = text.index("{", i)
    depth = 0
    for k in range(j, len(text)):
        if text[k] == "{":
            depth += 1
        elif text[k] == "}":
            depth -= 1
            if depth == 0:
                return text[i:k + 1]
    raise AssertionError(signature)


def build_and_run(day_policy, schedule_policy, root, tmp_path):
    (tmp_path / "ai/playerbot/policy/world").mkdir(parents=True, exist_ok=True)
    (tmp_path / "ai/playerbot/policy/world/PoolDayRhythmPolicy.h").write_text(day_policy)
    (tmp_path / "ai/playerbot/policy/world/PoolSchedulePolicy.h").write_text(schedule_policy)
    exe = tmp_path / "test_pool_day_rhythm_policy"
    subprocess.run([shutil.which("g++"), "-std=c++17", "-O1", "-I", str(tmp_path),
                    str(TOOLS / "test_pool_day_rhythm_policy.cpp"), "-o", str(exe)],
                   check=True, capture_output=True, text=True)
    return subprocess.run([str(exe)], capture_output=True, text=True)


class DayRhythmBehaviour(unittest.TestCase):
    def test_the_policy_test_passes(self):
        gxx = shutil.which("g++")
        if not gxx:
            self.skipTest("no g++")
        with tempfile.TemporaryDirectory(prefix="day-rhythm-") as tmp:
            tmp_path = pathlib.Path(tmp)
            exe = tmp_path / "test_pool_day_rhythm_policy"
            subprocess.run([gxx, "-std=c++17", "-O1", "-Wall", "-Wextra", "-I", str(ROOT),
                            str(TOOLS / "test_pool_day_rhythm_policy.cpp"), "-o", str(exe)],
                           check=True, capture_output=True, text=True)
            out = subprocess.run([str(exe)], capture_output=True, text=True)
        self.assertEqual(out.returncode, 0, out.stdout + out.stderr)
        self.assertIn("RESULT: PASS", out.stdout)


@unittest.skipUnless(os.environ.get("DAYRHYTHM_MUTATE") == "1", "set DAYRHYTHM_MUTATE=1 to compile the mutation")
class DayRhythmMutations(unittest.TestCase):
    def test_the_departing_skip_is_what_case_one_checks(self):
        gxx = shutil.which("g++")
        if not gxx:
            self.skipTest("no g++")
        with tempfile.TemporaryDirectory(prefix="day-rhythm-mutate-") as tmp:
            baseline = build_and_run(POLICY, SCHEDULE_POLICY, ROOT, pathlib.Path(tmp))
        self.assertEqual(baseline.returncode, 0, baseline.stdout + baseline.stderr)
        self.assertIn("RESULT: PASS", baseline.stdout)
        mutated = SCHEDULE_POLICY.replace("!bot.departingSinceMs && ", "", 1)
        self.assertNotEqual(mutated, SCHEDULE_POLICY, "the departing skip is gone from the policy")
        with tempfile.TemporaryDirectory(prefix="day-rhythm-mutate-") as tmp:
            out = build_and_run(POLICY, mutated, ROOT, pathlib.Path(tmp))
        self.assertNotEqual(out.returncode, 0, "the mutant was NOT caught:\n" + out.stdout)
        self.assertIn("FAIL", out.stdout)

    def test_the_surplus_rule_is_what_case_twelve_checks(self):
        gxx = shutil.which("g++")
        if not gxx:
            self.skipTest("no g++")
        with tempfile.TemporaryDirectory(prefix="day-rhythm-mutate-") as tmp:
            baseline = build_and_run(POLICY, SCHEDULE_POLICY, ROOT, pathlib.Path(tmp))
        self.assertEqual(baseline.returncode, 0, baseline.stdout + baseline.stderr)
        self.assertIn("RESULT: PASS", baseline.stdout)
        mutated = POLICY.replace("std::min<std::size_t>(walkers.size(), shortfall)", "walkers.size()")
        self.assertNotEqual(mutated, POLICY, "the surplus rule is gone from the policy")
        with tempfile.TemporaryDirectory(prefix="day-rhythm-mutate-") as tmp:
            out = build_and_run(mutated, SCHEDULE_POLICY, ROOT, pathlib.Path(tmp))
        self.assertNotEqual(out.returncode, 0, "the mutant was NOT caught:\n" + out.stdout)
        self.assertIn("FAIL", out.stdout)

    def test_the_shared_budget_is_what_case_thirteen_checks(self):
        gxx = shutil.which("g++")
        if not gxx:
            self.skipTest("no g++")
        with tempfile.TemporaryDirectory(prefix="day-rhythm-mutate-") as tmp:
            baseline = build_and_run(POLICY, SCHEDULE_POLICY, ROOT, pathlib.Path(tmp))
        self.assertEqual(baseline.returncode, 0, baseline.stdout + baseline.stderr)
        self.assertIn("RESULT: PASS", baseline.stdout)
        mutated = SCHEDULE_POLICY.replace(
            "return recent >= kPoolLogoutsPerSecond ? 0u : kPoolLogoutsPerSecond - recent;",
            "return kPoolLogoutsPerSecond;")
        self.assertNotEqual(mutated, SCHEDULE_POLICY, "the budget rule is gone from the policy")
        with tempfile.TemporaryDirectory(prefix="day-rhythm-mutate-") as tmp:
            out = build_and_run(POLICY, mutated, ROOT, pathlib.Path(tmp))
        self.assertNotEqual(out.returncode, 0, "the mutant was NOT caught:\n" + out.stdout)
        self.assertIn("FAIL", out.stdout)

    def test_the_bound_skip_is_what_case_twelve_checks(self):
        gxx = shutil.which("g++")
        if not gxx:
            self.skipTest("no g++")
        with tempfile.TemporaryDirectory(prefix="day-rhythm-mutate-") as tmp:
            baseline = build_and_run(POLICY, SCHEDULE_POLICY, ROOT, pathlib.Path(tmp))
        self.assertEqual(baseline.returncode, 0, baseline.stdout + baseline.stderr)
        self.assertIn("RESULT: PASS", baseline.stdout)
        mutated = POLICY.replace("{ return w.bound; }", "{ return false; }")
        self.assertNotEqual(mutated, POLICY, "the bound skip is gone from the policy")
        with tempfile.TemporaryDirectory(prefix="day-rhythm-mutate-") as tmp:
            out = build_and_run(mutated, SCHEDULE_POLICY, ROOT, pathlib.Path(tmp))
        self.assertNotEqual(out.returncode, 0, "the mutant was NOT caught:\n" + out.stdout)
        self.assertIn("FAIL", out.stdout)

    def test_the_walk_budget_is_what_case_fourteen_checks(self):
        gxx = shutil.which("g++")
        if not gxx:
            self.skipTest("no g++")
        with tempfile.TemporaryDirectory(prefix="day-rhythm-mutate-") as tmp:
            baseline = build_and_run(POLICY, SCHEDULE_POLICY, ROOT, pathlib.Path(tmp))
        self.assertEqual(baseline.returncode, 0, baseline.stdout + baseline.stderr)
        self.assertIn("RESULT: PASS", baseline.stdout)
        mutated = POLICY.replace("return fromTarget && allowance == 0;", "return false;")
        self.assertNotEqual(mutated, POLICY, "the walk budget rule is gone from the policy")
        with tempfile.TemporaryDirectory(prefix="day-rhythm-mutate-") as tmp:
            out = build_and_run(mutated, SCHEDULE_POLICY, ROOT, pathlib.Path(tmp))
        self.assertNotEqual(out.returncode, 0, "the mutant was NOT caught:\n" + out.stdout)
        self.assertIn("FAIL", out.stdout)


    def test_the_shutdown_walk_end_is_what_case_fifteen_checks(self):
        gxx = shutil.which("g++")
        if not gxx:
            self.skipTest("no g++")
        with tempfile.TemporaryDirectory(prefix="day-rhythm-mutate-") as tmp:
            baseline = build_and_run(POLICY, SCHEDULE_POLICY, ROOT, pathlib.Path(tmp))
        self.assertEqual(baseline.returncode, 0, baseline.stdout + baseline.stderr)
        self.assertIn("RESULT: PASS", baseline.stdout)
        mutated = POLICY.replace("(walk->step == DepartureStep::Continue && !shuttingDown)",
                                 "(walk->step == DepartureStep::Continue)")
        self.assertNotEqual(mutated, POLICY, "the shutdown walk end is gone from the policy")
        with tempfile.TemporaryDirectory(prefix="day-rhythm-mutate-") as tmp:
            out = build_and_run(mutated, SCHEDULE_POLICY, ROOT, pathlib.Path(tmp))
        self.assertNotEqual(out.returncode, 0, "the mutant was NOT caught:\n" + out.stdout)
        self.assertIn("FAIL", out.stdout)

    def test_the_returning_slot_is_what_case_sixteen_checks(self):
        gxx = shutil.which("g++")
        if not gxx:
            self.skipTest("no g++")
        with tempfile.TemporaryDirectory(prefix="day-rhythm-mutate-") as tmp:
            baseline = build_and_run(POLICY, SCHEDULE_POLICY, ROOT, pathlib.Path(tmp))
        self.assertEqual(baseline.returncode, 0, baseline.stdout + baseline.stderr)
        self.assertIn("RESULT: PASS", baseline.stdout)
        mutated = POLICY.replace("if (walk.returns)", "if (true)")
        self.assertNotEqual(mutated, POLICY, "the returning walker's slot rule is gone from the policy")
        with tempfile.TemporaryDirectory(prefix="day-rhythm-mutate-") as tmp:
            out = build_and_run(mutated, SCHEDULE_POLICY, ROOT, pathlib.Path(tmp))
        self.assertNotEqual(out.returncode, 0, "the mutant was NOT caught:\n" + out.stdout)
        self.assertIn("FAIL", out.stdout)


class DayRhythmWiring(unittest.TestCase):
    def test_the_pause_gate_holds_a_walking_bot(self):
        gate = func(MGR_CPP, "bool const pauseEngineForErrand")
        self.assertIn("TortoiseBots::pool::dayrhythm::HasActiveDeparture(me)", gate)

    def test_the_config_keys_are_the_shipped_ones(self):
        load = func(SCHED, "void LoadConfig()")
        for key, value in KEYS.items():
            self.assertIn(key, load, key)
            self.assertIn(f"{key} = {value}", CONF, f"{key} is not shipped with {value}")
            if key.endswith((".MaxWalking", ".MinOnline", ".RampPerMinute", ".WalkSeconds", ".WatchYards", ".InnYards")):
                self.assertIn(f'GetIntDefault("{key}", {value})', load, key)
        self.assertIn('GetBoolDefault("AiPlayerbot.WorldDayRhythm", false)', load)
        self.assertIn(f'AiPlayerbot.WorldDayRhythm.Curve = "{CURVE}"', CONF)
        self.assertIn('GetStringDefault("AiPlayerbot.WorldDayRhythm.Curve",', load)
        self.assertIn(CURVE, load)
        # The .dist string and the C++ default curve are the same 24 values.
        self.assertIn(
            "kDayRhythmDefaultCurve = {55,45,35,30,30,30,35,45,55,60,65,70,75,75,75,80,85,90,95,100,100,100,90,70}",
            POLICY)
        dist_curve = [int(v) for v in CURVE.split(",")]
        cpp_curve = [int(v) for v in
                     POLICY.split("kDayRhythmDefaultCurve = {", 1)[1].split("}", 1)[0].split(",")]
        self.assertEqual(dist_curve, cpp_curve)
        # A refused curve falls back to the default and names the key once.
        self.assertIn("ParseDayRhythmCurve", load)
        self.assertIn('LOG_LEVEL_ERROR', load)
        self.assertIn('ParseDayRhythmCurve', POLICY)
        # The block sits right after the pool keys and `.reload config` clears the test pin.
        self.assertIn("--- Pool: day rhythm ---", CONF)
        self.assertIn("PinHour(-1)", load)

    def test_the_rhythm_file_is_core_only(self):
        for banned in ("compat/", "Database", "QueryResult", "PreparedStatement"):
            self.assertNotIn(banned, DAY, f"{banned} in TbPoolDayRhythm.cpp")
        for engine in ("playerbot/PlayerbotAIConfig.h", "botpch_forever.h", "PlayerbotAI.h"):
            self.assertNotIn(engine, DAY)
        self.assertIn("namespace dayrhythm", DAY)
        self.assertIn("namespace dayrhythm", DAY_H)
        for name in ("void Configure(", "DayRhythmSettings const& Settings(", "void LocalHourMinute(",
                     "void PinHour(", "int PinnedHour(", "void BeginPass(", "float NearestRealPlayerYd(",
                     "bool AnyWatcher(", "bool Busy(", "bool BeginDeparture(", "world::DepartureStep TickDeparture(",
                     "void EndDeparture(", "bool HasActiveDeparture(", "std::uint32_t Walking(",
                     "void NoteLogoutPoint(", "bool ArrivalAllowed(", "void Forget("):
            self.assertIn(name, DAY + DAY_H, name)

    def test_the_scheduler_wires_the_rhythm(self):
        load = func(SCHED, "void LoadConfig()")
        self.assertIn("dayrhythm::Configure(", load)
        self.assertIn("s.settings.dayRhythm = ", load)
        self.assertIn("s.baseTarget = ", load)
        # A reload must not throw the ramped effective target back to the day's peak: only the off path (or no live schedule)
        # takes the configured value, and the bare assignment at the top of LoadConfig is gone.
        self.assertEqual(load.count("s.settings.targetOnline = s.baseTarget;"), 1)
        self.assertIn("if (!rhythm.on || !s.running)\n        s.settings.targetOnline = s.baseTarget;", load)
        start = func(SCHED, "SwitchResult Start(")
        self.assertIn("DayRhythmGoal", start)
        self.assertIn("rhythmStartedAtMs", start)
        update = func(SCHED, "bool Update(")
        self.assertIn("Pass(s)", update)
        pass_body = func(SCHED, "bool Pass(")
        self.assertIn("dayrhythm::BeginPass()", pass_body)
        self.assertIn("DayRhythmGoalNow(s)", pass_body)
        self.assertIn("world::DayRhythmRamp(", pass_body)
        self.assertIn("world::DayRhythmPercent(", SCHED)
        self.assertIn("world::DayRhythmGoal(", SCHED)
        self.assertIn("dayrhythm::Busy(player)", func(SCHED, "void Sync("))
        self.assertIn("dayrhythm::ArrivalAllowed(guid)", pass_body)
        self.assertIn("world::DayRhythmStaggeredLengthMs(", pass_body)
        self.assertIn("dayrhythm::BeginDeparture(", pass_body)
        self.assertIn("dayrhythm::TickDeparture(", SCHED)
        self.assertIn("dayrhythm::NoteLogoutPoint(", SCHED)
        self.assertIn("dayrhythm::Walking()", pass_body)
        self.assertIn("departingSinceMs", pass_body)
        self.assertIn('"pool rhythm"', SCHED)
        self.assertIn("dayrhythm::Forget(", SCHED)
        # A corpse or a teleporting bot never begins a walk; the plan's own logout takes it instead.
        begin = func(DAY, "bool BeginDeparture(")
        self.assertIn("world::MayStartDeparture(bot->IsAlive(), bot->IsBeingTeleported())", begin)
        # A walk that only lowered the population is cancelled once the ramped target catches up, before it can log out:
        # one planned pass does the aborts, the cancellations and the ends in the policy's order.
        self.assertIn("WalkDepartures(s, now, shuttingDown)", pass_body)
        self.assertIn("bool const shuttingDown = sWorld->IsShuttingDown();", pass_body)
        self.assertNotIn("s.stopping || !Enabled() || sWorld->IsShuttingDown()", pass_body)
        self.assertIn("DayRhythmCancelledDepartures(", POLICY)
        self.assertIn("world::PlanDayRhythmWalks(", SCHED)
        self.assertIn("world::DayRhythmWalk", SCHED)
        self.assertIn("departureFromTarget", pass_body)
        planned = func(SCHED, "void WalkDepartures(")
        self.assertIn("world::PlanDayRhythmWalks(", planned)
        self.assertIn("world::PoolLogoutAllowance(s.logouts, now)", planned)
        self.assertIn("dayrhythm::TickDeparture(", func(SCHED, "std::vector<world::DayRhythmWalk> WalksOf("))
        # A target-driven walk keeps its cancellation no-slot rule when a master takes it or its session clock runs out.
        walks = func(SCHED, "std::vector<world::DayRhythmWalk> WalksOf(")
        self.assertIn("walk.cancellable = track.departureFromTarget && !bot.bound && bot.phase == world::PoolPhase::Online && !sessionEnded;",
                      walks)
        self.assertIn("walk.returns = player != nullptr && !bot.bound;", walks)
        # A target-driven walk's end shares the pass's 5-per-second logout budget, even when its session clock ran out while it
        # walked, and stays ready when it is spent.
        planner = func(POLICY, "inline DayRhythmWalkPlan PlanDayRhythmWalks(")
        self.assertIn("DayRhythmWalkWaitsForBudget(walk->fromTarget, allowance)", planner)
        # The interrupted walker is back in the pool before the cancellation counts the target's room.
        self.assertLess(planner.index("++inWorld;"), planner.index("DayRhythmCancelledDepartures("))
        # A shutdown ends every walk where it stands, with the reason it began with: no cancellation, and the walks that are
        # still walking become ready instead of being dropped.
        self.assertIn("if (!shuttingDown)\n        plan.cancelled", planner)
        self.assertIn("(walk->step == DepartureStep::Continue && !shuttingDown)", planner)
        self.assertIn("retrying next pass", planned)
        refresh = func(SCHED, "void Refresh(")
        self.assertIn("dayrhythm::Forget(", refresh)
        status = func(SCHED, "std::vector<std::string> Status(")
        self.assertIn('"rhythm=on hour={:02}{} pct={} goal={} effective={} walking={}"', SCHED)
        self.assertIn('line += " " + DayRhythmLine(s);', status)
        self.assertIn("DayRhythmLine(s)", status)
        # `.tb pool rhythm [hour <0-23|off>]`
        table = SCRIPTS[SCRIPTS.index("static ChatCommandTable poolTable"):]
        table = table[:table.index("};")]
        self.assertRegex(table, r'\{ +"rhythm", +HandlePoolRhythm, +rbac::RBAC_PERM_COMMAND_GM, +Console::Yes +\}')
        handler = func(SCRIPTS, "static bool HandlePoolRhythm(")
        self.assertIn("PoolScheduler::RhythmStatus()", handler)
        self.assertIn("PoolScheduler::SetRhythmHour(", handler)
        self.assertIn("the day rhythm is off (AiPlayerbot.WorldDayRhythm = 0)", SCHED)
        self.assertIn("SetRhythmHour(Lower(words[1]))", handler)
        self.assertIn("RhythmStatus()", SCHED)
        self.assertIn("SetRhythmHour(", SCHED)
        # The stub build answers like its siblings.
        off = SCHED[SCHED.index("#else"):]
        self.assertIn("the bot engine is not built in", off)

    def test_the_shutdown_countdown_drains_the_pool(self):
        # A long countdown (a restart warning) keeps the pool playing: the drain starts in the pass only when the time left is
        # what the bots in the world need at the ordinary rate. A cancelled shutdown puts the schedule back; the teardown
        # stays the fallback for a countdown too short (or none at all).
        self.assertIn("void ShutdownInitiated();", SCHED_H)
        self.assertIn("void ShutdownCancelled();", SCHED_H)
        self.assertIn("void OnShutdownInitiate(ShutdownExitCode", SCRIPTS)
        initiate = func(SCRIPTS, "void OnShutdownInitiate(ShutdownExitCode")
        self.assertIn("PoolScheduler::ShutdownInitiated()", initiate)
        self.assertIn("void OnShutdownCancel()", SCRIPTS)
        cancel = func(SCRIPTS, "void OnShutdownCancel()")
        self.assertIn("PoolScheduler::ShutdownCancelled()", cancel)
        initiated = func(SCHED, "void ShutdownInitiated()")
        self.assertIn("s.shutdownPending = true;", initiated)
        self.assertIn("s.shutdownWasRunning = s.running;", initiated)
        # The drain is the ordinary pass, started from the countdown's time left, so it spends the same five-per-second
        # budget and says why the bots left.
        maybe = func(SCHED, "void MaybeStartShutdownDrain(")
        self.assertIn("sWorld->GetShutDownTimeLeft()", maybe)
        self.assertIn("world::PoolShutdownDrainSeconds(left)", maybe)
        self.assertIn("s.running = false;", maybe)
        self.assertIn("s.stopping = true;", maybe)
        pass_body = func(SCHED, "bool Pass(")
        self.assertIn("MaybeStartShutdownDrain(s);", pass_body)
        self.assertIn("in.stopping = s.stopping;", pass_body)
        self.assertIn('s.shutdownDrain ? "server shutdown"', pass_body)
        cancelled = func(SCHED, "void ShutdownCancelled()")
        self.assertIn("bool const drained = s.shutdownDrain;", cancelled)
        self.assertIn("if (!drained || !resume)", cancelled)
        self.assertIn("s.running = true;", cancelled)
        self.assertIn("s.stopping = false;", cancelled)
        self.assertIn("PoolShutdownDrainSeconds", SCHEDULE_POLICY)
        shutdown = func(SCRIPTS, "void OnShutdown()")
        self.assertIn('BotMgr::Instance().LogoutAll("server shutdown")', shutdown)

    def test_a_grouped_bot_is_never_taken_by_the_rhythm(self):
        # A player's group is the host's `busy` fact, beside the trader, instance, queue, flight and errand cases.
        busy = func(DAY, "bool Busy(")
        self.assertIn("bot->GetGroup() || bot->GetTrader()", busy)
        self.assertIn("dayrhythm::Busy(player)", func(SCHED, "void Sync("))
        # A walk interrupted by the group aborts (the slot goes back to the pool), and the pass skips a busy bot both at its
        # session's end and in a lowered target.
        self.assertIn("Busy(bot)", func(DAY, "world::DepartureStep TickDeparture("))
        plan = func(SCHEDULE_POLICY, "inline PoolPass PlanPoolPass(")
        self.assertEqual(plan.count("if (settings.dayRhythm && bot.busy)"), 2)

    def test_the_policy_has_the_new_fields_and_rules(self):
        for text in ("bool busy = false;", "std::int64_t departingSinceMs = 0;", "bool dayRhythm = false;"):
            self.assertIn(text, SCHEDULE_POLICY)
        plan = func(SCHEDULE_POLICY, "inline PoolPass PlanPoolPass(")
        self.assertIn("!bot.departingSinceMs", plan)
        self.assertIn("bot.busy", plan)
        self.assertIn("PoolOldestEndFirstPtr", plan)
        self.assertIn("PoolNewestSessionFirstPtr", plan)
        # The pure decisions the spec names.
        for name in ("ParseDayRhythmCurve", "DayRhythmPercent", "DayRhythmGoal", "DayRhythmRamp",
                     "DayRhythmStaggeredLengthMs", "ChooseDeparture", "StepDeparture", "ArrivalAllowed",
                     "PickHidePoint", "kDayRhythmDefaultCurve", "kDayRhythmStaggerWindowMs",
                     "MayStartDeparture", "DayRhythmCancelledDepartures", "DayRhythmWalkWaitsForBudget",
                     "DayRhythmWalk", "DayRhythmWalkPlan", "PlanDayRhythmWalks"):
            self.assertIn(name, POLICY, name)
        self.assertIn('#include "PoolSchedulePolicy.h"', POLICY)
        self.assertIn("PoolLogoutAllowance(recentLogouts, in.nowMs)", plan)

    def test_the_docs_carry_the_rhythm(self):
        pool_doc = (ROOT / "docs/server/bot-pool.md").read_text()
        world_doc = (ROOT / "docs/server/settings/world-population.md").read_text()
        admin = (ROOT / "docs/server/admin-commands.md").read_text()
        living = (ROOT / "docs/world/living-world.md").read_text()
        config = (ROOT / "docs/server/configuration.md").read_text()
        host_api = (ROOT / "docs/developers/host-api.md").read_text()
        changelog = (ROOT / "CHANGELOG.md").read_text()
        self.assertIn("### Day rhythm", pool_doc)
        self.assertIn("## Day rhythm", world_doc)
        self.assertIn("AiPlayerbot.WorldDayRhythm", world_doc)
        self.assertIn(".tb pool rhythm", admin)
        self.assertIn("WorldDayRhythm", living)
        self.assertIn("WorldDayRhythm", config)
        self.assertIn("dayrhythm", host_api)
        self.assertIn("day rhythm", changelog.lower())

    def test_a_stopped_pool_takes_a_new_population_target_directly(self):
        population = func(SCHED, "SwitchResult SetPopulation(")
        self.assertIn("if (!s.settings.dayRhythm || !s.running)", population)


if __name__ == "__main__":
    unittest.main()
