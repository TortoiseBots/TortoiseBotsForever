#pragma once

// Checks whether the address the dashboard was told to bind already has a program on it: one TCP connection and a
// GET /metrics. The dashboard can bind one specific address (a LAN address, ::1) or every interface, so the check
// resolves the configured bind host instead of assuming IPv4 loopback. No core header and no config call, so the
// socket code is tested on its own (forever/tools/test_dashboard_port_probe.cpp).

#include "TbDashboardAutostartPure.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <cstdint>
#include <string>

namespace TortoiseBots::dashboard_probe
{
namespace detail
{
#ifdef _WIN32
using Socket = SOCKET;
using SockLen = int;
constexpr Socket kNoSocket = INVALID_SOCKET;
inline void CloseSocket(Socket s) { closesocket(s); }
inline bool ConnectPending() { return WSAGetLastError() == WSAEWOULDBLOCK; }
inline void SetNonBlocking(Socket s) { u_long on = 1; ioctlsocket(s, FIONBIO, &on); }
inline void SetBlocking(Socket s) { u_long off = 0; ioctlsocket(s, FIONBIO, &off); }
inline bool WaitWritable(Socket s, int timeoutMs)
{
    fd_set wfds;
    FD_ZERO(&wfds);
    FD_SET(s, &wfds);
    timeval tv{};
    tv.tv_sec = timeoutMs / 1000;
    tv.tv_usec = (timeoutMs % 1000) * 1000;
    return select(0, nullptr, &wfds, nullptr, &tv) > 0;
}
inline void SetTimeouts(Socket s, int ms)
{
    DWORD const value = DWORD(ms);
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<char const*>(&value), sizeof(value));
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<char const*>(&value), sizeof(value));
}
inline int SendAll(Socket s, char const* data, int len) { return send(s, data, len, 0); }
inline int Receive(Socket s, char* buf, int len) { return recv(s, buf, len, 0); }
#else
using Socket = int;
using SockLen = socklen_t;
constexpr Socket kNoSocket = -1;
inline void CloseSocket(Socket s) { close(s); }
inline bool ConnectPending() { return errno == EINPROGRESS; }
inline void SetNonBlocking(Socket s)
{
    int const flags = fcntl(s, F_GETFL, 0);
    if (flags >= 0)
        fcntl(s, F_SETFL, flags | O_NONBLOCK);
}
inline void SetBlocking(Socket s)
{
    int const flags = fcntl(s, F_GETFL, 0);
    if (flags >= 0)
        fcntl(s, F_SETFL, flags & ~O_NONBLOCK);
}
inline bool WaitWritable(Socket s, int timeoutMs)
{
    pollfd pfd{};
    pfd.fd = s;
    pfd.events = POLLOUT;
    return poll(&pfd, 1, timeoutMs) > 0;
}
inline void SetTimeouts(Socket s, int ms)
{
    timeval tv{};
    tv.tv_sec = ms / 1000;
    tv.tv_usec = (ms % 1000) * 1000;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
}
inline int SendAll(Socket s, char const* data, int len)
{
#if defined(MSG_NOSIGNAL)
    return int(send(s, data, size_t(len), MSG_NOSIGNAL));
#else
    return int(send(s, data, size_t(len), 0));
#endif
}
inline int Receive(Socket s, char* buf, int len) { return int(recv(s, buf, size_t(len), 0)); }
#endif

inline Socket Connect(addrinfo const& info, int timeoutMs)
{
    Socket s = socket(info.ai_family, info.ai_socktype, info.ai_protocol);
    if (s == kNoSocket)
        return kNoSocket;
    SetNonBlocking(s);
    bool connected = connect(s, info.ai_addr, SockLen(info.ai_addrlen)) == 0;
    if (!connected && ConnectPending() && WaitWritable(s, timeoutMs))
    {
        int err = 0;
#ifdef _WIN32
        int len = sizeof(err);
#else
        socklen_t len = sizeof(err);
#endif
        connected = getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&err), &len) == 0 && err == 0;
    }
    if (!connected)
    {
        CloseSocket(s);
        return kNoSocket;
    }
    SetBlocking(s);
    return s;
}

inline bool PortInUseError()
{
#ifdef _WIN32
    return WSAGetLastError() == WSAEADDRINUSE;
#else
    return errno == EADDRINUSE;
#endif
}

// True when the dashboard could bind this address and port now. A connect to loopback cannot see a listener bound to
// one specific address while the dashboard binds every interface, but the bind itself can: the OS refuses the wider
// bind. The probe socket mirrors the daemon's options (SO_REUSEADDR on Unix only; on Windows it would let the check
// take a port another program holds).
inline bool CanBind(std::string const& bindHost, uint16_t port)
{
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    hints.ai_flags = AI_PASSIVE;
    std::string const service = std::to_string(port);
    addrinfo* results = nullptr;
    if (getaddrinfo(bindHost.empty() ? nullptr : bindHost.c_str(), service.c_str(), &hints, &results) != 0 || !results)
        return true; // cannot resolve: let the dashboard report it rather than skip every port

    bool free = true;
    for (addrinfo* rp = results; rp != nullptr; rp = rp->ai_next)
    {
        Socket s = socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
        if (s == kNoSocket)
            continue;
#ifndef _WIN32
        int one = 1;
        setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
#endif
        bool const bound = bind(s, rp->ai_addr, SockLen(rp->ai_addrlen)) == 0;
        bool const inUse = !bound && PortInUseError();
        CloseSocket(s);
        if (inUse)
        {
            free = false;
            break;
        }
        if (bound)
            break;
    }
    freeaddrinfo(results);
    return free;
}
} // namespace detail

// Nothing accepts a connection on the bind address (Free), our dashboard answers there (Dashboard), or another
// program holds it (Foreign). The address is resolved with its own family, so a listener bound to one specific
// address or to IPv6 loopback is found; a refused connect then checks whether the wider bind the dashboard needs
// would succeed, which catches a listener on another local address under a wildcard bind.
inline dashboard_autostart::PortState Probe(std::string const& bindHost, uint16_t port,
    int connectTimeoutMs = 150, int readTimeoutMs = 1000, size_t maxBytes = 512 * 1024)
{
    using dashboard_autostart::PortState;

    std::string const bind = dashboard_autostart::NormalizeBindHost(bindHost);
    std::string const host = dashboard_autostart::ProbeHost(bindHost);
    std::string const service = std::to_string(port);

    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    addrinfo* results = nullptr;
    if (getaddrinfo(host.c_str(), service.c_str(), &hints, &results) != 0 || !results)
        return PortState::Free;

    detail::Socket sock = detail::kNoSocket;
    for (addrinfo* rp = results; rp != nullptr; rp = rp->ai_next)
    {
        sock = detail::Connect(*rp, connectTimeoutMs);
        if (sock != detail::kNoSocket)
            break;
    }
    freeaddrinfo(results);
    if (sock == detail::kNoSocket)
        return detail::CanBind(bind.empty() ? host : bind, port) ? PortState::Free : PortState::Foreign;

    std::string const request = "GET /metrics HTTP/1.0\r\nHost: " + host + ":" + service +
                                "\r\nConnection: close\r\n\r\n";
    bool const sent = detail::SendAll(sock, request.data(), int(request.size())) == int(request.size());
    detail::SetTimeouts(sock, readTimeoutMs);

    std::string response;
    if (sent)
    {
        char buf[4096];
        while (response.size() < maxBytes)
        {
            int const got = detail::Receive(sock, buf, int(sizeof(buf)));
            if (got <= 0)
                break;
            response.append(buf, size_t(got));
            if (dashboard_autostart::LooksLikeDashboardMetrics(response))
                break;
        }
    }
    detail::CloseSocket(sock);
    return dashboard_autostart::LooksLikeDashboardMetrics(response) ? PortState::Dashboard : PortState::Foreign;
}
} // namespace TortoiseBots::dashboard_probe
