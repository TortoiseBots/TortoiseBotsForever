"""Wiring pins for round BG1 (BATTLEGROUNDS-SPEC.md): the queue, the join, the leave and the death of a bot in a battleground.

The core calls cannot run without a server, so these pin them in the source; each assertion fails on the code before BG1.

  1 the module queues only through WorldSession::JoinBattlegroundQueue (never BattlegroundQueue::AddGroup or a queue structure)
  2 an invitation is answered only through HandleBattleFieldPortOpcode (no direct SetBattlegroundId / SendToBattleground)
  3 the two LeaveBattleground calls carry D5's Deserter flag (match over: plain; Bg.MaxMinutes: true, true) and there are no others
  4 no float literal in forever/src/host/bg/ or policy/bg/ except the named constants of BgLimits.h (positions come from the core)
  5 every id in BgIds.h is in the pinned core text it cites (skipped when no core checkout can be read)
  6 Bg.Enable = 0 does no hook work: every hook and the tick return first, and the code default is the template's 0
  7 every `TortoiseBots.Bg.*` code fallback equals the value in forever/conf/tortoisebots.conf.dist
  8 slice_gen_context.py --check is clean (the BG actions are not registered by editing the generated file)
  9 no file under the core's src/ is in the diff (needs the base ref; skipped when git cannot answer)
 10 the BG2 PvP files are not in any slice list (the census for them stays 0 until BG2)
 11 the pool holds a battleground session (TbPoolScheduler passes inBg; the policy defers the end and a stop skips it)
 12 W1's ghost rescue is off inside a battleground (TbBotMgr)

BG_MUTATE=1 runs the same checks against mutated text and expects each to fail.
"""
import os
import pathlib
import re
import subprocess
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
HOST = ROOT / "forever/src/host/bg"
POLICY = ROOT / "ai/playerbot/policy/bg"
CONF = ROOT / "forever/conf/tortoisebots.conf.dist"
SCRIPTS = ROOT / "forever/src/TbScripts.cpp"
SCHED = ROOT / "forever/src/host/pool/TbPoolScheduler.cpp"
SCHED_POLICY = ROOT / "ai/playerbot/policy/world/PoolSchedulePolicy.h"
MGR = ROOT / "forever/src/TbBotMgr.cpp"
PIN = (ROOT / "forever/PINNED_CORE").read_text().strip()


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

def check_queue_only(src):
    text = src["forever/src/host/bg/TbBgQueue.cpp"]
    assert "JoinBattlegroundQueue(" in text, "the fill must queue through WorldSession::JoinBattlegroundQueue"
    for forbidden in ("AddGroup(", "m_QueuedGroups", "m_SelectionPools"):
        assert forbidden not in text, f"the module must not touch a queue structure ({forbidden})"


def check_port_only(src):
    text = src["forever/src/host/bg/TbBgQueue.cpp"]
    assert "HandleBattleFieldPortOpcode(" in text, "an invitation is answered through the core's handler"
    for forbidden in ("SetBattlegroundId(", "SendToBattleground("):
        assert forbidden not in text, f"the module must not enter a battleground itself ({forbidden})"


def check_leave_flags(src):
    text = src["forever/src/host/bg/TbBgQueue.cpp"]
    calls = re.findall(r"LeaveBattleground\(([^)]*)\)", text)
    assert calls, "BG1 leaves a match"
    assert len(calls) == 2, f"only D5's two leaves: {calls}"
    plain = [c for c in calls if c.strip() == ""]
    without = [c for c in calls if "withoutDeserterDebuff" in c and c.strip().startswith("true")]
    assert len(plain) == 1, f"the match-over leave is the plain LeaveBattleground(): {calls}"
    assert len(without) == 1, f"Bg.MaxMinutes leaves with LeaveBattleground(true, true): {calls}"
    # and the order in the source: the match-over branch first, the max-minutes one second
    assert text.index("LeaveBattleground()") < text.index("withoutDeserterDebuff"), "match-over before max-minutes"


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
    """The file at the pin, from any readable core checkout (FOREVER_CORE, ~/ForeverCore, ~/ForeverCore-<short>)."""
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


def check_ids(src):
    ids = src["ai/playerbot/policy/bg/BgIds.h"]
    wanted = {
        "kWsgListId": "game/Miscellaneous/SharedDefines.h",
        "kAbListId": "game/Miscellaneous/SharedDefines.h",
        "kWsgMapId": "scripts/Battlegrounds/WarsongGulch/battleground_warsong_gulch.cpp",
        "kAbMapId": "scripts/Battlegrounds/ArathiBasin/battleground_arathi_basin.cpp",
        "kWsgSilverwingFlag": "scripts/Battlegrounds/WarsongGulch/battleground_warsong_gulch.cpp",
        "kWsgWarsongFlag": "scripts/Battlegrounds/WarsongGulch/battleground_warsong_gulch.cpp",
        "kWsgSilverwingFlagDropped": "scripts/Battlegrounds/WarsongGulch/battleground_warsong_gulch.cpp",
        "kWsgWarsongFlagDropped": "scripts/Battlegrounds/WarsongGulch/battleground_warsong_gulch.cpp",
        "kWsgFlagTakenAlliance": "scripts/Battlegrounds/WarsongGulch/battleground_warsong_gulch.cpp",
        "kWsgFlagTakenHorde": "scripts/Battlegrounds/WarsongGulch/battleground_warsong_gulch.cpp",
        "kWsgCapturesAlliance": "scripts/Battlegrounds/WarsongGulch/battleground_warsong_gulch.cpp",
        "kWsgCapturesHorde": "scripts/Battlegrounds/WarsongGulch/battleground_warsong_gulch.cpp",
        "kAbResourcesAlliance": "scripts/Battlegrounds/ArathiBasin/battleground_arathi_basin.cpp",
        "kAbResourcesHorde": "scripts/Battlegrounds/ArathiBasin/battleground_arathi_basin.cpp",
    }
    cache = {}
    for name, relative in wanted.items():
        match = re.search(rf"{name}\s*=\s*(\d+)", ids)
        assert match, f"{name} is not a plain number in BgIds.h"
        number = match.group(1)
        if relative not in cache:
            cache[relative] = core_text(relative)
        text = cache[relative]
        if text is None:
            raise unittest.SkipTest(f"no core checkout at the pin {PIN[:9]} (set FOREVER_CORE)")
        assert re.search(rf"(?<![\w]){number}(?![\w])", text), f"{name} = {number} is not in {relative} at the pin"
    # the arrays carry five banners and five state ids, in the core's NodeData order, and each is in the AB script
    ab_script = cache.get("scripts/Battlegrounds/ArathiBasin/battleground_arathi_basin.cpp")
    if ab_script is None:
        raise unittest.SkipTest(f"no core checkout at the pin {PIN[:9]} (set FOREVER_CORE)")
    # the status numbers the pure leave rule mirrors are the core's enum values
    battleground = core_text("game/Battlegrounds/Battleground.h")
    if battleground is None:
        raise unittest.SkipTest(f"no core checkout at the pin {PIN[:9]} (set FOREVER_CORE)")
    pure = src["ai/playerbot/policy/bg/BgJoinLeavePolicy.h"]
    for name, core_name in (("statusWaitJoin", "STATUS_WAIT_JOIN"), ("statusInProgress", "STATUS_IN_PROGRESS"),
                            ("statusWaitLeave", "STATUS_WAIT_LEAVE")):
        ours = re.search(rf"constexpr std::int32_t {name} = (\d+);", pure)
        assert ours, f"{name} missing from the pure leave rule"
        theirs = re.search(rf"{core_name}\s*=\s*(\d+)", battleground)
        assert theirs, f"{core_name} missing from the core enum"
        assert ours.group(1) == theirs.group(1), f"{name} = {ours.group(1)} but {core_name} = {theirs.group(1)}"
    for array in ("kAbNodeBanners", "kAbNodeStateWorldStates"):
        match = re.search(rf"{array}\[kAbNodeBannerCount\]\s*=\s*\{{([^}}]*)\}}", ids)
        assert match, f"{array} missing"
        values = [v.strip() for v in match.group(1).split(",") if v.strip()]
        assert len(values) == 5, f"{array} must hold five ids"
        for value in values:
            assert re.search(rf"(?<![\w]){re.escape(value)}(?![\w])", ab_script), f"{array}: {value} is not in the AB script"


def check_disabled_is_inert(src, conf):
    text = src["forever/src/host/bg/TbBgQueue.cpp"]
    assert re.search(r"bool Enabled\(\)", text)
    # each hook starts with the enabled test; no hook reaches the core while disabled
    for hook in ("OnBattlegroundQueueJoin", "OnBattlegroundInvite", "OnBattlegroundPortFailed"):
        body = text[text.index(f"void {hook}("):]
        body = body[:body.index("\n    }")]
        assert "if (!Enabled()" in body, f"{hook} must return before doing work while Bg.Enable is 0"
    update = text[text.index("bool Update(std::uint32_t diff)"):]
    update = update[:update.index("\n}")]
    assert "if (!s.enabled)" in update and "return false;" in update, "Update must do nothing while disabled"
    assert re.search(r'GetIntDefault\("TortoiseBots\.Bg\.Enable", 0\)', text), "the code default of Enable is 0"
    assert re.search(r"^TortoiseBots\.Bg\.Enable = 0$", conf, re.M), "the template ships Enable = 0"


def check_config_defaults(src, conf):
    text = src["forever/src/host/bg/TbBgQueue.cpp"]
    keys = re.findall(r'GetIntDefault\("TortoiseBots\.Bg\.([A-Za-z.]+)", (-?\d+)\)', text)
    assert len(keys) >= 7, keys
    for key, default in keys:
        match = re.search(rf"^TortoiseBots\.Bg\.{re.escape(key)} = (-?\d+)$", conf, re.M)
        assert match, f"{key} has no template line"
        assert match.group(1) == default, f"{key}: code fallback {default} != template {match.group(1)}"
        assert f"#    TortoiseBots.Bg.{key}" in conf, f"{key} has no comment block"
    assert re.search(r'GetStringDefault\("TortoiseBots\.Bg\.Maps", "wsg,ab"\)', text)
    assert re.search(r'^TortoiseBots\.Bg\.Maps = "wsg,ab"$', conf, re.M)


def check_slice_gen_clean():
    run = subprocess.run(["python3", str(ROOT / "forever/tools/slice_gen_context.py"), "--check"],
                         capture_output=True, text=True)
    assert run.returncode == 0, run.stdout + run.stderr


def check_core_untouched():
    run = subprocess.run(["git", "-C", str(ROOT), "diff", "--name-only", "tbf/main...HEAD"], capture_output=True, text=True)
    if run.returncode != 0:
        raise unittest.SkipTest("git cannot name the base ref")
    touched = [p for p in run.stdout.split() if p.startswith(("src/server/", "src/common/"))]
    assert not touched, f"a core file is in the diff: {touched}"


BG2_FILES = (
    "strategy/values/EnemyPlayerValue.cpp",
    "strategy/values/PvpValues.cpp",
    "strategy/triggers/PvpTriggers.cpp",
    "strategy/generic/AttackEnemyPlayersStrategy.cpp",
)


def check_bg2_census_zero():
    for slice_list in (ROOT / "forever").glob("SLICE*.txt"):
        text = slice_list.read_text()
        for name in BG2_FILES:
            assert name not in text, f"{name} is in {slice_list.name}: the BG2 census is not 0"


def check_pool_hold(sched, policy):
    assert "facts.inBg = player->InBattleground() || player->InBattlegroundQueue();" in sched, \
        "the scheduler must tell the policy a bot is queued or inside"
    assert "kPoolBgHoldMs" in policy and "bot.sessionEndsMs = now + kPoolBgHoldMs;" in policy, \
        "a session that ended in a battleground is deferred, not spent"
    assert "bot.inBg" in policy.split("if (in.stopping)")[1].split("return out;")[0], \
        "a stop must skip a bot in a battleground"
    assert "bool inBg = false;" in policy


def check_w1_off_in_bg(mgr):
    body = mgr[mgr.index("void BotMgr::GhostRescue"):]
    life = mgr[mgr.index("void BotMgr::TrackLife"):]
    life = life[:life.index("\nvoid BotMgr::")]
    assert "IsBattleground()" in life and "GhostRescue(bot, me);" in life
    assert re.search(r"inBattleground = [^;]*IsBattleground\(\)", life), "the battleground test reads the map"
    assert "if (bot.free && !inBattleground)" in life, "the battleground test must guard the rescue"
    assert life.index("IsBattleground()") < life.index("GhostRescue(bot, me);")
    assert "ghostRescue.Reset()" in life


class Bg1Wiring(unittest.TestCase):
    def test_queue_only_through_the_core(self):
        check_queue_only(sources())

    def test_accept_only_through_the_port_handler(self):
        check_port_only(sources())

    def test_leave_calls_carry_the_deserter_flag(self):
        check_leave_flags(sources())

    def test_no_float_literal(self):
        check_no_float_literal(sources())

    def test_ids_match_the_pinned_core(self):
        check_ids(sources())

    def test_disabled_does_no_hook_work(self):
        check_disabled_is_inert(sources(), CONF.read_text())

    def test_config_defaults_match_the_template(self):
        check_config_defaults(sources(), CONF.read_text())

    def test_slice_context_is_generated(self):
        check_slice_gen_clean()

    def test_no_core_file_touched(self):
        check_core_untouched()

    def test_bg2_census_is_zero(self):
        check_bg2_census_zero()

    def test_pool_holds_a_battleground_session(self):
        check_pool_hold(SCHED.read_text(), SCHED_POLICY.read_text())

    def test_w1_off_inside_a_battleground(self):
        check_w1_off_in_bg(MGR.read_text())

    def test_the_scripts_file_calls_the_round(self):
        text = SCRIPTS.read_text()
        for needle in ("TortoiseBots::bg::LoadConfig();", "TortoiseBots::bg::LoadBgMapData();",
                       "TortoiseBots::bg::Update(diff);", "TortoiseBots::bg::RegisterScripts();"):
            self.assertIn(needle, text)


@unittest.skipUnless(os.environ.get("BG_MUTATE") == "1", "mutations are run on purpose: BG_MUTATE=1")
class Bg1Mutations(unittest.TestCase):
    """Each check must fail on a broken tree: the mutation is the smallest change that removes the guarantee."""

    def assertFails(self, fn, *args):
        with self.assertRaises(AssertionError):
            fn(*args)

    def test_queue_mutation(self):
        mutated = sources()
        rel = "forever/src/host/bg/TbBgQueue.cpp"
        mutated[rel] = mutated[rel].replace("session->JoinBattlegroundQueue(queueId);", "/* queued */")
        self.assertFails(check_queue_only, mutated)

    def test_add_group_mutation(self):
        mutated = sources()
        rel = "forever/src/host/bg/TbBgQueue.cpp"
        mutated[rel] = mutated[rel].replace("session->JoinBattlegroundQueue(queueId);",
                                           "sBattlegroundMgr->GetBattlegroundQueue(queueId).AddGroup(player, nullptr, ALLIANCE, nullptr, false, 0);")
        self.assertFails(check_queue_only, mutated)

    def test_port_mutation(self):
        mutated = sources()
        rel = "forever/src/host/bg/TbBgQueue.cpp"
        mutated[rel] = mutated[rel].replace("session->HandleBattleFieldPortOpcode(packet);", "BattlegroundMgr::SendToBattleground(player, nullptr);")
        self.assertFails(check_port_only, mutated)

    def test_leave_flag_mutation(self):
        mutated = sources()
        rel = "forever/src/host/bg/TbBgQueue.cpp"
        mutated[rel] = mutated[rel].replace("LeaveBattleground(true, /*withoutDeserterDebuff*/ true);", "LeaveBattleground();")
        self.assertFails(check_leave_flags, mutated)

    def test_float_mutation(self):
        mutated = sources()
        rel = "forever/src/host/bg/TbBgMapData.cpp"
        mutated[rel] = mutated[rel].replace("out.x = position.GetPositionX();", "out.x = 1540.4f;")
        self.assertFails(check_no_float_literal, mutated)

    def test_enabled_default_mutation(self):
        mutated = sources()
        rel = "forever/src/host/bg/TbBgQueue.cpp"
        mutated[rel] = mutated[rel].replace('GetIntDefault("TortoiseBots.Bg.Enable", 0)', 'GetIntDefault("TortoiseBots.Bg.Enable", 1)')
        self.assertFails(check_disabled_is_inert, mutated, CONF.read_text())

    def test_config_default_mutation(self):
        mutated = sources()
        rel = "forever/src/host/bg/TbBgQueue.cpp"
        mutated[rel] = mutated[rel].replace('GetIntDefault("TortoiseBots.Bg.MaxBots", 50)', 'GetIntDefault("TortoiseBots.Bg.MaxBots", 40)')
        self.assertFails(check_config_defaults, mutated, CONF.read_text())

    def test_pool_mutation(self):
        policy = SCHED_POLICY.read_text().replace("bot.sessionEndsMs = now + kPoolBgHoldMs;", "")
        self.assertFails(check_pool_hold, SCHED.read_text(), policy)

    def test_w1_mutation(self):
        mgr = MGR.read_text().replace("if (bot.free && !inBattleground)", "if (bot.free)")
        self.assertFails(check_w1_off_in_bg, mgr)


if __name__ == "__main__":
    unittest.main()
