#include <CloverOneBot11/Crypto/Codec.hpp>
#include <CloverOneBot11/Protocol/QuickOperation.hpp>
#include <CloverOneBot11/Transport/HttpCodec.hpp>
#include <CloverOneBot11/Transport/HttpWebhookClient.hpp>
#include <CloverOneBot11/Transport/Socket.hpp>

#include <algorithm>
#include <format>

namespace CloverOneBot11::Transport {
namespace {

    constexpr std::size_t kMaxPendingWebhookEvents = 1024U;

} // namespace

HttpWebhookClient::HttpWebhookClient(Protocol::ActionRouter&            router,
                                     std::vector<ConnectEndpointConfig> endpoints,
                                     std::string                        defaultAccessToken,
                                     LogCallback                        logCb)
    : mRouter(router),
      mEndpoints(std::move(endpoints)),
      mDefaultAccessToken(std::move(defaultAccessToken)),
      mLogCb(std::move(logCb)) {}

HttpWebhookClient::~HttpWebhookClient() {
    stop();
}

void HttpWebhookClient::log(const bool isError, const std::string_view msg) const {
    if (mLogCb) {
        try {
            mLogCb(isError, msg);
        } catch (...) {}
    }
}

void HttpWebhookClient::start() {
    bool anyEnabled = false;
    for (const auto& ep: mEndpoints) {
        if (ep.enable && !ep.url.empty()) {
            anyEnabled = true;
            break;
        }
    }
    if (!anyEnabled || mAccepting.exchange(true, std::memory_order_acq_rel)) {
        return;
    }
    mDraining.store(false, std::memory_order_release);
    mWorker = std::jthread([this] { workerLoop(); });
}

void HttpWebhookClient::stop() noexcept {
    if (!mAccepting.exchange(false, std::memory_order_acq_rel)) {
        return;
    }
    {
        std::lock_guard lock(mQueueMutex);
        mDraining.store(true, std::memory_order_release);
    }
    mQueueCv.notify_all();
    if (mWorker.joinable()) {
        mWorker.join();
    }
}

void HttpWebhookClient::postEvent(nlohmann::json eventJson, const std::optional<std::size_t> targetIndex) {
    if (!mAccepting.load(std::memory_order_acquire)) {
        return;
    }
    {
        std::lock_guard lock(mQueueMutex);
        if (mDraining.load(std::memory_order_acquire)) {
            return;
        }
        if (mQueue.size() >= kMaxPendingWebhookEvents) {
            mQueue.pop_front();
        }
        mQueue.push_back(QueuedDelivery{
                .eventJson   = std::move(eventJson),
                .targetIndex = targetIndex,
        });
    }
    mQueueCv.notify_one();
}

void HttpWebhookClient::workerLoop() {
    for (;;) {
        QueuedDelivery item;
        {
            std::unique_lock lock(mQueueMutex);
            mQueueCv.wait(lock, [this] { return !mQueue.empty() || mDraining.load(std::memory_order_acquire); });
            if (mQueue.empty()) {
                return;
            }
            item = std::move(mQueue.front());
            mQueue.pop_front();
        }

        const bool isHeartbeat = item.eventJson.is_object() && item.eventJson.value("post_type", "") == "meta_event" &&
                                 item.eventJson.value("meta_event_type", "") == "heartbeat";
        const std::string rawBody = item.eventJson.dump();

        if (item.targetIndex.has_value()) {
            const auto idx = *item.targetIndex;
            if (idx < mEndpoints.size()) {
                const auto& ep = mEndpoints[idx];
                if (ep.enable && !ep.url.empty() && (!isHeartbeat || ep.enableHeart)) {
                    deliverToEndpoint(ep, item.eventJson, rawBody);
                }
            }
            continue;
        }

        for (const auto& ep: mEndpoints) {
            if (!ep.enable || ep.url.empty()) {
                continue;
            }
            if (isHeartbeat && !ep.enableHeart) {
                continue;
            }
            deliverToEndpoint(ep, item.eventJson, rawBody);
        }
    }
}

void HttpWebhookClient::deliverToEndpoint(const ConnectEndpointConfig& ep,
                                          const nlohmann::json&        eventJson,
                                          const std::string_view       rawBody) {
    const auto parsedOpt = parseUrl(ep.url);
    if (!parsedOpt) {
        log(true, std::format("Invalid webhook URL (url=\"{}\")", ep.url));
        return;
    }
    const auto& url       = *parsedOpt;
    const int   timeoutMs = mDraining.load(std::memory_order_acquire) ? std::clamp(ep.timeout, 500, 2000)
                                                                      : std::clamp(ep.timeout, 500, 60000);

    TcpSocket sock;
    if (!sock.connect(url.host, url.port, timeoutMs)) {
        return;
    }

    const auto& token  = !ep.token.empty() ? ep.token : mDefaultAccessToken;
    const auto  selfId = eventJson.value("self_id", mRouter.currentSelfId());

    HeaderMap hdrs;
    hdrs["Host"]         = std::format("{}:{}", url.host, url.port);
    hdrs["Content-Type"] = "application/json; charset=utf-8";
    hdrs["User-Agent"]   = "CloverOneBot11";
    hdrs["Connection"]   = "close";
    hdrs["X-Self-ID"]    = std::to_string(selfId);
    if (!ep.secret.empty()) {
        hdrs["X-Signature"] = "sha1=" + Crypto::hmacSha1Hex(ep.secret, rawBody);
    }
    if (!token.empty()) {
        hdrs["Authorization"] = "Bearer " + token;
    }

    const auto rawReq = serializeHttpRequest("POST", url.target(), hdrs, rawBody);
    if (!sock.sendAll(rawReq, timeoutMs)) {
        return;
    }

    std::string carry;
    const auto  respOpt = readHttpResponse(sock, carry, timeoutMs);
    sock.shutdownAndClose();
    if (!respOpt || mDraining.load(std::memory_order_acquire)) {
        return;
    }

    if ((respOpt->statusCode == 200 || respOpt->statusCode == 201) && !respOpt->body.empty()) {
        const auto quickOp = nlohmann::json::parse(respOpt->body, nullptr, false);
        if (quickOp.is_object() && !quickOp.empty()) {
            Protocol::executeQuickOperation(
                    eventJson, quickOp, [this](const std::string_view act, nlohmann::json subParams) {
                        (void) mRouter.dispatch(std::string{act} + "_async", subParams);
                    });
        }
    }
}

} // namespace CloverOneBot11::Transport
