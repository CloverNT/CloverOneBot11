#include <CloverOneBot11/Crypto/Codec.hpp>
#include <CloverOneBot11/Protocol/EventSerializer.hpp>
#include <CloverOneBot11/Transport/HttpCodec.hpp>
#include <CloverOneBot11/Transport/HttpServer.hpp>
#include <CloverOneBot11/Transport/WebSocketCodec.hpp>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <optional>

namespace CloverOneBot11::Transport {
namespace {

    [[nodiscard]] auto resolveWsPathRole(std::string_view path, const std::optional<Ws::Role>& fixedDefault) noexcept
            -> std::optional<Ws::Role> {
        while (path.size() > 1 && path.back() == '/') {
            path.remove_suffix(1);
        }
        if (path.starts_with("/onebot/v11")) {
            path.remove_prefix(11);
        }
        if (path.empty() || path == "/" || path == "/ws" || path == "/onebot") {
            return fixedDefault.value_or(Ws::Role::Universal);
        }
        if (path == "/api") {
            return Ws::Role::Api;
        }
        if (path == "/event") {
            return Ws::Role::Event;
        }
        return std::nullopt;
    }

    [[nodiscard]] bool connectionWantsClose(const HttpRequest& req) noexcept {
        const auto conn = req.header("Connection");
        if (req.httpVersion == "HTTP/1.0") {
            return conn != "keep-alive" && conn != "Keep-Alive";
        }
        std::string lower{conn};
        std::ranges::transform(lower, lower.begin(), [](const unsigned char c) {
            return static_cast<char>(std::tolower(c));
        });
        return lower.find("close") != std::string::npos;
    }

    [[nodiscard]] auto queryAccessToken(const std::string_view query) -> std::string {
        const auto q = Crypto::parseQueryParams(query, false);
        if (const auto it = q.find("access_token"); it != q.end()) {
            return it->second;
        }
        return {};
    }

} // namespace

struct HttpServer::ClientConnection {
    TcpSocket         socket;
    std::mutex        writeMutex;
    std::atomic<bool> isWebSocket{false};
    std::atomic<bool> receivesEvents{false};
    std::atomic<bool> closed{false};

    explicit ClientConnection(TcpSocket s) noexcept : socket(std::move(s)) {}

    bool sendRawHttp(const std::string_view wire) {
        std::lock_guard lock(writeMutex);
        return !closed.load(std::memory_order_acquire) && socket.sendAll(wire, 5000);
    }

    bool sendWsText(const std::string_view payload) {
        const auto frame = encodeWebSocketText(payload, false);
        std::lock_guard lock(writeMutex);
        return !closed.load(std::memory_order_acquire) && socket.sendAll(frame, 5000);
    }

    void close() noexcept {
        if (!closed.exchange(true, std::memory_order_acq_rel)) {
            socket.shutdownAndClose();
        }
    }
};

HttpServer::HttpServer(HttpServerOptions opts, Protocol::ActionRouter& router, CloverNT::Logger* const logger)
    : mOpts(std::move(opts)), mRouter(router), mLogger(logger) {}

HttpServer::~HttpServer() {
    stop();
}

bool HttpServer::start() {
    if (mRunning.exchange(true, std::memory_order_acq_rel)) {
        return true;
    }
    if (!mListener.bindAndListen(mOpts.host, mOpts.port)) {
        if (mLogger != nullptr) {
            mLogger->error("Failed to bind OneBot11 server socket (host={}, port={})", mOpts.host, mOpts.port);
        }
        mRunning.store(false, std::memory_order_release);
        return false;
    }
    mBoundPort.store(mListener.boundPort(), std::memory_order_release);
    mAcceptThread = std::jthread([this](const std::stop_token& st) { acceptLoop(st); });
    return true;
}

void HttpServer::stop() noexcept {
    if (!mRunning.exchange(false, std::memory_order_acq_rel)) {
        return;
    }
    mAcceptThread.request_stop();
    mListener.shutdownAndClose();
    if (mAcceptThread.joinable()) {
        mAcceptThread.join();
    }

    std::vector<std::shared_ptr<ClientConnection>> conns;
    std::vector<std::jthread>                      threads;
    {
        std::lock_guard lock(mClientsMutex);
        conns   = std::move(mActiveConnections);
        threads = std::move(mClientThreads);
    }
    for (const auto& c: conns) {
        if (c) {
            c->close();
        }
    }
    for (auto& t: threads) {
        if (t.joinable()) {
            t.join();
        }
    }
    mBoundPort.store(0, std::memory_order_release);
}

void HttpServer::broadcastEvent(const std::string_view jsonText) {
    if (!mRunning.load(std::memory_order_acquire)) {
        return;
    }
    std::vector<std::shared_ptr<ClientConnection>> targets;
    {
        std::lock_guard lock(mClientsMutex);
        for (const auto& c: mActiveConnections) {
            if (c && !c->closed.load(std::memory_order_acquire) && c->receivesEvents.load(std::memory_order_acquire)) {
                targets.push_back(c);
            }
        }
    }
    for (const auto& c: targets) {
        if (!c->sendWsText(jsonText)) {
            c->close();
        }
    }
}

void HttpServer::acceptLoop(const std::stop_token& stopToken) {
    while (!stopToken.stop_requested() && mRunning.load(std::memory_order_acquire)) {
        auto clientOpt = mListener.accept(200);
        if (!clientOpt) {
            continue;
        }
        auto conn = std::make_shared<ClientConnection>(std::move(*clientOpt));
        {
            std::lock_guard lock(mClientsMutex);
            std::erase_if(mActiveConnections, [](const auto& c) { return !c || c->closed.load(); });
            mActiveConnections.push_back(conn);
            mClientThreads.emplace_back([this, c = std::move(conn)]() mutable { serveConnection(std::move(c)); });
        }
    }
}

bool HttpServer::tryServeRegisteredFile(const std::shared_ptr<ClientConnection>& conn,
                                        const std::string_view                   path,
                                        const bool                               keepAlive) {
    if (mOpts.fileRegistry == nullptr || !path.starts_with("/files/")) {
        return false;
    }
    const auto token    = path.substr(7);
    const auto entryOpt = mOpts.fileRegistry->resolveToken(token);
    if (!entryOpt) {
        (void) conn->sendRawHttp(makeJsonHttpResponse(
                404, Protocol::makeErrorResponse(Protocol::RetCode::kNotFound, "File token expired or not found"), keepAlive));
        return true;
    }

    std::ifstream ifs(entryOpt->filePath, std::ios::binary | std::ios::ate);
    if (!ifs) {
        (void) conn->sendRawHttp(makeJsonHttpResponse(
                404, Protocol::makeErrorResponse(Protocol::RetCode::kNotFound, "Unable to read local file"), keepAlive));
        return true;
    }
    const auto size = ifs.tellg();
    ifs.seekg(0, std::ios::beg);
    std::string body(static_cast<std::size_t>(std::max<std::streamoff>(0, size)), '\0');
    if (!body.empty()) {
        ifs.read(body.data(), static_cast<std::streamsize>(body.size()));
    }

    HeaderMap hdrs{
            {"Content-Type", entryOpt->contentType},
            {"Cache-Control", "private, max-age=3600"},
            {"Connection", keepAlive ? "keep-alive" : "close"},
            {"Server", "CloverOneBot11"},
    };
    if (mOpts.enableCors) {
        hdrs["Access-Control-Allow-Origin"] = "*";
    }
    (void) conn->sendRawHttp(serializeHttpResponse(200, hdrs, body));
    return true;
}

void HttpServer::serveConnection(std::shared_ptr<ClientConnection> conn) {
    std::string carryBuffer;

    while (mRunning.load(std::memory_order_acquire) && !conn->closed.load(std::memory_order_acquire)) {
        const auto reqOpt = readHttpRequest(conn->socket, carryBuffer, 15000);
        if (!reqOpt) {
            break;
        }
        const auto& req = *reqOpt;

        if (req.method == "OPTIONS" && mOpts.enableCors) {
            HeaderMap cors{
                    {"Access-Control-Allow-Origin", "*"},
                    {"Access-Control-Allow-Methods", "GET, POST, OPTIONS"},
                    {"Access-Control-Allow-Headers", "Authorization, Content-Type"},
                    {"Connection", "keep-alive"},
            };
            (void) conn->sendRawHttp(serializeHttpResponse(204, cors));
            continue;
        }

        if (isWebSocketUpgradeRequest(req)) {
            if (mOpts.mode == ServerServiceMode::HttpOnly) {
                (void) conn->sendRawHttp(makeJsonHttpResponse(
                        404, Protocol::makeErrorResponse(Protocol::RetCode::kNotFound, "WebSocket disabled"), false));
                break;
            }
            const auto roleOpt = resolveWsPathRole(req.path, mOpts.fixedWsRole);
            if (!roleOpt) {
                (void) conn->sendRawHttp(makeJsonHttpResponse(
                        404, Protocol::makeErrorResponse(Protocol::RetCode::kNotFound, "Unknown WebSocket endpoint"), false));
                break;
            }
            const auto auth = Crypto::verifyAccessToken(
                    mOpts.wsAccessToken, req.header("Authorization"), queryAccessToken(req.query));
            if (auth == Crypto::AuthStatus::MissingToken) {
                (void) conn->sendRawHttp(makeJsonHttpResponse(
                        401, Protocol::makeErrorResponse(Protocol::RetCode::kUnauthorized, "Missing access token"), false));
                break;
            }
            if (auth == Crypto::AuthStatus::InvalidToken) {
                (void) conn->sendRawHttp(makeJsonHttpResponse(
                        403, Protocol::makeErrorResponse(Protocol::RetCode::kForbidden, "Invalid access token"), false));
                break;
            }

            if (!conn->sendRawHttp(makeWebSocketAcceptResponse(req.header("Sec-WebSocket-Key")))) {
                break;
            }
            serveWebSocketLoop(conn, *roleOpt, carryBuffer);
            break;
        }

        if (mOpts.mode == ServerServiceMode::WsOnly) {
            HeaderMap hdrs{{"Upgrade", "websocket"}, {"Connection", "close"}};
            (void) conn->sendRawHttp(serializeHttpResponse(426, hdrs, "Upgrade Required"));
            break;
        }

        const bool keepAlive = !connectionWantsClose(req);

        // Capability-protected `/files/<token>` endpoint for `enableLocalFile2Url`
        if (req.method == "GET" && req.path.starts_with("/files/") && tryServeRegisteredFile(conn, req.path, keepAlive)) {
            if (!keepAlive) {
                break;
            }
            continue;
        }

        if (req.method != "GET" && req.method != "POST") {
            (void) conn->sendRawHttp(makeJsonHttpResponse(
                    405, Protocol::makeErrorResponse(Protocol::RetCode::kBadRequest, "Method not allowed"), false));
            break;
        }

        const auto auth = Crypto::verifyAccessToken(
                mOpts.httpAccessToken, req.header("Authorization"), queryAccessToken(req.query));
        if (auth == Crypto::AuthStatus::MissingToken) {
            (void) conn->sendRawHttp(makeJsonHttpResponse(
                    401, Protocol::makeErrorResponse(Protocol::RetCode::kUnauthorized, "Missing access token"), keepAlive));
            if (!keepAlive) break;
            continue;
        }
        if (auth == Crypto::AuthStatus::InvalidToken) {
            (void) conn->sendRawHttp(makeJsonHttpResponse(
                    403, Protocol::makeErrorResponse(Protocol::RetCode::kForbidden, "Invalid access token"), keepAlive));
            if (!keepAlive) break;
            continue;
        }

        const auto                    params = extractOneBotHttpParams(req);
        std::optional<nlohmann::json> echo;
        if (params.is_object() && params.contains("echo")) {
            echo = params["echo"];
        }

        const auto respJson   = mRouter.dispatch(req.path, params, echo);
        const int  retcode    = respJson.value("retcode", 0);
        const int  httpStatus = (retcode == Protocol::RetCode::kNotFound) ? 404 : 200;

        HeaderMap respHeaders{
                {"Content-Type", "application/json; charset=utf-8"},
                {"Connection", keepAlive ? "keep-alive" : "close"},
                {"Server", "CloverOneBot11"},
        };
        if (mOpts.enableCors) {
            respHeaders["Access-Control-Allow-Origin"] = "*";
        }
        if (!conn->sendRawHttp(serializeHttpResponse(httpStatus, respHeaders, respJson.dump()))) {
            break;
        }
        if (!keepAlive) {
            break;
        }
    }

    conn->close();
}

void HttpServer::serveWebSocketLoop(const std::shared_ptr<ClientConnection>& conn,
                                    const Ws::Role                           role,
                                    std::string&                             carryBuffer) {
    conn->isWebSocket.store(true, std::memory_order_release);
    const bool pushesEvents = (role == Ws::Role::Universal || role == Ws::Role::Event);
    const bool acceptsApi   = (role == Ws::Role::Universal || role == Ws::Role::Api);

    if (pushesEvents) {
        const auto connectEvt = Protocol::makeLifecycleEvent(mRouter.currentSelfId(), "connect");
        if (!conn->sendWsText(connectEvt.dump())) {
            return;
        }
        conn->receivesEvents.store(true, std::memory_order_release);
    }

    while (mRunning.load(std::memory_order_acquire) && !conn->closed.load(std::memory_order_acquire)) {
        const auto outcome = readWebSocketMessage(conn->socket, carryBuffer, false, 1000);
        if (outcome.status == WsReadStatus::Timeout) {
            continue;
        }
        if (outcome.status != WsReadStatus::Message || !outcome.message) {
            break;
        }
        if (!acceptsApi) {
            continue;
        }
        std::weak_ptr<ClientConnection> weakConn = conn;
        mRouter.dispatchWsPayloadAsync(
                std::move(outcome.message->payload), [weakConn](nlohmann::json resp) {
                    if (const auto locked = weakConn.lock()) {
                        if (!locked->sendWsText(resp.dump())) {
                            locked->close();
                        }
                    }
                });
    }

    conn->receivesEvents.store(false, std::memory_order_release);
}

} // namespace CloverOneBot11::Transport
