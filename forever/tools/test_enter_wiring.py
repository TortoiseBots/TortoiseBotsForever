#!/usr/bin/env python3
"""Wiring pins and mutations for `.tb enter` through a server-side area trigger (#279 R2).

Ruins of Lordaeron (2999) and Hall of Thanes (3065) have no areatrigger_teleport row: the way in is an `areatrigger`
spawn whose template action teleports to a world_safe_locs row on the instance map. The pick rules are core-free in
forever/src/host/TbEnterPure.h and proven by forever/tools/test_enter_pure.cpp, compiled and run from here; these pins
prove the handler reads the core's own data only with TortoiseBots.Run.EnterServerAreaTriggers on, keeps the old
`no-trigger` answer with the key off, sends the bots to the same destination the core's action uses, and says
`via=server-at`.

Run:
  python3 forever/tools/test_enter_wiring.py
  ENTER_MUTATE=1 python3 forever/tools/test_enter_wiring.py
"""
import os
import pathlib
import re
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
HOST = ROOT / "forever" / "src" / "host"
PURE = HOST / "TbEnterPure.h"
UNIT = ROOT / "forever" / "tools" / "test_enter_pure.cpp"
H4 = HOST / "TbH4.cpp"
CONF = ROOT / "forever" / "conf" / "tortoisebots.conf.dist"
INDEX_DOC = ROOT / "docs" / "server" / "admin-commands.md"
CONFIG_DOC = ROOT / "docs" / "server" / "configuration.md"
TB_DOC = ROOT / "forever" / "docs" / "TB-COMMANDS.md"


def read(path):
    return pathlib.Path(path).read_text(encoding="utf-8")


def function_body(source, signature_regex):
    m = re.search(signature_regex, source)
    assert m, f"function not found: {signature_regex}"
    start = source.index("{", m.end() - 1 if source[m.end() - 1] == "{" else m.end())
    depth = 0
    for i in range(start, len(source)):
        if source[i] == "{":
            depth += 1
        elif source[i] == "}":
            depth -= 1
            if depth == 0:
                return source[start:i + 1]
    raise AssertionError("unbalanced braces")


HANDLE_ENTER = r"bool HandleEnter\(ChatHandler\* handler, Trinity::ChatCommands::Tail tail\)\s*\{"


# ---- the pure pick, compiled against the real or a mutated header ----

def run_unit(pure_text):
    with tempfile.TemporaryDirectory() as tmp:
        holder = pathlib.Path(tmp) / "host"
        holder.mkdir(parents=True)
        (holder / "TbEnterPure.h").write_text(pure_text)
        exe = pathlib.Path(tmp) / "test_enter_pure"
        built = subprocess.run(["g++", "-std=c++17", "-O0", "-Wall", "-Wextra", "-I", tmp,
                                "-I", str(ROOT / "forever" / "src"), str(UNIT), "-o", str(exe)],
                               capture_output=True, text=True)
        if built.returncode != 0:
            return False, built.stderr
        ran = subprocess.run([str(exe)], capture_output=True, text=True)
        return ran.returncode == 0, ran.stdout + ran.stderr


MUTATIONS = {
    # names a reviewer tries
    "any-action": ("candidate.actionType != kTeleportAction || ", ""),
    "largest-id": ("candidate.spawnId < best.spawnId", "candidate.spawnId > best.spawnId"),
    "ignore-map": (" || candidate.safeLocMap != map", ""),
}


class Wiring(unittest.TestCase):
    def setUp(self):
        self.h4 = read(H4)
        self.pure = read(PURE)
        self.body = function_body(self.h4, HANDLE_ENTER)

    # ---- the pure pick ----

    def test_pure_unit_test_passes(self):
        ok, out = run_unit(self.pure)
        self.assertTrue(ok, out)

    def test_pure_header_names_no_core_type(self):
        for line in self.pure.splitlines():
            stripped = line.strip()
            if stripped.startswith("#include"):
                self.assertTrue(stripped.startswith("#include <"), f"TbEnterPure.h includes a core header: {stripped}")
        for name in ("struct AtCandidate", "PickServerAtEntry(", "kTeleportAction = 2"):
            self.assertIn(name, self.pure)

    @unittest.skipUnless(os.environ.get("ENTER_MUTATE") == "1", "mutation run only (ENTER_MUTATE=1)")
    def test_mutations_turn_the_pure_test_red(self):
        for name, (old, new) in MUTATIONS.items():
            mutated = self.pure.replace(old, new)
            self.assertNotEqual(mutated, self.pure, f"mutation {name}: text not found")
            ok, out = run_unit(mutated)
            self.assertFalse(ok, f"mutation {name} was not caught: {out}")

    # ---- the handler ----

    def test_the_server_at_scan_reads_the_core_stores(self):
        for token in ("sAreaTriggerDataStore->ForEachAreaTriggerSpawn(",
                      "sAreaTriggerDataStore->GetAreaTriggerCreateProperties(",
                      "->Template",
                      "Template->Actions",
                      "AREATRIGGER_ACTION_TELEPORT",
                      "sObjectMgr->GetWorldSafeLoc(",
                      "enterpure::PickServerAtEntry("):
            self.assertIn(token, self.h4, f"the server-at scan is missing {token}")

    def test_the_key_defaults_to_off_and_keeps_the_old_answer(self):
        key = 'sConfigMgr->GetBoolDefault("TortoiseBots.Run.EnterServerAreaTriggers", false)'
        self.assertIn(key, self.body, "the key is not read, or not with its shipped default (0)")
        # The key-off path answers exactly as before, before any spawn is read.
        guard = self.body.index('if (!' + key + ')')
        assert_in = self.body.index("no-trigger", guard)
        scan = self.body.index("FindServerAtEntry(")
        self.assertLess(guard, assert_in, "the key-off path lost its no-trigger answer")
        self.assertLess(assert_in, scan, "the spawn scan runs before the no-trigger answer (the key would no longer gate it)")
        # The key-on path with no candidate answers the same old no-trigger.
        self.assertIn("no-trigger", self.body[scan:], "a map with no server-at spawn lost its no-trigger answer")

    def test_the_destination_is_the_one_the_core_action_uses(self):
        self.assertIn("GetInstanceEntrance(", self.body, "the core's instance-entrance substitution is missing")
        self.assertIn("TeleportTo(", self.body, "the bots are not teleported")
        self.assertIn("NoteTeleportStarted(", self.body, "the landing is not recorded for .tb state")

    def test_the_reply_says_via_server_at(self):
        self.assertIn('S("via", "server-at")', self.body)

    def test_defaults_and_docs_agree(self):
        conf = read(CONF)
        self.assertIn("TortoiseBots.Run.EnterServerAreaTriggers = 0", conf)
        self.assertIn("TortoiseBots.Run.EnterServerAreaTriggers", read(CONFIG_DOC))
        self.assertIn("server area trigger", read(INDEX_DOC))
        self.assertIn("via=server-at", read(TB_DOC))


if __name__ == "__main__":
    if os.environ.get("ENTER_MUTATE") == "1":
        for name, (old, new) in MUTATIONS.items():
            text = read(PURE)
            ok, out = run_unit(text.replace(old, new))
            print(f"mutation {name}: {'caught' if not ok else 'NOT CAUGHT'}")
            if ok:
                sys.exit(1)
    unittest.main(verbosity=2)
