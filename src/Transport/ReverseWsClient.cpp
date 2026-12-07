#include <CloverOneBot11/Protocol/EventSerializer.hpp>
#include <CloverOneBot11/Transport/HttpCodec.hpp>
#include <CloverOneBot11/Transport/ReverseWsClient.hpp>
#include <CloverOneBot11/Transport/WebSocketCodec.hpp>

#include <algorithm>
#include <chrono>
#include <format>

namespace CloverOneBot11::Transport {

struct ReverseWsClient::ActiveSession {
    TcpSocket         socket;
    std::mutex        writeMutex;
    std::atomic<bool> closed{false};

    explicit ActiveSession(TcpSocket s) noexcept : socket(std::move(s)) {}

    bool sendMaskedText(const std::string_view text) {
        const auto frame = encodeWebSocketText(text, true);
        std::lock_guard lock(writeMutex);
        return !closed.load(std::memory_order_acquire) && socket.sendAll(frame, 5000);
    }

    void close() noexcept {
        if (!closed.exchange(true, std::memory_order_acq_rel)) {
            socket.shutdownAndClose();
        }
    }
};

ReverseWsClient::ReverseWsClient(ReverseWsOptions opts, Protocol::ActionRouter& router, CloverNT::Logger* const logger)
    : mOpts(std::move(opts)), mRouter(router), mLogger(logger) {}

ReverseWsClient::~ReverseWsClient() {
    stop();
}

void ReverseWsClient::start() {
    if (mOpts.url.empty() || mRunning.exchange(true, std::memory_order_acq_rel)) {
        return;
    }
    mThread = std::jthread([this](const std::stop_token& st) { connectionLoop(st); });
}

void ReverseWsClient::stop() noexcept {
    if (!mRunning.exchange(false, std::memory_order_acq_rel)) {
        return;
    }
    mThread.request_stop();
    mReconnectCv.notify_all();
    {
        std::lock_guard lock(mSessionMutex);
        if (mSession) {
            mSession->close();
        }
    }
    if (mThread.joinable()) {
        mThread.join();
    }
    mConnected.store(false, std::memory_order_release);
}

void ReverseWsClient::sendEvent(const std::string_view jsonText) {
    if (mOpts.role == Ws::Role::Api || !mConnected.load(std::memory_order_acquire)) {
        return;
    }
    std::shared_ptr<ActiveSession> sess;
    {
        std::lock_guard lock(mSessionMutex);
        sess = mSession;
    }
    if (sess && !sess->sendMaskedText(jsonText)) {
        sess->close();
    }
}

void ReverseWsClient::connectionLoop(const std::stop_token& stopToken) {
    const auto waitDelay = std::chrono::milliseconds(std::max<std::int32_t>(200, mOpts.reconnectIntervalMs));
    while (!stopToken.stop_requested() && mRunning.load(std::memory_order_acquire)) {
        (void) runSingleSession(stopToken);
        mConnected.store(false, std::memory_order_release);
        {
            std::lock_guard lock(mSessionMutex);
            mSession.reset();
        }
        if (stopToken.stop_requested() || !mRunning.load(std::memory_order_acquire)) {
            break;
        }
        std::unique_lock lk(mReconnectMutex);
        mReconnectCv.wait_for(lk, stopToken, waitDelay, [this] { return !mRunning.load(std::memory_order_acquire); });
    }
}

bool ReverseWsClient::runSingleSession(const std::stop_token& stopToken) {
    const auto selfId    = mRouter.currentSelfId();
    const auto parsedOpt = parseUrl(mOpts.url);
    if (!parsedOpt) {
        if (mLogger != nullptr) {
            mLogger->error("Invalid Reverse WebSocket URL (url=\"{}\")", mOpts.url);
        }
        return false;
    }
    const auto& parsed = *parsedOpt;

    TcpSocket sock;
    if (!sock.connect(parsed.host, parsed.port, 3000)) {
        if (mLogger != nullptr) {
            mLogger->debug("Reverse WS connect failed (url=\"{}\")", mOpts.url);
        }
        return false;
    }

    const std::string wsKey = generateWebSocketKey();
    HeaderMap         headers{
            {"Host", std::format("{}:{}", parsed.host, parsed.port)},
            {"Upgrade", "websocket"},
            {"Connection", "Upgrade"},
            {"Sec-WebSocket-Version", "13"},
            {"Sec-WebSocket-Key", wsKey},
            {"X-Self-ID", std::to_string(selfId > 0 ? selfId : 0)},
            {"X-Client-Role", std::string{Ws::roleHeaderValue(mOpts.role)}},
            {"User-Agent", "CloverOneBot11"},
    };
    if (!mOpts.accessToken.empty()) {
        headers["Authorization"] = "Bearer " + mOpts.accessToken;
    }

    const auto handshakeReq = serializeHttpRequest("GET", parsed.target(), headers);
    if (!sock.sendAll(handshakeReq, 3000)) {
        return false;
    }

    std::string carryBuffer;
    const auto  respOpt = readHttpResponse(sock, carryBuffer, 5000);
    if (!respOpt || respOpt->statusCode != 101 ||
        respOpt->header("Sec-WebSocket-Accept") != computeWebSocketAccept(wsKey)) {
        if (mLogger != nullptr) {
            mLogger->warn("Reverse WS handshake rejected (url=\"{}\", status={})",
                          mOpts.url,
                          respOpt ? respOpt->statusCode : -1);
        }
        return false;
    }

    auto sess = std::make_shared<ActiveSession>(std::move(sock));

    if (mOpts.role == Ws::Role::Universal || mOpts.role == Ws::Role::Event) {
        const auto connectEvt = Protocol::makeLifecycleEvent(mRouter.currentSelfId(), "connect");
        if (!sess->sendMaskedText(connectEvt.dump())) {
            sess->close();
            return false;
        }
    }

    {
        std::lock_guard lock(mSessionMutex);
        mSession = sess;
    }
    mConnected.store(true, std::memory_order_release);

    if (mLogger != nullptr) {
        mLogger->info("Reverse WS connected (url=\"{}\", role={})",
                      mOpts.url,
                      Ws::roleHeaderValue(mOpts.role));
    }

    const bool acceptsApi = (mOpts.role == Ws::Role::Universal || mOpts.role == Ws::Role::Api);
    while (!stopToken.stop_requested() && mRunning.load(std::memory_order_acquire) &&
           !sess->closed.load(std::memory_order_acquire)) {
        const auto outcome = readWebSocketMessage(sess->socket, carryBuffer, true, 1000);
        if (outcome.status == WsReadStatus::Timeout) {
            continue;
        }
        if (outcome.status != WsReadStatus::Message || !outcome.message) {
            break;
        }
        if (!acceptsApi) {
            continue;
        }
        std::weak_ptr<ActiveSession> weakSess = sess;
        mRouter.dispatchWsPayloadAsync(
                std::move(outcome.message->payload), [weakSess](nlohmann::json resp) {
                    if (const auto locked = weakSess.lock()) {
                        if (!locked->sendMaskedText(resp.dump())) {
                            locked->close();
                        }
                    }
                });
    }

    sess->close();
    return true;
}

} // namespace CloverOneBot11::Transport
