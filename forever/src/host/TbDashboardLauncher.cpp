// The world server starts the dashboard program itself: the program sits next to the worldserver, runs with the
// ForeverCore flavor and the server's own database login, answers on the configured HTTP port or the next free one,
// and stops with the server. Every decision is in TbDashboardAutostartPure.h and the busy-port check in
// TbDashboardProbe.h; this file reads the core's settings and owns the one child process.

// Winsock must precede windows.h to avoid the winsock1/winsock2 header collision.
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#pragma comment(lib, "ws2_32.lib")
#else
#include <cerrno>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

#include "TbDashboardLauncher.h"
#include "TbDashboardAutostartPure.h"
#include "TbDashboardProbe.h"
#include "TbDashboardWorkerThread.h"
#include "TbBotMgr.h"
#include "Config.h"
#include "Log.h"
#include "World.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <initializer_list>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace TortoiseBots::dashboard_launch
{
namespace
{
constexpr uint16_t kDefaultHttpPort = 8095;
constexpr uint16_t kDefaultUdpPort = 9195;
// The daemon stops its HTTP server with a 5 s budget and then flushes queued fights with a 10 s budget
// (tools/observability/cmd/server/main.go shutdownTimeout/historyShutdownTimeout), so it needs the full 15 s after a
// stop request (SIGTERM; Linux only: on Windows nothing can ask it to stop yet, #510); killing it earlier loses the
// fights it was trying to save.
constexpr int kStopGraceMs = 15000;
constexpr int kStopPollMs = 50;

#ifdef _WIN32
constexpr bool kIsWindows = true;
#else
constexpr bool kIsWindows = false;
#endif

// Set by the build (CMakeLists.txt) when the dashboard was fetched into the build folder; empty in a build without it.
#ifdef TORTOISEBOTS_DASHBOARD_BUILD_PATH
constexpr char const* kDownloadedDashboard = TORTOISEBOTS_DASHBOARD_BUILD_PATH;
#else
constexpr char const* kDownloadedDashboard = "";
#endif

struct LaunchConfig
{
    std::string bin;
    std::string loginDbRaw;
    std::string charDbRaw;
    std::string worldDbRaw;
    std::string dataDir;
    std::string itemsFile;
    std::string uimapsFile;
    std::string artDir;
    std::string traceDir;
    std::string httpHost;
    uint16_t httpPort = kDefaultHttpPort;
    uint16_t udpPort = kDefaultUdpPort;
    bool ui3d = true;
    dashboard_autostart::ServerPorts serverPorts; // the TCP ports this worldserver opens itself (never the dashboard's)
};

std::atomic<bool> g_started{false};
std::atomic<bool> g_stopping{false};
std::atomic<bool> g_running{false};
std::atomic<uint16_t> g_httpPort{0};
// Declared before the worker: static destruction runs in reverse, so the worker's last join cannot run after this
// mutex is gone (the start worker locks it while spawning).
std::mutex g_procMutex;
WorkerThread g_worker;
#ifdef _WIN32
void* g_childProcess = nullptr;
void* g_jobObject = nullptr;
#else
int g_childPid = -1;
#endif

bool IsRegularFile(std::string const& path)
{
    if (path.empty())
        return false;
    std::error_code ec;
    return std::filesystem::is_regular_file(std::filesystem::path(path), ec) && !ec;
}

bool IsDirectory(std::string const& path)
{
    if (path.empty())
        return false;
    std::error_code ec;
    return std::filesystem::is_directory(std::filesystem::path(path), ec) && !ec;
}

bool IsRunningInContainer()
{
#ifdef _WIN32
    return false;
#else
    std::error_code ec;
    return (std::filesystem::exists(std::filesystem::path("/.dockerenv"), ec) && !ec) ||
           (std::filesystem::exists(std::filesystem::path("/run/.containerenv"), ec) && !ec);
#endif
}

std::string GetExecutableDir()
{
#ifdef _WIN32
    char buf[MAX_PATH];
    DWORD len = GetModuleFileNameA(nullptr, buf, MAX_PATH);
    if (len > 0 && len < MAX_PATH)
        return dashboard_autostart::DirName(std::string(buf, len));
    return ".";
#else
    char buf[4096];
    ssize_t len = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (len > 0)
        return dashboard_autostart::DirName(std::string(buf, size_t(len)));
    return ".";
#endif
}

// Stop() closes the write end of the pipe feeding the child's stdin: with NUL the child never noticed, so the pipe
// gives Stop a real EOF to send. The daemon ignores stdin today (it shuts down on SIGTERM / console control events),
// so this is best-effort only; the Ctrl+Break attempt and the TerminateProcess fallback below stay.
#ifdef _WIN32
void* g_childStdinWrite = nullptr;
#endif

// ForeverCore's config spells the same setting two ways; either name works.
std::string ReadConfigPair(char const* dottedKey, char const* plainKey)
{
    std::string val = sConfigMgr->GetStringDefault(dottedKey, "");
    if (val.empty() && plainKey)
        val = sConfigMgr->GetStringDefault(plainKey, "");
    return val;
}

// The TCP ports this worldserver opens itself, with the core's own defaults, whether the optional ones are on or not.
// WorldServerPort is the core's own loaded value (already clamped); the rest go through the core's conversions
// (ServerPortsFromConfig), so an out-of-range setting is reserved where the core will really listen.
dashboard_autostart::ServerPorts ServerTcpPorts()
{
    return dashboard_autostart::ServerPortsFromConfig(int32_t(sWorld->getIntConfig(CONFIG_PORT_WORLD)),
        sConfigMgr->GetIntDefault("Ra.Port", 3443), sConfigMgr->GetIntDefault("SOAP.Port", 7878),
        sConfigMgr->GetIntDefault("StatusServer.Port", 8087));
}

uint16_t ConfiguredHttpPort()
{
    int port = sConfigMgr->GetIntDefault("TortoiseBots.Dashboard.HttpPort", kDefaultHttpPort);
    if (port <= 0 || port > 65535)
        port = kDefaultHttpPort;
    return uint16_t(port);
}

#ifdef _WIN32
bool EqualsIgnoreCase(std::string const& a, std::string const& b)
{
    if (a.size() != b.size())
        return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
            return false;
    return true;
}

std::vector<char> BuildWindowsEnvBlock(std::vector<dashboard_autostart::LaunchEnv> const& overrides)
{
    std::vector<char> block;
    LPCH rawEnv = GetEnvironmentStringsA();
    if (rawEnv)
    {
        char const* p = rawEnv;
        while (*p != '\0')
        {
            size_t len = std::strlen(p);
            std::string entry(p, len);
            size_t eq = entry.find('=');
            bool overridden = false;
            if (eq != std::string::npos && eq > 0)
            {
                std::string key = entry.substr(0, eq);
                for (auto const& kv : overrides)
                {
                    if (EqualsIgnoreCase(key, kv.key))
                    {
                        overridden = true;
                        break;
                    }
                }
            }
            if (!overridden)
            {
                block.insert(block.end(), entry.begin(), entry.end());
                block.push_back('\0');
            }
            p += len + 1;
        }
        FreeEnvironmentStringsA(rawEnv);
    }
    for (auto const& kv : overrides)
    {
        std::string line = kv.key + "=" + kv.value;
        block.insert(block.end(), line.begin(), line.end());
        block.push_back('\0');
    }
    block.push_back('\0');
    return block;
}
#endif

// The worker watches the child it spawned until Stop() or the child's death: Running() gates the GM login line, so
// a dashboard that dies mid-run must clear it (Stop() joins this worker first, so the handles below stay valid while
// the monitor polls).
#ifdef _WIN32
void MonitorChild(void* proc)
{
    HANDLE const child = static_cast<HANDLE>(proc);
    while (!g_stopping.load())
    {
        if (WaitForSingleObject(child, DWORD(kStopPollMs)) == WAIT_OBJECT_0)
        {
            g_running.store(false);
            return;
        }
    }
}
#else
void MonitorChild(pid_t pid)
{
    // No lock: Stop() joins this worker before touching g_childPid, so the write below cannot race it.
    while (!g_stopping.load())
    {
        int status = 0;
        pid_t const reaped = waitpid(pid, &status, WNOHANG);
        if (reaped == pid || (reaped == -1 && errno == ECHILD))
        {
            if (g_childPid == int(pid))
                g_childPid = -1;
            g_running.store(false);
            return;
        }
        if (reaped == 0)
            std::this_thread::sleep_for(std::chrono::milliseconds(kStopPollMs));
    }
}
#endif

void Worker(LaunchConfig cfg)
{
    std::string const exeDir = GetExecutableDir();
    std::string const binPath = dashboard_autostart::LocateBinary(exeDir, cfg.bin, kIsWindows, IsRegularFile, kDownloadedDashboard);
    if (binPath.empty())
    {
        std::string const expected = dashboard_autostart::CandidateFilenames(kIsWindows).front();
        TC_LOG_INFO("server.loading", "TortoiseBots: observability dashboard not found ({}); put {} next to worldserver or set "
            "TortoiseBots.Dashboard.Bin to start it automatically", exeDir, expected);
        return;
    }

    if (g_stopping.load())
        return;

    auto const choice = dashboard_autostart::ChooseHttpPortAvoiding(cfg.httpPort, cfg.serverPorts,
        [&cfg](uint16_t port) { return dashboard_probe::Probe(cfg.httpHost, port); },
        [] { return g_stopping.load(); });
    if (choice.port == 0)
    {
        if (g_stopping.load())
            return; // Stop() during the scan: no clash to report.
        TC_LOG_ERROR("server.loading", "TortoiseBots: ports {}-{} are all used by other programs or by this server; the dashboard was not started. "
            "Set TortoiseBots.Dashboard.HttpPort to a free port.",
            cfg.httpPort, uint32(cfg.httpPort) + dashboard_autostart::kHttpPortSpan - 1);
        return;
    }
    g_httpPort.store(choice.port);
    if (choice.alreadyRunning)
    {
        g_running.store(true);
        TC_LOG_INFO("server.loading", "TortoiseBots: observability dashboard already running -> http://localhost:{}/dashboard; not starting a second copy",
            choice.port);
        return;
    }
    if (choice.port != cfg.httpPort && cfg.serverPorts.Has(cfg.httpPort))
        TC_LOG_INFO("server.loading", "TortoiseBots: port {} is one this server opens itself (WorldServerPort, Ra.Port, SOAP.Port "
            "or StatusServer.Port); the dashboard uses port {} instead", cfg.httpPort, choice.port);
    else if (choice.port != cfg.httpPort)
        TC_LOG_INFO("server.loading", "TortoiseBots: port {} is used by another program; the dashboard uses port {} instead",
            cfg.httpPort, choice.port);
    if (g_stopping.load())
        return;

#ifndef _WIN32
    if (access(binPath.c_str(), X_OK) != 0)
    {
        TC_LOG_ERROR("server.loading", "TortoiseBots: observability dashboard '{}' is not executable (run chmod +x); it was not started", binPath);
        return;
    }
#endif

    dashboard_autostart::LaunchInputs in;
    in.login = dashboard_autostart::ParseDbInfo(cfg.loginDbRaw, "auth");
    in.character = dashboard_autostart::ParseDbInfo(cfg.charDbRaw, "characters");
    in.world = dashboard_autostart::ParseDbInfo(cfg.worldDbRaw, "world");
    in.dataDir = cfg.dataDir;
    in.itemsFile = cfg.itemsFile;
    in.uimapsFile = cfg.uimapsFile;
    in.artDir = dashboard_autostart::ResolveArtDir(cfg.artDir, exeDir, kIsWindows, IsDirectory);
    in.traceDir = cfg.traceDir;
    in.httpHost = cfg.httpHost;
    in.httpPort = choice.port;
    in.udpPort = cfg.udpPort;
    in.ui3d = cfg.ui3d;
    in.windows = kIsWindows;
    dashboard_autostart::LaunchPlan const plan = dashboard_autostart::BuildLaunchPlan(in);

    std::string const logPath = dashboard_autostart::LogFilePath(cfg.dataDir, kIsWindows);
    std::string const iconCacheDir = dashboard_autostart::IconCacheDir(cfg.dataDir, kIsWindows);
    {
        std::error_code ec;
        std::filesystem::create_directories(std::filesystem::path(iconCacheDir), ec);
        if (ec)
            TC_LOG_WARN("server.loading", "TortoiseBots: cannot create the dashboard icon cache {} ({}); its activity counters will not persist", iconCacheDir, ec.message());
    }

#ifdef _WIN32
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE hLog = CreateFileA(logPath.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
        &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hLog == INVALID_HANDLE_VALUE)
        hLog = CreateFileA("NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
            &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);

    // A pipe, not the old NUL handle: closing NUL delivered nothing, while closing the pipe's write end hands the
    // child an EOF. The daemon ignores stdin today, so this is best-effort only.
    HANDLE hChildStdin = INVALID_HANDLE_VALUE;
    HANDLE hStdinWrite = INVALID_HANDLE_VALUE;
    if (!CreatePipe(&hChildStdin, &hStdinWrite, &sa, 0) ||
        !SetHandleInformation(hStdinWrite, HANDLE_FLAG_INHERIT, 0))
    {
        if (hChildStdin != INVALID_HANDLE_VALUE)
            CloseHandle(hChildStdin);
        if (hStdinWrite != INVALID_HANDLE_VALUE)
            CloseHandle(hStdinWrite);
        hChildStdin = INVALID_HANDLE_VALUE;
        hStdinWrite = INVALID_HANDLE_VALUE;
    }

    STARTUPINFOA si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdInput = (hChildStdin != INVALID_HANDLE_VALUE) ? hChildStdin : GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput = (hLog != INVALID_HANDLE_VALUE) ? hLog : GetStdHandle(STD_OUTPUT_HANDLE);
    si.hStdError = si.hStdOutput;

    std::string cmdLine = dashboard_autostart::QuoteWindowsArgument(binPath);
    for (auto const& arg : plan.args)
        cmdLine += " " + dashboard_autostart::QuoteWindowsArgument(arg);
    std::vector<char> cmdBuf(cmdLine.begin(), cmdLine.end());
    cmdBuf.push_back('\0');

    std::vector<char> envBlock = BuildWindowsEnvBlock(plan.env);

    PROCESS_INFORMATION pi{};
    // No explicit working directory: the child inherits the server's, so a relative LogsDir or catalog setting names
    // the same folder the module wrote to. The program path is always absolute, so the dashboard's own folder is
    // not needed to find it. Its own process group keeps a Ctrl+C typed into the server console from reaching it; Stop()
    // ends it with TerminateProcess (no stop request reaches a CREATE_NO_WINDOW child, #510).
    BOOL ok = CreateProcessA(binPath.c_str(), cmdBuf.data(), nullptr, nullptr, TRUE,
        CREATE_NO_WINDOW | CREATE_NEW_PROCESS_GROUP, envBlock.data(), nullptr, &si, &pi);
    DWORD const createError = ok ? 0 : GetLastError();

    if (hLog != INVALID_HANDLE_VALUE)
        CloseHandle(hLog);
    // The child keeps its own read end; the parent's copy would hold the pipe open after Stop() closes the write
    // end, so the child would never see EOF.
    if (hChildStdin != INVALID_HANDLE_VALUE)
        CloseHandle(hChildStdin);

    if (!ok)
    {
        TC_LOG_ERROR("server.loading", "TortoiseBots: failed to start the observability dashboard '{}' (error={})", binPath,
            uint32(createError));
        if (hStdinWrite != INVALID_HANDLE_VALUE)
            CloseHandle(hStdinWrite);
        return;
    }

    CloseHandle(pi.hThread);

    HANDLE hJob = CreateJobObjectA(nullptr, nullptr);
    if (hJob)
    {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION jeli{};
        jeli.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (!SetInformationJobObject(hJob, JobObjectExtendedLimitInformation, &jeli, sizeof(jeli)) ||
            !AssignProcessToJobObject(hJob, pi.hProcess))
        {
            CloseHandle(hJob);
            hJob = nullptr;
        }
    }

    {
        std::lock_guard<std::mutex> lock(g_procMutex);
        g_childProcess = pi.hProcess;
        g_jobObject = hJob;
        g_childStdinWrite = (hStdinWrite != INVALID_HANDLE_VALUE) ? hStdinWrite : nullptr;
        hStdinWrite = INVALID_HANDLE_VALUE;
    }
    if (hStdinWrite != INVALID_HANDLE_VALUE)
        CloseHandle(hStdinWrite);
#else
    // Prepare argv and envp before the spawn, so the child never runs the C++ allocator.
    std::vector<std::string> envStorage;
    if (environ)
    {
        for (char** ep = environ; *ep != nullptr; ++ep)
        {
            std::string entry(*ep);
            size_t eq = entry.find('=');
            bool overridden = false;
            if (eq != std::string::npos)
            {
                std::string key = entry.substr(0, eq);
                for (auto const& kv : plan.env)
                {
                    if (key == kv.key)
                    {
                        overridden = true;
                        break;
                    }
                }
            }
            if (!overridden)
                envStorage.push_back(std::move(entry));
        }
    }
    for (auto const& kv : plan.env)
        envStorage.push_back(kv.key + "=" + kv.value);

    std::vector<char*> envp;
    envp.reserve(envStorage.size() + 1);
    for (auto& s : envStorage)
        envp.push_back(const_cast<char*>(s.c_str()));
    envp.push_back(nullptr);

    std::vector<std::string> argStorage;
    argStorage.reserve(plan.args.size() + 1);
    argStorage.push_back(binPath);
    for (auto const& a : plan.args)
        argStorage.push_back(a);
    std::vector<char*> argv;
    argv.reserve(argStorage.size() + 1);
    for (auto& s : argStorage)
        argv.push_back(const_cast<char*>(s.c_str()));
    argv.push_back(nullptr);

    std::lock_guard<std::mutex> lock(g_procMutex);
    if (g_stopping.load())
        return;

    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, logPath.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    posix_spawn_file_actions_adddup2(&actions, STDOUT_FILENO, STDERR_FILENO);

    pid_t pid = 0;
    int const rc = posix_spawn(&pid, binPath.c_str(), &actions, nullptr, argv.data(), envp.data());
    posix_spawn_file_actions_destroy(&actions);
    if (rc != 0)
    {
        TC_LOG_ERROR("server.loading", "TortoiseBots: failed to start the observability dashboard '{}' ({})", binPath, std::strerror(rc));
        return;
    }
    g_childPid = int(pid);
#endif

    g_running.store(true);
    TC_LOG_INFO("server.loading", "TortoiseBots: started the observability dashboard ({}, bind {}) -> http://localhost:{}/dashboard (log: {})",
        binPath, cfg.httpHost, choice.port, logPath);
#ifdef _WIN32
    MonitorChild(pi.hProcess);
#else
    MonitorChild(pid);
#endif
}

} // namespace

uint16_t HttpPort()
{
    uint16_t const port = g_httpPort.load();
    return port ? port : ConfiguredHttpPort();
}

bool Enabled()
{
    return BotMgr::Instance().Enabled() && sConfigMgr->GetBoolDefault("TortoiseBots.Dashboard.Enable", true);
}

bool Running()
{
    return g_running.load();
}

void Start()
{
    if (!Enabled())
        return;
    if (!sConfigMgr->GetBoolDefault("TortoiseBots.Dashboard.AutoStart", true))
        return;

    if (g_started.exchange(true))
        return;

    LaunchConfig cfg;
    cfg.bin = sConfigMgr->GetStringDefault("TortoiseBots.Dashboard.Bin", "");
    cfg.httpHost = sConfigMgr->GetStringDefault("TortoiseBots.Dashboard.HttpHost", "");
    cfg.httpPort = ConfiguredHttpPort();
    // Read here, on the thread that runs the server's startup: the worker only reads the copy.
    cfg.serverPorts = ServerTcpPorts();
    cfg.artDir = sConfigMgr->GetStringDefault("TortoiseBots.Dashboard.ArtDir", "");
    cfg.ui3d = sConfigMgr->GetBoolDefault("TortoiseBots.Dashboard.Ui3D", true);
    int udpPort = sConfigMgr->GetIntDefault("TortoiseBots.Dashboard.Port", kDefaultUdpPort);
    cfg.udpPort = uint16_t(std::clamp(udpPort, 1, 65535));
    cfg.loginDbRaw = ReadConfigPair("LoginDatabase.Info", "LoginDatabaseInfo");
    cfg.charDbRaw = ReadConfigPair("CharacterDatabase.Info", "CharacterDatabaseInfo");
    cfg.worldDbRaw = ReadConfigPair("WorldDatabase.Info", "WorldDatabaseInfo");

    std::string const logsDir = dashboard_autostart::EffectiveLogsDir(sConfigMgr->GetStringDefault("LogsDir", ""));
    dashboard_autostart::DashPaths const paths = dashboard_autostart::ResolveDashPaths(logsDir,
        sConfigMgr->GetStringDefault("TortoiseBots.Dashboard.ItemsFile", ""),
        sConfigMgr->GetStringDefault("TortoiseBots.Dashboard.UiMapsFile", ""),
        sConfigMgr->GetStringDefault("TortoiseBots.Dashboard.DataDir", ""),
        sConfigMgr->GetStringDefault("TortoiseBots.Dashboard.TraceDir", ""), kIsWindows);
    cfg.dataDir = paths.dataDir;
    cfg.itemsFile = paths.itemsFile;
    cfg.uimapsFile = paths.uimapsFile;
    cfg.traceDir = paths.traceDir;

    char const* envHttpHost = std::getenv("HTTP_HOST");
    std::string const configuredHost = cfg.httpHost;
    cfg.httpHost = dashboard_autostart::NormalizeBindHost(
        dashboard_autostart::EffectiveHttpHost(configuredHost, envHttpHost ? envHttpHost : "", IsRunningInContainer()));

    g_httpPort.store(cfg.httpPort);
    g_stopping.store(false);
    // A worldserver that returns before OnShutdown (a failed SOAP or socket start) never calls Stop(); without this the
    // spawned dashboard outlives the server and the still-joinable worker aborts the process at exit.
    std::atexit([] { Stop(); });
    g_worker.Start(Worker, std::move(cfg));
}

void Stop()
{
    g_stopping.store(true);
    g_worker.Join();

    std::lock_guard<std::mutex> lock(g_procMutex);
#ifdef _WIN32
    if (g_childStdinWrite)
    {
        // First, an EOF on the child's stdin: harmless if the daemon ignores it, and enough if a later daemon
        // treats it as a stop request.
        CloseHandle(static_cast<HANDLE>(g_childStdinWrite));
        g_childStdinWrite = nullptr;
    }
    if (g_childProcess)
    {
        HANDLE proc = static_cast<HANDLE>(g_childProcess);
        // Terminated at once (Windows live check of 55e74e901: the stop took 17 s instead of 2 s). The child was started
        // with CREATE_NO_WINDOW, so it runs on a hidden console of its own; GenerateConsoleCtrlEvent reaches only the
        // caller's console, yet it reported success, and Stop() then waited the full grace period for a Ctrl+Break that
        // never arrived. There is no stop request the child can receive today, so the dashboard is stopped without a
        // flush; a graceful stop needs the daemon to accept one (#510). The job object (KILL_ON_JOB_CLOSE) would end it
        // anyway when the server exits.
        TerminateProcess(proc, 0);
        WaitForSingleObject(proc, 1000);
        CloseHandle(proc);
        g_childProcess = nullptr;
    }
    if (g_jobObject)
    {
        CloseHandle(static_cast<HANDLE>(g_jobObject));
        g_jobObject = nullptr;
    }
#else
    if (g_childPid > 0)
    {
        pid_t const pid = pid_t(g_childPid);
        if (kill(pid, SIGTERM) == 0)
        {
            int status = 0;
            bool reaped = false;
            for (int waited = 0; waited < kStopGraceMs; waited += kStopPollMs)
            {
                pid_t const r = waitpid(pid, &status, WNOHANG);
                if (r == pid || (r == -1 && errno == ECHILD))
                {
                    reaped = true;
                    break;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(kStopPollMs));
            }
            if (!reaped)
            {
                kill(pid, SIGKILL);
                waitpid(pid, &status, 0);
            }
        }
        g_childPid = -1;
    }
#endif
    g_running.store(false);
}

} // namespace TortoiseBots::dashboard_launch
