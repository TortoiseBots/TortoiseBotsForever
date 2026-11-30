// Standalone test of the dashboard autostart decisions (forever/src/host/TbDashboardAutostartPure.h):
//   g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_dashboard_autostart_policy.cpp -o /tmp/test_dashboard_autostart_policy && /tmp/test_dashboard_autostart_policy
//
// The rules the launcher applies once, when the world starts: read the server's database login, find the
// dashboard program next to the executable, pick the configured HTTP port or the next free one (reusing a
// dashboard that already answers), bind loopback or all interfaces, and build the ForeverCore arguments
// and environment without putting the database password on the command line.

#include "../src/host/TbDashboardAutostartPure.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace dash = TortoiseBots::dashboard_autostart;

static int checks = 0;
#define CHECK(cond) do { \
    ++checks; \
    if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); std::exit(1); } \
} while (0)

namespace {

std::string FindEnv(dash::LaunchPlan const& plan, std::string const& key)
{
    for (auto const& kv : plan.env)
        if (kv.key == key)
            return kv.value;
    return "";
}

bool HasEnv(dash::LaunchPlan const& plan, std::string const& key)
{
    for (auto const& kv : plan.env)
        if (kv.key == key)
            return true;
    return false;
}

bool Has(dash::LaunchPlan const& plan, std::string const& arg)
{
    for (auto const& a : plan.args)
        if (a == arg)
            return true;
    return false;
}

std::string FindPrefix(dash::LaunchPlan const& plan, std::string const& prefix)
{
    for (auto const& a : plan.args)
        if (a.rfind(prefix, 0) == 0)
            return a;
    return "";
}

void TestParseDbInfo()
{
    {
        dash::DbInfo info = dash::ParseDbInfo("\"127.0.0.1;3310;trinity;secret;auth\"", "auth");
        CHECK(info.valid);
        CHECK(info.host == "127.0.0.1");
        CHECK(info.port == "3310");
        CHECK(info.user == "trinity");
        CHECK(info.password == "secret");
        CHECK(info.database == "auth");
    }
    {
        // An empty password ("host;port;user;;db") stays empty rather than falling back to the default.
        dash::DbInfo info = dash::ParseDbInfo("10.0.0.5;3307;botuser;;custom_char", "characters");
        CHECK(info.valid);
        CHECK(info.host == "10.0.0.5");
        CHECK(info.port == "3307");
        CHECK(info.user == "botuser");
        CHECK(info.password.empty());
        CHECK(info.database == "custom_char");
    }
    {
        // Missing settings use ForeverCore's own login defaults.
        dash::DbInfo info = dash::ParseDbInfo("", "world");
        CHECK(!info.valid);
        CHECK(info.host == "127.0.0.1");
        CHECK(info.port == "3306");
        CHECK(info.user == "trinity");
        CHECK(info.password == "trinity");
        CHECK(info.database == "world");
    }
    {
        dash::DbInfo info = dash::ParseDbInfo("127.0.0.1;3306;trinity;trinity;", "auth");
        CHECK(info.valid);
        CHECK(info.database == "auth");
    }
    {
        // The sixth field is the core's optional ssl flag, not part of the database name.
        dash::DbInfo info = dash::ParseDbInfo("127.0.0.1;3306;trinity;trinity;auth;ssl", "auth");
        CHECK(info.valid);
        CHECK(info.host == "127.0.0.1");
        CHECK(info.password == "trinity");
        CHECK(info.database == "auth");

        dash::DbInfo off = dash::ParseDbInfo("127.0.0.1;3306;trinity;trinity;characters;", "characters");
        CHECK(off.valid);
        CHECK(off.database == "characters");
    }
    {
        // A setting the core cannot connect with (not five or six fields) keeps the shipped login and this file's
        // default database instead of a half-parsed one.
        dash::DbInfo info = dash::ParseDbInfo("127.0.0.1;3306;trinity", "world");
        CHECK(!info.valid);
        CHECK(info.host == "127.0.0.1");
        CHECK(info.database == "world");
    }
}

void TestPaths()
{
    CHECK(dash::DirName("/opt/wow/bin/worldserver") == "/opt/wow/bin");
    CHECK(dash::DirName("C:\\Forever\\worldserver.exe") == "C:\\Forever");
    CHECK(dash::DirName("worldserver") == ".");
    CHECK(dash::DirName("/worldserver") == "/");

    CHECK(dash::JoinPath("/opt/wow/bin", "tortoise-observability", false) == "/opt/wow/bin/tortoise-observability");
    CHECK(dash::JoinPath("/opt/wow/bin/", "tortoise-observability", false) == "/opt/wow/bin/tortoise-observability");
    CHECK(dash::JoinPath("C:\\Forever\\", "tortoise-observability.exe", true) == "C:\\Forever\\tortoise-observability.exe");
    CHECK(dash::JoinPath(".", "dashboard.log", false) == "dashboard.log");

    CHECK(dash::LogFilePath("/srv/logs", false) == "/srv/logs/dashboard.log");
    CHECK(dash::IconCacheDir("/srv/logs", false) == "/srv/logs/.icon-cache");
    CHECK(dash::LogFilePath("", false) == "dashboard.log");

    CHECK(dash::DataDirFromItemsFile("/srv/logs/tortoisebots-items.json") == "/srv/logs");
    CHECK(dash::DataDirFromItemsFile("tortoisebots-items.json") == ".");
    CHECK(dash::DataDirFromItemsFile("") == "");

    std::vector<std::string> linux = dash::CandidateFilenames(false);
    CHECK(linux.size() == 2);
    CHECK(linux[0] == "tortoise-observability-linux-amd64");
    CHECK(linux[1] == "tortoise-observability");

    std::vector<std::string> windows = dash::CandidateFilenames(true);
    CHECK(windows.size() == 2);
    CHECK(windows[0] == "tortoise-observability-windows-amd64.exe");
    CHECK(windows[1] == "tortoise-observability.exe");
}

void TestLocateBinary()
{
    auto exists = [](std::string const& path) {
        return path == "/opt/wow/bin/dash" || path == "/opt/wow/bin/tortoise-observability" ||
               path == "/opt/dash/tortoise-observability" || path == "C:\\Forever\\dash.exe";
    };

    CHECK(dash::LocateBinary("/opt/wow/bin", "/opt/dash/tortoise-observability", false, exists) == "/opt/dash/tortoise-observability");
    CHECK(dash::LocateBinary("/opt/wow/bin", "dash", false, exists) == "/opt/wow/bin/dash");
    CHECK(dash::LocateBinary("/opt/wow/bin", "missing", false, exists).empty());
    CHECK(dash::LocateBinary("/opt/wow/bin", "", false, exists) == "/opt/wow/bin/tortoise-observability");
    CHECK(dash::LocateBinary("/opt/empty", "", false, exists).empty());
    CHECK(dash::LocateBinary("C:\\Forever", "dash.exe", true, exists) == "C:\\Forever\\dash.exe");

    // A server started from the build folder is not next to the download: the build path is the last thing checked.
    auto existsWithBuild = [](std::string const& path) {
        return path == "/opt/wow/bin/tortoise-observability" || path == "/build/tortoise-observability/tortoise-observability-linux-amd64";
    };
    CHECK(dash::LocateBinary("/opt/empty", "", false, existsWithBuild, "/build/tortoise-observability/tortoise-observability-linux-amd64")
          == "/build/tortoise-observability/tortoise-observability-linux-amd64");
    CHECK(dash::LocateBinary("/opt/wow/bin", "", false, existsWithBuild, "/build/tortoise-observability/tortoise-observability-linux-amd64")
          == "/opt/wow/bin/tortoise-observability");
    // A configured path that is missing is a mistake the owner can fix; it does not fall back to the build copy.
    CHECK(dash::LocateBinary("/opt/empty", "missing", false, existsWithBuild, "/build/tortoise-observability/tortoise-observability-linux-amd64").empty());
    // A stale build path (the build folder moved) is ignored, not started.
    CHECK(dash::LocateBinary("/opt/empty", "", false, existsWithBuild, "/gone/tortoise-observability-linux-amd64").empty());
}

void TestResolveArtDir()
{
    auto isDir = [](std::string const& path) { return path == "/opt/wow/bin/forever-art"; };

    // The setting always wins, even when the installed set is there.
    CHECK(dash::ResolveArtDir("/srv/art", "/opt/wow/bin", false, isDir) == "/srv/art");
    // Empty setting: the build's installed set beside the server, else no art at all.
    CHECK(dash::ResolveArtDir("", "/opt/wow/bin", false, isDir) == "/opt/wow/bin/forever-art");
    CHECK(dash::ResolveArtDir("", "/opt/elsewhere", false, isDir).empty());
    CHECK(dash::ResolveArtDir("", "C:\\Forever", true, [](std::string const&) { return false; }).empty());
}

void TestEffectiveHttpHost()
{
    // Local only by default; a container publishes its port.
    CHECK(dash::EffectiveHttpHost("", "", false) == "127.0.0.1");
    CHECK(dash::EffectiveHttpHost("", "", true) == "0.0.0.0");
    // The module setting wins over the environment and the container rule.
    CHECK(dash::EffectiveHttpHost("192.168.1.10", "", true) == "192.168.1.10");
    CHECK(dash::EffectiveHttpHost("", "0.0.0.0", false) == "0.0.0.0");
}

void TestNormalizeBindHost()
{
    // The daemon's flag and net.Listen take neither URL brackets nor "*".
    CHECK(dash::NormalizeBindHost("") == "");
    CHECK(dash::NormalizeBindHost("[::1]") == "::1");
    CHECK(dash::NormalizeBindHost(" * ") == "0.0.0.0");
    CHECK(dash::NormalizeBindHost("0.0.0.0") == "0.0.0.0");
    CHECK(dash::NormalizeBindHost("192.168.1.10") == "192.168.1.10");
}

void TestProbeHost()
{
    // A wildcard bind address has no client address; the check uses its loopback.
    CHECK(dash::ProbeHost("") == "127.0.0.1");
    CHECK(dash::ProbeHost("0.0.0.0") == "127.0.0.1");
    CHECK(dash::ProbeHost(" * ") == "127.0.0.1");
    CHECK(dash::ProbeHost("::") == "::1");
    CHECK(dash::ProbeHost("0:0:0:0:0:0:0:0") == "::1");
    CHECK(dash::ProbeHost("[::]") == "::1");
    // A specific bind address is checked on that address and family.
    CHECK(dash::ProbeHost("::1") == "::1");
    CHECK(dash::ProbeHost("[::1]") == "::1");
    CHECK(dash::ProbeHost("192.168.1.10") == "192.168.1.10");
    CHECK(dash::ProbeHost(" dashboard.local ") == "dashboard.local");
}

void TestChooseHttpPort()
{
    using dash::PortState;
    auto allFree = [](uint16_t) { return PortState::Free; };
    auto configuredFree = dash::ChooseHttpPort(8095, allFree);
    CHECK(configuredFree.port == 8095);
    CHECK(!configuredFree.alreadyRunning);

    // A dashboard already running anywhere in the span wins over a free earlier port.
    auto runningLater = [](uint16_t port) { return port == 8097 ? PortState::Dashboard : PortState::Free; };
    auto running = dash::ChooseHttpPort(8095, runningLater);
    CHECK(running.port == 8097);
    CHECK(running.alreadyRunning);

    // Another program on the configured port is skipped; the first free port after it is used.
    auto foreignFirst = [](uint16_t port) { return port == 8095 ? PortState::Foreign : PortState::Free; };
    auto next = dash::ChooseHttpPort(8095, foreignFirst);
    CHECK(next.port == 8096);
    CHECK(!next.alreadyRunning);

    // Every port in the span held by another program: no dashboard.
    auto allForeign = [](uint16_t) { return PortState::Foreign; };
    auto none = dash::ChooseHttpPort(8095, allForeign);
    CHECK(none.port == 0);

    // The span never wraps past the last port.
    auto freeAbove = [](uint16_t port) { return port == 65535 ? PortState::Free : PortState::Foreign; };
    auto tail = dash::ChooseHttpPort(65530, freeAbove);
    CHECK(tail.port == 65535);

    // A zero setting means the default port.
    auto zero = dash::ChooseHttpPort(0, allFree);
    CHECK(zero.port == 8095);

    // The span is exactly ten ports, so 8096 is the first candidate the second scan sees.
    int probed = 0;
    auto counting = [&probed](uint16_t) { ++probed; return PortState::Free; };
    dash::ChooseHttpPort(9000, counting);
    CHECK(probed == 10);
}

void TestServerPortsAreTheOnesTheCoreOpens()
{
    // Review of 4238895f1: the list must hold the ports the pinned core really listens on, converted as the core
    // converts them, not drop an out-of-range setting.
    using dash::PortState;
    auto ports = [](int32_t world, int32_t ra, int32_t soap, int32_t status) { return dash::ServerPortsFromConfig(world, ra, soap, status); };
    // The defaults.
    auto d = ports(8085, 3443, 7878, 8087);
    CHECK(d.Has(8085) && d.Has(3443) && d.Has(7878) && d.Has(8087) && d.ports.size() == 4);
    // WorldServerPort is clamped to 1..65535 (World.cpp): 65536 listens on 65535, 0 on 1.
    CHECK(ports(65536, 3443, 7878, 8087).Has(65535));
    CHECK(ports(0, 3443, 7878, 8087).Has(1));
    // Ra.Port and SOAP.Port wrap (uint16 cast in Main.cpp): 73631 is 8095, -1 is 65535; a wrap to 0 is left out.
    CHECK(ports(8085, 3443, 73631, 8087).Has(8095));
    CHECK(ports(8085, -1, 7878, 8087).Has(65535));
    auto wrapsToZero = ports(8085, 65536, 7878, 8087);
    CHECK(!wrapsToZero.Has(0) && wrapsToZero.ports.size() == 3);
    // StatusServer.Port out of range: no status server starts, so nothing is reserved for it.
    auto badStatus = ports(8085, 3443, 7878, 70000);
    CHECK(badStatus.ports.size() == 3 && !badStatus.Has(uint16_t(70000)));
    // The review's two cases end on a free port, never on the core's.
    auto allFree = [](uint16_t) { return PortState::Free; };
    CHECK(dash::ChooseHttpPortAvoiding(65535, ports(65536, 3443, 7878, 8087), allFree).port != 65535);
    CHECK(dash::ChooseHttpPortAvoiding(8095, ports(8085, 3443, 73631, 8087), allFree).port == 8096);
}

void TestTheServersOwnPortsAreNeverTaken()
{
    // Windows live check of 55e74e901: the dashboard chooses before the world opens WorldServerPort, so the world's port
    // still probes Free. With WorldServerPort = 8095 (the dashboard's default) it took 8095 and the world could not start.
    using dash::PortState;
    dash::ServerPorts const server{ { 8095, 3443, 7878, 8087 } };
    std::vector<uint16_t> probed;
    auto allFree = [&probed](uint16_t port) { probed.push_back(port); return PortState::Free; };
    auto c = dash::ChooseHttpPortAvoiding(8095, server, allFree);
    CHECK(c.port == 8096);
    CHECK(!c.alreadyRunning);
    bool probedServerPort = false;
    for (uint16_t p : probed)
        probedServerPort = probedServerPort || server.Has(p);
    CHECK(!probedServerPort);   // never probed, so never taken and never mistaken for a dashboard
    // A server port inside the span is skipped too, not only the configured one.
    dash::ServerPorts const mid{ { 8097 } };
    auto foreignFirst = [](uint16_t port) { return port <= 8096 ? PortState::Foreign : PortState::Free; };
    CHECK(dash::ChooseHttpPortAvoiding(8095, mid, foreignFirst).port == 8098);
    // A port the server owns is not "our dashboard already running", whatever answers there.
    auto dashboardOn8095 = [](uint16_t port) { return port == 8095 ? PortState::Dashboard : PortState::Free; };
    auto r = dash::ChooseHttpPortAvoiding(8095, server, dashboardOn8095);
    CHECK(r.port == 8096 && !r.alreadyRunning);
    // Every other port of the span held: no dashboard rather than the server's port.
    auto othersForeign = [](uint16_t) { return PortState::Foreign; };
    CHECK(dash::ChooseHttpPortAvoiding(8095, server, othersForeign).port == 0);
    // No server port in the span: the same choice as before.
    dash::ServerPorts const elsewhere{ { 8085, 3443, 7878, 8087 } };
    CHECK(dash::ChooseHttpPortAvoiding(8095, elsewhere, [](uint16_t) { return PortState::Free; }).port == 8095);
    // A stop during the scan still aborts it.
    CHECK(dash::ChooseHttpPortAvoiding(8095, server, [](uint16_t) { return PortState::Free; }, [] { return true; }).port == 0);
}

void TestChooseHttpPortStop()
{
    using dash::PortState;
    // Stop() during the scan: the flag trips after the third probe, so the rest of the span never runs.
    int probed = 0;
    bool stopping = false;
    auto slowForeign = [&](uint16_t) { ++probed; if (probed == 3) stopping = true; return PortState::Foreign; };
    auto aborted = dash::ChooseHttpPort(8095, slowForeign, [&] { return stopping; });
    CHECK(aborted.port == 0);
    CHECK(!aborted.alreadyRunning);
    CHECK(probed == 3);

    // Without the flag the same scan probes the whole span.
    int full = 0;
    auto allForeign = [&](uint16_t) { ++full; return PortState::Foreign; };
    auto none = dash::ChooseHttpPort(8095, allForeign);
    CHECK(none.port == 0);
    CHECK(full == 10);

    // The default two-argument call still works: no stop requested, full span probed.
    int plain = 0;
    auto counting = [&](uint16_t) { ++plain; return PortState::Free; };
    auto free = dash::ChooseHttpPort(8095, counting);
    CHECK(free.port == 8095);
    CHECK(plain == 10);
}

void TestLooksLikeDashboardMetrics()
{
    CHECK(dash::LooksLikeDashboardMetrics("# HELP tortoisebots_snapshots_total snapshots\n# TYPE tortoisebots_snapshots_total counter\n"));
    CHECK(!dash::LooksLikeDashboardMetrics("<html><body>another web server</body></html>"));
    CHECK(!dash::LooksLikeDashboardMetrics(""));
}

void TestLaunchPlan()
{
    dash::LaunchInputs in;
    in.login = dash::ParseDbInfo("127.0.0.1;3310;trinity;secret;auth", "auth");
    in.character = dash::ParseDbInfo("127.0.0.1;3310;trinity;secret;characters", "characters");
    in.world = dash::ParseDbInfo("127.0.0.1;3310;trinity;secret;world", "world");
    in.dataDir = "/srv/logs";
    in.itemsFile = "/srv/logs/tortoisebots-items.json";
    in.uimapsFile = "/srv/logs/tortoisebots-uimaps.json";
    in.artDir = "/srv/art";
    in.traceDir = "/srv/logs/runs";
    in.httpHost = "127.0.0.1";
    in.httpPort = 8097;
    in.udpPort = 9195;
    in.ui3d = true;

    dash::LaunchPlan plan = dash::BuildLaunchPlan(in);

    // ForeverCore flavor and the server's own database login.
    CHECK(Has(plan, "-core=forever"));
    CHECK(Has(plan, "-db-host=127.0.0.1"));
    CHECK(Has(plan, "-db-port=3310"));
    CHECK(Has(plan, "-db-user=trinity"));
    CHECK(Has(plan, "-db-name=auth"));
    CHECK(Has(plan, "-db-char=characters"));
    CHECK(Has(plan, "-db-world=world"));
    CHECK(Has(plan, "-http-host=127.0.0.1"));
    CHECK(Has(plan, "-http-port=8097"));
    CHECK(Has(plan, "-http-port-exact"));   // never a higher port than the one chosen (review of eddc58d47)
    CHECK(Has(plan, "-udp-host=127.0.0.1"));
    CHECK(Has(plan, "-udp-port=9195"));
    CHECK(Has(plan, "-data-dir=/srv/logs"));
    CHECK(Has(plan, "-items-file=/srv/logs/tortoisebots-items.json"));
    CHECK(Has(plan, "-uimaps-file=/srv/logs/tortoisebots-uimaps.json"));
    CHECK(Has(plan, "-art-dir=/srv/art"));
    CHECK(Has(plan, "-trace-dir=/srv/logs/runs"));
    CHECK(Has(plan, "-ui-3d"));

    // The password rides the environment, never the command line.
    CHECK(FindPrefix(plan, "-db-pass").empty());
    for (auto const& arg : plan.args)
        CHECK(arg.find("secret") == std::string::npos);
    CHECK(FindEnv(plan, "DB_PASSWORD") == "secret");
    CHECK(FindEnv(plan, "ICON_CACHE_DIR") == "/srv/logs/.icon-cache");

    // Every value-setting flag is explicit, so a variable exported in the shell cannot change the server's choice.
    CHECK(Has(plan, "-data-dir=/srv/logs"));
    CHECK(Has(plan, "-items-file=/srv/logs/tortoisebots-items.json"));
    CHECK(Has(plan, "-uimaps-file=/srv/logs/tortoisebots-uimaps.json"));
    CHECK(Has(plan, "-art-dir=/srv/art"));

    {
        // An empty database password is passed as an explicit empty flag: the dashboard's own fallback would be "trinity".
        dash::LaunchInputs empty = in;
        empty.login.password.clear();
        dash::LaunchPlan emptyPlan = dash::BuildLaunchPlan(empty);
        CHECK(Has(emptyPlan, "-db-pass="));
        CHECK(!HasEnv(emptyPlan, "DB_PASSWORD"));
    }
    {
        // Settings not filled in are still passed explicitly as empty values.
        dash::LaunchInputs bare = in;
        bare.dataDir.clear();
        bare.itemsFile.clear();
        bare.uimapsFile.clear();
        bare.artDir.clear();
        bare.traceDir.clear();
        bare.httpHost = "0.0.0.0";
        dash::LaunchPlan barePlan = dash::BuildLaunchPlan(bare);
        CHECK(Has(barePlan, "-data-dir="));
        CHECK(Has(barePlan, "-items-file="));
        CHECK(Has(barePlan, "-uimaps-file="));
        CHECK(Has(barePlan, "-art-dir="));
        CHECK(Has(barePlan, "-trace-dir="));
        CHECK(Has(barePlan, "-http-host=0.0.0.0"));
        CHECK(Has(barePlan, "-ui-3d"));
        CHECK(FindEnv(barePlan, "ICON_CACHE_DIR") == ".icon-cache");
        CHECK(FindEnv(barePlan, "DB_PASSWORD") == "secret");
    }
    {
        // Windows keeps the platform separator in the counter folder.
        dash::LaunchInputs win = in;
        win.dataDir = "C:\\Forever\\logs";
        win.windows = true;
        dash::LaunchPlan winPlan = dash::BuildLaunchPlan(win);
        CHECK(FindEnv(winPlan, "ICON_CACHE_DIR") == "C:\\Forever\\logs\\.icon-cache");
    }
    {
        // The bind host reaches the daemon in the form net.Listen needs.
        dash::LaunchInputs v6 = in;
        v6.httpHost = "[::1]";
        CHECK(Has(dash::BuildLaunchPlan(v6), "-http-host=::1"));

        dash::LaunchInputs any = in;
        any.httpHost = "*";
        CHECK(Has(dash::BuildLaunchPlan(any), "-http-host=0.0.0.0"));
    }
    {
        dash::LaunchInputs off = in;
        off.ui3d = false;
        dash::LaunchPlan offPlan = dash::BuildLaunchPlan(off);
        CHECK(Has(offPlan, "-ui-3d=false"));
        CHECK(!Has(offPlan, "-ui-3d"));
    }
}

void TestDataPaths()
{
    // ForeverCore's shipped LogsDir is "" ("the current path"). Every path built from it must stay relative: a
    // leading "/" would make a non-root server fail to open its log and a root server write into the root folder.
    CHECK(dash::EffectiveLogsDir("") == ".");
    CHECK(dash::EffectiveLogsDir("  \t") == ".");
    CHECK(dash::EffectiveLogsDir(" logs ") == "logs");

    dash::DashPaths const shipped = dash::ResolveDashPaths("", "", "", "", "", false);
    CHECK(shipped.itemsFile == "tortoisebots-items.json");
    CHECK(shipped.uimapsFile == "tortoisebots-uimaps.json");
    CHECK(shipped.dataDir == ".");
    CHECK(shipped.traceDir == "runs");
    CHECK(dash::LogFilePath(shipped.dataDir, false) == "dashboard.log");
    CHECK(dash::IconCacheDir(shipped.dataDir, false) == ".icon-cache");

    dash::DashPaths const logs = dash::ResolveDashPaths("/var/log/wow", "", "", "", "", false);
    CHECK(logs.itemsFile == "/var/log/wow/tortoisebots-items.json");
    CHECK(logs.uimapsFile == "/var/log/wow/tortoisebots-uimaps.json");
    CHECK(logs.dataDir == "/var/log/wow");
    CHECK(logs.traceDir == "/var/log/wow/runs");

    // An overridden ItemsFile still points -data-dir at its own folder, and keeps its full path for -items-file.
    dash::DashPaths const items = dash::ResolveDashPaths("/var/log/wow", "/srv/tables/items.json", "", "", "", false);
    CHECK(items.itemsFile == "/srv/tables/items.json");
    CHECK(items.uimapsFile == "/var/log/wow/tortoisebots-uimaps.json");
    CHECK(items.dataDir == "/srv/tables");
    CHECK(items.traceDir == "/var/log/wow/runs");

    // A catalog in another folder is passed as set, not folded into DataDir, so the dashboard reads the module's file.
    dash::DashPaths const separate = dash::ResolveDashPaths("/var/log/wow", "/srv/tables/items.json",
        "/srv/maps/uimaps.json", "/srv/data", "", false);
    CHECK(separate.itemsFile == "/srv/tables/items.json");
    CHECK(separate.uimapsFile == "/srv/maps/uimaps.json");
    CHECK(separate.dataDir == "/srv/data");

    // Explicit settings win over both fallbacks.
    dash::DashPaths const set = dash::ResolveDashPaths("/var/log/wow", "", "", "/srv/data", "/srv/traces", false);
    CHECK(set.itemsFile == "/var/log/wow/tortoisebots-items.json");
    CHECK(set.uimapsFile == "/var/log/wow/tortoisebots-uimaps.json");
    CHECK(set.dataDir == "/srv/data");
    CHECK(set.traceDir == "/srv/traces");

    // Windows keeps its separator.
    dash::DashPaths const win = dash::ResolveDashPaths("C:\\Forever\\logs", "", "", "", "", true);
    CHECK(win.itemsFile == "C:\\Forever\\logs\\tortoisebots-items.json");
    CHECK(win.uimapsFile == "C:\\Forever\\logs\\tortoisebots-uimaps.json");
    CHECK(win.dataDir == "C:\\Forever\\logs");
    CHECK(win.traceDir == "C:\\Forever\\logs\\runs");
}

void TestWindowsCommandLine()
{
    // An argument without a space or quote reaches the program unchanged.
    CHECK(dash::QuoteWindowsArgument("-ui-3d") == "-ui-3d");
    CHECK(dash::QuoteWindowsArgument("-core=forever") == "-core=forever");
    CHECK(dash::QuoteWindowsArgument("-data-dir=C:\\Forever\\logs") == "-data-dir=C:\\Forever\\logs");

    // A space makes it one argument, not two.
    CHECK(dash::QuoteWindowsArgument("C:\\Program Files\\Forever\\worldserver.exe") ==
          "\"C:\\Program Files\\Forever\\worldserver.exe\"");
    CHECK(dash::QuoteWindowsArgument("-data-dir=C:\\Program Files\\Forever\\logs") ==
          "\"-data-dir=C:\\Program Files\\Forever\\logs\"");
    CHECK(dash::QuoteWindowsArgument("-trace-dir=C:\\Forever runs") == "\"-trace-dir=C:\\Forever runs\"");

    // The escaping CommandLineToArgvW reads: a trailing backslash is doubled before the closing quote, and a quote
    // inside the value is escaped by the backslashes that precede it.
    CHECK(dash::QuoteWindowsArgument("-art-dir=C:\\a b\\") == "\"-art-dir=C:\\a b\\\\\"");
    CHECK(dash::QuoteWindowsArgument("-name=a\"b") == "\"-name=a\\\"b\"");
    CHECK(dash::QuoteWindowsArgument("a\\\\\"b") == "\"a\\\\\\\\\\\"b\"");
    CHECK(dash::QuoteWindowsArgument("") == "\"\"");
}

} // namespace

int main()
{
    TestParseDbInfo();
    TestPaths();
    TestLocateBinary();
    TestResolveArtDir();
    TestEffectiveHttpHost();
    TestNormalizeBindHost();
    TestProbeHost();
    TestChooseHttpPort();
    TestChooseHttpPortStop();
    TestTheServersOwnPortsAreNeverTaken();
    TestServerPortsAreTheOnesTheCoreOpens();
    TestLooksLikeDashboardMetrics();
    TestLaunchPlan();
    TestDataPaths();
    TestWindowsCommandLine();
    std::printf("test_dashboard_autostart_policy: %d checks passed\n", checks);
    return 0;
}
