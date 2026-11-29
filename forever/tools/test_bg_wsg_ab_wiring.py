#!/usr/bin/env python3
"""Wiring test for BG3 (Warsong Gulch flags) and BG4 (Arathi Basin nodes).

  python3 forever/tools/test_bg_wsg_ab_wiring.py

What it pins:
  1 both rounds tick inside TickInside, after the death handling and before the leave decision, and each asks the shared objective
    layer for its step (no host file moves a bot or uses a game object itself)
  2 `.tb bg status` names the role and the objective of a WSG/AB bot instead of the old dash
  3 Alterac Valley's tactics ship on, and the code fallback is the template's 1
  4 no float literal lives outside BgLimits.h: positions come from the core's spawn data and distances from the named constants
  5 the pure policies' cases (both maps, both sides, a flipped node, a dropped flag) pass in a standalone C++ test
"""
import pathlib
import re
import shutil
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
HOST = ROOT / "forever" / "src" / "host" / "bg"
POLICY = ROOT / "ai" / "playerbot" / "policy" / "bg"
QUEUE = "forever/src/host/bg/TbBgQueue.cpp"
CONF = ROOT / "forever" / "conf" / "tortoisebots.conf.dist"
WSG = "forever/src/host/bg/TbBgWsg.cpp"
WSG_H = "forever/src/host/bg/TbBgWsg.h"
AB = "forever/src/host/bg/TbBgAb.cpp"
AB_H = "forever/src/host/bg/TbBgAb.h"
PWSG = "ai/playerbot/policy/bg/WsgObjectivePolicy.h"
PAB = "ai/playerbot/policy/bg/AbObjectivePolicy.h"


def read(path):
    return pathlib.Path(path).read_text(encoding="utf-8")


def sources(overrides=None):
    overrides = overrides or {}
    out = {}
    for path in sorted(HOST.glob("*.cpp")) + sorted(HOST.glob("*.h")) + sorted(POLICY.glob("*.h")):
        rel = path.relative_to(ROOT).as_posix()
        out[rel] = read(path) if rel not in overrides else overrides[rel]
    return out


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


def check_dispatch(src):
    text = src[QUEUE]
    guard = re.search(
        r"if \(!track\.leaving && player->IsAlive\(\) && \(status == STATUS_WAIT_JOIN \|\| status == STATUS_IN_PROGRESS\)\)\s*"
        r"\{\s*TickAvTactics\(player, now\);\s*TickWsgTactics\(player, now\);\s*TickAbTactics\(player, now\);\s*\}",
        text)
    assert guard, "the three objective rounds tick in the live, pre-leave branch"
    death = text.index("SpiritHealer(player, track, now);")
    tick = text.index("TickWsgTactics(player, now);")
    leave = text.index("BgLeaveAction const action = BgLeaveDecision(")
    assert death < tick < leave, "the rounds run after the death handling and before the leave decision"


def check_status_roles(src):
    text = src[QUEUE]
    assert "WsgBotActivity(guid, role, objective);" in text, "status asks the WSG round for the bot's role and objective"
    assert "AbBotActivity(guid, role, objective);" in text, "status asks the AB round for the bot's role and objective"
    assert '"bg bot={} role={} objective={} ' in text, "the status line prints the computed role and objective"
    assert "role=- objective=-" not in text, "the old dash line is gone"
    for rel in (WSG, AB):
        assert "BotActivity(" in src[rel], f"{rel} answers its own status question"


def check_av_default(src, conf):
    assert 'GetIntDefault("TortoiseBots.Bg.Av.Tactics", 1)' in src[QUEUE], "the code fallback is the template's 1"
    assert re.search(r"^TortoiseBots\.Bg\.Av\.Tactics = 1$", conf, re.M), "the template ships Tactics = 1"


def check_shared_layer(src):
    for rel in (WSG, WSG_H, AB, AB_H):
        text = src[rel]
        assert "UseGameObject(" not in text, f"{rel} uses a game object instead of asking the shared layer"
        assert "MovePoint(" not in text, f"{rel} moves a bot instead of asking the shared layer"
    for rel in (WSG, AB):
        assert "ApplyBgObjective(player, step)" in src[rel], f"{rel} takes its step through the shared layer"
    for rel in (WSG, AB):
        assert "BgClickKind::" in src[rel], f"{rel} asks for a click through the shared click kinds"


def check_policies(src):
    wsg = src[PWSG]
    assert "enum class WsgRole" in wsg and "WsgRoleOf(" in wsg, "the WSG role split is pure"
    assert "if (facts.bound)" in wsg and "return WsgObjective();" in wsg, "a bound bot has no WSG objective"
    assert "carriesEnemyFlag" in wsg and "WsgWhy::CarryHome" in wsg, "a carrier runs the flag home"
    assert "WsgFlagState::Dropped" in wsg and "WsgClick::OwnDroppedFlag" in wsg, "a dropped flag is picked up or returned"
    ab = src[PAB]
    assert "enum class AbNodeState" in ab and "AbDecodeNodes(" in ab, "the AB node states are decoded from the world states"
    assert "if (facts.bound)" in ab and "return AbObjective();" in ab, "a bound bot has no AB objective"
    assert "enum class AbRole" in ab and "AbDefends(" in ab, "the AB role split is pure"
    assert "kAbAllianceOrder" in ab and "kAbHordeOrder" in ab, "both sides have their own node order"
    assert "kAbAssaultHoldMs" in ab and "holdExpired" in ab, "an attacker holds a node it assaulted"
    assert "AbPrepareClickFacts(" in ab and "AbRecordClickAttempt(" in ab, "bounded click retries are tracked"


def check_both_sides_in_host(src):
    wsg = src[WSG]
    assert "map->flags[side == BgSide::Alliance ? 0 : 1]" in wsg, "a side's own flag stand is its own base's"
    assert "map->flags[side == BgSide::Alliance ? 1 : 0]" in wsg, "the enemy flag stand is the other base's"
    ab = src[AB]
    assert "map->nodes[index]" in ab, "AB node points are the loaded spawn data"
    assert "AbDefends(guid)" in ab, "the AB role split reads the bot's guid counter"


class BgWsgAbWiringTest(unittest.TestCase):
    def test_dispatch(self):
        check_dispatch(sources())

    def test_status_roles(self):
        check_status_roles(sources())

    def test_av_default(self):
        check_av_default(sources(), CONF.read_text(encoding="utf-8"))

    def test_shared_layer(self):
        check_shared_layer(sources())

    def test_policies(self):
        check_policies(sources())

    def test_both_sides_in_host(self):
        check_both_sides_in_host(sources())

    def test_no_float_literal(self):
        check_no_float_literal(sources())

    def test_policy_cases(self):
        if shutil.which("g++") is None:
            self.skipTest("no g++")
        source = ROOT / "forever/tools/test_bg_wsg_ab_objective_policy.cpp"
        with tempfile.TemporaryDirectory() as tmp:
            exe = pathlib.Path(tmp) / "test_bg_wsg_ab_objective_policy"
            build = subprocess.run(
                ["g++", "-std=c++17", "-O1", "-Wall", "-Wextra", "-I", str(ROOT),
                 "-I", str(ROOT / "forever" / "src"), str(source), "-o", str(exe)],
                capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stderr)
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
            self.assertIn("0 failed", run.stdout)

    def test_dispatch_mutation(self):
        mutated = sources()
        mutated[QUEUE] = mutated[QUEUE].replace("        TickWsgTactics(player, now);\n", "", 1)
        self.assertFails(check_dispatch, mutated)

    def test_status_mutation(self):
        mutated = sources()
        mutated[QUEUE] = mutated[QUEUE].replace("WsgBotActivity(guid, role, objective);", "role = \"-\";", 1)
        self.assertFails(check_status_roles, mutated)

    def test_av_default_mutation(self):
        mutated = sources()
        mutated[QUEUE] = mutated[QUEUE].replace(
            'GetIntDefault("TortoiseBots.Bg.Av.Tactics", 1)', 'GetIntDefault("TortoiseBots.Bg.Av.Tactics", 0)')
        self.assertFails(check_av_default, mutated, CONF.read_text(encoding="utf-8"))

    def assertFails(self, check, *args):
        with self.assertRaises(AssertionError):
            check(*args)


if __name__ == "__main__":
    unittest.main()
