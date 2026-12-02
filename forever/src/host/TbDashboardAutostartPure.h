#pragma once

// The decisions behind the auto-started observability dashboard, with no core header and no I/O: the launcher
// (TbDashboardLauncher.cpp) reads the server config and the filesystem, and everything here is a pure function so
// the rules can be tested on their own (forever/tools/test_dashboard_autostart_policy.cpp).
//
// The dashboard is the Go daemon in tools/observability. The server starts it with the ForeverCore flavor and the
// server's own database login, on the configured HTTP port or the next free one, loopback unless the setting or a
// container says otherwise, and stops it with the server.

#include <cstdint>
#include <string>
#include <algorithm>
#include <initializer_list>
#include <utility>
#include <vector>

namespace TortoiseBots::dashboard_autostart {

// One "host;port;user;password;database" server setting, as the core stores it.
struct DbInfo
{
    std::string host;
    std::string port;
    std::string user;
    std::string password;
    std::string database;
    bool valid = false;
};

struct LaunchEnv
{
    std::string key;
    std::string value;
};

// What the launcher passes to the dashboard program.
struct LaunchInputs
{
    DbInfo login;
    DbInfo character;
    DbInfo world;
    std::string dataDir;   // folder holding the dashboard's other tables and its log (-data-dir)
    std::string itemsFile; // the item catalog the module writes (the dashboard's -items-file)
    std::string uimapsFile;// the map-name catalog the module writes (the dashboard's -uimaps-file)
    std::string artDir;    // ForeverCore art folder: maps/ and icons/ (the dashboard's -art-dir)
    std::string traceDir;  // run summaries for the Dungeon runs tab (the dashboard's -trace-dir)
    std::string httpHost;  // resolved with EffectiveHttpHost
    uint16_t httpPort = 8095;
    uint16_t udpPort = 9195;
    bool ui3d = true;      // the v2 3D model viewer
    bool windows = false;  // path separator for the values built here
};

struct LaunchPlan
{
    std::vector<std::string> args;
    std::vector<LaunchEnv> env;
};

inline std::string TrimCopy(std::string const& s)
{
    size_t start = 0;
    while (start < s.size() && (s[start] == ' ' || s[start] == '\t' || s[start] == '\r' || s[start] == '\n'))
        ++start;
    size_t end = s.size();
    while (end > start && (s[end - 1] == ' ' || s[end - 1] == '\t' || s[end - 1] == '\r' || s[end - 1] == '\n'))
        --end;
    return s.substr(start, end - start);
}

// ForeverCore's own login defaults when the setting is missing: 127.0.0.1;3306;trinity;trinity;<database>.
// The core splits the setting on every ';' and connects only with five fields, or six with the optional ssl flag as the
// sixth (MySQLConnection.cpp: field 4 is the database); any other shape leaves the connection unconfigured, and so does
// this parser, so the sixth field never ends up in the database name.
inline DbInfo ParseDbInfo(std::string const& raw, std::string const& defaultDb = "")
{
    DbInfo info;
    std::string clean = TrimCopy(raw);
    if (clean.size() >= 2 && clean.front() == '"' && clean.back() == '"')
        clean = clean.substr(1, clean.size() - 2);

    std::vector<std::string> fields;
    for (size_t start = 0;;)
    {
        size_t const pos = clean.find(';', start);
        fields.push_back(clean.substr(start, pos == std::string::npos ? std::string::npos : pos - start));
        if (pos == std::string::npos)
            break;
        start = pos + 1;
    }

    if (fields.size() != 5 && fields.size() != 6)
    {
        info.host = "127.0.0.1";
        info.port = "3306";
        info.user = "trinity";
        info.password = "trinity";
        info.database = defaultDb;
        return info;
    }

    info.host = fields[0].empty() ? "127.0.0.1" : fields[0];
    info.port = fields[1].empty() ? "3306" : fields[1];
    info.user = fields[2].empty() ? "trinity" : fields[2];
    info.password = fields[3]; // "host;port;user;;db" is an empty password on purpose.
    info.database = fields[4].empty() ? defaultDb : fields[4];
    info.valid = true;
    return info;
}

inline std::string DirName(std::string const& path)
{
    size_t pos = path.find_last_of("/\\");
    if (pos == std::string::npos)
        return ".";
    if (pos == 0)
        return path.substr(0, 1);
    if (pos == 2 && path.size() >= 3 && path[1] == ':')
        return path.substr(0, 3);
    return path.substr(0, pos);
}

inline std::string JoinPath(std::string const& dir, std::string const& name, bool isWindows)
{
    if (dir.empty() || dir == ".")
        return name;
    char const sep = isWindows ? '\\' : '/';
    if (dir.back() == '/' || dir.back() == '\\')
        return dir + name;
    return dir + sep + name;
}

inline bool IsAbsolutePath(std::string const& path)
{
    if (path.empty())
        return false;
    if (path[0] == '/' || path[0] == '\\')
        return true;
    return path.size() >= 3 && path[1] == ':' && (path[2] == '\\' || path[2] == '/');
}

// The dashboard's -data-dir: the folder of the module's own tables, so an overridden ItemsFile still points at them.
inline std::string DataDirFromItemsFile(std::string const& itemsFile)
{
    if (itemsFile.empty())
        return "";
    return DirName(itemsFile);
}

inline std::string LogFilePath(std::string const& dataDir, bool isWindows)
{
    return JoinPath(dataDir, "dashboard.log", isWindows);
}

// The dashboard keeps its activity counters and icon cache here; it must be writable.
inline std::string IconCacheDir(std::string const& dataDir, bool isWindows)
{
    return JoinPath(dataDir, ".icon-cache", isWindows);
}

// ForeverCore's shipped worldserver.conf has LogsDir = "" ("log files will be stored in the current path"), and the
// setting is present, so the core's own fallback never applies; "" means the server's working folder here too.
inline std::string EffectiveLogsDir(std::string const& logsDir)
{
    std::string const trimmed = TrimCopy(logsDir);
    return trimmed.empty() ? "." : trimmed;
}

// The files the module's tables land in and the folder holding them, from the server's LogsDir and the module settings.
struct DashPaths
{
    std::string itemsFile;
    std::string uimapsFile;
    std::string dataDir;
    std::string traceDir;
};

// Never build these by adding "/" to LogsDir: with the shipped empty value that yields "/tortoisebots-items.json", and a
// non-root server then fails to open its own log while root writes into the root folder.
inline DashPaths ResolveDashPaths(std::string const& logsDir, std::string const& itemsFileSetting,
    std::string const& uimapsFileSetting, std::string const& dataDirSetting,
    std::string const& traceDirSetting, bool isWindows)
{
    std::string const logs = EffectiveLogsDir(logsDir);
    DashPaths paths;
    paths.itemsFile = itemsFileSetting.empty() ? JoinPath(logs, "tortoisebots-items.json", isWindows) : itemsFileSetting;
    paths.uimapsFile = uimapsFileSetting.empty() ? JoinPath(logs, "tortoisebots-uimaps.json", isWindows) : uimapsFileSetting;
    paths.dataDir = dataDirSetting.empty() ? DataDirFromItemsFile(paths.itemsFile) : dataDirSetting;
    paths.traceDir = traceDirSetting.empty() ? JoinPath(logs, "runs", isWindows) : traceDirSetting;
    return paths;
}

inline std::vector<std::string> CandidateFilenames(bool isWindows)
{
    if (isWindows)
        return {"tortoise-observability-windows-amd64.exe", "tortoise-observability.exe"};
    return {"tortoise-observability-linux-amd64", "tortoise-observability"};
}

// The program the setting names (absolute, or relative to the worldserver folder), else the first candidate beside it,
// else the file the build fetched into its own folder (TORTOISEBOTS_DASHBOARD_BUILD_PATH): a server started from the
// build tree is not next to the download.
template <typename Exists>
inline std::string LocateBinary(std::string const& exeDir, std::string const& configured, bool isWindows, Exists&& exists,
    std::string const& buildPath = std::string())
{
    if (!configured.empty())
    {
        std::string const path = IsAbsolutePath(configured) ? configured : JoinPath(exeDir, configured, isWindows);
        return exists(path) ? path : std::string();
    }
    for (auto const& name : CandidateFilenames(isWindows))
    {
        std::string const path = JoinPath(exeDir, name, isWindows);
        if (exists(path))
            return path;
    }
    return !buildPath.empty() && exists(buildPath) ? buildPath : std::string();
}

// The ForeverCore art folder: the setting, else `forever-art` beside the worldserver when the build installed the
// generated set there (empty = no client art, the dashboard draws its plain maps).
template <typename IsDirectory>
inline std::string ResolveArtDir(std::string const& configured, std::string const& exeDir, bool isWindows, IsDirectory&& isDirectory)
{
    if (!configured.empty())
        return configured;
    std::string const installed = JoinPath(exeDir, "forever-art", isWindows);
    return isDirectory(installed) ? installed : std::string();
}

// One Windows command-line argument, escaped the way CommandLineToArgvW splits the line back: a value with a space or
// a quote is wrapped, a backslash run before a quote is doubled, and a trailing backslash is doubled so it does not
// escape the closing quote. A path with a space otherwise reaches the program as two arguments.
inline std::string QuoteWindowsArgument(std::string const& arg)
{
    bool needsQuotes = arg.empty();
    for (char const c : arg)
        if (c == ' ' || c == '\t' || c == '\n' || c == '\v' || c == '"')
            needsQuotes = true;
    if (!needsQuotes)
        return arg;

    std::string quoted = "\"";
    size_t backslashes = 0;
    for (char const c : arg)
    {
        if (c == '\\')
        {
            ++backslashes;
            continue;
        }
        if (c == '"')
        {
            quoted.append(backslashes * 2 + 1, '\\');
            quoted.push_back('"');
        }
        else
        {
            quoted.append(backslashes, '\\');
            quoted.push_back(c);
        }
        backslashes = 0;
    }
    quoted.append(backslashes * 2, '\\');
    quoted.push_back('"');
    return quoted;
}

// A container must publish its port, so it binds all interfaces; the setting wins, then an exported HTTP_HOST, then
// loopback.
inline std::string EffectiveHttpHost(std::string const& configured, std::string const& envHost, bool inContainer)
{
    if (!configured.empty())
        return configured;
    if (!envHost.empty())
        return envHost;
    return inContainer ? "0.0.0.0" : "127.0.0.1";
}

// The bind host as the dashboard program needs it: an IPv6 literal without URL brackets, and "*" spelled as the IPv4
// wildcard. The daemon's flag parser and net.Listen cannot take a bracketed literal or "*".
inline std::string NormalizeBindHost(std::string const& httpHost)
{
    std::string host = TrimCopy(httpHost);
    if (host.size() >= 2 && host.front() == '[' && host.back() == ']')
        host = host.substr(1, host.size() - 2);
    if (host == "*")
        return "0.0.0.0";
    return host;
}

// The address the launcher connects to when it checks the port: the bind host the dashboard gets, except a wildcard
// (which no client can connect to) becomes the matching loopback.
inline std::string ProbeHost(std::string const& httpHost)
{
    std::string const host = NormalizeBindHost(httpHost);
    if (host.empty() || host == "0.0.0.0")
        return "127.0.0.1";
    if (host == "::" || host == "0:0:0:0:0:0:0:0")
        return "::1";
    return host;
}

enum class PortState
{
    Free,      // nothing accepts connections
    Dashboard, // our dashboard answers on it
    Foreign    // another program holds it
};

// How many ports, starting at the configured one, the launcher may use.
constexpr uint16_t kHttpPortSpan = 10;

struct PortChoice
{
    uint16_t port = 0;           // 0 = every port in the span is held by another program
    bool alreadyRunning = false; // our dashboard already answers on `port`
};

// The marker is a plain counter, so it is in every /metrics answer, even before the first snapshot.
inline bool LooksLikeDashboardMetrics(std::string const& response)
{
    return response.find("tortoisebots_snapshots_total") != std::string::npos;
}

// A probe that never asks to stop: the two-argument ChooseHttpPort below.
struct NeverStop
{
    bool operator()() const { return false; }
};

// A dashboard already running anywhere in the span wins over a free port: a copy left on a fallback port (after a
// crash) still holds the telemetry UDP port, so a second copy could not start there.
// ShouldStop is checked before each port (Stop() sets it while the worker probes): aborting returns port 0, so the
// worker returns without logging a clash. Each probe still runs to its own timeout, bounding Stop()'s wait to one
// in-flight probe instead of the whole ten-port span.
template <typename Probe, typename ShouldStop = NeverStop>
PortChoice ChooseHttpPort(uint16_t configured, Probe&& probe, ShouldStop&& shouldStop = ShouldStop{})
{
    if (configured == 0)
        configured = 8095;

    PortChoice choice;
    uint16_t firstFree = 0;
    for (uint32_t i = 0; i < kHttpPortSpan; ++i)
    {
        if (shouldStop())
            return PortChoice{};
        uint32_t const candidate = uint32_t(configured) + i;
        if (candidate > 65535)
            break;
        uint16_t const port = uint16_t(candidate);
        PortState const state = probe(port);
        if (state == PortState::Dashboard)
        {
            choice.port = port;
            choice.alreadyRunning = true;
            return choice;
        }
        if (state == PortState::Free && firstFree == 0)
            firstFree = port;
    }
    choice.port = firstFree;
    return choice;
}

// The TCP ports this worldserver opens itself (Windows live check of 55e74e901): the dashboard picks its port in
// OnWorldInitialized, before the world network starts, so a probe finds the world's own port still free. With
// WorldServerPort = 8095 (the dashboard's default) the dashboard took it and the world stopped with "Failed to initialize
// network". These ports are never offered to the dashboard, the configured one included. The optional services (RA, SOAP,
// the status endpoint) are kept out whether they are on or not, so turning one on later cannot clash either.
struct ServerPorts
{
    std::vector<uint16_t> ports;
    bool Has(uint16_t port) const
    {
        for (uint16_t p : ports)
            if (p == port)
                return true;
        return false;
    }
};

// The ports the pinned core really listens on for these settings, converted the way the core converts them:
// - WorldServerPort is clamped to 1..65535 (World.cpp's load definition, Min 1, Max uint16 max);
// - Ra.Port and SOAP.Port are cast to uint16 (worldserver/Main.cpp), so an out-of-range value wraps;
// - StatusServer.Port outside 1..65535 is refused, and no status server starts (ServerStatusService.cpp).
// A port that wraps to 0 is left out: a listener on port 0 gets a port the system picks.
inline ServerPorts ServerPortsFromConfig(int32_t worldPort, int32_t raPort, int32_t soapPort, int32_t statusPort)
{
    ServerPorts out;
    out.ports.push_back(uint16_t(std::clamp<int32_t>(worldPort, 1, 65535)));
    for (int32_t const wrapped : { raPort, soapPort })
        if (uint16_t const port = uint16_t(wrapped))
            out.ports.push_back(port);
    if (statusPort > 0 && statusPort <= 65535)
        out.ports.push_back(uint16_t(statusPort));
    return out;
}

// ChooseHttpPort with the server's own ports taken: such a port is never probed and counts as held by another program.
template <typename Probe, typename ShouldStop = NeverStop>
PortChoice ChooseHttpPortAvoiding(uint16_t configured, ServerPorts const& server, Probe&& probe,
    ShouldStop&& shouldStop = ShouldStop{})
{
    return ChooseHttpPort(configured,
        [&](uint16_t port) { return server.Has(port) ? PortState::Foreign : probe(port); },
        std::forward<ShouldStop>(shouldStop));
}

// Every value-setting flag is explicit (an empty value included): the dashboard reads the environment first, and an
// exported TBDASH_* variable must not change what the server chose. Only the password is withheld from the command
// line (an empty one is passed as -db-pass=, whose built-in fallback is the default user's password).
inline LaunchPlan BuildLaunchPlan(LaunchInputs const& in)
{
    LaunchPlan plan;
    plan.args.reserve(20);
    plan.args.push_back("-core=forever");
    plan.args.push_back("-db-host=" + in.login.host);
    plan.args.push_back("-db-port=" + in.login.port);
    plan.args.push_back("-db-user=" + in.login.user);
    if (in.login.password.empty())
        plan.args.push_back("-db-pass=");
    plan.args.push_back("-db-name=" + in.login.database);
    plan.args.push_back("-db-char=" + in.character.database);
    plan.args.push_back("-db-world=" + in.world.database);
    plan.args.push_back("-http-host=" + NormalizeBindHost(in.httpHost));
    plan.args.push_back("-http-port=" + std::to_string(in.httpPort));
    // Exactly this port: the choice already kept the server's own ports out, and a dashboard moving up on its own could
    // land on one of them (the world opens its port after the dashboard started). Taken by then: the dashboard exits.
    plan.args.push_back("-http-port-exact");
    plan.args.push_back("-udp-host=127.0.0.1");
    plan.args.push_back("-udp-port=" + std::to_string(in.udpPort));
    plan.args.push_back("-data-dir=" + in.dataDir);
    plan.args.push_back("-items-file=" + in.itemsFile);
    plan.args.push_back("-uimaps-file=" + in.uimapsFile);
    plan.args.push_back("-art-dir=" + in.artDir);
    plan.args.push_back("-trace-dir=" + in.traceDir);
    plan.args.push_back(in.ui3d ? "-ui-3d" : "-ui-3d=false");

    if (!in.login.password.empty())
        plan.env.push_back({"DB_PASSWORD", in.login.password});
    plan.env.push_back({"ICON_CACHE_DIR", IconCacheDir(in.dataDir, in.windows)});
    return plan;
}

} // namespace TortoiseBots::dashboard_autostart
