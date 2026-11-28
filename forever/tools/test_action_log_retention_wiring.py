#!/usr/bin/env python3
"""Wiring and runtime pins for the per-bot action log's retention and blocked-destination brake.

The world tick cannot run here (no server), so these tests pin:
1. The world tick schedules retention off-thread (never running a synchronous
   folder walk on the world thread) and shutdown never stops or drains the log.
2. Retention opens the bots directory without following symlinks and anchors
   enumeration and deletion to that directory handle, coordinated with log opens.
3. Both pure policy checks (tools/test_action_log_policy.cpp) and real
   filesystem + concurrency checks (tools/test_action_log_retention.cpp) build
   and pass.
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
RETENTION_TEST = TOOLS / "test_action_log_retention.cpp"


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

    def test_world_tick_schedules_maintenance_and_shutdown_never_waits_on_the_log(self):
        # Maintain must run from the world tick, while shutdown must never stop,
        # drain or close the log: exit may not wait on a stalled volume.
        body = function_body(self.scripts_code, r"void\s+OnBeforeMapsUpdate\s*\(")
        self.assertIn("BotActionLog::Maintain()", body,
                      "the world tick no longer runs the action log's maintenance: nothing prunes the files")
        shutdown = function_body(self.scripts_code, r"void\s+OnShutdown\s*\(")
        self.assertNotIn("BotActionLog::Shutdown()", shutdown,
                         "OnShutdown still stops or drains the action log")
        self.assertNotIn("BotActionLog::CloseAll()", shutdown,
                         "OnShutdown still closes action log files")
        self.assertIn('#include "ai/playerbot/BotActionLog.h"', self.scripts,
                      "TbScripts.cpp does not include the action log it maintains")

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
        # At shutdown the close path must not write a footer, flush, close,
        # release a name to retention or start a worker: a stalled log volume
        # would hold the bot saves and then the process exit.
        begin_body = function_body(self.cpp_code, r"void\s+BotActionLog::BeginShutdown\s*\(")
        self.assertIn("sShuttingDown.store(true", begin_body)

        close_body = function_body(self.cpp_code, r"void\s+BotActionLog::Close\s*\(\s*uint32")
        self.assertIn("DisposeHandle", close_body,
                      "Close() does not go through the shared close path")

        all_body = function_body(self.cpp_code, r"void\s+BotActionLog::CloseAll\s*\(")
        self.assertIn("DisposeHandle", all_body,
                      "CloseAll() does not close files through the shared close path")

        dispose_body = function_body(self.cpp_code, r"static\s+void\s+DisposeHandle\s*\(")
        self.assertIn("sShuttingDown", dispose_body,
                      "the close path ignores the shutdown phase")
        self.assertIn("CloseBotActionLogFile", dispose_body,
                      "the close path does not go through the shared close helper")
        for token in ("fprintf", "fflush", "fclose", "Enqueue", "std::thread"):
            self.assertNotIn(token, dispose_body,
                             f"the close path still touches the stream at shutdown ({token})")

        self.assertNotRegex(self.cpp_code, r"BotActionLog::Shutdown\s*\(",
                            "BotActionLog::Shutdown still exists; the exit must not touch the log")

        append_body = function_body(self.cpp_code, r"void\s+BotActionLog::AppendLine\s*\(")
        self.assertIn("sShuttingDown", append_body,
                      "AppendLine() can still block on the log volume during shutdown")

        open_body = function_body(self.cpp_code, r"std::FILE\*\s+BotActionLog::Open\s*\(")
        self.assertIn("sShuttingDown", open_body,
                      "Open() still creates a file during shutdown")

        retention = code(text(AI / "ActionLogRetention.h"))
        self.assertNotIn("ActionLogCloseWorker", retention,
                         "the shutdown close worker is still in the retention header")
        helper_body = function_body(retention, r"inline\s+void\s+CloseBotActionLogFile\s*\(")
        guard_pos = helper_body.index("shuttingDown")
        for call in ("std::fputs", "std::fflush", "std::fclose", "active.Release"):
            self.assertIn(call, helper_body,
                          f"CloseBotActionLogFile does not {call} on the normal path")
            self.assertLess(guard_pos, helper_body.index(call),
                            f"CloseBotActionLogFile touches the file ({call}) before the shutdown check")
        for token in ("std::thread", "detach", "wait_for"):
            self.assertNotIn(token, helper_body,
                             f"CloseBotActionLogFile waits or starts a thread ({token})")

    def test_worker_shutdown_is_bounded_and_state_is_shared(self):
        retention = code(text(AI / "ActionLogRetention.h"))
        shutdown_body = function_body(retention, r"bool\s+Shutdown\s*\(")
        self.assertIn("wait_for", shutdown_body,
                      "ActionLogRetentionWorker::Shutdown() must wait with a bounded deadline")
        self.assertIn("detach()", shutdown_body,
                      "ActionLogRetentionWorker::Shutdown() must detach a stalled worker at deadline")
        self.assertIn("std::shared_ptr<State>", retention,
                      "ActionLogRetentionWorker/ActiveRegistry must isolate worker state behind shared ownership")

    def test_maintenance_and_shutdown_stay_out_of_the_module_only_build(self):
        # BotActionLog.cpp is compiled only with the engine, and only that build
        # has ai/playerbot on its include path: the include and both calls must
        # sit inside the slice guard, or the module-only build stops.
        lines = self.scripts.splitlines()
        for marker in ('#include "ai/playerbot/BotActionLog.h"',
                       "BotActionLog::Maintain()",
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

    def test_maintain_dispatches_to_background_worker_not_inline_sweep(self):
        maintain = function_body(self.cpp_code, r"void\s+BotActionLog::Maintain\s*\(")
        self.assertNotRegex(maintain, r"\bSweep\s*\(",
                            "Maintain() still runs Sweep() synchronously on the world thread")
        self.assertIn("TrySchedule", maintain,
                      "Maintain() does not schedule retention onto the background worker")
        self.assertIn("IsInFlight", maintain,
                      "Maintain() does not enforce at most one sweep in flight")
        run_sweep = function_body(self.cpp_code, r"static\s+void\s+RunSweep\s*\(")
        self.assertIn("SweepBotLogDir", run_sweep)

    def test_retention_does_not_follow_symlinked_bots_dir_and_coordinates_opens(self):
        # Retention must not use symlink-following fs::is_directory on the bots folder.
        self.assertNotIn("ResolveBotLogDir", self.cpp_code,
                         "symlink-following ResolveBotLogDir is still present")
        open_body = function_body(self.cpp_code, r"std::FILE\*\s+BotActionLog::Open\s*\(")
        self.assertIn("sActiveLogs", open_body,
                      "Open() does not register active filenames with retention")
        self.assertIn("TryReset", open_body,
                      "Open() does not skip filenames currently reserved for deletion")
        for fn_sig in (r"void\s+BotActionLog::Close\s*\(\s*uint32",
                       r"void\s+BotActionLog::CloseAll\s*\(",
                       r"void\s+BotActionLog::RefreshScope\s*\("):
            body = function_body(self.cpp_code, fn_sig)
            self.assertIn("DisposeHandle", body,
                          f"{fn_sig} closes a file without releasing its name for retention")
        dispose_body = function_body(self.cpp_code, r"static\s+void\s+DisposeHandle\s*\(")
        self.assertIn("CloseBotActionLogFile", dispose_body,
                      "the shared close path does not release closed log filenames from retention guard")
        helper_body = function_body(code(text(AI / "ActionLogRetention.h")),
                                    r"inline\s+void\s+CloseBotActionLogFile\s*\(")
        self.assertIn("active.Release", helper_body,
                      "the shared close helper does not release closed log filenames from retention guard")
        append_body = function_body(self.cpp_code, r"void\s+BotActionLog::AppendLine\s*\(")
        self.assertIn("sActiveLogs.Release", append_body,
                      "AppendLine does not release a rotated file's name from retention guard")

    def test_configured_folder_is_created_with_its_parents(self):
        # A fresh install often has no LogsDir yet; a leaf-only mkdir would fail
        # with ENOENT and leave the documented folder missing forever.
        ensure = function_body(self.cpp_code, r"std::string\s+BotActionLog::EnsureLogDir\s*\(")
        self.assertIn("create_directories(configured", ensure)
        self.assertIn("ec.message()", ensure, "a failed create does not report its OS reason")

    def test_windows_retention_does_not_delete_by_path(self):
        # Windows lacks dirfd-anchored unlinkat here; path-based fs::remove after
        # IsWindowsDirSafe can delete from a replacement directory at the same path.
        retention = text(AI / "ActionLogRetention.h")
        m = re.search(r"#ifndef\s+_WIN32\b.*?#else\s*//\s*_WIN32(.*?)#endif\s*//\s*_WIN32", retention, re.DOTALL)
        self.assertIsNotNone(m, "missing #else // _WIN32 retention block in ActionLogRetention.h")
        win_block = code(m.group(1))
        self.assertNotIn("fs::remove", win_block,
                         "Windows retention still deletes files by path via fs::remove")
        self.assertNotIn("DeleteFile", win_block,
                         "Windows retention still deletes files by path via DeleteFile")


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


class RetentionRuntimeTest(unittest.TestCase):
    def test_retention_runtime_test_builds_and_passes(self):
        build = tempfile.mkdtemp(prefix="action-log-retention-")
        binary = os.path.join(build, "test_action_log_retention")
        subprocess.run(
            ["g++", "-std=c++17", "-O1", "-Wall", "-Wextra", "-pthread",
             "-I", str(ROOT), str(RETENTION_TEST), "-o", binary],
            check=True, cwd=str(ROOT),
        )
        run = subprocess.run([binary], capture_output=True, text=True, timeout=60)
        self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
        self.assertIn("test_action_log_retention: all checks passed", run.stdout)


if __name__ == "__main__":
    unittest.main()
