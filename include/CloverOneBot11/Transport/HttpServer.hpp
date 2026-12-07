#pragma once

#include <CloverNT/API/Logger.hpp>
#include <CloverOneBot11/Protocol/ActionRouter.hpp>
#include <CloverOneBot11/Transport/FileUrlRegistry.hpp>
#include <CloverOneBot11/Transport/Socket.hpp>

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace CloverOneBot11::Transport {

namespace Ws {
    enum class Role : std::uint8_t {
        Universal,
        Api,
        Event,
    };

    [[nodiscard]] constexpr auto roleHeaderValue(const Role role) noexcept -> std::string_view {
        switch (role) {
        case Role::Universal:
            return "Universal";
        case Role::Api:
            return "API";
        case Role::Event:
            return "Event";
        }
        return "Universal";
    }

    [[nodiscard]] inline auto parseRole(const std::string_view roleStr) noexcept -> Role {
        if (roleStr == "api" || roleStr == "API") {
            return Role::Api;
        }
        if (roleStr == "event" || roleStr == "Event") {
            return Role::Event;
        }
        return Role::Universal;
    }
} // namespace Ws

enum class ServerServiceMode : std::uint8_t {
    HttpOnly,
    WsOnly,
    CombinedHttpAndWs,
};

struct HttpServerOptions {
    std::string             host{"127.0.0.1"};
    std::uint16_t           port{3000};
    ServerServiceMode       mode{ServerServiceMode::CombinedHttpAndWs};
    std::optional<Ws::Role> fixedWsRole; // If set on WsOnly endpoint, overrides root `/` role
    std::string             httpAccessToken;
    std::string             wsAccessToken;
    bool                    enableCors{true};
    std::int64_t            wsHeartIntervalMs{60000};
    FileUrlRegistry*        fileRegistry{nullptr};
};

class HttpServer {
public:
    HttpServer(HttpServerOptions opts, Protocol::ActionRouter& router, CloverNT::Logger* logger = nullptr);
    ~HttpServer();

    HttpServer(const HttpServer&)            = delete;
    HttpServer& operator=(const HttpServer&) = delete;

    [[nodiscard]] bool start();
    void               stop() noexcept;

    [[nodiscard]] auto boundPort() const noexcept -> std::uint16_t {
        return mBoundPort.load(std::memory_order_acquire);
    }

    [[nodiscard]] auto options() const noexcept -> const HttpServerOptions& {
        return mOpts;
    }

    void broadcastEvent(std::string_view jsonText);

private:
    struct ClientConnection;

    void acceptLoop(const std::stop_token& stopToken);
    void serveConnection(std::shared_ptr<ClientConnection> conn);
    bool tryServeRegisteredFile(const std::shared_ptr<ClientConnection>& conn, std::string_view path, bool keepAlive);
    void serveWebSocketLoop(const std::shared_ptr<ClientConnection>& conn, Ws::Role role, std::string& carryBuffer);

    HttpServerOptions       mOpts;
    Protocol::ActionRouter& mRouter;
    CloverNT::Logger*       mLogger{nullptr};

    TcpSocket                  mListener;
    std::atomic<std::uint16_t> mBoundPort{0};
    std::atomic<bool>          mRunning{false};
    std::jthread               mAcceptThread;

    std::mutex                                     mClientsMutex;
    std::vector<std::shared_ptr<ClientConnection>> mActiveConnections;
    std::vector<std::jthread>                      mClientThreads;
};

} // namespace CloverOneBot11::Transport
