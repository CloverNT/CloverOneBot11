#include <CloverNT/API/Logger.hpp>
#include <CloverOneBot11/Protocol/ActionContext.hpp>
#include <CloverOneBot11/Protocol/ActionRouter.hpp>
#include <CloverOneBot11/Protocol/JsonParams.hpp>

#include <algorithm>
#include <chrono>

namespace CloverOneBot11::Protocol {
namespace {

    constexpr std::size_t kMaxAsyncQueueDepth = 2048U;

} // namespace

auto parseActionName(std::string_view rawAction) -> ParsedActionName {
    while (!rawAction.empty() && rawAction.front() == '/') {
        rawAction.remove_prefix(1);
    }
    if (rawAction.starts_with("onebot/v11/")) {
        rawAction.remove_prefix(11U);
    }
    while (!rawAction.empty() && rawAction.front() == '/') {
        rawAction.remove_prefix(1);
    }
    while (!rawAction.empty() && rawAction.back() == '/') {
        rawAction.remove_suffix(1);
    }
    if (rawAction.ends_with(".json")) {
        rawAction.remove_suffix(5U);
    }

    ParsedActionName out;
    for (;;) {
        if (rawAction.ends_with("_rate_limited")) {
            out.isRateLimited = true;
            out.isAsync       = true;
            rawAction.remove_suffix(13U);
        } else if (rawAction.ends_with("_async")) {
            out.isAsync = true;
            rawAction.remove_suffix(6U);
        } else {
            break;
        }
    }
    out.canonical.assign(rawAction);
    return out;
}

auto makeSuccessResponse(nlohmann::json data, const std::optional<nlohmann::json>& echo) -> nlohmann::json {
    nlohmann::json res = {
            {"status", "ok"},
            {"retcode", RetCode::kOk},
            {"data", std::move(data)},
            {"message", ""},
            {"wording", ""},
    };
    if (echo.has_value()) {
        res["echo"] = *echo;
    }
    return res;
}

auto makeAsyncResponse(const std::optional<nlohmann::json>& echo) -> nlohmann::json {
    nlohmann::json res = {
            {"status", "async"},
            {"retcode", RetCode::kAsync},
            {"data", nullptr},
            {"message", ""},
            {"wording", ""},
    };
    if (echo.has_value()) {
        res["echo"] = *echo;
    }
    return res;
}

auto makeErrorResponse(const int retcode, const std::string_view message, const std::optional<nlohmann::json>& echo)
        -> nlohmann::json {
    nlohmann::json res = {
            {"status", "failed"},
            {"retcode", retcode},
            {"data", nullptr},
            {"message", std::string{message}},
            {"wording", std::string{message}},
    };
    if (echo.has_value()) {
        res["echo"] = *echo;
    }
    return res;
}

ActionRouter::ActionRouter(const bool arrayMessageFormat, const std::size_t workerThreads)
    : mArrayFormat(arrayMessageFormat) {
    registerAllBuiltinActions();
    const std::size_t threadCount = std::clamp<std::size_t>(workerThreads, 1U, 16U);
    mWorkers.reserve(threadCount);
    for (std::size_t i = 0; i < threadCount; ++i) {
        mWorkers.emplace_back([this](const std::stop_token& st) { workerLoop(st); });
    }
}

ActionRouter::~ActionRouter() {
    shutdown();
}

void ActionRouter::registerAllBuiltinActions() {
    ActionContext ctx{*this};
    registerMessageActions(ctx);
    registerUserAndFriendActions(ctx);
    registerGroupActions(ctx);
    registerRequestAndFileActions(ctx);
    registerSystemAndLlbotActions(ctx);
}

void ActionRouter::registerBuiltin(std::string name, BuiltinHandler handler) {
    mBuiltinHandlers[std::move(name)] = std::move(handler);
}

void ActionRouter::registerAlias(std::string aliasName, std::string targetCanonical) {
    mAliases[std::move(aliasName)] = std::move(targetCanonical);
}

void ActionRouter::shutdown() noexcept {
    if (mStopped.exchange(true, std::memory_order_acq_rel)) {
        return;
    }
    for (auto& w: mWorkers) {
        w.request_stop();
    }
    mQueueCv.notify_all();
    for (auto& w: mWorkers) {
        if (w.joinable()) {
            w.join();
        }
    }
    mWorkers.clear();
}

void ActionRouter::setArrayMessageFormat(const bool arrayFormat) noexcept {
    mArrayFormat.store(arrayFormat, std::memory_order_release);
}

bool ActionRouter::arrayMessageFormat() const noexcept {
    return mArrayFormat.load(std::memory_order_acquire);
}

void ActionRouter::setMediaFormatOptions(MediaFormatOptions opts) {
    std::lock_guard lock(mOptionsMutex);
    mMediaOptions = std::move(opts);
}

auto ActionRouter::mediaFormatOptions() const -> MediaFormatOptions {
    std::lock_guard lock(mOptionsMutex);
    return mMediaOptions;
}

void ActionRouter::setRuntimeHooks(RuntimeHooks hooks) {
    std::lock_guard lock(mOptionsMutex);
    mHooks = std::move(hooks);
}

auto ActionRouter::runtimeHooks() const -> RuntimeHooks {
    std::lock_guard lock(mOptionsMutex);
    return mHooks;
}

void ActionRouter::setSelfIdHint(const std::int64_t selfId) noexcept {
    if (selfId > 0) {
        mSelfIdHint.store(selfId, std::memory_order_release);
    }
}

auto ActionRouter::currentSelfId() const noexcept -> std::int64_t {
    if (const auto hinted = mSelfIdHint.load(std::memory_order_acquire); hinted > 0) {
        return hinted;
    }
    try {
        const auto st = CloverNT::Nt::Client().system().getStatus();
        if (st.selfUin > 0) {
            return st.selfUin;
        }
    } catch (...) {}
    return 0;
}

void ActionRouter::attachMessageIdDatabase(std::shared_ptr<CloverNT::Storage::SqliteDatabase> db) {
    mMessageIdStore.attachDatabase(std::move(db));
}

auto ActionRouter::messageIds() noexcept -> MessageIdStore& {
    return mMessageIdStore;
}

auto ActionRouter::messageIds() const noexcept -> const MessageIdStore& {
    return mMessageIdStore;
}

auto ActionRouter::recordMessage(const CloverNT::Event::MessageEvent& ev) -> std::int32_t {
    if (ev.selfUin > 0) {
        setSelfIdHint(ev.selfUin);
    }
    return mMessageIdStore.internMessageEvent(ev);
}

auto ActionRouter::recordMessageRecord(const CloverNT::Nt::MessageRecord& rec) -> std::int32_t {
    return mMessageIdStore.internMessageRecord(rec);
}

auto ActionRouter::recordSentMessage(const CloverNT::Nt::SendMessageResult& res, const std::int64_t groupId)
        -> std::int32_t {
    return mMessageIdStore.internSentMessage(res, groupId, currentSelfId());
}

auto ActionRouter::lookupMessage(const std::int32_t messageId) const -> std::optional<MessageIndexEntry> {
    return mMessageIdStore.lookupById(messageId);
}

auto ActionRouter::lookupMessageByRawId(const std::string_view msgId) const -> std::optional<MessageIndexEntry> {
    return mMessageIdStore.lookupByRawId(msgId);
}

auto ActionRouter::lookupPrivateAnchorBySeq(const std::int64_t msgSeq) const -> std::string {
    return mMessageIdStore.lookupPrivateAnchorBySeq(msgSeq);
}

void ActionRouter::registerCustomAction(std::string actionName, CustomHandler handler) {
    std::lock_guard lock(mCustomMutex);
    mCustomHandlers[std::move(actionName)] = std::move(handler);
}

auto ActionRouter::supportedActions() const -> std::vector<std::string> {
    std::vector<std::string> list;
    list.reserve(mBuiltinHandlers.size() + mAliases.size() + 8U);
    for (const auto& [name, _]: mBuiltinHandlers) {
        list.push_back(name);
    }
    for (const auto& [aliasName, _]: mAliases) {
        list.push_back(aliasName);
    }
    {
        std::lock_guard lock(mCustomMutex);
        for (const auto& [name, _]: mCustomHandlers) {
            list.push_back(name);
        }
    }
    std::ranges::sort(list);
    list.erase(std::ranges::unique(list).begin(), list.end());
    return list;
}

void ActionRouter::workerLoop(const std::stop_token& stopToken) {
    while (!stopToken.stop_requested()) {
        QueuedTask task;
        {
            std::unique_lock lock(mQueueMutex);
            mQueueCv.wait(lock, stopToken, [this] { return !mAsyncQueue.empty() || mStopped.load(); });
            if (stopToken.stop_requested() || mStopped.load() || mAsyncQueue.empty()) {
                return;
            }
            task = std::move(mAsyncQueue.front());
            mAsyncQueue.pop_front();
        }
        if (task.wsCallback) {
            try {
                auto resp = dispatchWsPayload(task.rawWsPayload);
                task.wsCallback(std::move(resp));
            } catch (...) {}
            continue;
        }
        if (task.rateLimited) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        try {
            (void) executeCanonical(task.action, task.params);
        } catch (...) {}
    }
}

void ActionRouter::enqueueBackgroundAction(std::string canonicalAction, nlohmann::json params, const bool rateLimited) {
    if (mStopped.load(std::memory_order_acquire)) {
        return;
    }
    {
        std::lock_guard lock(mQueueMutex);
        if (mAsyncQueue.size() >= kMaxAsyncQueueDepth) {
            mAsyncQueue.pop_front();
        }
        mAsyncQueue.push_back(QueuedTask{
                .action      = std::move(canonicalAction),
                .params      = std::move(params),
                .rateLimited = rateLimited,
        });
    }
    mQueueCv.notify_one();
}

void ActionRouter::dispatchWsPayloadAsync(std::string jsonText, WsReplyCallback onReply) {
    if (!onReply || mStopped.load(std::memory_order_acquire)) {
        return;
    }
    {
        std::lock_guard lock(mQueueMutex);
        if (mAsyncQueue.size() >= kMaxAsyncQueueDepth) {
            mAsyncQueue.pop_front();
        }
        mAsyncQueue.push_back(QueuedTask{
                .rawWsPayload = std::move(jsonText),
                .wsCallback   = std::move(onReply),
        });
    }
    mQueueCv.notify_one();
}

auto ActionRouter::resolveMessageTarget(const std::int32_t messageId) const -> std::optional<MessageIndexEntry> {
    return mMessageIdStore.lookupById(messageId);
}

auto ActionRouter::resolveMessageTargetByAny(const std::string_view rawOrShortId) const
        -> std::optional<MessageIndexEntry> {
    return mMessageIdStore.lookupAny(rawOrShortId);
}

auto ActionRouter::resolvePrivatePeer(const std::int64_t userId) const -> std::optional<CloverNT::Nt::Peer> {
    auto& userSvc = CloverNT::Nt::Client().user();
    if (auto cachedUid = userSvc.getCachedUid(userId); !cachedUid.empty()) {
        return CloverNT::Nt::Peer::privatePeer(std::move(cachedUid));
    }
    auto resolved = userSvc.resolveUid(userId).get();
    if (!resolved || resolved->empty()) {
        return std::nullopt;
    }
    return CloverNT::Nt::Peer::privatePeer(std::move(*resolved));
}

auto ActionRouter::dispatch(const std::string_view               rawAction,
                            const nlohmann::json&                params,
                            const std::optional<nlohmann::json>& echo) -> nlohmann::json {
    const auto parsed = parseActionName(rawAction);
    if (parsed.canonical.empty()) {
        return makeErrorResponse(RetCode::kBadRequest, "Missing action name", echo);
    }

    const nlohmann::json normalizedParams = params.is_object() ? params : nlohmann::json::object();

    if (parsed.isAsync) {
        enqueueBackgroundAction(parsed.canonical, normalizedParams, parsed.isRateLimited);
        return makeAsyncResponse(echo);
    }

    try {
        auto data = executeCanonical(parsed.canonical, normalizedParams);
        return makeSuccessResponse(std::move(data), echo);
    } catch (const BadRequestError& ex) {
        if (const auto lg = CloverNT::LoggerRegistry::getInstance().getOrCreate("CloverOneBot11")) {
            lg->warn("Action '{}' bad request: {}", parsed.canonical, ex.what());
        }
        return makeErrorResponse(RetCode::kBadRequest, ex.what(), echo);
    } catch (const UnknownActionError& ex) {
        return makeErrorResponse(RetCode::kNotFound, ex.what(), echo);
    } catch (const std::exception& ex) {
        if (const auto lg = CloverNT::LoggerRegistry::getInstance().getOrCreate("CloverOneBot11")) {
            lg->warn("Action '{}' failed: {}", parsed.canonical, ex.what());
        }
        return makeErrorResponse(RetCode::kInternalError, ex.what(), echo);
    } catch (...) {
        if (const auto lg = CloverNT::LoggerRegistry::getInstance().getOrCreate("CloverOneBot11")) {
            lg->warn("Action '{}' failed with unknown exception", parsed.canonical);
        }
        return makeErrorResponse(RetCode::kInternalError, "Unhandled internal error", echo);
    }
}

auto ActionRouter::dispatchWsPayload(const std::string_view jsonText) -> nlohmann::json {
    const auto doc = nlohmann::json::parse(jsonText, nullptr, false);
    if (doc.is_discarded() || !doc.is_object()) {
        return makeErrorResponse(RetCode::kBadRequest, "Invalid JSON action frame");
    }

    std::optional<nlohmann::json> echo;
    if (const auto echoIt = doc.find("echo"); echoIt != doc.end()) {
        echo = *echoIt;
    }

    const auto actionIt = doc.find("action");
    if (actionIt == doc.end() || !actionIt->is_string()) {
        return makeErrorResponse(RetCode::kBadRequest, "Missing 'action' string field", echo);
    }

    nlohmann::json params = nlohmann::json::object();
    if (const auto paramsIt = doc.find("params"); paramsIt != doc.end() && paramsIt->is_object()) {
        params = *paramsIt;
    }

    return dispatch(actionIt->get_ref<const std::string&>(), params, echo);
}

auto ActionRouter::executeCanonical(const std::string_view action, const nlohmann::json& params) -> nlohmann::json {
    std::string key{action};
    {
        std::lock_guard lock(mCustomMutex);
        if (const auto it = mCustomHandlers.find(key); it != mCustomHandlers.end() && it->second) {
            return it->second(params);
        }
    }

    if (const auto aliasIt = mAliases.find(key); aliasIt != mAliases.end()) {
        key = aliasIt->second;
        std::lock_guard lock(mCustomMutex);
        if (const auto it = mCustomHandlers.find(key); it != mCustomHandlers.end() && it->second) {
            return it->second(params);
        }
    }

    const auto builtIt = mBuiltinHandlers.find(key);
    if (builtIt == mBuiltinHandlers.end() || !builtIt->second) {
        throw UnknownActionError("Unsupported OneBot v11 action: " + std::string{action});
    }

    ActionContext ctx{*this};
    return builtIt->second(ctx, params);
}

} // namespace CloverOneBot11::Protocol
