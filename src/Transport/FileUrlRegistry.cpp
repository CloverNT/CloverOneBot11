#include <CloverOneBot11/Crypto/Codec.hpp>
#include <CloverOneBot11/Transport/FileUrlRegistry.hpp>

#include <algorithm>
#include <cctype>
#include <random>

namespace CloverOneBot11::Transport {
namespace {

    [[nodiscard]] auto stripFileUriScheme(std::string_view raw) -> std::string {
        if (raw.starts_with("file:///")) {
#if defined(_WIN32)
            return Crypto::urlDecode(raw.substr(8), false);
#else
            return "/" + Crypto::urlDecode(raw.substr(8), false);
#endif
        }
        if (raw.starts_with("file://")) {
            return Crypto::urlDecode(raw.substr(7), false);
        }
        return std::string{raw};
    }

    [[nodiscard]] auto guessMimeType(const std::filesystem::path& p) -> std::string {
        std::string ext = p.extension().string();
        std::ranges::transform(
                ext, ext.begin(), [](const unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (ext == ".png")
            return "image/png";
        if (ext == ".jpg" || ext == ".jpeg")
            return "image/jpeg";
        if (ext == ".gif")
            return "image/gif";
        if (ext == ".webp")
            return "image/webp";
        if (ext == ".bmp")
            return "image/bmp";
        if (ext == ".mp3")
            return "audio/mpeg";
        if (ext == ".wav")
            return "audio/wav";
        if (ext == ".ogg" || ext == ".opus")
            return "audio/ogg";
        if (ext == ".amr" || ext == ".silk")
            return "audio/amr";
        if (ext == ".mp4")
            return "video/mp4";
        if (ext == ".webm")
            return "video/webm";
        if (ext == ".pdf")
            return "application/pdf";
        if (ext == ".json")
            return "application/json";
        if (ext == ".txt")
            return "text/plain; charset=utf-8";
        return "application/octet-stream";
    }

    [[nodiscard]] auto generateSecretSeed() -> std::string {
        std::random_device                           rd;
        std::mt19937_64                              gen(rd());
        std::uniform_int_distribution<std::uint64_t> dist;
        const std::uint64_t                          a = dist(gen);
        const std::uint64_t                          b = dist(gen);
        return std::to_string(a) + "-" + std::to_string(b);
    }

} // namespace

FileUrlRegistry::FileUrlRegistry(const std::chrono::seconds ttl, const std::size_t maxEntries)
    : mTtl(ttl), mMaxEntries(std::max<std::size_t>(64, maxEntries)), mSecretSeed(generateSecretSeed()) {}

void FileUrlRegistry::setBaseOrigin(std::string origin) {
    while (!origin.empty() && origin.back() == '/') {
        origin.pop_back();
    }
    std::lock_guard lock(mMutex);
    mBaseOrigin = std::move(origin);
}

auto FileUrlRegistry::baseOrigin() const -> std::string {
    std::lock_guard lock(mMutex);
    return mBaseOrigin;
}

auto FileUrlRegistry::registerFile(const std::filesystem::path& localPath) -> std::string {
    std::error_code ec;
    const auto      absPath = std::filesystem::weakly_canonical(localPath, ec);
    const auto&     effPath = ec ? localPath : absPath;

    ec.clear();
    if (!std::filesystem::is_regular_file(effPath, ec) || ec) {
        return {};
    }

    const auto pathUtf8 = effPath.string();
    const auto token    = Crypto::hmacSha1Hex(mSecretSeed, pathUtf8);
    const auto exp      = std::chrono::steady_clock::now() + mTtl;

    std::lock_guard lock(mMutex);
    if (!mEntries.contains(token)) {
        mOrder.push_back(token);
        while (mOrder.size() > mMaxEntries) {
            const auto oldest = std::move(mOrder.front());
            mOrder.pop_front();
            mEntries.erase(oldest);
        }
    }
    mEntries[token] = StoredItem{
            .filePath    = effPath,
            .contentType = guessMimeType(effPath),
            .fileName    = effPath.filename().string(),
            .expiresAt   = exp,
    };
    return token;
}

auto FileUrlRegistry::resolveToken(const std::string_view token) -> std::optional<RegisteredFileEntry> {
    if (token.size() != 40) {
        return std::nullopt;
    }
    const auto            now = std::chrono::steady_clock::now();
    std::filesystem::path path;
    std::string           mime;
    std::string           name;
    {
        std::lock_guard lock(mMutex);
        const auto      it = mEntries.find(std::string{token});
        if (it == mEntries.end()) {
            return std::nullopt;
        }
        if (now > it->second.expiresAt) {
            mEntries.erase(it);
            return std::nullopt;
        }
        path = it->second.filePath;
        mime = it->second.contentType;
        name = it->second.fileName;
    }

    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec) || ec) {
        return std::nullopt;
    }
    return RegisteredFileEntry{
            .filePath    = std::move(path),
            .contentType = std::move(mime),
            .fileName    = std::move(name),
    };
}

auto FileUrlRegistry::toHttpUrl(const std::string_view localPathOrUri) -> std::string {
    if (localPathOrUri.empty()) {
        return {};
    }
    const auto origin = baseOrigin();
    if (origin.empty()) {
        return {};
    }
    const auto cleaned = stripFileUriScheme(localPathOrUri);
    if (cleaned.empty() || cleaned.starts_with("http://") || cleaned.starts_with("https://") ||
        cleaned.starts_with("base64://")) {
        return {};
    }
    const auto token = registerFile(std::filesystem::path{cleaned});
    if (token.empty()) {
        return {};
    }
    return origin + "/files/" + token;
}

} // namespace CloverOneBot11::Transport
