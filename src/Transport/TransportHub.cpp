#include <CloverNT/API/Nt/Services.hpp>
#include <CloverOneBot11/Protocol/EventSerializer.hpp>
#include <CloverOneBot11/Transport/TransportHub.hpp>

#include <algorithm>
#include <chrono>
#include <format>

namespace CloverOneBot11::Transport {
namespace {

    constexpr std::size_t kMaxPendingHubEvents = 2048U;

    [[nodiscard]] auto normalizePublicHost(const std::string_view listenHost) -> std::string {
        if (listenHost.empty() || listenHost == "0.0.0.0" || listenHost == "::" || listenHost == "[::]") {
            return "127.0.0.1";
        }
        return std::string{listenHost};
    }

} // namespace

TransportHub::TransportHub(PluginSettings settings, CloverNT::Logger* const logger)
    : mSettings(std::move(settings)), mLogger(logger), mRouter(mSettings.ob11.messagePostFormat != "string") {
    normalizePluginSettings(mSettings);

    Protocol::MediaFormatOptions mediaOpts;
    mediaOpts.enableLocalFile2Url = mSettings.ob11.enableLocalFile2Url;
    mediaOpts.enableBase64        = mSettings.ob11.enableBase64;
    if (mSettings.ob11.enableLocalFile2Url) {
        mediaOpts.localFileToUrl = [this](const std::string_view localPath) {
            return mFileRegistry.toHttpUrl(localPath);
        };
    }
    mRouter.setMediaFormatOptions(std::move(mediaOpts));
    mRouter.setRuntimeHooks(Protocol::RuntimeHooks{
            .getPacketCounters = [this] { return packetCounters(); },
            .getConfig         = [this] { return mSettings; },
    });
}

TransportHub::~TransportHub() {
    stop();
}

bool TransportHub::start() {
    if (!mSettings.enable || !mSettings.ob11.enable) {
        return true;
    }
    if (mStarted.exchange(true, std::memory_order_acq_rel)) {
        return true;
    }

    auto rollbackStart = [this] {
        for (auto& srv: mServers) {
            if (srv) {
                srv->stop();
            }
        }
        mServers.clear();
        mStarted.store(false, std::memory_order_release);
    };

    const auto& ob = mSettings.ob11;

    struct PendingServerSpec {
        HttpServerOptions opts;
        int               httpIdx{-1};
        int               wsIdx{-1};
    };
    std::vector<PendingServerSpec> specs;

    for (std::size_t i = 0; i < ob.connect.size(); ++i) {
        const auto& ep = ob.connect[i];
        if (!ep.enable) {
            continue;
        }
        const std::string effToken = !ep.token.empty() ? ep.token : ob.token;

        if (ep.type == "http") {
            bool merged = false;
            if (ep.port > 0) {
                for (auto& sp: specs) {
                    if (sp.httpIdx < 0 && sp.wsIdx >= 0 && sp.opts.host == ep.host &&
                        sp.opts.port == static_cast<std::uint16_t>(ep.port)) {
                        sp.opts.mode            = ServerServiceMode::CombinedHttpAndWs;
                        sp.opts.httpAccessToken = effToken;
                        sp.opts.enableCors      = ep.enableCors;
                        sp.opts.fileRegistry    = ob.enableLocalFile2Url ? &mFileRegistry : nullptr;
                        sp.httpIdx              = static_cast<int>(i);
                        merged                  = true;
                        break;
                    }
                }
            }
            if (!merged) {
                specs.push_back(PendingServerSpec{
                        .opts =
                                HttpServerOptions{
                                        .host            = ep.host,
                                        .port            = static_cast<std::uint16_t>(ep.port),
                                        .mode            = ServerServiceMode::HttpOnly,
                                        .httpAccessToken = effToken,
                                        .enableCors      = ep.enableCors,
                                        .fileRegistry    = ob.enableLocalFile2Url ? &mFileRegistry : nullptr,
                                },
                        .httpIdx = static_cast<int>(i),
                });
            }
        } else if (ep.type == "ws") {
            const auto wsRole  = Ws::parseRole(ep.role);
            const auto heartMs = ep.heartInterval >= 0 ? ep.heartInterval : ob.heartInterval;
            bool       merged  = false;
            for (auto& sp: specs) {
                if (sp.wsIdx < 0 && sp.httpIdx >= 0 && sp.opts.host == ep.host &&
                    sp.opts.port == static_cast<std::uint16_t>(ep.port)) {
                    sp.opts.mode              = ServerServiceMode::CombinedHttpAndWs;
                    sp.opts.wsAccessToken     = effToken;
                    sp.opts.wsHeartIntervalMs = heartMs;
                    if (wsRole != Ws::Role::Universal) {
                        sp.opts.fixedWsRole = wsRole;
                    }
                    sp.wsIdx = static_cast<int>(i);
                    merged   = true;
                    break;
                }
            }
            if (!merged) {
                specs.push_back(PendingServerSpec{
                        .opts =
                                HttpServerOptions{
                                        .host          = ep.host,
                                        .port          = static_cast<std::uint16_t>(ep.port),
                                        .mode          = ServerServiceMode::WsOnly,
                                        .fixedWsRole   = wsRole != Ws::Role::Universal ? std::optional<Ws::Role>{wsRole}
                                                                                       : std::nullopt,
                                        .wsAccessToken = effToken,
                                        .wsHeartIntervalMs = heartMs,
                                },
                        .wsIdx = static_cast<int>(i),
                });
            }
        }
    }

    for (auto& sp: specs) {
        auto srv = std::make_unique<HttpServer>(std::move(sp.opts), mRouter, mLogger);
        if (!srv->start()) {
            rollbackStart();
            return false;
        }
        if (ob.enableLocalFile2Url && mFileRegistry.baseOrigin().empty() &&
            srv->options().mode != ServerServiceMode::WsOnly) {
            mFileRegistry.setBaseOrigin(
                    std::format("http://{}:{}", normalizePublicHost(srv->options().host), srv->boundPort()));
        }
        mServers.push_back(std::move(srv));
    }

    std::vector<ConnectEndpointConfig> webhooks;
    for (const auto& ep: ob.connect) {
        if (ep.enable && ep.type == "http-post" && !ep.url.empty()) {
            webhooks.push_back(ep);
        }
    }
    if (!webhooks.empty()) {
        auto* logPtr   = mLogger;
        mWebhookClient = std::make_unique<HttpWebhookClient>(
                mRouter, std::move(webhooks), ob.token, [logPtr](const bool isErr, const std::string_view msg) {
                    if (logPtr != nullptr) {
                        if (isErr) {
                            logPtr->warn("{}", msg);
                        } else {
                            logPtr->debug("{}", msg);
                        }
                    }
                });
        mWebhookClient->start();
    }

    for (const auto& ep: ob.connect) {
        if (!ep.enable || ep.type != "ws-reverse" || ep.url.empty()) {
            continue;
        }
        const std::string effToken = !ep.token.empty() ? ep.token : ob.token;
        auto              client   = std::make_unique<ReverseWsClient>(
                ReverseWsOptions{
                        .url                 = ep.url,
                        .role                = Ws::parseRole(ep.role),
                        .accessToken         = effToken,
                        .heartIntervalMs     = ep.heartInterval >= 0 ? ep.heartInterval : ob.heartInterval,
                        .reconnectIntervalMs = ep.reconnectInterval,
                },
                mRouter,
                mLogger);
        client->start();
        mReverseClients.push_back(std::move(client));
    }

    {
        std::lock_guard lock(mEventMutex);
        mEventStopping = false;
    }
    mEventThread = std::jthread([this] { eventWorkerLoop(); });

    if (mWebhookClient) {
        mWebhookClient->postEvent(Protocol::makeLifecycleEvent(mRouter.currentSelfId(), "enable"));
    }

    bool anyHeartbeat = false;
    for (const auto& srv: mServers) {
        if (srv && srv->options().mode != ServerServiceMode::HttpOnly && srv->options().wsHeartIntervalMs > 0) {
            anyHeartbeat = true;
        }
    }
    for (const auto& rc: mReverseClients) {
        if (rc && rc->options().role != Ws::Role::Api && rc->options().heartIntervalMs > 0) {
            anyHeartbeat = true;
        }
    }
    if (mWebhookClient) {
        for (const auto& ep: mWebhookClient->endpoints()) {
            if (ep.enable && ep.enableHeart && ep.heartInterval > 0) {
                anyHeartbeat = true;
            }
        }
    }

    if (anyHeartbeat) {
        mHeartbeatThread = std::jthread([this](const std::stop_token& st) { heartbeatLoop(st); });
    }

    return true;
}

void TransportHub::stop() noexcept {
    if (!mStarted.exchange(false, std::memory_order_acq_rel)) {
        return;
    }

    mHeartbeatThread.request_stop();
    mHbCv.notify_all();
    if (mHeartbeatThread.joinable()) {
        mHeartbeatThread.join();
    }

    {
        std::lock_guard lock(mEventMutex);
        mEventStopping = true;
    }
    mEventCv.notify_all();
    if (mEventThread.joinable()) {
        mEventThread.join();
    }

    try {
        if (mWebhookClient) {
            mWebhookClient->postEvent(Protocol::makeLifecycleEvent(mRouter.currentSelfId(), "disable"));
        }
    } catch (...) {}

    for (auto& rc: mReverseClients) {
        if (rc) {
            rc->stop();
        }
    }
    mReverseClients.clear();

    if (mWebhookClient) {
        mWebhookClient->stop();
        mWebhookClient.reset();
    }

    for (auto& srv: mServers) {
        if (srv) {
            srv->stop();
        }
    }
    mServers.clear();

    mRouter.shutdown();
}

auto TransportHub::httpBoundPort() const noexcept -> std::uint16_t {
    for (const auto& srv: mServers) {
        if (srv && srv->options().mode != ServerServiceMode::WsOnly) {
            return srv->boundPort();
        }
    }
    return 0;
}

auto TransportHub::wsBoundPort() const noexcept -> std::uint16_t {
    for (const auto& srv: mServers) {
        if (srv && srv->options().mode != ServerServiceMode::HttpOnly) {
            return srv->boundPort();
        }
    }
    return 0;
}

auto TransportHub::allHttpBoundPorts() const -> std::vector<std::uint16_t> {
    std::vector<std::uint16_t> out;
    for (const auto& srv: mServers) {
        if (srv && srv->options().mode != ServerServiceMode::WsOnly) {
            out.push_back(srv->boundPort());
        }
    }
    return out;
}

auto TransportHub::allWsBoundPorts() const -> std::vector<std::uint16_t> {
    std::vector<std::uint16_t> out;
    for (const auto& srv: mServers) {
        if (srv && srv->options().mode != ServerServiceMode::HttpOnly) {
            out.push_back(srv->boundPort());
        }
    }
    return out;
}

void TransportHub::publishEvent(nlohmann::json eventJson) {
    if (!mStarted.load(std::memory_order_acquire)) {
        return;
    }
    {
        std::lock_guard lock(mEventMutex);
        if (mEventStopping) {
            return;
        }
        if (mEventQueue.size() >= kMaxPendingHubEvents) {
            mEventQueue.pop_front();
        }
        mEventQueue.emplace_back(std::move(eventJson));
    }
    mEventCv.notify_one();
}

void TransportHub::publishFriendFileUpload(CloverNT::Event::FriendFileUploadEvent ev, const std::int64_t selfId) {
    if (!mStarted.load(std::memory_order_acquire)) {
        return;
    }
    {
        std::lock_guard lock(mEventMutex);
        if (mEventStopping) {
            return;
        }
        if (mEventQueue.size() >= kMaxPendingHubEvents) {
            mEventQueue.pop_front();
        }
        mEventQueue.emplace_back(PendingFriendFileEvent{.ev = std::move(ev), .selfId = selfId});
    }
    mEventCv.notify_one();
}

void TransportHub::eventWorkerLoop() {
    for (;;) {
        EventJob job;
        {
            std::unique_lock lock(mEventMutex);
            mEventCv.wait(lock, [this] { return !mEventQueue.empty() || mEventStopping; });
            if (mEventQueue.empty()) {
                return;
            }
            job = std::move(mEventQueue.front());
            mEventQueue.pop_front();
        }

        if (auto* directJson = std::get_if<nlohmann::json>(&job)) {
            dispatchEventNow(*directJson);
        } else if (auto* pendingFile = std::get_if<PendingFriendFileEvent>(&job)) {
            std::string resolvedUrl;
            try {
                auto& nt = CloverNT::Nt::client();
                if (nt.isReady() && !pendingFile->ev.fileId.empty()) {
                    if (auto urlRes = nt.file()
                                              .getPrivateFileUrl(pendingFile->ev.userUin,
                                                                 pendingFile->ev.fileId,
                                                                 pendingFile->ev.fileHash)
                                              .get()) {
                        resolvedUrl = std::move(*urlRes);
                    }
                }
            } catch (...) {}
            const auto evJson = Protocol::serializeFriendFileUpload(pendingFile->ev, pendingFile->selfId, resolvedUrl);
            dispatchEventNow(evJson);
        }
    }
}

void TransportHub::dispatchEventNow(const nlohmann::json& eventJson) {
    const std::string serialized = eventJson.dump();
    for (const auto& srv: mServers) {
        if (srv && srv->options().mode != ServerServiceMode::HttpOnly) {
            srv->broadcastEvent(serialized);
        }
    }
    for (const auto& rc: mReverseClients) {
        if (rc) {
            rc->sendEvent(serialized);
        }
    }
    if (mWebhookClient) {
        mWebhookClient->postEvent(eventJson);
    }
}

void TransportHub::heartbeatLoop(const std::stop_token& stopToken) {
    using Clock        = std::chrono::steady_clock;
    const auto startTp = Clock::now();

    std::vector<Clock::time_point> srvLast(mServers.size(), startTp);
    std::vector<Clock::time_point> rwsLast(mReverseClients.size(), startTp);
    std::vector<Clock::time_point> whLast(mWebhookClient ? mWebhookClient->endpoints().size() : 0U, startTp);

    while (!stopToken.stop_requested() && mStarted.load(std::memory_order_acquire)) {
        {
            std::unique_lock lk(mHbMutex);
            mHbCv.wait_for(lk, stopToken, std::chrono::milliseconds(250), [this] {
                return !mStarted.load(std::memory_order_acquire);
            });
        }
        if (stopToken.stop_requested() || !mStarted.load(std::memory_order_acquire)) {
            break;
        }

        const auto                      now           = Clock::now();
        bool                            statusQueried = false;
        CloverNT::Nt::RuntimeStatusInfo status{};
        auto                            getStatusLazy = [&]() -> const CloverNT::Nt::RuntimeStatusInfo& {
            if (!statusQueried) {
                statusQueried = true;
                try {
                    status = CloverNT::Nt::client().system().getStatus();
                } catch (...) {}
            }
            return status;
        };

        const auto [pktRecv, pktSent] = packetCounters();
        const auto selfId             = mRouter.currentSelfId();

        for (std::size_t i = 0; i < mServers.size(); ++i) {
            const auto& srv = mServers[i];
            if (!srv || srv->options().mode == ServerServiceMode::HttpOnly) {
                continue;
            }
            const auto ivMs = srv->options().wsHeartIntervalMs;
            if (ivMs <= 0) {
                continue;
            }
            const auto iv = std::chrono::milliseconds(std::max<std::int64_t>(500, ivMs));
            if (now - srvLast[i] >= iv) {
                srvLast[i]    = now;
                const auto hb = Protocol::makeHeartbeatEvent(selfId, getStatusLazy(), iv.count(), pktRecv, pktSent);
                srv->broadcastEvent(hb.dump());
            }
        }

        for (std::size_t i = 0; i < mReverseClients.size(); ++i) {
            const auto& rc = mReverseClients[i];
            if (!rc || rc->options().role == Ws::Role::Api) {
                continue;
            }
            const auto ivMs = rc->options().heartIntervalMs;
            if (ivMs <= 0) {
                continue;
            }
            const auto iv = std::chrono::milliseconds(std::max<std::int64_t>(500, ivMs));
            if (now - rwsLast[i] >= iv) {
                rwsLast[i]    = now;
                const auto hb = Protocol::makeHeartbeatEvent(selfId, getStatusLazy(), iv.count(), pktRecv, pktSent);
                rc->sendEvent(hb.dump());
            }
        }

        if (mWebhookClient) {
            const auto& eps = mWebhookClient->endpoints();
            for (std::size_t i = 0; i < eps.size(); ++i) {
                if (!eps[i].enable || !eps[i].enableHeart || eps[i].heartInterval <= 0) {
                    continue;
                }
                const auto iv = std::chrono::milliseconds(std::max<std::int64_t>(500, eps[i].heartInterval));
                if (now - whLast[i] >= iv) {
                    whLast[i]     = now;
                    const auto hb = Protocol::makeHeartbeatEvent(selfId, getStatusLazy(), iv.count(), pktRecv, pktSent);
                    mWebhookClient->postEvent(hb, i);
                }
            }
        }
    }
}

} // namespace CloverOneBot11::Transport
