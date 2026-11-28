// Standalone test of the dashboard port probe (forever/src/host/TbDashboardProbe.h):
//   g++ -std=c++17 -O1 -Wall -Wextra -pthread -I. forever/tools/test_dashboard_port_probe.cpp -o /tmp/test_dashboard_port_probe && /tmp/test_dashboard_port_probe
//
// The launcher probes the address the dashboard was told to bind, not fixed IPv4 loopback: a dashboard or another
// program bound to one specific address (a LAN address, ::1) must be found there, or the launcher picks a port that
// is already taken and the new dashboard fails to bind. These tests bind real loopback listeners on 127.0.0.1,
// 127.0.0.2 and ::1 and check the probe's answer for each.

#include "../src/host/TbDashboardProbe.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>

namespace dash = TortoiseBots::dashboard_autostart;
namespace probe = TortoiseBots::dashboard_probe;

static int checks = 0;
#define CHECK(cond) do { \
    ++checks; \
    if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); std::exit(1); } \
} while (0)

namespace {

char const kDashboardAnswer[] =
    "HTTP/1.0 200 OK\r\nContent-Type: text/plain\r\n\r\ntortoisebots_snapshots_total 1\n";
char const kForeignAnswer[] = "HTTP/1.0 200 OK\r\nContent-Type: text/plain\r\n\r\nanother program\n";

// One loopback TCP listener on one address; answers every connection with the given bytes.
class Listener
{
public:
    Listener(char const* address, char const* response) : response_(response)
    {
        bool const v6 = std::strchr(address, ':') != nullptr;
        fd_ = socket(v6 ? AF_INET6 : AF_INET, SOCK_STREAM, 0);
        if (fd_ < 0)
            return;
        int one = 1;
        setsockopt(fd_, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));

        sockaddr_storage addr{};
        socklen_t addrLen = 0;
        if (v6)
        {
            auto* a = reinterpret_cast<sockaddr_in6*>(&addr);
            a->sin6_family = AF_INET6;
            if (inet_pton(AF_INET6, address, &a->sin6_addr) != 1)
            {
                Close();
                return;
            }
            addrLen = sizeof(sockaddr_in6);
        }
        else
        {
            auto* a = reinterpret_cast<sockaddr_in*>(&addr);
            a->sin_family = AF_INET;
            if (inet_pton(AF_INET, address, &a->sin_addr) != 1)
            {
                Close();
                return;
            }
            addrLen = sizeof(sockaddr_in);
        }
        if (bind(fd_, reinterpret_cast<sockaddr*>(&addr), addrLen) != 0 || listen(fd_, 8) != 0)
        {
            Close();
            return;
        }
        socklen_t got = sizeof(addr);
        if (getsockname(fd_, reinterpret_cast<sockaddr*>(&addr), &got) != 0)
        {
            Close();
            return;
        }
        port_ = ntohs(v6 ? reinterpret_cast<sockaddr_in6*>(&addr)->sin6_port
                         : reinterpret_cast<sockaddr_in*>(&addr)->sin_port);
        thread_ = std::thread([this] { Serve(); });
    }

    ~Listener() { Stop(); }

    Listener(Listener const&) = delete;
    Listener& operator=(Listener const&) = delete;

    bool ok() const { return fd_ >= 0; }
    uint16_t port() const { return port_; }

private:
    void Serve()
    {
        while (!stop_.load())
        {
            pollfd pfd{};
            pfd.fd = fd_;
            pfd.events = POLLIN;
            if (poll(&pfd, 1, 20) <= 0)
                continue;
            int conn = accept(fd_, nullptr, nullptr);
            if (conn < 0)
                continue;
            char buf[2048];
            recv(conn, buf, sizeof(buf), 0);
            size_t sent = 0;
            while (sent < response_.size())
            {
                ssize_t n = send(conn, response_.data() + sent, response_.size() - sent, MSG_NOSIGNAL);
                if (n <= 0)
                    break;
                sent += size_t(n);
            }
            close(conn);
        }
    }

    void Close()
    {
        if (fd_ >= 0)
        {
            close(fd_);
            fd_ = -1;
        }
    }

    void Stop()
    {
        stop_.store(true);
        if (thread_.joinable())
            thread_.join();
        Close();
    }

    int fd_ = -1;
    uint16_t port_ = 0;
    std::string response_;
    std::thread thread_;
    std::atomic<bool> stop_{false};
};

// A port nothing listens on: bind 127.0.0.1:0, read the port back, close it.
uint16_t ClosedPort()
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(fd >= 0);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    CHECK(bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0);
    socklen_t len = sizeof(addr);
    CHECK(getsockname(fd, reinterpret_cast<sockaddr*>(&addr), &len) == 0);
    uint16_t const port = ntohs(addr.sin_port);
    close(fd);
    return port;
}

void TestBindAddressIsProbed()
{
    // A dashboard bound to one specific loopback address is found on that address. The old fixed 127.0.0.1 probe
    // reported Free here, so the launcher would reuse the occupied port and the new dashboard could not bind.
    Listener dashboardOnAlias("127.0.0.2", kDashboardAnswer);
    if (!dashboardOnAlias.ok())
    {
        std::printf("skip: cannot bind 127.0.0.2 on this host\n");
    }
    else
    {
        CHECK(probe::Probe("127.0.0.2", dashboardOnAlias.port(), 150, 300) == dash::PortState::Dashboard);
    }

    // Another program on that address is not mistaken for our dashboard.
    Listener foreignOnAlias("127.0.0.2", kForeignAnswer);
    if (foreignOnAlias.ok())
    {
        CHECK(probe::Probe("127.0.0.2", foreignOnAlias.port(), 150, 300) == dash::PortState::Foreign);

        // A wildcard bind cannot take a port a specific-address listener holds, even though loopback is free: the
        // dashboard would fail to bind, so the launcher must skip the port rather than advertise it.
        CHECK(probe::Probe("0.0.0.0", foreignOnAlias.port(), 150, 300) == dash::PortState::Foreign);
    }

    // A wildcard bind is checked through its loopback: a listener holding the port is found.
    Listener dashboardOnLoopback("127.0.0.1", kDashboardAnswer);
    CHECK(dashboardOnLoopback.ok());
    CHECK(probe::Probe("0.0.0.0", dashboardOnLoopback.port(), 150, 300) == dash::PortState::Dashboard);
    CHECK(probe::Probe("", dashboardOnLoopback.port(), 150, 300) == dash::PortState::Dashboard);
}

void TestIPv6LoopbackIsProbed()
{
    Listener dashboardOnV6("::1", kDashboardAnswer);
    if (!dashboardOnV6.ok())
    {
        std::printf("skip: no IPv6 loopback on this host\n");
        return;
    }
    CHECK(probe::Probe("::1", dashboardOnV6.port(), 150, 300) == dash::PortState::Dashboard);
    CHECK(probe::Probe("::", dashboardOnV6.port(), 150, 300) == dash::PortState::Dashboard);

    Listener foreignOnV6("::1", kForeignAnswer);
    CHECK(foreignOnV6.ok());
    CHECK(probe::Probe("::1", foreignOnV6.port(), 150, 300) == dash::PortState::Foreign);
}

void TestNothingOnThePort()
{
    uint16_t const closed = ClosedPort();
    CHECK(probe::Probe("127.0.0.1", closed, 150, 300) == dash::PortState::Free);
    // A wildcard bind on a free port succeeds, so the bind check must not report it as held.
    CHECK(probe::Probe("0.0.0.0", closed, 150, 300) == dash::PortState::Free);
    CHECK(probe::Probe("127.0.0.2", ClosedPort(), 150, 300) == dash::PortState::Free);
}

} // namespace

int main()
{
    TestBindAddressIsProbed();
    TestIPv6LoopbackIsProbed();
    TestNothingOnThePort();
    std::printf("test_dashboard_port_probe: %d checks passed\n", checks);
    return 0;
}
