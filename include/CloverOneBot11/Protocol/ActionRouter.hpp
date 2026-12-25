#pragma once

#include <CloverNT/API/Events/NtEvents.hpp>
#include <CloverNT/API/Storage/SqliteDatabase.hpp>
#include <CloverNT/Nt/Services.hpp>
#include <CloverNT/Nt/Types.hpp>
#include <CloverOneBot11/Config.hpp>
#include <CloverOneBot11/Protocol/MessageConverter.hpp>
#include <CloverOneBot11/Protocol/MessageIdStore.hpp>

#include <nlohmann/json.hpp>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>

namespace CloverOneBot11::Protocol {

namespace RetCode {
    inline constexpr int kOk            = 0;
    inline constexpr int kAsync         = 1;
    inline constexpr int kInternalError = 1200;
    inline constexpr int kBadRequest    = 1400;
    inline constexpr int kUnauthorized  = 1401;
    inline constexpr int kForbidden     = 1403;
    inline constexpr int kNotFound      = 1404;
} // namespace RetCode

struct ParsedActionName {
    std::string canonical;
    bool        isAsync{false};
    bool        isRateLimited{false};
};

struct RuntimeHooks {
    std::function<std::pair<std::uint64_t, std::uint64_t>()> getPacketCounters;
    std::function<PluginSettings()>                          getConfig;
    std::function<void(const PluginSettings&)>               setConfig;
    std::function<void(std::int32_t delayMs)>                requestRestart;
};

[[nodiscard]] auto parseActionName(std::string_view rawAction) -> ParsedActionName;

[[nodiscard]] auto makeSuccessResponse(nlohmann::json data, const std::optional<nlohmann::json>& echo = std::nullopt)
        -> nlohmann::json;
[[nodiscard]] auto makeAsyncResponse(const std::optional<nlohmann::json>& echo = std::nullopt) -> nlohmann::json;
[[nodiscard]] auto makeErrorResponse(int                                  retcode,
                                     std::string_view                     message,
                                     const std::optional<nlohmann::json>& echo = std::nullopt) -> nlohmann::json;

class ActionContext;

class ActionRouter {
public:
    using CustomHandler   = std::function<nlohmann::json(const nlohmann::json& params)>;
    using BuiltinHandler  = std::function<nlohmann::json(ActionContext& ctx, const nlohmann::json& params)>;
    using WsReplyCallback = std::function<void(nlohmann::json response)>;

    explicit ActionRouter(bool arrayMessageFormat = true, std::size_t workerThreads = 4);
    ~ActionRouter();

    ActionRouter(const ActionRouter&)            = delete;
    ActionRouter& operator=(const ActionRouter&) = delete;

    void               setArrayMessageFormat(bool arrayFormat) noexcept;
    [[nodiscard]] bool arrayMessageFormat() const noexcept;

    void               setMediaFormatOptions(MediaFormatOptions opts);
    [[nodiscard]] auto mediaFormatOptions() const -> MediaFormatOptions;

    void               setRuntimeHooks(RuntimeHooks hooks);
    [[nodiscard]] auto runtimeHooks() const -> RuntimeHooks;

    void               setSelfIdHint(std::int64_t selfId) noexcept;
    [[nodiscard]] auto currentSelfId() const noexcept -> std::int64_t;

    void               attachMessageIdDatabase(std::shared_ptr<CloverNT::Storage::SqliteDatabase> db);
    [[nodiscard]] auto messageIds() noexcept -> MessageIdStore&;
    [[nodiscard]] auto messageIds() const noexcept -> const MessageIdStore&;

    auto               recordMessage(const CloverNT::Event::MessageEvent& ev) -> std::int32_t;
    auto               recordMessageRecord(const CloverNT::Nt::MessageRecord& rec) -> std::int32_t;
    auto               recordSentMessage(const CloverNT::Nt::SendMessageResult& res, std::int64_t groupId = 0)
            -> std::int32_t;
    [[nodiscard]] auto lookupMessage(std::int32_t messageId) const -> std::optional<MessageIndexEntry>;
    [[nodiscard]] auto lookupMessageByRawId(std::string_view msgId) const -> std::optional<MessageIndexEntry>;
    [[nodiscard]] auto lookupPrivateAnchorBySeq(std::int64_t msgSeq) const -> std::string;

    [[nodiscard]] auto resolveMessageTarget(std::int32_t messageId) const -> std::optional<MessageIndexEntry>;
    [[nodiscard]] auto resolveMessageTargetByAny(std::string_view rawOrShortId) const
            -> std::optional<MessageIndexEntry>;
    [[nodiscard]] auto resolvePrivatePeer(std::int64_t userId) const -> std::optional<CloverNT::Nt::Peer>;

    void               registerCustomAction(std::string actionName, CustomHandler handler);
    [[nodiscard]] auto supportedActions() const -> std::vector<std::string>;

    [[nodiscard]] auto dispatch(std::string_view                     rawAction,
                                const nlohmann::json&                params,
                                const std::optional<nlohmann::json>& echo = std::nullopt) -> nlohmann::json;


    [[nodiscard]] auto dispatchWsPayload(std::string_view jsonText) -> nlohmann::json;

    void dispatchWsPayloadAsync(std::string jsonText, WsReplyCallback onReply);

    void enqueueBackgroundAction(std::string canonicalAction, nlohmann::json params, bool rateLimited);

    void shutdown() noexcept;

private:
    friend class ActionContext;

    struct QueuedTask {
        std::string     action;
        nlohmann::json  params;
        bool            rateLimited{false};
        std::string     rawWsPayload;
        WsReplyCallback wsCallback;
    };

    void registerAllBuiltinActions();
    void registerBuiltin(std::string name, BuiltinHandler handler);
    void registerAlias(std::string aliasName, std::string targetCanonical);
    void workerLoop(const std::stop_token& stopToken);

    [[nodiscard]] auto executeCanonical(std::string_view canonicalAction, const nlohmann::json& params)
            -> nlohmann::json;

    std::atomic<bool>         mArrayFormat{true};
    std::atomic<std::int64_t> mSelfIdHint{0};

    mutable std::mutex mOptionsMutex;
    MediaFormatOptions mMediaOptions{};
    RuntimeHooks       mHooks{};

    MessageIdStore mMessageIdStore;

    std::unordered_map<std::string, BuiltinHandler> mBuiltinHandlers;
    std::unordered_map<std::string, std::string>    mAliases;

    mutable std::mutex                             mCustomMutex;
    std::unordered_map<std::string, CustomHandler> mCustomHandlers;

    std::mutex                  mQueueMutex;
    std::condition_variable_any mQueueCv;
    std::deque<QueuedTask>      mAsyncQueue;
    std::atomic<bool>           mStopped{false};
    std::vector<std::jthread>   mWorkers;
};

} // namespace CloverOneBot11::Protocol
