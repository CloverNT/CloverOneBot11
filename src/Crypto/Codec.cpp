#include <CloverOneBot11/Crypto/Codec.hpp>

#include <algorithm>
#include <cctype>
#include <cstring>

namespace CloverOneBot11::Crypto {
namespace {

    [[nodiscard]] constexpr auto rotl32(const std::uint32_t value, const unsigned int count) noexcept -> std::uint32_t {
        return (value << count) | (value >> (32U - count));
    }

    [[nodiscard]] auto hexDigitValue(const char ch) noexcept -> int {
        if (ch >= '0' && ch <= '9') {
            return ch - '0';
        }
        if (ch >= 'a' && ch <= 'f') {
            return ch - 'a' + 10;
        }
        if (ch >= 'A' && ch <= 'F') {
            return ch - 'A' + 10;
        }
        return -1;
    }

    [[nodiscard]] auto trimAscii(std::string_view sv) noexcept -> std::string_view {
        while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.front())) != 0) {
            sv.remove_prefix(1);
        }
        while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.back())) != 0) {
            sv.remove_suffix(1);
        }
        return sv;
    }

    [[nodiscard]] bool startsWithIgnoreCase(const std::string_view text, const std::string_view prefix) noexcept {
        if (text.size() < prefix.size()) {
            return false;
        }
        for (std::size_t i = 0; i < prefix.size(); ++i) {
            if (std::tolower(static_cast<unsigned char>(text[i])) !=
                std::tolower(static_cast<unsigned char>(prefix[i]))) {
                return false;
            }
        }
        return true;
    }

    void sha1Transform(std::uint32_t state[5], const std::uint8_t block[64]) noexcept {
        std::uint32_t w[80]{};
        for (int i = 0; i < 16; ++i) {
            w[i] = (static_cast<std::uint32_t>(block[i * 4 + 0]) << 24U) |
                   (static_cast<std::uint32_t>(block[i * 4 + 1]) << 16U) |
                   (static_cast<std::uint32_t>(block[i * 4 + 2]) << 8U) |
                   (static_cast<std::uint32_t>(block[i * 4 + 3]));
        }
        for (int i = 16; i < 80; ++i) {
            w[i] = rotl32(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1U);
        }

        std::uint32_t a = state[0];
        std::uint32_t b = state[1];
        std::uint32_t c = state[2];
        std::uint32_t d = state[3];
        std::uint32_t e = state[4];

        for (int i = 0; i < 80; ++i) {
            std::uint32_t f = 0;
            std::uint32_t k = 0;
            if (i < 20) {
                f = (b & c) | ((~b) & d);
                k = 0x5A827999U;
            } else if (i < 40) {
                f = b ^ c ^ d;
                k = 0x6ED9EBA1U;
            } else if (i < 60) {
                f = (b & c) | (b & d) | (c & d);
                k = 0x8F1BBCDCU;
            } else {
                f = b ^ c ^ d;
                k = 0xCA62C1D6U;
            }
            const std::uint32_t temp = rotl32(a, 5U) + f + e + k + w[i];
            e                        = d;
            d                        = c;
            c                        = rotl32(b, 30U);
            b                        = a;
            a                        = temp;
        }

        state[0] += a;
        state[1] += b;
        state[2] += c;
        state[3] += d;
        state[4] += e;
    }

} // namespace

auto sha1(const std::span<const std::uint8_t> data) noexcept -> std::array<std::uint8_t, 20> {
    std::uint32_t state[5] = {
            0x67452301U,
            0xEFCDAB89U,
            0x98BADCFEU,
            0x10325476U,
            0xC3D2E1F0U,
    };

    const std::size_t fullBlocks = data.size() / 64U;
    for (std::size_t b = 0; b < fullBlocks; ++b) {
        sha1Transform(state, data.data() + b * 64U);
    }

    std::uint8_t      tail[128]{};
    const std::size_t rem = data.size() - fullBlocks * 64U;
    if (rem > 0) {
        std::memcpy(tail, data.data() + fullBlocks * 64U, rem);
    }
    tail[rem] = 0x80U;

    const std::size_t   totalTailLen = (rem >= 56U) ? 128U : 64U;
    const std::uint64_t bitLen       = static_cast<std::uint64_t>(data.size()) * 8ULL;
    for (int i = 0; i < 8; ++i) {
        tail[totalTailLen - 8U + i] = static_cast<std::uint8_t>((bitLen >> ((7 - i) * 8)) & 0xFFU);
    }

    sha1Transform(state, tail);
    if (totalTailLen == 128U) {
        sha1Transform(state, tail + 64U);
    }

    std::array<std::uint8_t, 20> digest{};
    for (int i = 0; i < 5; ++i) {
        digest[i * 4 + 0] = static_cast<std::uint8_t>((state[i] >> 24U) & 0xFFU);
        digest[i * 4 + 1] = static_cast<std::uint8_t>((state[i] >> 16U) & 0xFFU);
        digest[i * 4 + 2] = static_cast<std::uint8_t>((state[i] >> 8U) & 0xFFU);
        digest[i * 4 + 3] = static_cast<std::uint8_t>(state[i] & 0xFFU);
    }
    return digest;
}

auto sha1(const std::string_view text) noexcept -> std::array<std::uint8_t, 20> {
    return sha1(std::span<const std::uint8_t>{reinterpret_cast<const std::uint8_t*>(text.data()), text.size()});
}

auto hmacSha1(const std::string_view key, const std::span<const std::uint8_t> message) noexcept
        -> std::array<std::uint8_t, 20> {
    std::array<std::uint8_t, 64> keyBlock{};
    if (key.size() > 64U) {
        const auto hashedKey = sha1(key);
        std::memcpy(keyBlock.data(), hashedKey.data(), hashedKey.size());
    } else if (!key.empty()) {
        std::memcpy(keyBlock.data(), key.data(), key.size());
    }

    std::vector<std::uint8_t> inner;
    inner.resize(64U + message.size());
    for (std::size_t i = 0; i < 64U; ++i) {
        inner[i] = static_cast<std::uint8_t>(keyBlock[i] ^ 0x36U);
    }
    if (!message.empty()) {
        std::memcpy(inner.data() + 64U, message.data(), message.size());
    }
    const auto innerDigest = sha1(inner);

    std::array<std::uint8_t, 64U + 20U> outer{};
    for (std::size_t i = 0; i < 64U; ++i) {
        outer[i] = static_cast<std::uint8_t>(keyBlock[i] ^ 0x5CU);
    }
    std::memcpy(outer.data() + 64U, innerDigest.data(), innerDigest.size());
    return sha1(outer);
}

auto hmacSha1Hex(const std::string_view key, const std::string_view message) -> std::string {
    const auto digest = hmacSha1(
            key, std::span<const std::uint8_t>{reinterpret_cast<const std::uint8_t*>(message.data()), message.size()});
    return toHexLower(digest);
}

auto toHexLower(const std::span<const std::uint8_t> bytes) -> std::string {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string           out;
    out.resize(bytes.size() * 2U);
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        out[i * 2U + 0] = kHex[(bytes[i] >> 4U) & 0x0FU];
        out[i * 2U + 1] = kHex[bytes[i] & 0x0FU];
    }
    return out;
}

auto base64Encode(const std::span<const std::uint8_t> bytes) -> std::string {
    static constexpr char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string           out;
    out.reserve(((bytes.size() + 2U) / 3U) * 4U);

    std::size_t i = 0;
    while (i + 3U <= bytes.size()) {
        const std::uint32_t triple = (static_cast<std::uint32_t>(bytes[i]) << 16U) |
                                     (static_cast<std::uint32_t>(bytes[i + 1]) << 8U) |
                                     static_cast<std::uint32_t>(bytes[i + 2]);
        out.push_back(kAlphabet[(triple >> 18U) & 0x3FU]);
        out.push_back(kAlphabet[(triple >> 12U) & 0x3FU]);
        out.push_back(kAlphabet[(triple >> 6U) & 0x3FU]);
        out.push_back(kAlphabet[triple & 0x3FU]);
        i += 3U;
    }

    const std::size_t rem = bytes.size() - i;
    if (rem == 1U) {
        const std::uint32_t triple = static_cast<std::uint32_t>(bytes[i]) << 16U;
        out.push_back(kAlphabet[(triple >> 18U) & 0x3FU]);
        out.push_back(kAlphabet[(triple >> 12U) & 0x3FU]);
        out.push_back('=');
        out.push_back('=');
    } else if (rem == 2U) {
        const std::uint32_t triple =
                (static_cast<std::uint32_t>(bytes[i]) << 16U) | (static_cast<std::uint32_t>(bytes[i + 1]) << 8U);
        out.push_back(kAlphabet[(triple >> 18U) & 0x3FU]);
        out.push_back(kAlphabet[(triple >> 12U) & 0x3FU]);
        out.push_back(kAlphabet[(triple >> 6U) & 0x3FU]);
        out.push_back('=');
    }
    return out;
}

auto base64Encode(const std::string_view text) -> std::string {
    return base64Encode(std::span<const std::uint8_t>{reinterpret_cast<const std::uint8_t*>(text.data()), text.size()});
}

auto base64Decode(const std::string_view encoded) -> std::vector<std::uint8_t> {
    static constexpr auto kDecodeTable = [] {
        std::array<std::int8_t, 256> table{};
        table.fill(-1);
        for (int c = 'A'; c <= 'Z'; ++c)
            table[static_cast<std::size_t>(c)] = static_cast<std::int8_t>(c - 'A');
        for (int c = 'a'; c <= 'z'; ++c)
            table[static_cast<std::size_t>(c)] = static_cast<std::int8_t>(c - 'a' + 26);
        for (int c = '0'; c <= '9'; ++c)
            table[static_cast<std::size_t>(c)] = static_cast<std::int8_t>(c - '0' + 52);
        table[static_cast<std::size_t>('+')] = 62;
        table[static_cast<std::size_t>('/')] = 63;
        table[static_cast<std::size_t>('-')] = 62;
        table[static_cast<std::size_t>('_')] = 63;
        return table;
    }();

    std::vector<std::uint8_t> out;
    out.reserve((encoded.size() * 3U) / 4U);

    std::uint32_t buffer = 0;
    int           bits   = 0;
    for (const char ch: encoded) {
        if (ch == '=') {
            break;
        }
        const std::int8_t val = kDecodeTable[static_cast<unsigned char>(ch)];
        if (val < 0) {
            continue;
        }
        buffer = (buffer << 6U) | static_cast<std::uint32_t>(val);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<std::uint8_t>((buffer >> static_cast<unsigned>(bits)) & 0xFFU));
        }
    }
    return out;
}

auto urlEncode(const std::string_view input) -> std::string {
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string           out;
    out.reserve(input.size());
    for (const unsigned char ch: input) {
        if ((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '-' ||
            ch == '_' || ch == '.' || ch == '~') {
            out.push_back(static_cast<char>(ch));
        } else {
            out.push_back('%');
            out.push_back(kHex[(ch >> 4U) & 0x0FU]);
            out.push_back(kHex[ch & 0x0FU]);
        }
    }
    return out;
}

auto urlDecode(const std::string_view input, const bool plusAsSpace) -> std::string {
    std::string out;
    out.reserve(input.size());
    for (std::size_t i = 0; i < input.size(); ++i) {
        const char ch = input[i];
        if (ch == '+' && plusAsSpace) {
            out.push_back(' ');
        } else if (ch == '%' && i + 2U < input.size()) {
            const int hi = hexDigitValue(input[i + 1U]);
            const int lo = hexDigitValue(input[i + 2U]);
            if (hi >= 0 && lo >= 0) {
                out.push_back(static_cast<char>((hi << 4) | lo));
                i += 2U;
            } else {
                out.push_back(ch);
            }
        } else {
            out.push_back(ch);
        }
    }
    return out;
}

auto parseQueryParams(std::string_view query, const bool plusAsSpace)
        -> std::map<std::string, std::string, std::less<>> {
    if (!query.empty() && query.front() == '?') {
        query.remove_prefix(1);
    }
    std::map<std::string, std::string, std::less<>> params;
    while (!query.empty()) {
        const auto amp  = query.find('&');
        const auto pair = (amp == std::string_view::npos) ? query : query.substr(0, amp);
        query           = (amp == std::string_view::npos) ? std::string_view{} : query.substr(amp + 1U);
        if (pair.empty()) {
            continue;
        }
        const auto eq = pair.find('=');
        if (eq == std::string_view::npos) {
            params[urlDecode(pair, plusAsSpace)] = {};
        } else {
            params[urlDecode(pair.substr(0, eq), plusAsSpace)] = urlDecode(pair.substr(eq + 1U), plusAsSpace);
        }
    }
    return params;
}

bool constantTimeEquals(const std::string_view a, const std::string_view b) noexcept {
    volatile unsigned char diff = (a.size() == b.size()) ? 0U : 1U;
    const std::size_t      len  = std::min(a.size(), b.size());
    for (std::size_t i = 0; i < len; ++i) {
        diff |= static_cast<unsigned char>(a[i] ^ b[i]);
    }
    return diff == 0U && a.size() == b.size();
}

auto verifyAccessToken(const std::string_view expectedToken,
                       std::string_view       authorizationHeader,
                       const std::string_view queryToken) noexcept -> AuthStatus {
    if (expectedToken.empty()) {
        return AuthStatus::Authorized;
    }

    authorizationHeader = trimAscii(authorizationHeader);
    std::string_view candidate;
    bool             provided = false;

    if (!authorizationHeader.empty()) {
        provided = true;
        if (startsWithIgnoreCase(authorizationHeader, "Bearer ")) {
            candidate = trimAscii(authorizationHeader.substr(7U));
        } else if (startsWithIgnoreCase(authorizationHeader, "Token ")) {
            candidate = trimAscii(authorizationHeader.substr(6U));
        } else {
            candidate = authorizationHeader;
        }
    } else if (!queryToken.empty()) {
        provided  = true;
        candidate = queryToken;
    }

    if (!provided || candidate.empty()) {
        return AuthStatus::MissingToken;
    }
    return constantTimeEquals(expectedToken, candidate) ? AuthStatus::Authorized : AuthStatus::InvalidToken;
}

} // namespace CloverOneBot11::Crypto
