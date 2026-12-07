#include <CloverNT/API/Storage/PluginConfig.hpp>
#include <CloverOneBot11/Config.hpp>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <fstream>
#include <sstream>

namespace CloverOneBot11 {
namespace {

    [[nodiscard]] auto toLowerAscii(std::string_view sv) -> std::string {
        std::string out{sv};
        std::ranges::transform(
                out, out.begin(), [](const unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return out;
    }

    [[nodiscard]] auto jsonToString(const nlohmann::json& obj, const std::string_view key, std::string def = {})
            -> std::string {
        if (!obj.is_object()) {
            return def;
        }
        const auto it = obj.find(key);
        if (it == obj.end() || it->is_null()) {
            return def;
        }
        if (it->is_string()) {
            return it->get<std::string>();
        }
        if (it->is_number_integer()) {
            return std::to_string(it->get<std::int64_t>());
        }
        if (it->is_number_unsigned()) {
            return std::to_string(it->get<std::uint64_t>());
        }
        if (it->is_boolean()) {
            return it->get<bool>() ? "true" : "false";
        }
        return def;
    }

    [[nodiscard]] auto jsonToInt64(const nlohmann::json& obj, const std::string_view key, const std::int64_t def)
            -> std::int64_t {
        if (!obj.is_object()) {
            return def;
        }
        const auto it = obj.find(key);
        if (it == obj.end() || it->is_null()) {
            return def;
        }
        if (it->is_number_integer()) {
            return it->get<std::int64_t>();
        }
        if (it->is_number_unsigned()) {
            return static_cast<std::int64_t>(it->get<std::uint64_t>());
        }
        if (it->is_boolean()) {
            return it->get<bool>() ? 1 : 0;
        }
        if (it->is_string()) {
            const auto&  s       = it->get_ref<const std::string&>();
            std::int64_t val     = 0;
            const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), val);
            if (ec == std::errc{} && ptr == s.data() + s.size()) {
                return val;
            }
        }
        return def;
    }

    [[nodiscard]] bool jsonToBool(const nlohmann::json& obj, const std::string_view key, const bool def) {
        if (!obj.is_object()) {
            return def;
        }
        const auto it = obj.find(key);
        if (it == obj.end() || it->is_null()) {
            return def;
        }
        if (it->is_boolean()) {
            return it->get<bool>();
        }
        if (it->is_number_integer()) {
            return it->get<std::int64_t>() != 0;
        }
        if (it->is_string()) {
            const auto lower = toLowerAscii(it->get_ref<const std::string&>());
            if (lower == "true" || lower == "1" || lower == "yes") {
                return true;
            }
            if (lower == "false" || lower == "0" || lower == "no") {
                return false;
            }
        }
        return def;
    }

    [[nodiscard]] auto normalizeConnectType(std::string_view raw) -> std::string {
        const auto lower = toLowerAscii(raw);
        if (lower == "http" || lower == "http-server") {
            return "http";
        }
        if (lower == "ws" || lower == "websocket" || lower == "ws-server") {
            return "ws";
        }
        if (lower == "ws-reverse" || lower == "ws_reverse" || lower == "reverse-ws" || lower == "reverse_ws") {
            return "ws-reverse";
        }
        if (lower == "http-post" || lower == "http_post" || lower == "webhook") {
            return "http-post";
        }
        return "http";
    }

    [[nodiscard]] auto normalizeRole(std::string_view raw) -> std::string {
        const auto lower = toLowerAscii(raw);
        if (lower == "api") {
            return "api";
        }
        if (lower == "event") {
            return "event";
        }
        return "universal";
    }

    [[nodiscard]] bool isLegacyCloverFlatConfig(const nlohmann::json& obj) {
        return obj.is_object() && !obj.contains("ob11") &&
               (obj.contains("httpEnabled") || obj.contains("httpPort") || obj.contains("wsEnabled") ||
                obj.contains("wsPort") || obj.contains("httpPost") || obj.contains("reverseWs") ||
                obj.contains("accessToken") || obj.contains("heartbeatIntervalMs") || obj.contains("debugLog"));
    }

    [[nodiscard]] bool isLegacyLlOneBotFlatConfig(const nlohmann::json& obj) {
        if (!obj.is_object()) {
            return false;
        }
        const nlohmann::json& target = (obj.contains("ob11") && obj["ob11"].is_object()) ? obj["ob11"] : obj;
        return !target.contains("connect") &&
               (target.contains("enableHttp") || target.contains("enableWs") || target.contains("enableWsReverse") ||
                target.contains("wsReverseUrls") || target.contains("wsHosts") || target.contains("enableHttpPost") ||
                target.contains("httpHosts"));
    }

    [[nodiscard]] auto parseConnectEndpoint(const nlohmann::json& item, const std::int64_t defaultHeartMs)
            -> ConnectEndpointConfig {
        ConnectEndpointConfig ep;
        ep.type              = normalizeConnectType(jsonToString(item, "type", "http"));
        ep.enable            = jsonToBool(item, "enable", jsonToBool(item, "enabled", true));
        ep.name              = jsonToString(item, "name");
        ep.host              = jsonToString(item, "host", "127.0.0.1");
        ep.port              = static_cast<std::int32_t>(jsonToInt64(item, "port", 3000));
        ep.url               = jsonToString(item, "url");
        ep.role              = normalizeRole(jsonToString(item, "role", "universal"));
        ep.token             = jsonToString(item, "token", jsonToString(item, "accessToken"));
        ep.secret            = jsonToString(item, "secret");
        ep.enableCors        = jsonToBool(item, "enableCors", true);
        ep.enableHeart       = jsonToBool(item, "enableHeart", false);
        ep.heartInterval     = jsonToInt64(item, "heartInterval", defaultHeartMs);
        ep.reconnectInterval = static_cast<std::int32_t>(
                jsonToInt64(item, "reconnectInterval", jsonToInt64(item, "reconnectIntervalMs", 3000)));
        ep.timeout = static_cast<std::int32_t>(jsonToInt64(item, "timeout", jsonToInt64(item, "timeoutMs", 5000)));
        return ep;
    }

    [[nodiscard]] auto migrateLegacyCloverFlat(const nlohmann::json& raw) -> PluginSettings {
        PluginSettings out;
        out.enable                  = jsonToBool(raw, "enabled", jsonToBool(raw, "enable", true));
        out.debug                   = jsonToBool(raw, "debugLog", jsonToBool(raw, "debug", false));
        out.ob11.enable             = true;
        out.ob11.token              = jsonToString(raw, "accessToken", jsonToString(raw, "token"));
        out.ob11.messagePostFormat  = jsonToString(raw, "messagePostFormat", "array");
        out.ob11.reportSelfMessage  = jsonToBool(raw, "reportSelfMessage", false);
        const bool enableHb         = jsonToBool(raw, "enableHeartbeat", true);
        const auto hbMs             = jsonToInt64(raw, "heartbeatIntervalMs", 5000);
        out.ob11.heartInterval      = enableHb ? hbMs : 0;
        const std::string defSecret = jsonToString(raw, "secret");

        if (raw.contains("httpEnabled") || raw.contains("httpPort") || raw.contains("httpHost")) {
            out.ob11.connect.push_back(ConnectEndpointConfig{
                    .type       = "http",
                    .enable     = jsonToBool(raw, "httpEnabled", true),
                    .name       = "http-server",
                    .host       = jsonToString(raw, "httpHost", "127.0.0.1"),
                    .port       = static_cast<std::int32_t>(jsonToInt64(raw, "httpPort", 3000)),
                    .token      = jsonToString(raw, "httpAccessToken"),
                    .enableCors = true,
            });
        }

        if (raw.contains("wsEnabled") || raw.contains("wsPort") || raw.contains("wsHost")) {
            out.ob11.connect.push_back(ConnectEndpointConfig{
                    .type          = "ws",
                    .enable        = jsonToBool(raw, "wsEnabled", true),
                    .name          = "ws-server",
                    .host          = jsonToString(raw, "wsHost", "127.0.0.1"),
                    .port          = static_cast<std::int32_t>(jsonToInt64(raw, "wsPort", 3000)),
                    .role          = "universal",
                    .token         = jsonToString(raw, "wsAccessToken"),
                    .heartInterval = out.ob11.heartInterval,
            });
        }

        if (const auto hpIt = raw.find("httpPost"); hpIt != raw.end() && hpIt->is_array()) {
            std::size_t idx = 0;
            for (const auto& item: *hpIt) {
                if (!item.is_object()) {
                    continue;
                }
                const std::string epSecret = jsonToString(item, "secret", defSecret);
                out.ob11.connect.push_back(ConnectEndpointConfig{
                        .type          = "http-post",
                        .enable        = jsonToBool(item, "enabled", jsonToBool(item, "enable", true)),
                        .name          = "webhook-" + std::to_string(++idx),
                        .url           = jsonToString(item, "url"),
                        .token         = jsonToString(item, "accessToken", jsonToString(item, "token")),
                        .secret        = epSecret,
                        .enableHeart   = enableHb && out.ob11.heartInterval > 0,
                        .heartInterval = out.ob11.heartInterval,
                        .timeout       = static_cast<std::int32_t>(jsonToInt64(item, "timeoutMs", 5000)),
                });
            }
        }

        if (const auto rwsIt = raw.find("reverseWs"); rwsIt != raw.end() && rwsIt->is_array()) {
            std::size_t idx = 0;
            for (const auto& item: *rwsIt) {
                if (!item.is_object()) {
                    continue;
                }
                const bool        enabled = jsonToBool(item, "enabled", jsonToBool(item, "enable", true));
                const std::string tok     = jsonToString(item, "accessToken", jsonToString(item, "token"));
                const auto        reconn  = static_cast<std::int32_t>(jsonToInt64(item, "reconnectIntervalMs", 3000));

                if (const auto u = jsonToString(item, "url"); !u.empty()) {
                    out.ob11.connect.push_back(ConnectEndpointConfig{
                            .type              = "ws-reverse",
                            .enable            = enabled,
                            .name              = "ws-reverse-" + std::to_string(++idx),
                            .url               = u,
                            .role              = "universal",
                            .token             = tok,
                            .heartInterval     = out.ob11.heartInterval,
                            .reconnectInterval = reconn,
                    });
                }
                if (const auto apiU = jsonToString(item, "apiUrl"); !apiU.empty()) {
                    out.ob11.connect.push_back(ConnectEndpointConfig{
                            .type              = "ws-reverse",
                            .enable            = enabled,
                            .name              = "ws-reverse-api-" + std::to_string(++idx),
                            .url               = apiU,
                            .role              = "api",
                            .token             = tok,
                            .heartInterval     = 0,
                            .reconnectInterval = reconn,
                    });
                }
                if (const auto evtU = jsonToString(item, "eventUrl"); !evtU.empty()) {
                    out.ob11.connect.push_back(ConnectEndpointConfig{
                            .type              = "ws-reverse",
                            .enable            = enabled,
                            .name              = "ws-reverse-event-" + std::to_string(++idx),
                            .url               = evtU,
                            .role              = "event",
                            .token             = tok,
                            .heartInterval     = out.ob11.heartInterval,
                            .reconnectInterval = reconn,
                    });
                }
            }
        }

        normalizePluginSettings(out);
        return out;
    }

    [[nodiscard]] auto migrateLegacyLlOneBot(const nlohmann::json& raw) -> PluginSettings {
        PluginSettings out;
        out.enable = jsonToBool(raw, "enable", true);
        out.debug  = jsonToBool(raw, "debug", jsonToBool(raw, "log", false));

        const nlohmann::json& ob = (raw.contains("ob11") && raw["ob11"].is_object()) ? raw["ob11"] : raw;
        out.ob11.enable          = jsonToBool(ob, "enable", true);
        out.ob11.token           = jsonToString(ob, "token", jsonToString(raw, "token"));
        out.ob11.messagePostFormat =
                jsonToString(ob, "messagePostFormat", jsonToString(raw, "messagePostFormat", "array"));
        out.ob11.reportSelfMessage = jsonToBool(ob, "reportSelfMessage", jsonToBool(raw, "reportSelfMessage", false));
        out.ob11.enableLocalFile2Url =
                jsonToBool(ob, "enableLocalFile2Url", jsonToBool(raw, "enableLocalFile2Url", false));
        out.ob11.enableBase64  = jsonToBool(ob, "enableBase64", false);
        out.ob11.heartInterval = jsonToInt64(ob, "heartInterval", jsonToInt64(raw, "heartInterval", 60000));

        const std::string listenHost = jsonToString(ob, "listenHost", "127.0.0.1");
        if (ob.contains("enableHttp") || ob.contains("httpPort")) {
            out.ob11.connect.push_back(ConnectEndpointConfig{
                    .type       = "http",
                    .enable     = jsonToBool(ob, "enableHttp", false),
                    .name       = "llbot-http",
                    .host       = listenHost,
                    .port       = static_cast<std::int32_t>(jsonToInt64(ob, "httpPort", 3000)),
                    .enableCors = true,
            });
        }

        if (ob.contains("enableWs") || ob.contains("wsPort")) {
            out.ob11.connect.push_back(ConnectEndpointConfig{
                    .type          = "ws",
                    .enable        = jsonToBool(ob, "enableWs", false),
                    .name          = "llbot-ws",
                    .host          = listenHost,
                    .port          = static_cast<std::int32_t>(jsonToInt64(ob, "wsPort", 3001)),
                    .role          = "universal",
                    .heartInterval = out.ob11.heartInterval,
            });
        }

        const bool        enableHttpPost  = jsonToBool(ob, "enableHttpPost", true);
        const bool        enableHttpHeart = jsonToBool(ob, "enableHttpHeart", false);
        const std::string httpSecret      = jsonToString(ob, "httpSecret");
        if (const auto hh = ob.find("httpHosts"); hh != ob.end() && hh->is_array()) {
            std::size_t idx = 0;
            for (const auto& entry: *hh) {
                const std::string url = entry.is_string() ? entry.get<std::string>() : jsonToString(entry, "url");
                if (url.empty()) {
                    continue;
                }
                out.ob11.connect.push_back(ConnectEndpointConfig{
                        .type          = "http-post",
                        .enable        = enableHttpPost,
                        .name          = "llbot-http-post-" + std::to_string(++idx),
                        .url           = url,
                        .secret        = entry.is_object() ? jsonToString(entry, "secret", httpSecret) : httpSecret,
                        .enableHeart   = enableHttpHeart,
                        .heartInterval = out.ob11.heartInterval,
                });
            }
        }

        const bool enableWsRev = jsonToBool(ob, "enableWsReverse", true);
        for (const char* key: {"wsReverseUrls", "wsHosts"}) {
            if (const auto wh = ob.find(key); wh != ob.end() && wh->is_array()) {
                std::size_t idx = 0;
                for (const auto& entry: *wh) {
                    const std::string url = entry.is_string() ? entry.get<std::string>() : jsonToString(entry, "url");
                    if (url.empty()) {
                        continue;
                    }
                    out.ob11.connect.push_back(ConnectEndpointConfig{
                            .type          = "ws-reverse",
                            .enable        = enableWsRev,
                            .name          = "llbot-ws-reverse-" + std::to_string(++idx),
                            .url           = url,
                            .role          = "universal",
                            .heartInterval = out.ob11.heartInterval,
                    });
                }
            }
        }

        normalizePluginSettings(out);
        return out;
    }

} // namespace

auto makeDefaultPluginSettings() -> PluginSettings {
    PluginSettings s;
    s.enable       = true;
    s.debug        = false;
    s.ob11.connect = {
            ConnectEndpointConfig{
                    .type       = "http",
                    .enable     = true,
                    .name       = "default-http",
                    .host       = "127.0.0.1",
                    .port       = 3000,
                    .enableCors = true,
            },
            ConnectEndpointConfig{
                    .type          = "ws",
                    .enable        = true,
                    .name          = "default-ws",
                    .host          = "127.0.0.1",
                    .port          = 3000,
                    .role          = "universal",
                    .heartInterval = 60000,
            },
    };
    return s;
}

void normalizePluginSettings(PluginSettings& settings) {
    const auto fmtLower             = toLowerAscii(settings.ob11.messagePostFormat);
    settings.ob11.messagePostFormat = (fmtLower == "string" || fmtLower == "cq") ? "string" : "array";

    if (settings.ob11.heartInterval < 0) {
        settings.ob11.heartInterval = 0;
    }

    for (auto& ep: settings.ob11.connect) {
        ep.type = normalizeConnectType(ep.type);
        ep.role = normalizeRole(ep.role);
        if (ep.host.empty()) {
            ep.host = "127.0.0.1";
        }
        ep.port = std::clamp(ep.port, 0, 65535);
        if (ep.heartInterval < 0) {
            ep.heartInterval = 0;
        }
        ep.reconnectInterval = std::clamp(ep.reconnectInterval, 200, 300000);
        ep.timeout           = std::clamp(ep.timeout, 500, 120000);
    }
}

auto settingsToJson(const PluginSettings& settings, const bool compactByType) -> nlohmann::json {
    nlohmann::json connectArr = nlohmann::json::array();
    for (const auto& ep: settings.ob11.connect) {
        nlohmann::json item = {
                {"type", ep.type},
                {"enable", ep.enable},
        };
        if (!ep.name.empty() || !compactByType) {
            item["name"] = ep.name;
        }
        if (ep.type == "http") {
            item["host"]       = ep.host;
            item["port"]       = ep.port;
            item["token"]      = ep.token;
            item["enableCors"] = ep.enableCors;
        } else if (ep.type == "ws") {
            item["host"]          = ep.host;
            item["port"]          = ep.port;
            item["role"]          = ep.role;
            item["token"]         = ep.token;
            item["heartInterval"] = ep.heartInterval;
        } else if (ep.type == "ws-reverse") {
            item["url"]               = ep.url;
            item["role"]              = ep.role;
            item["token"]             = ep.token;
            item["heartInterval"]     = ep.heartInterval;
            item["reconnectInterval"] = ep.reconnectInterval;
        } else if (ep.type == "http-post") {
            item["url"]           = ep.url;
            item["token"]         = ep.token;
            item["secret"]        = ep.secret;
            item["enableHeart"]   = ep.enableHeart;
            item["heartInterval"] = ep.heartInterval;
            item["timeout"]       = ep.timeout;
        }
        if (!compactByType) {
            item["host"]              = ep.host;
            item["port"]              = ep.port;
            item["url"]               = ep.url;
            item["role"]              = ep.role;
            item["token"]             = ep.token;
            item["secret"]            = ep.secret;
            item["enableCors"]        = ep.enableCors;
            item["enableHeart"]       = ep.enableHeart;
            item["heartInterval"]     = ep.heartInterval;
            item["reconnectInterval"] = ep.reconnectInterval;
            item["timeout"]           = ep.timeout;
        }
        connectArr.push_back(std::move(item));
    }

    return nlohmann::json{
            {"enable", settings.enable},
            {"debug", settings.debug},
            {"ob11",
             {
                     {"enable", settings.ob11.enable},
                     {"token", settings.ob11.token},
                     {"messagePostFormat", settings.ob11.messagePostFormat},
                     {"reportSelfMessage", settings.ob11.reportSelfMessage},
                     {"enableLocalFile2Url", settings.ob11.enableLocalFile2Url},
                     {"enableBase64", settings.ob11.enableBase64},
                     {"heartInterval", settings.ob11.heartInterval},
                     {"connect", std::move(connectArr)},
             }},
    };
}

auto parseAndMigrateConfigJson(const nlohmann::json& rawInput, bool* const outMigrated) -> PluginSettings {
    if (outMigrated != nullptr) {
        *outMigrated = false;
    }
    if (!rawInput.is_object()) {
        return makeDefaultPluginSettings();
    }

    const nlohmann::json& raw =
            (rawInput.contains("config") && rawInput["config"].is_object()) ? rawInput["config"] : rawInput;

    if (isLegacyCloverFlatConfig(raw)) {
        if (outMigrated != nullptr) {
            *outMigrated = true;
        }
        return migrateLegacyCloverFlat(raw);
    }

    if (isLegacyLlOneBotFlatConfig(raw)) {
        if (outMigrated != nullptr) {
            *outMigrated = true;
        }
        return migrateLegacyLlOneBot(raw);
    }

    PluginSettings out;
    out.enable = jsonToBool(raw, "enable", true);
    out.debug  = jsonToBool(raw, "debug", false);

    const nlohmann::json& ob = (raw.contains("ob11") && raw["ob11"].is_object()) ? raw["ob11"] : raw;

    out.ob11.enable              = jsonToBool(ob, "enable", true);
    out.ob11.token               = jsonToString(ob, "token");
    out.ob11.messagePostFormat   = jsonToString(ob, "messagePostFormat", "array");
    out.ob11.reportSelfMessage   = jsonToBool(ob, "reportSelfMessage", false);
    out.ob11.enableLocalFile2Url = jsonToBool(ob, "enableLocalFile2Url", false);
    out.ob11.enableBase64        = jsonToBool(ob, "enableBase64", false);
    out.ob11.heartInterval       = jsonToInt64(ob, "heartInterval", 60000);

    if (const auto connIt = ob.find("connect"); connIt != ob.end() && connIt->is_array()) {
        out.ob11.connect.reserve(connIt->size());
        for (const auto& item: *connIt) {
            if (item.is_object()) {
                out.ob11.connect.push_back(parseConnectEndpoint(item, out.ob11.heartInterval));
            }
        }
    }

    normalizePluginSettings(out);
    return out;
}

bool savePluginSettingsToFile(const std::filesystem::path& filePath, const PluginSettings& settings) {
    if (filePath.empty()) {
        return false;
    }
    std::error_code ec;
    if (filePath.has_parent_path()) {
        std::filesystem::create_directories(filePath.parent_path(), ec);
    }
    const auto tmpPath = filePath.string() + ".tmp";
    {
        std::ofstream ofs(tmpPath, std::ios::binary | std::ios::trunc);
        if (!ofs) {
            return false;
        }
        const auto serialized = settingsToJson(settings, true).dump(2) + "\n";
        ofs.write(serialized.data(), static_cast<std::streamsize>(serialized.size()));
        if (!ofs.good()) {
            return false;
        }
    }
    std::filesystem::rename(tmpPath, filePath, ec);
    if (ec) {
        ec.clear();
        std::filesystem::copy_file(tmpPath, filePath, std::filesystem::copy_options::overwrite_existing, ec);
        std::error_code rmEc;
        std::filesystem::remove(tmpPath, rmEc);
        return !ec;
    }
    return true;
}

auto loadPluginSettings(const std::string_view pluginName, std::filesystem::path* const outPath) -> PluginSettings {
    const auto rawCfg = CloverNT::Storage::RawPluginConfig::forPlugin(pluginName);
    const auto path   = rawCfg ? rawCfg->filePath() : std::filesystem::path{};
    if (outPath != nullptr) {
        *outPath = path;
    }

    if (path.empty()) {
        return makeDefaultPluginSettings();
    }

    std::error_code ec;
    if (!std::filesystem::exists(path, ec) || ec) {
        auto defaults = makeDefaultPluginSettings();
        (void) savePluginSettingsToFile(path, defaults);
        if (rawCfg) {
            (void) rawCfg->reload();
        }
        return defaults;
    }

    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) {
        return makeDefaultPluginSettings();
    }
    std::ostringstream ss;
    ss << ifs.rdbuf();
    const auto parsedJson = nlohmann::json::parse(ss.str(), nullptr, false);
    if (parsedJson.is_discarded() || !parsedJson.is_object()) {
        auto defaults = makeDefaultPluginSettings();
        return defaults;
    }

    bool migrated = false;
    auto settings = parseAndMigrateConfigJson(parsedJson, &migrated);
    if (migrated) {
        (void) savePluginSettingsToFile(path, settings);
        if (rawCfg) {
            (void) rawCfg->reload();
        }
    }
    return settings;
}

} // namespace CloverOneBot11
