"""Wiring pins for round R2 (SPEC-tbf-303-av-and-random-bg.md): Alterac Valley tactics behind TortoiseBots.Bg.Av.Tactics.

The core calls cannot run without a server, so these pin them in the source; each assertion fails on the tree before R2.

 1 `Tactics = 0` reaches no act: the AV tick clears any stale leash point and returns before moving or clicking, the queue's
   call is inside its own switch and match-status branch, and the code fallback is the template's 0
 2 the only movement and the only game object use of forever/src/host/bg/ are the shared objective layer's (BG3 reuses it), and a
   click goes through `UseGameObject`, never a hand-built packet
 3 the sixty NodeWorldStates ids of BgIds.h are the pinned core's own rows, in its column order
 4 no float literal in forever/src/host/bg/ or ai/playerbot/policy/bg/ except the named constants of BgLimits.h
 5 the tick is called from TickInside after the death handling and before the leave decision, for a live bot only
 6 a bound bot is asked through the bot manager and the policy answers it None (no objective)
 7 the fifteen node states come from WorldStateMgr::GetValue over the pinned table, decoded by the pure policy (no id typed in
   the host), and the points come from R1's loaded map (the map must be loaded, enabled and complete)
 8 the shared layer writes the "bg objective" leash key BG2 reads
 9 the role and Snowfall splits are the pure policy's, read off the bot's guid counter
10 a hold that does not flip ends at the core's five-minute capture window, per bot
11 the pure policy test compiles and passes (the rule cases run in this file, not by hand)
12 each side walks to the other side's general (the map's loaded array order pinned)
13 an objective walk is a route the layer computed with the core's path search and launched itself, and only a complete route
   on the terrain is walked; an objective with no such route drops its leash and backs off instead of walking a straight line
14 a step that launches no walk retires the walk this layer started for the objective it had before, and a refused route is
   reported to the map layer, which skips that node in the step for its own wait

AV_MUTATE=1 runs the same checks against mutated text and expects each to fail.
"""
import os
import pathlib
import re
import shutil
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
HOST = ROOT / "forever/src/host/bg"
POLICY = ROOT / "ai/playerbot/policy/bg"
CONF = ROOT / "forever/conf/tortoisebots.conf.dist"
PIN = (ROOT / "forever/PINNED_CORE").read_text().strip()

QUEUE = "forever/src/host/bg/TbBgQueue.cpp"
QUEUE_H = "forever/src/host/bg/TbBgQueue.h"
AV = "forever/src/host/bg/TbBgAv.cpp"
AV_H = "forever/src/host/bg/TbBgAv.h"
OBJECTIVE = "forever/src/host/bg/TbBgObjective.cpp"
OBJECTIVE_H = "forever/src/host/bg/TbBgObjective.h"
IDS = "ai/playerbot/policy/bg/BgIds.h"
LIMITS = "ai/playerbot/policy/bg/BgLimits.h"
PAV = "ai/playerbot/policy/bg/AvObjectivePolicy.h"
PMOVE = "ai/playerbot/policy/bg/BgObjectiveMove.h"


def read(path, override=None):
    return override if override is not None else path.read_text()


def sources(overrides=None):
    overrides = overrides or {}
    out = {}
    for path in sorted(HOST.glob("*.cpp")) + sorted(HOST.glob("*.h")) + sorted(POLICY.glob("*.h")):
        rel = path.relative_to(ROOT).as_posix()
        out[rel] = read(path, overrides.get(rel))
    return out


# ---- the checks, each a function of the source texts so the mutations reuse them ----

def check_off_touches_nothing(src, conf):
    text = src[QUEUE]
    guard = re.search(
        r"if \(!track\.leaving && player->IsAlive\(\) && \(status == STATUS_WAIT_JOIN \|\| status == STATUS_IN_PROGRESS\)\)\s*"
        r"\{\s*TickAvTactics\(player, now\);", text)
    assert guard, "the AV tick runs only for a live bot before or inside its match, and not after a leave was sent"
    for needle in ("STATUS_WAIT_JOIN", "STATUS_IN_PROGRESS"):
        assert needle in guard.group(0), f"the tick's branch must name {needle}"
    assert 'GetIntDefault("TortoiseBots.Bg.Av.Tactics", 1)' in text, "the code fallback is the template's 1"
    assert re.search(r"^TortoiseBots\.Bg\.Av\.Tactics = 1$", conf, re.M), "the template ships Tactics = 1"
    av = src[AV]
    assert "if (!AvTactics()" in av, "the AV layer asks the switch itself"
    assert "ClearBgObjective(player);" in av, "a switch turned off mid-match clears the leash point"
    assert av.index("if (!AvTactics()") < av.index("ApplyBgObjective("), "the switch is checked before any act"


def check_one_shared_layer(src):
    obj = src[OBJECTIVE]
    assert '#include "host/TbGameObjectUse.h"' in obj, "the shared layer uses a game object through the host helper"
    assert "UseGameObject(" in obj, "the shared layer clicks through UseGameObject"
    # The AV driver asks for a step; it never moves or uses a game object itself.
    for rel in (AV, AV_H):
        assert "MovePoint(" not in src[rel], f"{rel} moves a bot instead of asking the shared layer"
        assert "UseGameObject(" not in src[rel], f"{rel} uses a game object instead of asking the shared layer"
    assert "ApplyBgObjective(player, step)" in src[AV], "the AV driver takes its step through the shared layer"
    for rel, text in src.items():
        if rel.startswith("forever/src/host/bg/") and rel != OBJECTIVE:
            assert "UseGameObject(" not in text, f"{rel} uses a game object outside the shared layer"
    for forbidden in ("HandleGameObjectUseOpcode", "GameObjUse", "CMSG_GAME_OBJ_USE"):
        assert forbidden not in obj, f"the layer builds its own use packet ({forbidden}) instead of UseGameObject"
        assert forbidden not in src[AV], f"the AV layer builds its own use packet ({forbidden})"
    assert "tbhost::UseGameObject" in obj


FLOAT = re.compile(r"(?<![\w.])\d+\.\d+(?:[eE][+-]?\d+)?f?")
NAMED_FLOAT = re.compile(r"inline constexpr float k[A-Za-z0-9_]+ = \d+\.\d+f;")


def check_no_float_literal(src):
    for rel, text in src.items():
        if rel.endswith("BgLimits.h"):
            for line in text.splitlines():
                if FLOAT.search(line):
                    assert NAMED_FLOAT.search(line.strip()), f"float literal not a named constant in {rel}: {line.strip()}"
            continue
        for number, line in enumerate(text.splitlines(), 1):
            assert not FLOAT.search(line), f"float literal in {rel}:{number}: {line.strip()}"


def core_text(relative):
    """The file at the pin, from any readable core checkout (the FOREVER_CORE environment variable, or a checkout next to the home directory named after the pin)."""
    candidates = []
    if os.environ.get("FOREVER_CORE"):
        candidates.append(pathlib.Path(os.environ["FOREVER_CORE"]))
    candidates.append(pathlib.Path.home() / "ForeverCore")
    candidates.append(pathlib.Path.home() / f"ForeverCore-{PIN[:9]}")
    for core in candidates:
        if not (core / ".git").exists() and not (core / "src").exists():
            continue
        run = subprocess.run(["git", "-C", str(core), "show", f"{PIN}:src/server/{relative}"],
                             capture_output=True, text=True)
        if run.returncode == 0:
            return run.stdout
    return None


def check_node_world_states(src):
    ids = src[IDS]
    table = re.search(r"kAvNodeWorldStates\[kAvNodeCount\]\[4\]\s*=\s*\{(.*?)\n\};", ids, re.S)
    assert table, "BgIds.h has no kAvNodeWorldStates table"
    rows = re.findall(r"\{\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*\}", table.group(1))
    assert len(rows) == 15, f"the table has 15 rows, not {len(rows)}"
    mine = [[int(value) for value in row] for row in rows]

    script = core_text("scripts/Battlegrounds/AlteracValley/battleground_alterac_valley.cpp")
    if script is None:
        raise unittest.SkipTest(f"no core checkout at the pin {PIN[:9]} (set FOREVER_CORE)")
    core_table = re.search(r"NodeWorldStates\s*=\s*\{\s*\{(.*?)\}\s*\};", script, re.S)
    assert core_table, "the pinned core has no NodeWorldStates table"
    core_rows = re.findall(r"\{\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*\}", core_table.group(1))
    core = [[int(value) for value in row] for row in core_rows]
    assert mine == core, f"kAvNodeWorldStates {mine} != the core's rows {core}"
    order = "alliance assaulted, alliance controlled, horde assaulted, horde controlled"
    assert order in script, "the core's column order changed: re-read AvObjectivePolicy's decode"
    assert order in ids, "BgIds.h must state the column order it copies"


def check_tick_place(src):
    text = src[QUEUE]
    death = text.index("SpiritHealer(player, track, now);")
    tick = text.index("TickAvTactics(player, now);")
    leave = text.index("BgLeaveAction const action = BgLeaveDecision(")
    assert death < tick < leave, "the AV tick runs after the death handling and before the leave decision"


def check_bound_bot(src):
    av = src[AV]
    assert "BotMgr::Instance().IsFreeBot(" in av, "the AV layer asks the bot manager whether the bot is bound"
    assert re.search(r"facts\.bound\s*=\s*!BotMgr::Instance\(\)\.IsFreeBot\(", av), "the policy's bound fact is the bot manager's answer"
    policy = src[PAV]
    assert "if (facts.bound)" in policy, "the policy answers a bound bot no objective"
    none = policy.index("if (facts.bound)")
    assert policy.index("return AvObjective();", none) > none, "a bound bot's objective is None"


def check_facts_from_the_world(src):
    av = src[AV]
    assert "WorldStateMgr::GetValue(kAvNodeWorldStates[node][column], map)" in av, \
        "the node states are read from the core's world state manager over the pinned table"
    assert "AvDecodeNodes(values)" in av, "the decode is the pure policy's"
    # No world state id typed in the host: every read goes through the table.
    world_states = {str(value) for row in re.findall(r"\{\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*\}", src[IDS])
                    for value in row}
    for number in re.findall(r"\b(\d{4})\b", av):
        assert number not in world_states, f"TbBgAv.cpp types a node world state ({number}) instead of reading the table"
    assert "BgMapByMapId(kAvMapId)" in av and "map->offWhy.empty()" in av, "the map's points are the loaded R1 data, or off"
    assert "map->avNodes[" in av and "map->generals[" in av, "the points come from R1's loaded spawn data"
    assert "AvDefends(guid)" in av and "AvSnowfallFirst(guid)" in av, "the role and Snowfall splits are the pure policy's"
    assert "player->GetGUID().GetCounter()" in av, "the splits read the bot's own guid counter"


def check_public_linkage(src):
    """A function another file calls must not be defined in an unnamed namespace: the header's declaration would stay undefined."""
    text = src[QUEUE]
    for pattern in (r"^bool AvTactics\(\)\s*\{", r"^void LogObjectiveEvent\([^\n]*\)\s*\{"):
        match = re.search(pattern, text, re.M)
        assert match, f"no definition matches {pattern} in TbBgQueue.cpp"
        before = text[:match.start()]
        opened = max((m.start() for m in re.finditer(r"^namespace\s*$", before, re.M)), default=-1)
        closed = max((m.start() for m in re.finditer(r"^\} // namespace\s*$", before, re.M)), default=-1)
        assert closed > opened, f"{pattern} is defined inside an unnamed namespace: its caller cannot link"


def check_general_sides(src):
    # TbBgMapData stores [0] Vanndar and [1] Drek'Thar; the policy must attack the other side's index (the Alliance Drek'Thar
    # 11946, the Horde Vanndar 11948; both ids are pinned to the core by the round's own wiring).
    data = src["forever/src/host/bg/TbBgMapData.cpp"]
    assert "data.id == kAvVanndar ? 0 : (data.id == kAvDrekThar ? 1 : -1)" in data, \
        "the generals' array order is Vanndar 0, Drek'Thar 1"
    policy = src[PAV]
    assert "side == BgSide::Alliance ? 1 : 0" in policy, "each side attacks the other side's general"


def check_hold_window(src):
    av = src[AV]
    assert "entry.assaultedSinceMs[index] = now;" in av, "the assault clock starts on the first assault tick"
    assert "facts.holdExpired[index] = instance.assaultedSinceMs[index] != 0 &&" in av, \
        "the window is the core's capture time, per instance and node"
    assert "now - instance.assaultedSinceMs[index] >= kAvAssaultHoldMs" in av, "the window is five minutes"
    policy = src[PAV]
    assert "kAvAssaultHoldMs = 300000" in policy, "the capture window is five minutes in milliseconds"
    assert "if (facts.holdExpired[std::size_t(node)])" in policy, "the policy drops only the expired node"


def check_leash_key(src):
    obj = src[OBJECTIVE]
    assert '"bg objective"' in obj, 'the shared layer writes the "bg objective" position BG2\'s leash reads'
    assert "positions[kObjectiveKey]" in obj, "the objective is written under the leash key"


def check_world_state_scoping(src):
    av = src[AV]
    tick = av[av.index("void TickAvTactics("):]
    assert "WorldStateMgr::GetWorldStateTemplate(" in av, \
        "AV tactics must validate world-state templates before calling WorldStateMgr::GetValue"
    assert "AvFirstUnscopedNodeWorldState(" in av, "all 60 AV node world states must be checked through the policy helper"
    assert "MapIds.contains(kAvMapId)" in av, "each AV node world state template must be scoped to map 30"
    assert "AvNodeWorldStatesScoped()" in av and "TC_LOG_ERROR(" in av, \
        "unscoped or missing world-state templates must log a diagnostic and disable tactics"
    assert "if (!AvNodeWorldStatesScoped())" in tick, "TickAvTactics must gate on template scoping"
    assert tick.index("if (!AvNodeWorldStatesScoped())") < tick.index("NodesOf("), \
        "template validation must run before reading world states"
    assert "lane.instanceId != battleground->GetInstanceID()" in av, \
        "per-bot Lane state must reset when entering a different AV instance"


def check_banner_approach_and_retries(src):
    obj = src[OBJECTIVE]
    assert "NearestNodeBanner(" in obj and "approachBanner = true;" in obj, \
        "ApplyBgObjective must approach the live banner when UseGameObject rejects"
    assert "BgStepWantsMove(atTarget, bot->IsInCombat(), step.movesInCombat, approachBanner," in obj, \
        "the step's move gate takes the banner approach and the step's combat flag"
    assert "(approachBanner || distanceYd > kAvObjectiveMoveYd)" in src[PMOVE], \
        "banner approach must continue past the static node cutoff until UseGameObject accepts"
    assert "banner->GetPositionX()" in obj and "banner->GetPositionY()" in obj and "banner->GetPositionZ()" in obj, \
        "banner approach must target the live banner coordinates, not the static node point"
    av = src[AV]
    assert "AvPrepareClickFacts(" in av and "AvRecordClickAttempt(" in av, \
        "TbBgAv must track click attempts and require a node-state change to confirm"
    assert av.index("AvPrepareClickFacts(") < av.index("AvChooseObjective(") < av.index("AvRecordClickAttempt("), \
        "click facts must be prepared before choosing and updated after applying"


def check_checked_walk(src):
    obj = src[OBJECTIVE]
    assert '#include "MoveSplineInit.h"' in obj and '#include "PathGenerator.h"' in obj, \
        "the shared layer computes and launches its own route"
    assert "PathGenerator path(bot);" in obj, "the route is searched for the bot that walks it"
    assert "path.CalculatePath(target.x, target.y, target.z, false)" in obj, \
        "the route is searched before the walk starts"
    assert "path.GetPathType() == PATHFIND_NORMAL" in obj, \
        "only a complete route on the terrain is walked: no straight-line fallback, no shortcut or partial route"
    assert "MovebyPath(route)" in obj and "init.Launch()" in obj, \
        "the route the search completed is the one the bot walks"
    assert "MovePoint(" not in obj, \
        "a point move falls back to a direct line when the path search fails, so the layer must not submit one"
    assert "state.routeFailed = true;" in obj and "kAvObjectiveRouteRetryMs" in obj, \
        "an objective with no walkable route backs off instead of running the same search every tick"
    assert "RouteBackedOff(*state, target, now)" in obj and "return false;" in obj, \
        "a backed-off objective starts no walk"


def check_step_owns_its_walk(src):
    obj = src[OBJECTIVE]
    assert "bool const atTarget = Distance3d(bot, moveTarget) <= kMoveSampleYd;" in obj, \
        "a point the bot already stands at starts no route: a zero-length one would stop whatever movement it has"
    assert "WalkStart::Arrived" in obj and "(route.back() - route.front()).squaredLength() <= kMoveSampleYd * kMoveSampleYd" in obj, \
        "a route that ends where it starts is not launched, so the core never ends another layer's spline for it"
    assert "BgStepEndsOtherWalk(acted, routeRefused," in obj and "walkToStepYd > kAvObjectiveMoveYd" in src[PMOVE], \
        "a step that needs no walk retires the walk this layer started for the objective it had before"
    assert "step.result->routeRefused = routeRefused;" in obj, \
        "the step reports that the objective has no walkable route, so the selector can take another one"
    av = src[AV]
    assert "facts.routeBlocked[index] = " in av and "kAvObjectiveRouteBlockMs" in av, \
        "the AV facts tell the step which nodes have no walkable route, for the host's block wait"
    assert "stepResult.routeRefused" in av and "lane.routeRefusedAtMs[std::size_t(objective.node)] = now;" in av, \
        "a refused objective route is remembered per bot and node"
    policy = src[PAV]
    assert "if (AvOursHeld(state, facts.side) || facts.routeBlocked[std::size_t(node)])" in policy, \
        "the attacker's list skips a node with no walkable route"
    assert "!facts.routeBlocked[3]" in policy, "the Snowfall step is skipped too when its route is refused"


def check_av_move_cancel_on_disable(src):
    obj = src[OBJECTIVE]
    assert "void ClearObjectiveMove(" in obj and "bool RouteBackedOff(" in obj, \
        "ClearObjectiveMove must be its own function ahead of the route back-off"
    clear_move = obj[obj.index("void ClearObjectiveMove("):obj.index("bool RouteBackedOff(")]
    clear = obj[obj.index("void ClearBgObjective("):obj.index("bool ApplyBgObjective(")]
    assert "ClearObjectiveMove(bot);" in clear, "ClearBgObjective must cancel AV-owned movement"
    assert "StopObjectiveWalk(bot, found->second);" in clear_move, \
        "ClearObjectiveMove must stop the walk while its record still names the spline"
    assert "GetId() == state.splineId" in obj and "!bot->movespline->Finalized()" in obj, \
        "only the spline this layer launched counts as its walk, so unrelated movement is preserved"
    assert "bot->StopMoving()" in obj, "stopping an AV walk must stop the bot"
    queue = src[QUEUE]
    load = queue[queue.index("void LoadConfig()"):queue.index("bool Enabled()")]
    assert "wasAvTactics && !s.avTactics" in load and "ClearBgObjective(" in load, \
        "disabling TortoiseBots.Bg.Av.Tactics on reload must cancel active AV objective movement"


def check_refused_route(src):
    obj = src[OBJECTIVE]
    header = src[OBJECTIVE_H]
    assert "WalkStart StartObjectiveMove(" in obj and "Movement::MoveSplineInit init(bot);" in obj, \
        "the shared layer starts and launches its own walk"
    assert "bool ApplyBgObjective(" in obj and "    else\n        WriteObjective(" in obj and "if (refused)" in obj, \
        "ApplyBgObjective decides the leash before it publishes it"
    assert "inline constexpr bool BgStepKeepsObjectiveWalk(" in header, \
        "a step that cannot walk to its own point decides whether another objective's walk stays"
    assert "dx * dx + dy * dy > kAvObjectiveMoveYd * kAvObjectiveMoveYd" in header, \
        "only a walk to a different point (beyond the walk tolerance) is kept"
    assert "void RefuseObjectiveMove(" in obj, "a refused objective is handled in one place"
    refuse = obj[obj.index("void RefuseObjectiveMove("):obj.index("WalkStart StartObjectiveMove(")]
    assert "BgStepKeepsObjectiveWalk(IsObjectiveWalkActive(bot, state), state.target, target)" in refuse, \
        "a refused route keeps the walk this layer started to another objective"
    assert "WriteObjective(bot, state.target);" in refuse, \
        "the kept walk's own point stays the leash"
    assert "StopObjectiveWalk(bot, state);" in refuse, \
        "a rejected route must stop the walk to the objective it replaces, while the record still names that spline"
    assert "ClearLeash(bot);" in refuse, \
        "an objective with no walkable route must not stay published as the combat leash"
    assert "state.routeFailed = true;" in refuse and "kAvObjectiveRouteRetryMs" in obj, \
        "a refused objective backs off instead of being retried every tick"
    start = obj[obj.index("WalkStart StartObjectiveMove("):]
    no_route = start[start.index("if (!routed)"):start.index("Movement::MoveSplineInit init(bot);")]
    assert "RefuseObjectiveMove(bot, state, target, now);" in no_route, \
        "a route the path search did not complete refuses the walk"
    assert "if (!init.Launch())" in start, "a launch the core refused must not be recorded as this layer's walk"
    assert start.index("if (!init.Launch())") < start.index("state.splineId = bot->movespline"), \
        "the spline id is recorded only after the core accepted the launch, so another layer's spline is never claimed"
    launch_refused = start[start.index("if (!init.Launch())"):start.index("state.routeFailed = false;")]
    assert "RefuseObjectiveMove(bot, state, target, now);" in launch_refused, \
        "a refused launch keeps no walk and no leash, like a missing route"
    apply = obj[obj.index("bool ApplyBgObjective("):]
    backed_off = apply[apply.index("if (refused)"):apply.index("    else\n        WriteObjective(")]
    assert "BgStepKeepsObjectiveWalk(IsObjectiveWalkActive(bot, *state), state->target, moveTarget)" in backed_off, \
        "a backed-off objective keeps the walk to another objective too"
    assert "StopObjectiveWalk(bot, *refusedState);" in backed_off and "ClearLeash(bot);" in backed_off, \
        "a backed-off objective that owns the walk stops it and keeps no leash until a route exists"
    assert "bool const refused = wantsMove && state && RouteBackedOff(" in apply, \
        "the leash decision is the route back-off's answer for the target the step walks to"


class BgAvWiring(unittest.TestCase):
    def test_off_touches_nothing(self):
        check_off_touches_nothing(sources(), CONF.read_text())

    def test_one_shared_objective_layer(self):
        check_one_shared_layer(sources())

    def test_node_world_states_match_the_pinned_core(self):
        check_node_world_states(sources())

    def test_no_float_literal(self):
        check_no_float_literal(sources())

    def test_tick_place(self):
        check_tick_place(sources())

    def test_bound_bot_has_no_objective(self):
        check_bound_bot(sources())

    def test_facts_come_from_the_world(self):
        check_facts_from_the_world(sources())

    def test_leash_key(self):
        check_leash_key(sources())

    def test_hold_window(self):
        check_hold_window(sources())

    def test_general_sides(self):
        check_general_sides(sources())

    def test_objective_rules(self):
        if shutil.which("g++") is None:
            self.skipTest("no g++")
        source = ROOT / "forever/tools/test_bg_av_objective_policy.cpp"
        with tempfile.TemporaryDirectory() as tmp:
            exe = pathlib.Path(tmp) / "test_bg_av_objective_policy"
            build = subprocess.run(
                ["g++", "-std=c++17", "-O1", "-Wall", "-Wextra", "-I", str(ROOT),
                 "-I", str(ROOT / "forever" / "src"), str(source), "-o", str(exe)],
                capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stderr)
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
            self.assertIn("0 failed", run.stdout)

    def test_crowd_controlled_carrier_does_not_walk(self):
        if shutil.which("g++") is None:
            self.skipTest("no g++")
        source = ROOT / "forever/tools/test_bg_objective_walk.cpp"
        fakes = ROOT / "forever/tools/bg_objective_fakes"
        with tempfile.TemporaryDirectory() as tmp:
            exe = pathlib.Path(tmp) / "test_bg_objective_walk"
            build = subprocess.run(
                ["g++", "-std=c++17", "-O1", "-Wall", "-Wextra", "-I", str(fakes), "-I", str(ROOT),
                 "-I", str(ROOT / "forever" / "src"), str(source),
                 str(ROOT / "forever" / "src" / "host" / "bg" / "TbBgObjective.cpp"),
                 str(fakes / "bg_objective_fakes.cpp"), "-o", str(exe)],
                capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stderr)
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
            self.assertIn("0 failed", run.stdout)

    def test_exported_functions_have_external_linkage(self):
        check_public_linkage(sources())

    def test_world_state_scoping(self):
        check_world_state_scoping(sources())

    def test_banner_approach_and_retries(self):
        check_banner_approach_and_retries(sources())

    def test_checked_walk(self):
        check_checked_walk(sources())

    def test_refused_route(self):
        check_refused_route(sources())

    def test_step_owns_its_walk(self):
        check_step_owns_its_walk(sources())

    def test_av_move_cancel_on_disable(self):
        check_av_move_cancel_on_disable(sources())

    def test_no_core_file_touched(self):
        check_core_untouched()


def check_core_untouched():
    # The base the PR is read against: tbf/dev when the branch is ported on it, else tbf/main.
    base = "tbf/dev" if subprocess.run(["git", "-C", str(ROOT), "rev-parse", "-q", "--verify", "tbf/dev"],
                                       capture_output=True).returncode == 0 else "tbf/main"
    run = subprocess.run(["git", "-C", str(ROOT), "diff", "--name-only", f"{base}...HEAD"], capture_output=True, text=True)
    if run.returncode != 0:
        raise unittest.SkipTest("git cannot name the base")
    touched = [line for line in run.stdout.splitlines() if line.startswith("src/server/")]
    assert not touched, f"a core file is in the diff: {touched}"


@unittest.skipUnless(os.environ.get("AV_MUTATE") == "1", "mutations are run on purpose: AV_MUTATE=1")
class BgAvMutations(unittest.TestCase):
    """Each check must fail on a broken tree: the mutation is the smallest change that removes the guarantee."""

    def assertFails(self, fn, *args):
        with self.assertRaises(AssertionError):
            fn(*args)

    def test_switch_mutation(self):
        mutated = sources()
        mutated[AV] = mutated[AV].replace("if (!AvTactics()", "if (false")
        self.assertFails(check_off_touches_nothing, mutated, CONF.read_text())

    def test_default_mutation(self):
        mutated = sources()
        mutated[QUEUE] = mutated[QUEUE].replace('GetIntDefault("TortoiseBots.Bg.Av.Tactics", 1)',
                                                'GetIntDefault("TortoiseBots.Bg.Av.Tactics", 0)')
        self.assertFails(check_off_touches_nothing, mutated, CONF.read_text())

    def test_click_packet_mutation(self):
        mutated = sources()
        mutated[OBJECTIVE] = mutated[OBJECTIVE].replace("tbhost::UseGameObject(bot, target)",
                                                        "bot->GetSession()->HandleGameObjectUseOpcode(packet)")
        self.assertFails(check_one_shared_layer, mutated)

    def test_move_outside_the_layer_mutation(self):
        mutated = sources()
        mutated[AV] = mutated[AV] + "\n// bot->GetMotionMaster()->MovePoint(0, 1.0f, 2.0f, 3.0f, true);\n"
        mutated[AV] = mutated[AV].replace("ApplyBgObjective(player, step);",
                                          "player->GetMotionMaster()->MovePoint(0, 1, 2, 3, true);")
        self.assertFails(check_one_shared_layer, mutated)

    def test_float_mutation(self):
        mutated = sources()
        mutated[AV] = mutated[AV].replace("player->GetPositionX()", "1540.4f")
        self.assertFails(check_no_float_literal, mutated)

    def test_world_state_mutation(self):
        mutated = sources()
        mutated[IDS] = mutated[IDS].replace("{ 1326, 1325, 1328, 1327 }", "{ 1326, 1325, 1328, 1329 }")
        self.assertFails(check_node_world_states, mutated)

    def test_column_order_mutation(self):
        mutated = sources()
        mutated[IDS] = mutated[IDS].replace(
            "alliance assaulted, alliance controlled, horde assaulted, horde controlled",
            "alliance controlled, alliance assaulted, horde controlled, horde assaulted")
        self.assertFails(check_node_world_states, mutated)

    def test_tick_place_mutation(self):
        mutated = sources()
        text = mutated[QUEUE]
        call = "        TickAvTactics(player, now);\n"
        assert call in text
        text = text.replace(call, "", 1)
        mutated[QUEUE] = text.replace("    // D6: a dead bot in a battleground does not corpse-run",
                                      call + "    // D6: a dead bot in a battleground does not corpse-run", 1)
        self.assertFails(check_tick_place, mutated)

    def test_bound_mutation(self):
        mutated = sources()
        mutated[AV] = mutated[AV].replace("facts.bound = !BotMgr::Instance().IsFreeBot(player->GetGUID());",
                                          "facts.bound = false;")
        self.assertFails(check_bound_bot, mutated)

    def test_leash_mutation(self):
        mutated = sources()
        mutated[OBJECTIVE] = mutated[OBJECTIVE].replace("positions[kObjectiveKey].Set(", "positions[\"here\"].Set(")
        self.assertFails(check_leash_key, mutated)

    def test_hold_window_mutation(self):
        mutated = sources()
        mutated[AV] = mutated[AV].replace(
            "facts.holdExpired[index] = instance.assaultedSinceMs[index] != 0 &&",
            "facts.holdExpired[index] = false &&")
        self.assertFails(check_hold_window, mutated)

    def test_namespace_mutation(self):
        mutated = sources()
        mutated[QUEUE] = mutated[QUEUE].replace("void LogObjectiveEvent(Player* player",
                                                "namespace\nvoid LogObjectiveEvent(Player* player")
        self.assertFails(check_public_linkage, mutated)

    def test_world_state_typed_mutation(self):
        mutated = sources()
        mutated[AV] = mutated[AV].replace("step.point = { objective.point.x, objective.point.y, objective.point.z };",
                                          "step.point = { 1327, objective.point.y, objective.point.z };")
        self.assertFails(check_facts_from_the_world, mutated)

    def test_world_state_scoping_mutation(self):
        mutated = sources()
        mutated[AV] = mutated[AV].replace("if (!AvNodeWorldStatesScoped())", "if (false)")
        self.assertFails(check_world_state_scoping, mutated)

    def test_banner_approach_mutation(self):
        mutated = sources()
        mutated[OBJECTIVE] = mutated[OBJECTIVE].replace("approachBanner = true;", "approachBanner = false;")
        self.assertFails(check_banner_approach_and_retries, mutated)

    def test_unchecked_walk_mutation(self):
        mutated = sources()
        mutated[OBJECTIVE] = mutated[OBJECTIVE].replace(
            "    Movement::MoveSplineInit init(bot);\n    init.MovebyPath(route);\n    if (!init.Launch())",
            "    bot->GetMotionMaster()->MovePoint(0, target.x, target.y, target.z, true);\n"
            "    return true;\n"
            "    Movement::MoveSplineInit init(bot);\n    init.MovebyPath(route);\n    if (!init.Launch())")
        self.assertFails(check_checked_walk, mutated)

    def test_route_failure_walk_mutation(self):
        mutated = sources()
        mutated[OBJECTIVE] = mutated[OBJECTIVE].replace(
            "        StopObjectiveWalk(bot, state);\n", "")
        self.assertFails(check_refused_route, mutated)

    def test_refused_leash_mutation(self):
        mutated = sources()
        mutated[OBJECTIVE] = mutated[OBJECTIVE].replace(
            "        ClearLeash(bot);\n", "")
        self.assertFails(check_refused_route, mutated)

    def test_kept_walk_mutation(self):
        mutated = sources()
        mutated[OBJECTIVE] = mutated[OBJECTIVE].replace(
            "    if (BgStepKeepsObjectiveWalk(IsObjectiveWalkActive(bot, state), state.target, target))",
            "    if (false)")
        self.assertFails(check_refused_route, mutated)

    def test_launch_result_mutation(self):
        mutated = sources()
        mutated[OBJECTIVE] = mutated[OBJECTIVE].replace(
            "if (!init.Launch())", "init.Launch(); if (false)")
        self.assertFails(check_refused_route, mutated)

    def test_zero_length_route_mutation(self):
        mutated = sources()
        mutated[OBJECTIVE] = mutated[OBJECTIVE].replace(
            "(route.back() - route.front()).squaredLength() <= kMoveSampleYd * kMoveSampleYd",
            "false")
        self.assertFails(check_step_owns_its_walk, mutated)

    def test_stale_walk_mutation(self):
        mutated = sources()
        mutated[OBJECTIVE] = mutated[OBJECTIVE].replace(
            "BgStepEndsOtherWalk(acted, routeRefused,", "BgStepEndsOtherWalkDisabled(acted, routeRefused,")
        self.assertFails(check_step_owns_its_walk, mutated)

    def test_route_block_record_mutation(self):
        mutated = sources()
        mutated[AV] = mutated[AV].replace(
            "        lane.routeRefusedAtMs[std::size_t(objective.node)] = now;\n", "")
        self.assertFails(check_step_owns_its_walk, mutated)

    def test_route_block_policy_mutation(self):
        mutated = sources()
        mutated[PAV] = mutated[PAV].replace(
            "if (AvOursHeld(state, facts.side) || facts.routeBlocked[std::size_t(node)])",
            "if (AvOursHeld(state, facts.side))")
        self.assertFails(check_step_owns_its_walk, mutated)

    def test_av_move_cancel_mutation(self):
        mutated = sources()
        mutated[OBJECTIVE] = mutated[OBJECTIVE].replace("ClearObjectiveMove(bot);", "")
        self.assertFails(check_av_move_cancel_on_disable, mutated)


if __name__ == "__main__":
    unittest.main()
