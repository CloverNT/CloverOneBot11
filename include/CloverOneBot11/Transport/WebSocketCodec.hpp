#pragma once

#include <CloverOneBot11/Transport/HttpCodec.hpp>
#include <CloverOneBot11/Transport/Socket.hpp>

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace CloverOneBot11::Transport {

enum class WsOpcode : std::uint8_t {
    Continuation = 0x0,
    Text         = 0x1,
    Binary       = 0x2,
    Close        = 0x8,
    Ping         = 0x9,
    Pong         = 0xA,
};

struct WsMessage {
    WsOpcode    opcode{WsOpcode::Text};
    std::string payload;
};

enum class WsReadStatus : std::uint8_t {
    Message,
    Timeout,
    Closed,
    Error,
};

struct WsReadOutcome {
    WsReadStatus             status{WsReadStatus::Error};
    std::optional<WsMessage> message;
};

[[nodiscard]] auto computeWebSocketAccept(std::string_view secWebSocketKey) -> std::string;
[[nodiscard]] auto generateWebSocketKey() -> std::string;

[[nodiscard]] bool isWebSocketUpgradeRequest(const HttpRequest& req) noexcept;
[[nodiscard]] auto makeWebSocketAcceptResponse(std::string_view secWebSocketKey) -> std::string;

[[nodiscard]] auto
encodeWebSocketFrame(WsOpcode opcode, std::span<const std::uint8_t> payload, bool maskPayload, bool fin = true)
        -> std::vector<std::uint8_t>;

[[nodiscard]] auto encodeWebSocketText(std::string_view text, bool maskPayload) -> std::vector<std::uint8_t>;
[[nodiscard]] auto encodeWebSocketControl(WsOpcode opcode, std::string_view payload, bool maskPayload)
        -> std::vector<std::uint8_t>;

[[nodiscard]] auto
readWebSocketMessage(TcpSocket& socket, std::string& carryBuffer, bool maskOutgoingControl, int timeoutMs = 1000)
        -> WsReadOutcome;

} // namespace CloverOneBot11::Transport
