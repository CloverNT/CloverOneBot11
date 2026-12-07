#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace CloverOneBot11::Transport {

struct ParsedUrl {
    std::string   scheme; // "http" | "ws"
    std::string   host;
    std::uint16_t port{80};
    std::string   path{"/"};
    std::string   query;

    [[nodiscard]] auto target() const -> std::string {
        return query.empty() ? path : (path + "?" + query);
    }
};

[[nodiscard]] auto parseUrl(std::string_view rawUrl) -> std::optional<ParsedUrl>;

class TcpSocket {
public:
    using NativeHandle                           = std::uintptr_t;
    static constexpr NativeHandle kInvalidHandle = ~static_cast<NativeHandle>(0);

    TcpSocket() noexcept;
    explicit TcpSocket(NativeHandle handle) noexcept;
    ~TcpSocket();

    TcpSocket(const TcpSocket&)            = delete;
    TcpSocket& operator=(const TcpSocket&) = delete;

    TcpSocket(TcpSocket&& other) noexcept;
    TcpSocket& operator=(TcpSocket&& other) noexcept;

    [[nodiscard]] bool valid() const noexcept;
    [[nodiscard]] auto boundPort() const noexcept -> std::uint16_t;

    [[nodiscard]] bool bindAndListen(std::string_view host, std::uint16_t port, int backlog = 64);
    [[nodiscard]] auto accept(int timeoutMs = 200) -> std::optional<TcpSocket>;
    [[nodiscard]] bool connect(std::string_view host, std::uint16_t port, int timeoutMs = 3000);

    [[nodiscard]] int waitReadable(int timeoutMs) const noexcept;

    [[nodiscard]] auto recvSome(void* buffer, std::size_t maxBytes, int timeoutMs = 5000) -> std::ptrdiff_t;
    [[nodiscard]] bool sendAll(std::span<const std::uint8_t> data, int timeoutMs = 5000);
    [[nodiscard]] bool sendAll(std::string_view text, int timeoutMs = 5000);

    void shutdownAndClose() noexcept;

private:
    std::atomic<NativeHandle> mHandle{kInvalidHandle};
};

} // namespace CloverOneBot11::Transport
