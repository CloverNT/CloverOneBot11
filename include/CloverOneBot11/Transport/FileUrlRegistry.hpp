#pragma once

#include <chrono>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace CloverOneBot11::Transport {

struct RegisteredFileEntry {
    std::filesystem::path filePath;
    std::string           contentType;
    std::string           fileName;
};

class FileUrlRegistry {
public:
    explicit FileUrlRegistry(std::chrono::seconds ttl = std::chrono::hours(2), std::size_t maxEntries = 2048);

    [[nodiscard]] auto registerFile(const std::filesystem::path& localPath) -> std::string;
    [[nodiscard]] auto resolveToken(std::string_view token) -> std::optional<RegisteredFileEntry>;

    void               setBaseOrigin(std::string origin);
    [[nodiscard]] auto baseOrigin() const -> std::string;

    [[nodiscard]] auto toHttpUrl(std::string_view localPathOrUri) -> std::string;

private:
    struct StoredItem {
        std::filesystem::path                 filePath;
        std::string                           contentType;
        std::string                           fileName;
        std::chrono::steady_clock::time_point expiresAt;
    };

    std::chrono::seconds mTtl;
    std::size_t          mMaxEntries;
    std::string          mSecretSeed;

    mutable std::mutex                          mMutex;
    std::string                                 mBaseOrigin;
    std::deque<std::string>                     mOrder;
    std::unordered_map<std::string, StoredItem> mEntries;
};

} // namespace CloverOneBot11::Transport
