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
    CHECK(Has(plan, "-udp-host=127.0.0.1"));
    CHECK(Has(plan, "-udp-port=9195"));
    CHECK(Has(plan, "-data-dir=/srv/logs"));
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
        bare.artDir.clear();
        bare.traceDir.clear();
        bare.httpHost = "0.0.0.0";
        dash::LaunchPlan barePlan = dash::BuildLaunchPlan(bare);
        CHECK(Has(barePlan, "-data-dir="));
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
        dash::LaunchInputs off = in;
        off.ui3d = false;
        dash::LaunchPlan offPlan = dash::BuildLaunchPlan(off);
        CHECK(Has(offPlan, "-ui-3d=false"));
        CHECK(!Has(offPlan, "-ui-3d"));
    }
}

} // namespace

int main()
{
    TestParseDbInfo();
    TestPaths();
    TestLocateBinary();
    TestEffectiveHttpHost();
    TestChooseHttpPort();
    TestLooksLikeDashboardMetrics();
    TestLaunchPlan();
    std::printf("test_dashboard_autostart_policy: %d checks passed\n", checks);
    return 0;
}
