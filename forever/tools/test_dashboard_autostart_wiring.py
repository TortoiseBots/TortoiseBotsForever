"""Wiring pins for the auto-started observability dashboard (issue #417): the server starts the dashboard program itself.

Proves, by reading the sources, that (1) the launcher is a host file with no database call, (2) it is off unless the module and
telemetry are on and the AutoStart key says so, (3) the program starts once, after the module's data tables are written, and is
stopped with the world, (4) a dashboard already answering on a port in the span is reused instead of a second copy, (5) the
ForeverCore settings come from the server config, (6) a GM sees the address after logging in, (7) the keys and their code
fallbacks match forever/conf/tortoisebots.conf.dist, and (8) the file is in both builds.

Run: python3 -m unittest forever/tools/test_dashboard_autostart_wiring.py
"""
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
LAUNCHER_CPP = ROOT / "forever/src/host/TbDashboardLauncher.cpp"
LAUNCHER_H = ROOT / "forever/src/host/TbDashboardLauncher.h"
POLICY = ROOT / "forever/src/host/TbDashboardAutostartPure.h"
SCRIPTS = ROOT / "forever/src/TbScripts.cpp"
CONF = ROOT / "forever/conf/tortoisebots.conf.dist"
DOC = ROOT / "docs/server/dashboard.md"
CMAKE = ROOT / "CMakeLists.txt"


def text(path):
    return path.read_text()


def conf_value(key):
    match = re.search(r"(?m)^%s\s*=\s*(.*?)\s*$" % re.escape(key), text(CONF))
    if not match:
        raise AssertionError("%s missing from forever/conf/tortoisebots.conf.dist" % key)
    return match.group(1).strip()


class DashboardAutostartWiring(unittest.TestCase):
    def test_launcher_is_a_host_file(self):
        for path in (LAUNCHER_CPP, LAUNCHER_H, POLICY):
            self.assertTrue(path.is_file(), "%s missing" % path)
        cpp = text(LAUNCHER_CPP)
        self.assertIn('#include "TbDashboardAutostartPure.h"', cpp)
        for call in ("dashboard_autostart::LocateBinary", "dashboard_autostart::ChooseHttpPort",
                     "dashboard_autostart::EffectiveHttpHost", "dashboard_autostart::BuildLaunchPlan"):
            self.assertIn(call, cpp)

    def test_no_database_access(self):
        # The launcher only reads the core's config; the dashboard program talks to the databases itself.
        for path in (LAUNCHER_CPP, POLICY):
            body = text(path)
            for word in ("PreparedStatement", "->Query(", ".Query(", "SELECT ", "INSERT ", "DELETE FROM"):
                self.assertNotIn(word, body, "%s names %s" % (path.name, word))

    def test_off_unless_module_and_telemetry_and_the_key_are_on(self):
        cpp = text(LAUNCHER_CPP)
        self.assertIn('GetBoolDefault("TortoiseBots.Dashboard.Enable", true)', cpp)
        self.assertIn("BotMgr::Instance().Enabled()", cpp)
        start = re.search(r"void Start\(\)\s*\{(.*?)\n\}", cpp, re.S).group(1)
        self.assertIn("if (!Enabled())", start, "the module and the telemetry switch gate the start")
        self.assertIn('GetBoolDefault("TortoiseBots.Dashboard.AutoStart", true)', start)
        # Exactly one program per server process.
        self.assertIn("g_started.exchange(true)", start)

    def test_starts_after_the_data_tables_and_stops_with_the_world(self):
        scripts = text(SCRIPTS)
        self.assertEqual(scripts.count("dashboard_launch::Start();"), 1)
        self.assertEqual(scripts.count("dashboard_launch::Stop();"), 1)

        init = re.search(r"void OnWorldInitialized\(\) override\s*\{(.*?)\n    \}", scripts, re.S).group(1)
        self.assertIn("dashboard_launch::Start();", init)
        self.assertLess(init.index("TortoiseBots::Dashboard::WriteItemsFile();"),
                        init.index("dashboard_launch::Start();"),
                        "the dashboard must find the module's tables")

        shutdown = re.search(r"void OnShutdown\(\) override\s*\{(.*?)\n    \}", scripts, re.S).group(1)
        self.assertIn("dashboard_launch::Stop();", shutdown)
        self.assertLess(shutdown.index('BotMgr::Instance().LogoutAll("server shutdown");'),
                        shutdown.index("dashboard_launch::Stop();"),
                        "the last roster must reach the dashboard before it stops")

    def test_an_existing_dashboard_is_reused(self):
        cpp = text(LAUNCHER_CPP)
        self.assertIn("choice.alreadyRunning", cpp)
        already = cpp.index("if (choice.alreadyRunning)")
        spawn = cpp.index("posix_spawn") if "posix_spawn" in cpp else cpp.index("CreateProcessA")
        self.assertLess(already, spawn, "the reuse check must come before the program is started")

    def test_only_the_program_it_started_is_stopped(self):
        cpp = text(LAUNCHER_CPP)
        stop = re.search(r"void Stop\(\)\s*\{(.*?)\n\}", cpp, re.S).group(1)
        self.assertIn("g_childPid > 0", stop)
        self.assertIn("g_childProcess", stop)
        # A reused dashboard was never spawned, so it has no child handle and is left running.
        self.assertNotIn("kill(0", stop)

    def test_forever_settings_come_from_the_server(self):
        cpp = text(LAUNCHER_CPP)
        self.assertIn('"-core=forever"', text(POLICY))
        for key in ("LoginDatabase.Info", "CharacterDatabase.Info", "WorldDatabase.Info", "LogsDir"):
            self.assertIn(key, cpp)
        self.assertIn('GetStringDefault("TortoiseBots.Dashboard.DataDir", "")', cpp)
        self.assertIn('GetStringDefault("TortoiseBots.Dashboard.ArtDir", "")', cpp)
        self.assertIn('GetBoolDefault("TortoiseBots.Dashboard.Ui3D", true)', cpp)
        self.assertIn('GetIntDefault("TortoiseBots.Dashboard.HttpPort", kDefaultHttpPort)', cpp)
        self.assertIn("constexpr uint16_t kDefaultHttpPort = 8095;", cpp)
        self.assertIn('GetStringDefault("TortoiseBots.Dashboard.HttpHost", "")', cpp)
        self.assertIn('GetStringDefault("TortoiseBots.Dashboard.Bin", "")', cpp)

    def test_container_binds_all_interfaces(self):
        cpp = text(LAUNCHER_CPP)
        self.assertIn('"/.dockerenv"', cpp)
        self.assertIn('"/run/.containerenv"', cpp)
        policy = text(POLICY)
        self.assertIn('return inContainer ? "0.0.0.0" : "127.0.0.1";', policy)

    def test_a_gm_sees_the_address_after_logging_in(self):
        scripts = text(SCRIPTS)
        login = re.search(r"void OnLogin\(Player\* player, bool /\*firstLogin\*\/\) override", scripts)
        self.assertIsNotNone(login)
        body = scripts[login.start():]
        body = body[:body.index("void OnLevelChanged")]
        self.assertIn("dashboard_launch::HttpPort()", body)
        self.assertIn("SEC_GAMEMASTER", body)
        self.assertIn("http://localhost:%u/dashboard", body)
        self.assertIn("dashboard_launch::Enabled()", body)

    def test_code_fallbacks_match_the_shipped_conf(self):
        self.assertEqual(conf_value("TortoiseBots.Dashboard.AutoStart"), "1")
        self.assertEqual(conf_value("TortoiseBots.Dashboard.HttpPort"), "8095")
        self.assertEqual(conf_value('TortoiseBots.Dashboard.HttpHost'), '""')
        self.assertEqual(conf_value('TortoiseBots.Dashboard.Bin'), '""')
        self.assertEqual(conf_value('TortoiseBots.Dashboard.DataDir'), '""')
        self.assertEqual(conf_value('TortoiseBots.Dashboard.ArtDir'), '""')
        self.assertEqual(conf_value("TortoiseBots.Dashboard.Ui3D"), "1")

        cpp = text(LAUNCHER_CPP)
        self.assertIn('GetBoolDefault("TortoiseBots.Dashboard.AutoStart", true)', cpp)
        self.assertIn('GetIntDefault("TortoiseBots.Dashboard.HttpPort", kDefaultHttpPort)', cpp)
        self.assertIn("constexpr uint16_t kDefaultHttpPort = 8095;", cpp)
        self.assertIn('GetBoolDefault("TortoiseBots.Dashboard.Ui3D", true)', cpp)

        # Each key is documented where an operator looks for it.
        doc = text(DOC)
        for key in ("TortoiseBots.Dashboard.AutoStart", "TortoiseBots.Dashboard.HttpPort",
                    "TortoiseBots.Dashboard.HttpHost", "TortoiseBots.Dashboard.Bin",
                    "TortoiseBots.Dashboard.DataDir", "TortoiseBots.Dashboard.ArtDir",
                    "TortoiseBots.Dashboard.Ui3D"):
            self.assertIn(key, doc)

    def test_built_in_both_builds(self):
        # The CMake glob takes every forever/src file; only files named TbHost* (and the listed slice-only ones) are filtered.
        cmake = text(CMAKE)
        self.assertIn("${CMAKE_CURRENT_SOURCE_DIR}/forever/src/*.cpp", cmake)
        self.assertEqual(cmake.count("TortoiseBots: downloading the dashboard"), 0,
                         "the program is not fetched by this build")
        for line in cmake.splitlines():
            if "FILTER PRIVATE_SOURCES EXCLUDE" in line:
                self.assertNotIn("TbDashboardLauncher", line)


if __name__ == "__main__":
    unittest.main()
