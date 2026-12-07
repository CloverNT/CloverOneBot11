#pragma once

#include <CloverNT/API/Logger.hpp>
#include <CloverOneBot11/Protocol/ActionRouter.hpp>
#include <CloverOneBot11/Transport/HttpServer.hpp>
#include <CloverOneBot11/Transport/Socket.hpp>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>

namespace CloverOneBot11::Transport {

struct ReverseWsOptions {
    std::string  url;
    Ws::Role     role{Ws::Role::Universal};
    std::string  accessToken;
    std::int64_t heartIntervalMs{60000};
    std::int32_t reconnectIntervalMs{3000};
};

class ReverseWsClient {
public:
    ReverseWsClient(ReverseWsOptions opts, Protocol::ActionRouter& router, CloverNT::Logger* logger = nullptr);
    ~ReverseWsClient();

    ReverseWsClient(const ReverseWsClient&)            = delete;
    ReverseWsClient& operator=(const ReverseWsClient&) = delete;

    void start();
    void stop() noexcept;

    [[nodiscard]] bool isConnected() const noexcept {
        return mConnected.load(std::memory_order_acquire);
    }

    [[nodiscard]] auto options() const noexcept -> const ReverseWsOptions& {
        return mOpts;
    }

    void sendEvent(std::string_view jsonText);

private:
    struct ActiveSession;

    void connectionLoop(const std::stop_token& stopToken);
    bool runSingleSession(const std::stop_token& stopToken);

    ReverseWsOptions        mOpts;
    Protocol::ActionRouter& mRouter;
    CloverNT::Logger*       mLogger{nullptr};

    std::mutex                     mSessionMutex;
    std::shared_ptr<ActiveSession> mSession;
    std::atomic<bool>              mConnected{false};
    std::atomic<bool>              mRunning{false};

    std::mutex                  mReconnectMutex;
    std::condition_variable_any mReconnectCv;
    std::jthread                mThread;
};

} // namespace CloverOneBot11::Transport
