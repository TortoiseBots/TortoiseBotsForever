// The world server starts the dashboard program itself: the program sits next to the worldserver, runs with the
// ForeverCore flavor and the server's own database login, answers on the configured HTTP port or the next free one,
// and stops with the server. Every decision is in TbDashboardAutostartPure.h; this file reads the core's settings and
// owns the one child process.

// Winsock must precede windows.h to avoid the winsock1/winsock2 header collision.
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#pragma comment(lib, "ws2_32.lib")
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

#include "TbDashboardLauncher.h"
#include "TbDashboardAutostartPure.h"
#include "TbDashboardWorkerThread.h"
#include "TbBotMgr.h"
#include "Config.h"
#include "Log.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace TortoiseBots::dashboard_launch
{
namespace
{
constexpr uint16_t kDefaultHttpPort = 8095;
constexpr uint16_t kDefaultUdpPort = 9195;
constexpr int kPortProbeTimeoutMs = 150;
constexpr int kHttpProbeTimeoutMs = 1000;
constexpr size_t kHttpProbeMaxBytes = 512 * 1024;

#ifdef _WIN32
constexpr bool kIsWindows = true;
#else
constexpr bool kIsWindows = false;
#endif

struct LaunchConfig
{
    std::string bin;
    std::string loginDbRaw;
    std::string charDbRaw;
    std::string worldDbRaw;
    std::string dataDir;
    std::string artDir;
    std::string traceDir;
    std::string httpHost;
    uint16_t httpPort = kDefaultHttpPort;
    uint16_t udpPort = kDefaultUdpPort;
    bool ui3d = true;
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

#ifdef _WIN32
using SocketHandle = SOCKET;
constexpr SocketHandle kNoSocket = INVALID_SOCKET;
void CloseSocket(SocketHandle s) { closesocket(s); }
#else
using SocketHandle = int;
constexpr SocketHandle kNoSocket = -1;
void CloseSocket(SocketHandle s) { close(s); }
#endif

// Connects to 127.0.0.1:port within kPortProbeTimeoutMs; returns a blocking socket with read/write timeouts, or kNoSocket.
SocketHandle ConnectLoopback(uint16_t port)
{
#ifdef _WIN32
    SOCKET sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (sock == INVALID_SOCKET)
        return kNoSocket;

    u_long nonBlocking = 1;
    ioctlsocket(sock, FIONBIO, &nonBlocking);

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);

    int rc = connect(sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
    bool connected = false;
    if (rc == 0)
    {
        connected = true;
    }
    else if (WSAGetLastError() == WSAEWOULDBLOCK)
    {
        fd_set wfds;
        FD_ZERO(&wfds);
        FD_SET(sock, &wfds);
        timeval tv{};
        tv.tv_usec = kPortProbeTimeoutMs * 1000;
        if (select(0, nullptr, &wfds, nullptr, &tv) > 0)
        {
            int err = 0;
            int errLen = sizeof(err);
            if (getsockopt(sock, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&err), &errLen) == 0 && err == 0)
                connected = true;
        }
    }
    if (!connected)
    {
        closesocket(sock);
        return kNoSocket;
    }
    u_long blocking = 0;
    ioctlsocket(sock, FIONBIO, &blocking);
    DWORD timeoutMs = kHttpProbeTimeoutMs;
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<char const*>(&timeoutMs), sizeof(timeoutMs));
    setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<char const*>(&timeoutMs), sizeof(timeoutMs));
    return sock;
#else
    int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0)
        return kNoSocket;

    int flags = fcntl(sock, F_GETFL, 0);
    if (flags >= 0)
        fcntl(sock, F_SETFL, flags | O_NONBLOCK);

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);

    int rc = connect(sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
    bool connected = false;
    if (rc == 0)
    {
        connected = true;
    }
    else if (errno == EINPROGRESS)
    {
        pollfd pfd{};
        pfd.fd = sock;
        pfd.events = POLLOUT;
        if (poll(&pfd, 1, kPortProbeTimeoutMs) > 0)
        {
            int err = 0;
            socklen_t errLen = sizeof(err);
            if (getsockopt(sock, SOL_SOCKET, SO_ERROR, &err, &errLen) == 0 && err == 0)
                connected = true;
        }
    }
    if (!connected)
    {
        close(sock);
        return kNoSocket;
    }
    if (flags >= 0)
        fcntl(sock, F_SETFL, flags);
    timeval tv{};
    tv.tv_sec = kHttpProbeTimeoutMs / 1000;
    tv.tv_usec = (kHttpProbeTimeoutMs % 1000) * 1000;
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    return sock;
#endif
}

// Free when nothing accepts the connection; Dashboard when GET /metrics shows our marker; Foreign for anything else
// (another web server, a silent service).
dashboard_autostart::PortState ProbePort(uint16_t port)
{
    using dashboard_autostart::PortState;

    SocketHandle sock = ConnectLoopback(port);
    if (sock == kNoSocket)
        return PortState::Free;

    static char const kRequest[] = "GET /metrics HTTP/1.0\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n";
    int const requestLen = int(sizeof(kRequest) - 1);
#ifdef _WIN32
    bool sent = send(sock, kRequest, requestLen, 0) == requestLen;
#elif defined(MSG_NOSIGNAL)
    bool sent = send(sock, kRequest, size_t(requestLen), MSG_NOSIGNAL) == requestLen;
#else
    bool sent = send(sock, kRequest, size_t(requestLen), 0) == requestLen;
#endif

    std::string response;
    if (sent)
    {
        char buf[4096];
        while (response.size() < kHttpProbeMaxBytes)
        {
#ifdef _WIN32
            int got = recv(sock, buf, int(sizeof(buf)), 0);
#else
            ssize_t got = recv(sock, buf, sizeof(buf), 0);
#endif
            if (got <= 0)
                break;
            response.append(buf, size_t(got));
            if (dashboard_autostart::LooksLikeDashboardMetrics(response))
                break;
        }
    }
    CloseSocket(sock);

    return dashboard_autostart::LooksLikeDashboardMetrics(response) ? PortState::Dashboard : PortState::Foreign;
}

// ForeverCore's config spells the same setting two ways; either name works.
std::string ReadConfigPair(char const* dottedKey, char const* plainKey)
{
    std::string val = sConfigMgr->GetStringDefault(dottedKey, "");
    if (val.empty() && plainKey)
        val = sConfigMgr->GetStringDefault(plainKey, "");
    return val;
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

void Worker(LaunchConfig cfg)
{
    std::string const exeDir = GetExecutableDir();
    std::string const binPath = dashboard_autostart::LocateBinary(exeDir, cfg.bin, kIsWindows, IsRegularFile);
    if (binPath.empty())
    {
        std::string const expected = dashboard_autostart::CandidateFilenames(kIsWindows).front();
        TC_LOG_INFO("server.loading", "TortoiseBots: observability dashboard not found ({}); put {} next to worldserver or set "
            "TortoiseBots.Dashboard.Bin to start it automatically", exeDir, expected);
        return;
    }

    if (g_stopping.load())
        return;

    auto const choice = dashboard_autostart::ChooseHttpPort(cfg.httpPort, &ProbePort);
    if (choice.port == 0)
    {
        TC_LOG_ERROR("server.loading", "TortoiseBots: ports {}-{} are all used by other programs; the dashboard was not started. "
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
    if (choice.port != cfg.httpPort)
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
    in.artDir = cfg.artDir;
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

    HANDLE hNullIn = CreateFileA("NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
        &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);

    STARTUPINFOA si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdInput = (hNullIn != INVALID_HANDLE_VALUE) ? hNullIn : GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput = (hLog != INVALID_HANDLE_VALUE) ? hLog : GetStdHandle(STD_OUTPUT_HANDLE);
    si.hStdError = si.hStdOutput;

    std::string cmdLine = dashboard_autostart::QuoteWindowsArgument(binPath);
    for (auto const& arg : plan.args)
        cmdLine += " " + dashboard_autostart::QuoteWindowsArgument(arg);
    std::vector<char> cmdBuf(cmdLine.begin(), cmdLine.end());
    cmdBuf.push_back('\0');

    std::vector<char> envBlock = BuildWindowsEnvBlock(plan.env);
    std::string const binDir = dashboard_autostart::DirName(binPath);

    PROCESS_INFORMATION pi{};
    BOOL ok = CreateProcessA(binPath.c_str(), cmdBuf.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
        envBlock.data(), binDir.c_str(), &si, &pi);

    if (hLog != INVALID_HANDLE_VALUE)
        CloseHandle(hLog);
    if (hNullIn != INVALID_HANDLE_VALUE)
        CloseHandle(hNullIn);

    if (!ok)
    {
        TC_LOG_ERROR("server.loading", "TortoiseBots: failed to start the observability dashboard '{}' (error={})", binPath,
            uint32(GetLastError()));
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
    }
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
        sConfigMgr->GetStringDefault("TortoiseBots.Dashboard.DataDir", ""),
        sConfigMgr->GetStringDefault("TortoiseBots.Dashboard.TraceDir", ""), kIsWindows);
    cfg.dataDir = paths.dataDir;
    cfg.traceDir = paths.traceDir;

    char const* envHttpHost = std::getenv("HTTP_HOST");
    std::string const configuredHost = cfg.httpHost;
    cfg.httpHost = dashboard_autostart::EffectiveHttpHost(configuredHost, envHttpHost ? envHttpHost : "", IsRunningInContainer());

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
    if (g_childProcess)
    {
        HANDLE proc = static_cast<HANDLE>(g_childProcess);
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
            for (int i = 0; i < 20; ++i)
            {
                pid_t const r = waitpid(pid, &status, WNOHANG);
                if (r == pid || (r == -1 && errno == ECHILD))
                {
                    reaped = true;
                    break;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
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
}

} // namespace TortoiseBots::dashboard_launch
