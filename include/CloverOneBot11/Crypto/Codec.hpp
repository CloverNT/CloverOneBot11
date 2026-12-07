#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace CloverOneBot11::Crypto {

enum class AuthStatus : std::uint8_t {
    Authorized,
    MissingToken, // HTTP 401 Unauthorized
    InvalidToken, // HTTP 403 Forbidden
};

[[nodiscard]] auto sha1(std::span<const std::uint8_t> data) noexcept -> std::array<std::uint8_t, 20>;
[[nodiscard]] auto sha1(std::string_view text) noexcept -> std::array<std::uint8_t, 20>;

[[nodiscard]] auto hmacSha1(std::string_view key, std::span<const std::uint8_t> message) noexcept
        -> std::array<std::uint8_t, 20>;
[[nodiscard]] auto hmacSha1Hex(std::string_view key, std::string_view message) -> std::string;

[[nodiscard]] auto toHexLower(std::span<const std::uint8_t> bytes) -> std::string;

[[nodiscard]] auto base64Encode(std::span<const std::uint8_t> bytes) -> std::string;
[[nodiscard]] auto base64Encode(std::string_view text) -> std::string;
[[nodiscard]] auto base64Decode(std::string_view encoded) -> std::vector<std::uint8_t>;

[[nodiscard]] auto urlEncode(std::string_view input) -> std::string;
[[nodiscard]] auto urlDecode(std::string_view input, bool plusAsSpace = true) -> std::string;
[[nodiscard]] auto parseQueryParams(std::string_view query, bool plusAsSpace = true)
        -> std::map<std::string, std::string, std::less<>>;

[[nodiscard]] bool constantTimeEquals(std::string_view a, std::string_view b) noexcept;

[[nodiscard]] auto verifyAccessToken(std::string_view expectedToken,
                                     std::string_view authorizationHeader,
                                     std::string_view queryToken) noexcept -> AuthStatus;

} // namespace CloverOneBot11::Crypto
