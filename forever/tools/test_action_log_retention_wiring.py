#!/usr/bin/env python3
"""Wiring pins for the per-bot action log's retention and its blocked-destination brake.

The world tick and the file open cannot run here (no server), so these tests pin
the two calls that make the documented behaviour real: the per-tick maintenance
that reaches the sweep, and the retry brake that keeps a broken folder off the
bot event path. On the pre-fix source every one of them fails: nothing called
BotActionLog::Maintain(), so the age and size limits ran on no folder, and Open()
retried a failing mkdir+fopen (with a line per event) on every eligible event.
"""
import os
import re
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
AI = ROOT / "ai" / "playerbot"
SRC = ROOT / "forever" / "src"
TOOLS = ROOT / "tools"
POLICY_TEST = TOOLS / "test_action_log_policy.cpp"


def text(path):
    return Path(path).read_text()


def code(source):
    """The source without // comments (the notes in them name calls the tests must not accept alone)."""
    return re.sub(r"//[^\n]*", "", source)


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


class Retention(unittest.TestCase):
    def setUp(self):
        self.scripts = text(SRC / "TbScripts.cpp")
        self.scripts_code = code(self.scripts)
        self.cpp = text(AI / "BotActionLog.cpp")
        self.cpp_code = code(self.cpp)

    def test_world_tick_runs_the_maintenance(self):
        # The sweep only runs from Maintain, and Maintain only runs if a world tick calls it.
        body = function_body(self.scripts_code, r"void\s+OnBeforeMapsUpdate\s*\(")
        self.assertIn("BotActionLog::Maintain()", body,
                      "the world tick no longer runs the action log's maintenance: nothing prunes the files")
        self.assertIn('#include "playerbot/BotActionLog.h"', self.scripts,
                      "TbScripts.cpp does not include the action log it maintains")

    def test_maintenance_reaches_the_sweep(self):
        maintain = function_body(self.cpp_code, r"void\s+BotActionLog::Maintain\s*\(")
        self.assertIn("Sweep()", maintain)
        sweep = function_body(self.cpp_code, r"void\s+BotActionLog::Sweep\s*\(")
        self.assertIn("PickActionLogDeletions", sweep)

    def test_configured_folder_is_the_swept_one(self):
        resolve = function_body(self.cpp_code, r"static\s+fs::path\s+ResolveBotLogDir\s*\(")
        self.assertIn("sPlayerbotAIConfig.actionLogDir", resolve)
        self.assertIn("configured.empty()", resolve)
        self.assertIn("fs::is_directory(configured", resolve)
        # One folder, the same rule for both layouts.
        sweep = function_body(self.cpp_code, r"void\s+BotActionLog::Sweep\s*\(")
        self.assertIn("ResolveBotLogDir()", sweep)
        self.assertIn("actionLogMaxAgeDays", sweep)
        self.assertIn("actionLogMaxTotalMB", sweep)


class BlockedDestination(unittest.TestCase):
    def setUp(self):
        self.cpp = code(text(AI / "BotActionLog.cpp"))
        self.policy = text(AI / "ActionLogPolicy.h")

    def test_open_brakes_before_touching_the_filesystem(self):
        body = function_body(self.cpp, r"std::FILE\*\s+BotActionLog::Open\s*\(")
        self.assertIn("ActionLogOpenRetryDue", body,
                      "Open() has no retry brake: a broken folder costs a mkdir+fopen on every event")
        self.assertIn("sOpenRetryAtMs", body)
        # The brake is read before EnsureLogDir, or the mkdir already happened.
        self.assertLess(body.index("ActionLogOpenRetryDue"), body.index("EnsureLogDir"))

    def test_failure_is_reported_once_at_operator_severity(self):
        body = function_body(self.cpp, r"std::FILE\*\s+BotActionLog::Open\s*\(")
        self.assertIn("sLog.outError", body, "a blocked destination reports only at detail level")
        self.assertIn("strerror", body, "the failure line does not carry the OS error")
        self.assertIn("sOpenFailureReported", body, "a persistent failure logs on every event")

    def test_failure_arms_the_retry_and_success_clears_it(self):
        body = function_body(self.cpp, r"std::FILE\*\s+BotActionLog::Open\s*\(")
        self.assertIn("kActionLogOpenRetryMs", body)
        self.assertIn("sOpenRetryAtMs.store(0", body,
                      "a repaired folder is not retried until the brake is cleared on success")

    def test_policy_defines_the_brake(self):
        for token in ("kActionLogOpenRetryMs", "ActionLogOpenRetryDue"):
            self.assertIn(token, self.policy, f"ActionLogPolicy.h missing {token}")


class PolicyTest(unittest.TestCase):
    def test_policy_test_builds_and_passes(self):
        build = tempfile.mkdtemp(prefix="action-log-wiring-")
        binary = os.path.join(build, "test_action_log_policy")
        subprocess.run(
            ["g++", "-std=c++17", "-O1", "-Wall", "-Wextra",
             "-I", str(ROOT), str(POLICY_TEST), "-o", binary],
            check=True, cwd=str(ROOT),
        )
        run = subprocess.run([binary], capture_output=True, text=True, timeout=60)
        self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
        self.assertIn("test_action_log_policy: all checks passed", run.stdout)


if __name__ == "__main__":
    unittest.main()
