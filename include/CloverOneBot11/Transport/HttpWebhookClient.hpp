#pragma once

#include <CloverOneBot11/Config.hpp>
#include <CloverOneBot11/Protocol/ActionRouter.hpp>

#include <nlohmann/json.hpp>

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace CloverOneBot11::Transport {

class HttpWebhookClient {
public:
    using LogCallback = std::function<void(bool isError, std::string_view message)>;

    HttpWebhookClient(Protocol::ActionRouter&            router,
                      std::vector<ConnectEndpointConfig> endpoints,
                      std::string                        defaultAccessToken,
                      LogCallback                        logCb = {});
    ~HttpWebhookClient();

    HttpWebhookClient(const HttpWebhookClient&)            = delete;
    HttpWebhookClient& operator=(const HttpWebhookClient&) = delete;

    void start();
    void stop() noexcept;

    void postEvent(nlohmann::json eventJson, std::optional<std::size_t> targetIndex = std::nullopt);

    [[nodiscard]] auto endpoints() const noexcept -> const std::vector<ConnectEndpointConfig>& {
        return mEndpoints;
    }

private:
    struct QueuedDelivery {
        nlohmann::json             eventJson;
        std::optional<std::size_t> targetIndex;
    };

    void workerLoop();
    void deliverToEndpoint(const ConnectEndpointConfig& ep, const nlohmann::json& eventJson, std::string_view rawBody);
    void log(bool isError, std::string_view msg) const;

    Protocol::ActionRouter&            mRouter;
    std::vector<ConnectEndpointConfig> mEndpoints;
    std::string                        mDefaultAccessToken;
    LogCallback                        mLogCb;

    std::mutex                 mQueueMutex;
    std::condition_variable    mQueueCv;
    std::deque<QueuedDelivery> mQueue;
    std::atomic<bool>          mAccepting{false};
    std::atomic<bool>          mDraining{false};
    std::jthread               mWorker;
};

} // namespace CloverOneBot11::Transport
