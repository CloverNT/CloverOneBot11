#include <CloverOneBot11/Crypto/Codec.hpp>
#include <CloverOneBot11/Transport/WebSocketCodec.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <random>

namespace CloverOneBot11::Transport {
namespace {

    constexpr std::string_view kWsGuid         = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
    constexpr std::size_t      kMaxWsFrameSize = 32U * 1024U * 1024U;

    [[nodiscard]] auto randomMaskBytes() -> std::array<std::uint8_t, 4> {
        thread_local std::mt19937 rng{std::random_device{}()};
        const std::uint32_t       val = rng();
        return {
                static_cast<std::uint8_t>((val >> 24U) & 0xFFU),
                static_cast<std::uint8_t>((val >> 16U) & 0xFFU),
                static_cast<std::uint8_t>((val >> 8U) & 0xFFU),
                static_cast<std::uint8_t>(val & 0xFFU),
        };
    }

    [[nodiscard]] bool containsTokenIgnoreCase(const std::string_view headerVal,
                                               const std::string_view token) noexcept {
        if (token.empty() || headerVal.size() < token.size()) {
            return false;
        }
        auto it = std::search(headerVal.begin(), headerVal.end(), token.begin(), token.end(), [](char a, char b) {
            return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
        });
        return it != headerVal.end();
    }

    [[nodiscard]] auto
    ensureCarryBytes(TcpSocket& socket, std::string& carryBuffer, const std::size_t needed, const int timeoutMs)
            -> WsReadStatus {
        char buf[8192];
        while (carryBuffer.size() < needed) {
            const auto n = socket.recvSome(buf, sizeof(buf), timeoutMs);
            if (n == -1) {
                return WsReadStatus::Timeout;
            }
            if (n == 0) {
                return WsReadStatus::Closed;
            }
            if (n < 0) {
                return WsReadStatus::Error;
            }
            carryBuffer.append(buf, static_cast<std::size_t>(n));
        }
        return WsReadStatus::Message;
    }

} // namespace

auto computeWebSocketAccept(const std::string_view secWebSocketKey) -> std::string {
    std::string combined;
    combined.reserve(secWebSocketKey.size() + kWsGuid.size());
    combined.append(secWebSocketKey);
    combined.append(kWsGuid);
    const auto digest = Crypto::sha1(combined);
    return Crypto::base64Encode(digest);
}

auto generateWebSocketKey() -> std::string {
    thread_local std::mt19937    rng{std::random_device{}()};
    std::array<std::uint8_t, 16> raw{};
    for (std::size_t i = 0; i < 4U; ++i) {
        const std::uint32_t v = rng();
        raw[i * 4 + 0]        = static_cast<std::uint8_t>((v >> 24U) & 0xFFU);
        raw[i * 4 + 1]        = static_cast<std::uint8_t>((v >> 16U) & 0xFFU);
        raw[i * 4 + 2]        = static_cast<std::uint8_t>((v >> 8U) & 0xFFU);
        raw[i * 4 + 3]        = static_cast<std::uint8_t>(v & 0xFFU);
    }
    return Crypto::base64Encode(raw);
}

bool isWebSocketUpgradeRequest(const HttpRequest& req) noexcept {
    return req.method == "GET" && containsTokenIgnoreCase(req.header("Upgrade"), "websocket") &&
           !req.header("Sec-WebSocket-Key").empty();
}

auto makeWebSocketAcceptResponse(const std::string_view secWebSocketKey) -> std::string {
    HeaderMap headers;
    headers["Upgrade"]              = "websocket";
    headers["Connection"]           = "Upgrade";
    headers["Sec-WebSocket-Accept"] = computeWebSocketAccept(secWebSocketKey);
    headers["Server"]               = "CloverOneBot11/1.0.0";
    return serializeHttpResponse(101, headers);
}

auto encodeWebSocketFrame(const WsOpcode                      opcode,
                          const std::span<const std::uint8_t> payload,
                          const bool                          maskPayload,
                          const bool                          fin) -> std::vector<std::uint8_t> {
    std::vector<std::uint8_t> frame;
    frame.reserve(14U + payload.size());

    const std::uint8_t b0 =
            static_cast<std::uint8_t>((fin ? 0x80U : 0x00U) | (static_cast<std::uint8_t>(opcode) & 0x0FU));
    frame.push_back(b0);

    const std::uint8_t maskBit = maskPayload ? 0x80U : 0x00U;
    if (payload.size() <= 125U) {
        frame.push_back(static_cast<std::uint8_t>(maskBit | static_cast<std::uint8_t>(payload.size())));
    } else if (payload.size() <= 0xFFFFU) {
        frame.push_back(static_cast<std::uint8_t>(maskBit | 126U));
        frame.push_back(static_cast<std::uint8_t>((payload.size() >> 8U) & 0xFFU));
        frame.push_back(static_cast<std::uint8_t>(payload.size() & 0xFFU));
    } else {
        frame.push_back(static_cast<std::uint8_t>(maskBit | 127U));
        const std::uint64_t len64 = payload.size();
        for (int i = 7; i >= 0; --i) {
            frame.push_back(static_cast<std::uint8_t>((len64 >> (static_cast<unsigned>(i) * 8U)) & 0xFFU));
        }
    }

    if (maskPayload) {
        const auto mask = randomMaskBytes();
        frame.insert(frame.end(), mask.begin(), mask.end());
        const std::size_t payloadOffset = frame.size();
        frame.resize(payloadOffset + payload.size());
        for (std::size_t i = 0; i < payload.size(); ++i) {
            frame[payloadOffset + i] = static_cast<std::uint8_t>(payload[i] ^ mask[i & 3U]);
        }
    } else if (!payload.empty()) {
        frame.insert(frame.end(), payload.begin(), payload.end());
    }

    return frame;
}

auto encodeWebSocketText(const std::string_view text, const bool maskPayload) -> std::vector<std::uint8_t> {
    return encodeWebSocketFrame(
            WsOpcode::Text,
            std::span<const std::uint8_t>{reinterpret_cast<const std::uint8_t*>(text.data()), text.size()},
            maskPayload,
            true);
}

auto encodeWebSocketControl(const WsOpcode opcode, const std::string_view payload, const bool maskPayload)
        -> std::vector<std::uint8_t> {
    const auto clipped = payload.substr(0, std::min<std::size_t>(payload.size(), 125U));
    return encodeWebSocketFrame(
            opcode,
            std::span<const std::uint8_t>{reinterpret_cast<const std::uint8_t*>(clipped.data()), clipped.size()},
            maskPayload,
            true);
}

auto readWebSocketMessage(TcpSocket&   socket,
                          std::string& carryBuffer,
                          const bool   maskOutgoingControl,
                          const int    timeoutMs) -> WsReadOutcome {
    WsOpcode    assembledOpcode = WsOpcode::Text;
    std::string assembledPayload;
    bool        inFragmentedMessage = false;

    for (;;) {
        const int stepTimeout = inFragmentedMessage ? 5000 : timeoutMs;
        if (const auto st = ensureCarryBytes(socket, carryBuffer, 2U, stepTimeout); st != WsReadStatus::Message) {
            return WsReadOutcome{.status = st, .message = std::nullopt};
        }

        const auto    b0     = static_cast<std::uint8_t>(carryBuffer[0]);
        const auto    b1     = static_cast<std::uint8_t>(carryBuffer[1]);
        const bool    fin    = (b0 & 0x80U) != 0;
        const auto    opcode = static_cast<WsOpcode>(b0 & 0x0FU);
        const bool    masked = (b1 & 0x80U) != 0;
        std::uint64_t len    = static_cast<std::uint64_t>(b1 & 0x7FU);
        std::size_t   hdrLen = 2U;

        if (len == 126U) {
            hdrLen += 2U;
            if (const auto st = ensureCarryBytes(socket, carryBuffer, hdrLen, 5000); st != WsReadStatus::Message) {
                return WsReadOutcome{.status = st, .message = std::nullopt};
            }
            len = (static_cast<std::uint64_t>(static_cast<std::uint8_t>(carryBuffer[2])) << 8U) |
                  static_cast<std::uint64_t>(static_cast<std::uint8_t>(carryBuffer[3]));
        } else if (len == 127U) {
            hdrLen += 8U;
            if (const auto st = ensureCarryBytes(socket, carryBuffer, hdrLen, 5000); st != WsReadStatus::Message) {
                return WsReadOutcome{.status = st, .message = std::nullopt};
            }
            len = 0;
            for (int i = 0; i < 8; ++i) {
                len = (len << 8U) | static_cast<std::uint64_t>(static_cast<std::uint8_t>(carryBuffer[2 + i]));
            }
        }

        if (len > kMaxWsFrameSize || (assembledPayload.size() + len) > kMaxWsFrameSize) {
            return WsReadOutcome{.status = WsReadStatus::Error, .message = std::nullopt};
        }

        std::array<std::uint8_t, 4> maskKey{};
        if (masked) {
            if (const auto st = ensureCarryBytes(socket, carryBuffer, hdrLen + 4U, 5000); st != WsReadStatus::Message) {
                return WsReadOutcome{.status = st, .message = std::nullopt};
            }
            for (std::size_t i = 0; i < 4U; ++i) {
                maskKey[i] = static_cast<std::uint8_t>(carryBuffer[hdrLen + i]);
            }
            hdrLen += 4U;
        }

        const auto totalFrameBytes = hdrLen + static_cast<std::size_t>(len);
        if (const auto st = ensureCarryBytes(socket, carryBuffer, totalFrameBytes, 5000); st != WsReadStatus::Message) {
            return WsReadOutcome{.status = st, .message = std::nullopt};
        }

        std::string frameData = carryBuffer.substr(hdrLen, static_cast<std::size_t>(len));
        carryBuffer.erase(0, totalFrameBytes);

        if (masked) {
            for (std::size_t i = 0; i < frameData.size(); ++i) {
                frameData[i] = static_cast<char>(static_cast<std::uint8_t>(frameData[i]) ^ maskKey[i & 3U]);
            }
        }

        // Control frames (Ping / Pong / Close) may be interleaved between fragments per RFC 6455
        if (opcode == WsOpcode::Ping) {
            const auto pong = encodeWebSocketControl(WsOpcode::Pong, frameData, maskOutgoingControl);
            (void) socket.sendAll(pong, 2000);
            continue;
        }
        if (opcode == WsOpcode::Pong) {
            continue;
        }
        if (opcode == WsOpcode::Close) {
            const auto closeFrame = encodeWebSocketControl(WsOpcode::Close, {}, maskOutgoingControl);
            (void) socket.sendAll(closeFrame, 1000);
            return WsReadOutcome{.status = WsReadStatus::Closed, .message = std::nullopt};
        }

        if (opcode == WsOpcode::Continuation) {
            if (!inFragmentedMessage) {
                return WsReadOutcome{.status = WsReadStatus::Error, .message = std::nullopt};
            }
            assembledPayload.append(frameData);
        } else if (opcode == WsOpcode::Text || opcode == WsOpcode::Binary) {
            assembledOpcode     = opcode;
            assembledPayload    = std::move(frameData);
            inFragmentedMessage = !fin;
        } else {
            return WsReadOutcome{.status = WsReadStatus::Error, .message = std::nullopt};
        }

        if (fin) {
            return WsReadOutcome{
                    .status  = WsReadStatus::Message,
                    .message = WsMessage{.opcode = assembledOpcode, .payload = std::move(assembledPayload)},
            };
        }
    }
}

} // namespace CloverOneBot11::Transport
