#pragma once

#include <cstdint>
#include <filesystem>
#include <nlohmann/json.hpp>
#include <string>
#include <string_view>
#include <vector>

namespace CloverOneBot11 {

struct ConnectEndpointConfig {
    std::string  type{"http"}; // "http" | "ws" | "ws-reverse" | "http-post"
    bool         enable{true};
    std::string  name;
    std::string  host{"127.0.0.1"};       // Used by "http" and "ws"
    std::int32_t port{3000};              // Used by "http" and "ws" (0 = OS ephemeral port)
    std::string  url;                     // Used by "ws-reverse" and "http-post"
    std::string  role{"universal"};       // "universal" | "api" | "event"
    std::string  token;                   // Overrides `ob11.token` when non-empty
    std::string  secret;                  // HMAC-SHA1 `X-Signature` secret for "http-post"
    bool         enableCors{true};        // CORS response headers for "http"
    bool         enableHeart{false};      // Heartbeat push toggle for "http-post"
    std::int64_t heartInterval{60000};    // Heartbeat interval in ms (<= 0 disables heartbeat)
    std::int32_t reconnectInterval{3000}; // Reconnect backoff in ms for "ws-reverse"
    std::int32_t timeout{5000};           // Request timeout in ms for "http-post"
};


struct Ob11Config {
    bool                               enable{true};
    std::string                        token;
    std::string                        messagePostFormat{"array"}; // "array" | "string"
    bool                               reportSelfMessage{false};
    bool                               enableLocalFile2Url{false};
    bool                               enableBase64{false};
    std::int64_t                       heartInterval{60000}; // Default heartbeat interval in ms
    std::vector<ConnectEndpointConfig> connect;
};


struct PluginSettings {
    bool       enable{true};
    bool       debug{false};
    Ob11Config ob11{};
};


[[nodiscard]] auto makeDefaultPluginSettings() -> PluginSettings;


void normalizePluginSettings(PluginSettings& settings);


[[nodiscard]] auto settingsToJson(const PluginSettings& settings, bool compactByType = true) -> nlohmann::json;

[[nodiscard]] auto parseAndMigrateConfigJson(const nlohmann::json& raw, bool* outMigrated = nullptr) -> PluginSettings;

[[nodiscard]] auto loadPluginSettings(std::string_view pluginName, std::filesystem::path* outPath = nullptr)
        -> PluginSettings;

[[nodiscard]] bool savePluginSettingsToFile(const std::filesystem::path& filePath, const PluginSettings& settings);

} // namespace CloverOneBot11
