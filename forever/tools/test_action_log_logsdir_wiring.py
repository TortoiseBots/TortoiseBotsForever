#!/usr/bin/env python3
"""Wiring pins for the per-bot action log's LogsDir location and its blocked-destination brake.

The world tick and shutdown cannot run here (no server), so these tests pin:
1. There is no automatic retention: no retention header, worker, sweep or timer,
   and the world tick does not schedule one.
2. Bot saves run first at shutdown, and the log does no I/O and starts no thread
   there, so the exit cannot wait on a stalled log volume.
3. The configured folder is created with its parents, and a blocked destination
   brakes before touching the filesystem and reports once.
4. The pure policy checks (tools/test_action_log_policy.cpp) build and pass.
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


class NoRetention(unittest.TestCase):
    def setUp(self):
        self.cpp = text(AI / "BotActionLog.cpp")
        self.cpp_code = code(self.cpp)
        self.header = code(text(AI / "BotActionLog.h"))
        self.policy = code(text(AI / "ActionLogPolicy.h"))
        self.scripts = text(SRC / "TbScripts.cpp")

    def test_no_retention_thread_is_started(self):
        # #416 only places the files where LogsDir points; automatic retention
        # is designed separately (issue #467). A worker, a sweep or a timer
        # coming back here means that design landed in the wrong change.
        self.assertFalse((AI / "ActionLogRetention.h").exists(),
                         "the retention header is back")
        for name, source in (("BotActionLog.cpp", self.cpp_code),
                             ("BotActionLog.h", self.header),
                             ("ActionLogPolicy.h", self.policy)):
            for token in ("std::thread", "<thread>", "ActionLogRetention", "SweepBotLogDir",
                          "PickActionLogDeletions", "ActionLogSweepDue", "sRetentionWorker",
                          "kActionLogSweepIntervalSec"):
                self.assertNotIn(token, source,
                                 f"{name} still starts or schedules retention ({token})")
        body = function_body(code(self.scripts), r"void\s+OnBeforeMapsUpdate\s*\(")
        self.assertNotIn("BotActionLog::", body,
                         "the world tick still schedules action log retention")

    def test_retention_config_and_its_docs_are_gone(self):
        config = code(text(AI / "PlayerbotAIConfig.h")) + code(text(AI / "PlayerbotAIConfig.cpp"))
        for token in ("ActionLogMaxAgeDays", "ActionLogMaxTotalMB",
                      "actionLogMaxAgeDays", "actionLogMaxTotalMB"):
            self.assertNotIn(token, config, f"{token} is still read or stored")
        logging = text(ROOT / "docs" / "server" / "settings" / "logging.md")
        self.assertIn("no automatic retention", logging.lower(),
                      "the logging manual does not say that retention is absent")
        self.assertIn("issues/467", logging,
                      "the logging manual does not point retention at its issue")


class Shutdown(unittest.TestCase):
    def setUp(self):
        self.scripts = text(SRC / "TbScripts.cpp")
        self.scripts_code = code(self.scripts)
        self.cpp = text(AI / "BotActionLog.cpp")
        self.cpp_code = code(self.cpp)

    def test_shutdown_saves_and_logs_out_bots_before_touching_the_log(self):
        # The log must stop writing before the bot save pass, and nothing may
        # touch it afterwards: the exit must not wait on the log volume.
        shutdown = function_body(self.scripts_code, r"void\s+OnShutdown\s*\(")
        begin_pos = shutdown.index("BotActionLog::BeginShutdown()")
        logout_pos = shutdown.index("BotMgr::Instance().LogoutAll(")
        update_pos = shutdown.index("BotMgr::Instance().Update(0)")
        self.assertLess(begin_pos, logout_pos,
                        "bots are logged out before the action log stops writing")
        self.assertLess(logout_pos, update_pos)
        self.assertNotIn("BotActionLog::", shutdown[update_pos:],
                         "shutdown still touches the action log after the bot save pass")

    def test_shutdown_close_path_does_no_io_and_starts_no_thread(self):
        # At shutdown every close path must not write a footer, flush or close:
        # a stalled log volume would hold the bot saves and then the exit.
        begin_body = function_body(self.cpp_code, r"void\s+BotActionLog::BeginShutdown\s*\(")
        self.assertIn("sShuttingDown.store(true", begin_body)

        for signature in (r"void\s+BotActionLog::Close\s*\(\s*uint32",
                          r"void\s+BotActionLog::CloseAll\s*\(",
                          r"void\s+BotActionLog::RefreshScope\s*\("):
            body = function_body(self.cpp_code, signature)
            self.assertIn("DisposeHandle", body,
                          f"{signature} does not close files through the shared close path")

        dispose_body = function_body(self.cpp_code, r"static\s+void\s+DisposeHandle\s*\(")
        guard_pos = dispose_body.index("sShuttingDown")
        for call in ("std::fputs", "std::fflush", "std::fclose"):
            self.assertIn(call, dispose_body,
                          f"the close path does not {call} on the normal path")
            self.assertLess(guard_pos, dispose_body.index(call),
                            f"the close path calls {call} before the shutdown check")
        for token in ("std::thread", "detach", "wait_for"):
            self.assertNotIn(token, dispose_body,
                             f"the close path waits or starts a thread ({token})")

        append_body = function_body(self.cpp_code, r"void\s+BotActionLog::AppendLine\s*\(")
        self.assertIn("sShuttingDown", append_body,
                      "AppendLine() can still block on the log volume during shutdown")
        first_write = min(append_body.index(call) for call in ("fwrite", "fputc", "fflush"))
        self.assertLess(append_body.index("sShuttingDown"), first_write,
                        "AppendLine() writes before it checks the shutdown phase")

        open_body = function_body(self.cpp_code, r"std::FILE\*\s+BotActionLog::Open\s*\(")
        self.assertIn("sShuttingDown", open_body,
                      "Open() still creates a file during shutdown")

    def test_shutdown_stays_out_of_the_module_only_build(self):
        # BotActionLog.cpp is compiled only with the engine, and only that build
        # has ai/playerbot on its include path: the include and the shutdown call
        # must sit inside the slice guard, or the module-only build stops.
        lines = self.scripts.splitlines()
        for marker in ('#include "ai/playerbot/BotActionLog.h"',
                       "BotActionLog::BeginShutdown()"):
            index = next((i for i, line in enumerate(lines) if marker in line), None)
            self.assertIsNotNone(index, f"TbScripts.cpp no longer names {marker}")
            stack = []
            for line in lines[:index]:
                stripped = line.strip()
                if stripped.startswith(("#if", "#ifdef", "#ifndef")):
                    stack.append("TORTOISEBOTS_SLICE1" in stripped)
                elif stripped.startswith("#endif") and stack:
                    stack.pop()
            self.assertTrue(any(stack), f"{marker} is outside #ifdef TORTOISEBOTS_SLICE1")


class Destination(unittest.TestCase):
    def setUp(self):
        self.cpp = code(text(AI / "BotActionLog.cpp"))
        self.policy = text(AI / "ActionLogPolicy.h")

    def test_configured_folder_is_created_with_its_parents(self):
        # A fresh install often has no LogsDir yet; a leaf-only mkdir would fail
        # with ENOENT and leave the documented folder missing forever.
        ensure = function_body(self.cpp, r"std::string\s+BotActionLog::EnsureLogDir\s*\(")
        self.assertIn("create_directories(configured", ensure)
        self.assertIn("ec.message()", ensure, "a failed create does not report its OS reason")

    def test_files_follow_the_resolved_logsdir_folder(self):
        build = function_body(self.cpp, r"std::string\s+BotActionLog::BuildPath\s*\(")
        self.assertIn("sPlayerbotAIConfig.actionLogDir", build,
                      "BuildPath() still guesses a folder instead of using LogsDir")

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
        for token in ("kActionLogOpenRetryMs", "ActionLogOpenRetryDue", "ActionLogDir"):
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
