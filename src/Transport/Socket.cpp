#include <CloverOneBot11/Transport/Socket.hpp>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstring>
#include <string>

#if defined(CloverNT_SYSTEM_WINDOWS)
    #include <WS2tcpip.h>
    #include <WinSock2.h>
#else
    #include <arpa/inet.h>
    #include <cerrno>
    #include <fcntl.h>
    #include <netdb.h>
    #include <netinet/in.h>
    #include <netinet/tcp.h>
    #include <poll.h>
    #include <sys/socket.h>
    #include <unistd.h>
#endif

namespace CloverOneBot11::Transport {
namespace {

    void ensureSocketSubsystem() noexcept {
#if defined(CloverNT_SYSTEM_WINDOWS)
        struct WsaRuntime {
            WsaRuntime() noexcept {
                WSADATA wsa{};
                (void) ::WSAStartup(MAKEWORD(2, 2), &wsa);
            }
            ~WsaRuntime() {
                (void) ::WSACleanup();
            }
        };
        static const WsaRuntime sRuntime{};
        (void) sRuntime;
#endif
    }

#if defined(CloverNT_SYSTEM_WINDOWS)
    [[nodiscard]] constexpr auto toNative(const TcpSocket::NativeHandle h) noexcept -> SOCKET {
        return h == TcpSocket::kInvalidHandle ? INVALID_SOCKET : static_cast<SOCKET>(h);
    }
    [[nodiscard]] constexpr auto fromNative(const SOCKET s) noexcept -> TcpSocket::NativeHandle {
        return s == INVALID_SOCKET ? TcpSocket::kInvalidHandle : static_cast<TcpSocket::NativeHandle>(s);
    }
#else
    [[nodiscard]] constexpr auto toNative(const TcpSocket::NativeHandle h) noexcept -> int {
        return h == TcpSocket::kInvalidHandle ? -1 : static_cast<int>(h);
    }
    [[nodiscard]] constexpr auto fromNative(const int fd) noexcept -> TcpSocket::NativeHandle {
        return fd < 0 ? TcpSocket::kInvalidHandle : static_cast<TcpSocket::NativeHandle>(fd);
    }
#endif

    bool setNonBlocking(const TcpSocket::NativeHandle raw, const bool nonBlocking) noexcept {
#if defined(CloverNT_SYSTEM_WINDOWS)
        const SOCKET s = toNative(raw);
        if (s == INVALID_SOCKET) {
            return false;
        }
        u_long mode = nonBlocking ? 1UL : 0UL;
        return ::ioctlsocket(s, FIONBIO, &mode) == 0;
#else
        const int fd = toNative(raw);
        if (fd < 0) {
            return false;
        }
        const int flags = ::fcntl(fd, F_GETFL, 0);
        if (flags < 0) {
            return false;
        }
        return ::fcntl(fd, F_SETFL, nonBlocking ? (flags | O_NONBLOCK) : (flags & ~O_NONBLOCK)) == 0;
#endif
    }

    void configureStreamSocket(const TcpSocket::NativeHandle raw) noexcept {
        const int flag = 1;
#if defined(CloverNT_SYSTEM_WINDOWS)
        (void) ::setsockopt(
                toNative(raw), IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&flag), sizeof(flag));
#else
        const int fd = toNative(raw);
        if (fd < 0) {
            return;
        }
        (void) ::setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &flag, sizeof(flag));
    #if defined(SO_NOSIGPIPE)
        (void) ::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &flag, sizeof(flag));
    #endif
#endif
    }

    [[nodiscard]] int pollSocket(const TcpSocket::NativeHandle raw, const short events, const int timeoutMs) noexcept {
#if defined(CloverNT_SYSTEM_WINDOWS)
        const SOCKET s = toNative(raw);
        if (s == INVALID_SOCKET) {
            return -1;
        }
        WSAPOLLFD pfd{};
        pfd.fd       = s;
        pfd.events   = events;
        const int rc = ::WSAPoll(&pfd, 1, timeoutMs);
        if (rc <= 0) {
            return rc;
        }
        if ((pfd.revents & (POLLERR | POLLNVAL)) != 0) {
            return -1;
        }
        if ((pfd.revents & events) != 0) {
            return 1;
        }
        if ((pfd.revents & POLLHUP) != 0) {
            return (events & POLLRDNORM) != 0 ? 1 : -1;
        }
        return 0;
#else
        const int fd = toNative(raw);
        if (fd < 0) {
            return -1;
        }
        pollfd pfd{};
        pfd.fd       = fd;
        pfd.events   = events;
        const int rc = ::poll(&pfd, 1, timeoutMs);
        if (rc <= 0) {
            return rc;
        }
        if ((pfd.revents & (POLLERR | POLLNVAL)) != 0) {
            return -1;
        }
        if ((pfd.revents & events) != 0) {
            return 1;
        }
        if ((pfd.revents & POLLHUP) != 0) {
            return (events & POLLIN) != 0 ? 1 : -1;
        }
        return 0;
#endif
    }

} // namespace

auto parseUrl(std::string_view rawUrl) -> std::optional<ParsedUrl> {
    while (!rawUrl.empty() && std::isspace(static_cast<unsigned char>(rawUrl.front())) != 0) {
        rawUrl.remove_prefix(1);
    }
    while (!rawUrl.empty() && std::isspace(static_cast<unsigned char>(rawUrl.back())) != 0) {
        rawUrl.remove_suffix(1);
    }

    const auto schemeEnd = rawUrl.find("://");
    if (schemeEnd == std::string_view::npos || schemeEnd == 0) {
        return std::nullopt;
    }

    ParsedUrl out;
    out.scheme.assign(rawUrl.substr(0, schemeEnd));
    std::ranges::transform(
            out.scheme, out.scheme.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

    if (out.scheme == "http" || out.scheme == "ws") {
        out.port = 80;
    } else if (out.scheme == "https" || out.scheme == "wss") {
        out.port = 443;
    } else {
        return std::nullopt;
    }

    std::string_view rest = rawUrl.substr(schemeEnd + 3U);
    std::string_view authority;
    const auto       slashPos = rest.find_first_of("/?");
    if (slashPos == std::string_view::npos) {
        authority = rest;
        rest      = {};
    } else {
        authority = rest.substr(0, slashPos);
        rest      = rest.substr(slashPos);
    }

    if (authority.empty()) {
        return std::nullopt;
    }

    if (authority.front() == '[') {
        const auto closeBracket = authority.find(']');
        if (closeBracket == std::string_view::npos) {
            return std::nullopt;
        }
        out.host.assign(authority.substr(1U, closeBracket - 1U));
        if (closeBracket + 1U < authority.size() && authority[closeBracket + 1U] == ':') {
            const auto    portSv = authority.substr(closeBracket + 2U);
            std::uint16_t p      = 0;
            const auto [ptr, ec] = std::from_chars(portSv.data(), portSv.data() + portSv.size(), p);
            if (ec != std::errc{} || ptr != portSv.data() + portSv.size() || p == 0) {
                return std::nullopt;
            }
            out.port = p;
        }
    } else {
        const auto colon = authority.rfind(':');
        if (colon != std::string_view::npos) {
            out.host.assign(authority.substr(0, colon));
            const auto    portSv = authority.substr(colon + 1U);
            std::uint16_t p      = 0;
            const auto [ptr, ec] = std::from_chars(portSv.data(), portSv.data() + portSv.size(), p);
            if (ec != std::errc{} || ptr != portSv.data() + portSv.size() || p == 0) {
                return std::nullopt;
            }
            out.port = p;
        } else {
            out.host.assign(authority);
        }
    }

    if (out.host.empty()) {
        return std::nullopt;
    }

    if (rest.empty()) {
        out.path = "/";
    } else {
        const auto qPos = rest.find('?');
        if (qPos == std::string_view::npos) {
            out.path.assign(rest);
        } else {
            out.path = (qPos == 0) ? "/" : std::string{rest.substr(0, qPos)};
            out.query.assign(rest.substr(qPos + 1U));
        }
    }

    return out;
}

TcpSocket::TcpSocket() noexcept {
    ensureSocketSubsystem();
}

TcpSocket::TcpSocket(const NativeHandle handle) noexcept : mHandle(handle) {
    ensureSocketSubsystem();
    if (handle != kInvalidHandle) {
        configureStreamSocket(handle);
    }
}

TcpSocket::~TcpSocket() {
    shutdownAndClose();
}

TcpSocket::TcpSocket(TcpSocket&& other) noexcept
    : mHandle(other.mHandle.exchange(kInvalidHandle, std::memory_order_acq_rel)) {}

TcpSocket& TcpSocket::operator=(TcpSocket&& other) noexcept {
    if (this != &other) {
        shutdownAndClose();
        mHandle.store(other.mHandle.exchange(kInvalidHandle, std::memory_order_acq_rel), std::memory_order_release);
    }
    return *this;
}

bool TcpSocket::valid() const noexcept {
    return mHandle.load(std::memory_order_acquire) != kInvalidHandle;
}

auto TcpSocket::boundPort() const noexcept -> std::uint16_t {
    const auto raw = mHandle.load(std::memory_order_acquire);
    if (raw == kInvalidHandle) {
        return 0;
    }
    sockaddr_storage ss{};
#if defined(CloverNT_SYSTEM_WINDOWS)
    int len = sizeof(ss);
    if (::getsockname(toNative(raw), reinterpret_cast<sockaddr*>(&ss), &len) != 0) {
        return 0;
    }
#else
    socklen_t len = sizeof(ss);
    if (::getsockname(toNative(raw), reinterpret_cast<sockaddr*>(&ss), &len) != 0) {
        return 0;
    }
#endif
    if (ss.ss_family == AF_INET) {
        return ntohs(reinterpret_cast<const sockaddr_in*>(&ss)->sin_port);
    }
    if (ss.ss_family == AF_INET6) {
        return ntohs(reinterpret_cast<const sockaddr_in6*>(&ss)->sin6_port);
    }
    return 0;
}

bool TcpSocket::bindAndListen(const std::string_view host, const std::uint16_t port, const int backlog) {
    shutdownAndClose();

    addrinfo hints{};
    hints.ai_family   = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    hints.ai_flags    = AI_PASSIVE;

    const std::string hostStr = host.empty() ? "0.0.0.0" : std::string{host};
    const std::string portStr = std::to_string(port);

    addrinfo* result = nullptr;
    if (::getaddrinfo(hostStr.c_str(), portStr.c_str(), &hints, &result) != 0 || result == nullptr) {
        return false;
    }

    NativeHandle boundHandle = kInvalidHandle;
    for (const addrinfo* rp = result; rp != nullptr; rp = rp->ai_next) {
#if defined(CloverNT_SYSTEM_WINDOWS)
        const SOCKET s = ::socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
        if (s == INVALID_SOCKET) {
            continue;
        }
        const BOOL excl = TRUE;
        (void) ::setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&excl), sizeof(excl));
        if (::bind(s, rp->ai_addr, static_cast<int>(rp->ai_addrlen)) == 0 && ::listen(s, backlog) == 0) {
            boundHandle = fromNative(s);
            break;
        }
        ::closesocket(s);
#else
        const int fd = ::socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
        if (fd < 0) {
            continue;
        }
        const int reuse = 1;
        (void) ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
#if defined(SO_NOSIGPIPE)
        (void) ::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &reuse, sizeof(reuse));
#endif
        if (::bind(fd, rp->ai_addr, rp->ai_addrlen) == 0 && ::listen(fd, backlog) == 0) {
            boundHandle = fromNative(fd);
            break;
        }
        ::close(fd);
#endif
    }

    ::freeaddrinfo(result);
    if (boundHandle == kInvalidHandle) {
        return false;
    }

    mHandle.store(boundHandle, std::memory_order_release);
    return true;
}

auto TcpSocket::accept(const int timeoutMs) -> std::optional<TcpSocket> {
    const auto raw = mHandle.load(std::memory_order_acquire);
    if (raw == kInvalidHandle) {
        return std::nullopt;
    }
#if defined(CloverNT_SYSTEM_WINDOWS)
    if (pollSocket(raw, POLLRDNORM, timeoutMs) <= 0) {
        return std::nullopt;
    }
    const SOCKET client = ::accept(toNative(raw), nullptr, nullptr);
    if (client == INVALID_SOCKET) {
        return std::nullopt;
    }
    const auto nh = fromNative(client);
    configureStreamSocket(nh);
    return TcpSocket{nh};
#else
    if (pollSocket(raw, POLLIN, timeoutMs) <= 0) {
        return std::nullopt;
    }
    const int client = ::accept(toNative(raw), nullptr, nullptr);
    if (client < 0) {
        return std::nullopt;
    }
    const auto nh = fromNative(client);
    configureStreamSocket(nh);
    return TcpSocket{nh};
#endif
}

bool TcpSocket::connect(const std::string_view host, const std::uint16_t port, const int timeoutMs) {
    shutdownAndClose();

    addrinfo hints{};
    hints.ai_family   = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;

    const std::string hostStr{host};
    const std::string portStr = std::to_string(port);
    addrinfo*         result  = nullptr;
    if (::getaddrinfo(hostStr.c_str(), portStr.c_str(), &hints, &result) != 0 || result == nullptr) {
        return false;
    }

    NativeHandle connectedHandle = kInvalidHandle;
    for (const addrinfo* rp = result; rp != nullptr; rp = rp->ai_next) {
#if defined(CloverNT_SYSTEM_WINDOWS)
        const SOCKET s = ::socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
        if (s == INVALID_SOCKET) {
            continue;
        }
        const auto nh = fromNative(s);
        (void) setNonBlocking(nh, true);
        const int rc  = ::connect(s, rp->ai_addr, static_cast<int>(rp->ai_addrlen));
        const int err = (rc == 0) ? 0 : ::WSAGetLastError();
        if (rc == 0 || (err == WSAEWOULDBLOCK && pollSocket(nh, POLLWRNORM, timeoutMs) > 0)) {
            int soErr = 0;
            int soLen = sizeof(soErr);
            if (::getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&soErr), &soLen) == 0 && soErr == 0) {
                (void) setNonBlocking(nh, false);
                configureStreamSocket(nh);
                connectedHandle = nh;
                break;
            }
        }
        ::closesocket(s);
#else
        const int fd = ::socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
        if (fd < 0) {
            continue;
        }
        const auto nh = fromNative(fd);
        (void) setNonBlocking(nh, true);
        const int rc = ::connect(fd, rp->ai_addr, rp->ai_addrlen);
        if (rc == 0 || (errno == EINPROGRESS && pollSocket(nh, POLLOUT, timeoutMs) > 0)) {
            int       soErr = 0;
            socklen_t soLen = sizeof(soErr);
            if (::getsockopt(fd, SOL_SOCKET, SO_ERROR, &soErr, &soLen) == 0 && soErr == 0) {
                (void) setNonBlocking(nh, false);
                configureStreamSocket(nh);
                connectedHandle = nh;
                break;
            }
        }
        ::close(fd);
#endif
    }

    ::freeaddrinfo(result);
    if (connectedHandle == kInvalidHandle) {
        return false;
    }

    mHandle.store(connectedHandle, std::memory_order_release);
    return true;
}

int TcpSocket::waitReadable(const int timeoutMs) const noexcept {
    const auto raw = mHandle.load(std::memory_order_acquire);
    if (raw == kInvalidHandle) {
        return -1;
    }
#if defined(CloverNT_SYSTEM_WINDOWS)
    return pollSocket(raw, POLLRDNORM, timeoutMs);
#else
    return pollSocket(raw, POLLIN, timeoutMs);
#endif
}

auto TcpSocket::recvSome(void* const buffer, const std::size_t maxBytes, const int timeoutMs) -> std::ptrdiff_t {
    const auto raw = mHandle.load(std::memory_order_acquire);
    if (raw == kInvalidHandle || buffer == nullptr || maxBytes == 0) {
        return -2;
    }
    if (timeoutMs >= 0) {
        const int ready = waitReadable(timeoutMs);
        if (ready == 0) {
            return -1;
        }
        if (ready < 0) {
            return -2;
        }
    }
#if defined(CloverNT_SYSTEM_WINDOWS)
    const int n = ::recv(
            toNative(raw), static_cast<char*>(buffer), static_cast<int>(std::min<std::size_t>(maxBytes, 1U << 20U)), 0);
    if (n == 0) {
        return 0;
    }
    if (n < 0) {
        const int err = ::WSAGetLastError();
        return (err == WSAEWOULDBLOCK || err == WSAETIMEDOUT) ? -1 : -2;
    }
    return static_cast<std::ptrdiff_t>(n);
#else
    const ssize_t n = ::recv(toNative(raw), buffer, maxBytes, 0);
    if (n == 0) {
        return 0;
    }
    if (n < 0) {
        return (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) ? -1 : -2;
    }
    return static_cast<std::ptrdiff_t>(n);
#endif
}

bool TcpSocket::sendAll(const std::span<const std::uint8_t> data, const int timeoutMs) {
    const auto raw = mHandle.load(std::memory_order_acquire);
    if (raw == kInvalidHandle) {
        return false;
    }
    std::size_t sentTotal = 0;
    while (sentTotal < data.size()) {
#if defined(CloverNT_SYSTEM_WINDOWS)
        if (timeoutMs >= 0 && pollSocket(raw, POLLWRNORM, timeoutMs) <= 0) {
            return false;
        }
        const auto chunk = static_cast<int>(std::min<std::size_t>(data.size() - sentTotal, 1U << 20U));
        const int  n     = ::send(toNative(raw), reinterpret_cast<const char*>(data.data() + sentTotal), chunk, 0);
        if (n <= 0) {
            return false;
        }
        sentTotal += static_cast<std::size_t>(n);
#else
        if (timeoutMs >= 0 && pollSocket(raw, POLLOUT, timeoutMs) <= 0) {
            return false;
        }
    #if defined(MSG_NOSIGNAL)
        constexpr int kSendFlags = MSG_NOSIGNAL;
    #else
        constexpr int kSendFlags = 0;
    #endif
        const ssize_t n = ::send(toNative(raw), data.data() + sentTotal, data.size() - sentTotal, kSendFlags);
        if (n <= 0) {
            if (n < 0 && errno == EINTR) {
                continue;
            }
            return false;
        }
        sentTotal += static_cast<std::size_t>(n);
#endif
    }
    return true;
}

bool TcpSocket::sendAll(const std::string_view text, const int timeoutMs) {
    return sendAll(std::span<const std::uint8_t>{reinterpret_cast<const std::uint8_t*>(text.data()), text.size()},
                   timeoutMs);
}

void TcpSocket::shutdownAndClose() noexcept {
    const auto raw = mHandle.exchange(kInvalidHandle, std::memory_order_acq_rel);
    if (raw == kInvalidHandle) {
        return;
    }
#if defined(CloverNT_SYSTEM_WINDOWS)
    const SOCKET s = toNative(raw);
    (void) ::shutdown(s, SD_BOTH);
    (void) ::closesocket(s);
#else
    const int fd = toNative(raw);
    (void) ::shutdown(fd, SHUT_RDWR);
    (void) ::close(fd);
#endif
}

} // namespace CloverOneBot11::Transport
