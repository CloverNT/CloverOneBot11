#pragma once

#include <CloverNT/API/Expected.hpp>
#include <CloverOneBot11/Crypto/Codec.hpp>

#include <nlohmann/json.hpp>

#include <charconv>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace CloverOneBot11::Protocol {

class BadRequestError final : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

class UnknownActionError final : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

template <class T>
auto unwrapNt(CloverNT::Expected<T>&& res, const std::string_view context) -> T {
    if (!res) {
        throw std::runtime_error(std::string{context} + ": " + res.error().message);
    }
    if constexpr (!std::is_void_v<T>) {
        return std::move(*res);
    }
}

[[nodiscard]] constexpr auto sexToOb11(const std::int32_t sex) noexcept -> const char* {
    switch (sex) {
    case 1:
        return "male";
    case 2:
        return "female";
    default:
        return "unknown";
    }
}

[[nodiscard]] inline auto parseSexCode(const std::string_view s) noexcept -> std::optional<std::int32_t> {
    if (s == "male" || s == "1") {
        return 1;
    }
    if (s == "female" || s == "2") {
        return 2;
    }
    if (s == "unknown" || s == "0") {
        return 0;
    }
    return std::nullopt;
}

[[nodiscard]] inline auto parseStrictInt64(const std::string_view sv, const std::int64_t fallback = 0) noexcept
        -> std::int64_t {
    if (sv.empty()) {
        return fallback;
    }
    std::int64_t val     = 0;
    const auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), val);
    return (ec == std::errc{} && ptr == sv.data() + sv.size()) ? val : fallback;
}

[[nodiscard]] inline auto readFileAsBase64(const std::string_view rawPath,
                                           const std::size_t      maxBytes = 64ULL * 1024ULL * 1024ULL) -> std::string {
    if (rawPath.empty()) {
        return {};
    }
    std::string cleaned{rawPath};
    if (rawPath.starts_with("file:///")) {
#if defined(_WIN32)
        cleaned = Crypto::urlDecode(rawPath.substr(8), false);
#else
        cleaned = "/" + Crypto::urlDecode(rawPath.substr(8), false);
#endif
    } else if (rawPath.starts_with("file://")) {
        cleaned = Crypto::urlDecode(rawPath.substr(7), false);
    }

    std::error_code       ec;
    std::filesystem::path fsPath{cleaned};
    if (!std::filesystem::is_regular_file(fsPath, ec) || ec) {
        return {};
    }
    const auto sz = std::filesystem::file_size(fsPath, ec);
    if (ec || sz == 0 || sz > maxBytes) {
        return {};
    }
    std::ifstream ifs(fsPath, std::ios::binary);
    if (!ifs) {
        return {};
    }
    std::vector<std::uint8_t> buf(static_cast<std::size_t>(sz));
    ifs.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
    if (!ifs) {
        return {};
    }
    return Crypto::base64Encode(buf);
}

struct ParamReader {
    const nlohmann::json& p;

    [[nodiscard]] bool has(const std::string_view key) const {
        return p.is_object() && p.contains(key) && !p[key].is_null();
    }

    [[nodiscard]] bool hasAny(const std::initializer_list<std::string_view> keys) const {
        for (const auto k: keys) {
            if (has(k)) {
                return true;
            }
        }
        return false;
    }

    [[nodiscard]] auto str(const std::string_view key, std::string def = {}) const -> std::string {
        if (!has(key)) {
            return def;
        }
        const auto& v = p[key];
        if (v.is_string()) {
            return v.get<std::string>();
        }
        if (v.is_number_integer()) {
            return std::to_string(v.get<std::int64_t>());
        }
        if (v.is_number_unsigned()) {
            return std::to_string(v.get<std::uint64_t>());
        }
        if (v.is_boolean()) {
            return v.get<bool>() ? "true" : "false";
        }
        if (v.is_number_float()) {
            return v.dump();
        }
        return def;
    }

    [[nodiscard]] auto strAny(const std::initializer_list<std::string_view> keys, std::string def = {}) const
            -> std::string {
        for (const auto k: keys) {
            if (has(k)) {
                auto val = str(k);
                if (!val.empty()) {
                    return val;
                }
            }
        }
        return def;
    }

    [[nodiscard]] auto reqStr(const std::string_view key) const -> std::string {
        auto val = str(key);
        if (val.empty()) {
            throw BadRequestError("Missing required string parameter: " + std::string{key});
        }
        return val;
    }

    [[nodiscard]] auto reqStrAny(const std::initializer_list<std::string_view> keys) const -> std::string {
        for (const auto k: keys) {
            auto val = str(k);
            if (!val.empty()) {
                return val;
            }
        }
        const std::string primary = keys.size() > 0 ? std::string{*keys.begin()} : "parameter";
        throw BadRequestError("Missing required string parameter: " + primary);
    }

    [[nodiscard]] auto i64(const std::string_view key, const std::int64_t def = 0) const -> std::int64_t {
        if (!has(key)) {
            return def;
        }
        const auto& v = p[key];
        if (v.is_number_integer()) {
            return v.get<std::int64_t>();
        }
        if (v.is_number_unsigned()) {
            return static_cast<std::int64_t>(v.get<std::uint64_t>());
        }
        if (v.is_boolean()) {
            return v.get<bool>() ? 1 : 0;
        }
        if (v.is_string()) {
            return parseStrictInt64(v.get_ref<const std::string&>(), def);
        }
        return def;
    }

    [[nodiscard]] auto i64Any(const std::initializer_list<std::string_view> keys, const std::int64_t def = 0) const
            -> std::int64_t {
        for (const auto k: keys) {
            if (has(k)) {
                const auto val = i64(k, INT64_MIN);
                if (val != INT64_MIN) {
                    return val;
                }
            }
        }
        return def;
    }

    [[nodiscard]] auto reqI64(const std::string_view key) const -> std::int64_t {
        if (!has(key)) {
            throw BadRequestError("Missing required integer parameter: " + std::string{key});
        }
        const auto val = i64(key, INT64_MIN);
        if (val == INT64_MIN) {
            throw BadRequestError("Invalid integer parameter: " + std::string{key});
        }
        return val;
    }

    [[nodiscard]] auto reqI64Any(const std::initializer_list<std::string_view> keys) const -> std::int64_t {
        for (const auto k: keys) {
            if (has(k)) {
                const auto val = i64(k, INT64_MIN);
                if (val != INT64_MIN) {
                    return val;
                }
            }
        }
        const std::string primary = keys.size() > 0 ? std::string{*keys.begin()} : "parameter";
        throw BadRequestError("Missing required integer parameter: " + primary);
    }

    [[nodiscard]] auto i32(const std::string_view key, const std::int32_t def = 0) const -> std::int32_t {
        return static_cast<std::int32_t>(i64(key, def));
    }

    [[nodiscard]] auto reqI32(const std::string_view key) const -> std::int32_t {
        return static_cast<std::int32_t>(reqI64(key));
    }

    [[nodiscard]] auto f64(const std::string_view key, const double def = 0.0) const -> double {
        if (!has(key)) {
            return def;
        }
        const auto& v = p[key];
        if (v.is_number()) {
            return v.get<double>();
        }
        if (v.is_string()) {
            try {
                return std::stod(v.get_ref<const std::string&>());
            } catch (...) {}
        }
        return def;
    }

    [[nodiscard]] bool flag(const std::string_view key, const bool def = false) const {
        if (!has(key)) {
            return def;
        }
        const auto& v = p[key];
        if (v.is_boolean()) {
            return v.get<bool>();
        }
        if (v.is_number_integer()) {
            return v.get<std::int64_t>() != 0;
        }
        if (v.is_string()) {
            const auto& s = v.get_ref<const std::string&>();
            if (s == "true" || s == "1" || s == "yes") {
                return true;
            }
            if (s == "false" || s == "0" || s == "no") {
                return false;
            }
        }
        return def;
    }

    [[nodiscard]] auto jsonField(const std::string_view key) const -> nlohmann::json {
        if (!has(key)) {
            return nullptr;
        }
        const auto& v = p[key];
        if (v.is_string()) {
            const auto& s = v.get_ref<const std::string&>();
            if (!s.empty() && ((s.front() == '[' && s.back() == ']') || (s.front() == '{' && s.back() == '}'))) {
                auto parsed = nlohmann::json::parse(s, nullptr, false);
                if (!parsed.is_discarded()) {
                    return parsed;
                }
            }
        }
        return v;
    }

    [[nodiscard]] auto i64List(const std::string_view key) const -> std::vector<std::int64_t> {
        std::vector<std::int64_t> out;
        const auto                arr = jsonField(key);
        if (arr.is_array()) {
            out.reserve(arr.size());
            for (const auto& el: arr) {
                if (el.is_number_integer()) {
                    out.push_back(el.get<std::int64_t>());
                } else if (el.is_number_unsigned()) {
                    out.push_back(static_cast<std::int64_t>(el.get<std::uint64_t>()));
                } else if (el.is_string()) {
                    if (const auto parsed = parseStrictInt64(el.get_ref<const std::string&>(), INT64_MIN);
                        parsed != INT64_MIN) {
                        out.push_back(parsed);
                    }
                }
            }
        } else if (has(key)) {
            if (const auto single = i64(key, INT64_MIN); single != INT64_MIN) {
                out.push_back(single);
            }
        }
        return out;
    }

    [[nodiscard]] auto strList(const std::string_view key) const -> std::vector<std::string> {
        std::vector<std::string> out;
        const auto               arr = jsonField(key);
        if (arr.is_array()) {
            out.reserve(arr.size());
            for (const auto& el: arr) {
                if (el.is_string()) {
                    out.push_back(el.get<std::string>());
                } else if (el.is_number_integer()) {
                    out.push_back(std::to_string(el.get<std::int64_t>()));
                }
            }
        } else if (has(key)) {
            auto s = str(key);
            if (!s.empty()) {
                out.push_back(std::move(s));
            }
        }
        return out;
    }
};

} // namespace CloverOneBot11::Protocol
