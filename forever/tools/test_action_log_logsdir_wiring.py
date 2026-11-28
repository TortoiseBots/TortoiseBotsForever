#!/usr/bin/env python3
"""Wiring pins for the per-bot action log's LogsDir location, its blocked-destination brake, and its startup-only retention.

The world tick and shutdown cannot run here (no server), so these tests pin:
1. Retention is one pass at world initialisation, before any bot logs in: no
   thread, timer or world-tick work, and no cleanup at shutdown.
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


class StartupRetention(unittest.TestCase):
    def setUp(self):
        self.cpp = text(AI / "BotActionLog.cpp")
        self.cpp_code = code(self.cpp)
        self.header = code(text(AI / "BotActionLog.h"))
        self.policy = code(text(AI / "ActionLogPolicy.h"))
        self.scripts = text(SRC / "TbScripts.cpp")
        self.scripts_code = code(self.scripts)

    def test_no_retention_thread_timer_or_tick_work(self):
        # #467: the pass is one bounded batch at startup. A worker, a sweep
        # interval or a world-tick hook coming back means the dropped design
        # landed here again.
        self.assertFalse((AI / "ActionLogRetention.h").exists(),
                         "the background retention header is back")
        for name, source in (("BotActionLog.cpp", self.cpp_code),
                             ("BotActionLog.h", self.header),
                             ("ActionLogPolicy.h", self.policy)):
            for token in ("std::thread", "<thread>",
                          "sRetentionWorker", "kActionLogSweepIntervalSec"):
                self.assertNotIn(token, source,
                                 f"{name} starts or schedules a retention worker ({token})")
        for hook in (r"void\s+OnBeforeMapsUpdate\s*\(",
                     r"void\s+OnConfigLoad\s*\("):
            body = function_body(self.scripts_code, hook)
            self.assertNotIn("RunStartupRetention", body,
                             "retention is scheduled outside the world initialisation")
            self.assertNotIn("BotActionLog::", body,
                             "the world tick or a config reload touches the action log")

    def test_retention_runs_once_at_world_init_before_bots_login(self):
        body = function_body(self.scripts_code, r"void\s+OnWorldInitialized\s*\(")
        self.assertIn("BotActionLog::RunStartupRetention()", body,
                      "the startup cleanup is not called")
        self.assertEqual(body.count("RunStartupRetention"), 1,
                         "the startup cleanup is called more than once")
        # The key comes from the engine's own config file, which is read first.
        self.assertLess(body.index("LoadEngineConfig()"), body.index("RunStartupRetention"),
                        "retention reads its key before the config load")
        self.assertIn("ConfigReady()", body,
                      "retention runs without the config that holds its key")

    def test_retention_deletes_anchored_and_skips_windows(self):
        # Windows cannot anchor a path-based delete to the folder it listed, so
        # the pass must do nothing there (#424's decision).
        body = function_body(self.cpp_code, r"void\s+BotActionLog::RunStartupRetention\s*\(")
        self.assertIn("#ifdef _WIN32", body)
        win = body[body.index("#ifdef _WIN32"):body.index("#else", body.index("#ifdef _WIN32"))]
        self.assertNotIn("unlink", win, "Windows still deletes by path")
        self.assertIn("scheduled task", win)
        # POSIX opens the folder itself (no-follow) and deletes through its fd.
        sweep = function_body(self.cpp_code, r"bool\s+SweepActionLogDir\s*\(")
        for token in ("O_NOFOLLOW", "fdopendir", "AT_SYMLINK_NOFOLLOW", "unlinkat"):
            self.assertIn(token, sweep, f"the POSIX pass is not anchored ({token})")
        self.assertIn("ActionLogEntryDeletable", sweep,
                      "the pass can delete an entry that is not a regular log file")
        self.assertIn("PickActionLogDeletions", sweep)
        self.assertIn("kActionLogRetentionMaxDeletes", self.policy)

    def test_retention_config_and_docs_name_it(self):
        config = code(text(AI / "PlayerbotAIConfig.h")) + code(text(AI / "PlayerbotAIConfig.cpp"))
        self.assertIn("ActionLogMaxAgeDays", config, "the age key is not read or stored")
        self.assertIn('GetIntDefault("AiPlayerbot.ActionLogMaxAgeDays", 3)', config,
                      "the key's code fallback is not the shipped 3 days")
        logging = text(ROOT / "docs" / "server" / "settings" / "logging.md")
        self.assertIn("AiPlayerbot.ActionLogMaxAgeDays", logging,
                      "the logging manual does not document the age key")
        self.assertIn("scheduled task", logging.lower(),
                      "the logging manual has no external-cleanup alternative")
        self.assertNotIn("ActionLogMaxTotalMB", code(text(AI / "PlayerbotAIConfig.cpp")),
                         "the dropped size key is read again")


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
                       "BotActionLog::BeginShutdown()",
                       "BotActionLog::RunStartupRetention()"):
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
