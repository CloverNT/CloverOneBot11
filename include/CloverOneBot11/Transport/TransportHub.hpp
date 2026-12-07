#pragma once

#include <CloverNT/API/Events/NtEvents.hpp>
#include <CloverNT/API/Logger.hpp>
#include <CloverOneBot11/Config.hpp>
#include <CloverOneBot11/Protocol/ActionRouter.hpp>
#include <CloverOneBot11/Transport/FileUrlRegistry.hpp>
#include <CloverOneBot11/Transport/HttpServer.hpp>
#include <CloverOneBot11/Transport/HttpWebhookClient.hpp>
#include <CloverOneBot11/Transport/ReverseWsClient.hpp>

#include <nlohmann/json.hpp>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <variant>
#include <vector>

namespace CloverOneBot11::Transport {

class TransportHub {
public:
    explicit TransportHub(PluginSettings settings, CloverNT::Logger* logger = nullptr);
    ~TransportHub();

    TransportHub(const TransportHub&)            = delete;
    TransportHub& operator=(const TransportHub&) = delete;

    [[nodiscard]] bool start();
    void               stop() noexcept;

    [[nodiscard]] auto router() noexcept -> Protocol::ActionRouter& {
        return mRouter;
    }
    [[nodiscard]] auto router() const noexcept -> const Protocol::ActionRouter& {
        return mRouter;
    }

    [[nodiscard]] auto settings() const noexcept -> const PluginSettings& {
        return mSettings;
    }

    [[nodiscard]] auto fileRegistry() noexcept -> FileUrlRegistry& {
        return mFileRegistry;
    }

    /**
     * Bound port of the first active HTTP listener (or 0 if none).
     */
    [[nodiscard]] auto httpBoundPort() const noexcept -> std::uint16_t;

    /**
     * Bound port of the first active Forward WebSocket listener (or 0 if none).
     */
    [[nodiscard]] auto wsBoundPort() const noexcept -> std::uint16_t;

    [[nodiscard]] auto allHttpBoundPorts() const -> std::vector<std::uint16_t>;
    [[nodiscard]] auto allWsBoundPorts() const -> std::vector<std::uint16_t>;

    void notePacketReceived() noexcept {
        mPacketsReceived.fetch_add(1, std::memory_order_relaxed);
    }
    void notePacketSent() noexcept {
        mPacketsSent.fetch_add(1, std::memory_order_relaxed);
    }
    [[nodiscard]] auto packetCounters() const noexcept -> std::pair<std::uint64_t, std::uint64_t> {
        return {mPacketsReceived.load(std::memory_order_relaxed), mPacketsSent.load(std::memory_order_relaxed)};
    }


    void publishEvent(nlohmann::json eventJson);

    void publishFriendFileUpload(CloverNT::Event::FriendFileUploadEvent ev, std::int64_t selfId);

private:
    struct PendingFriendFileEvent {
        CloverNT::Event::FriendFileUploadEvent ev;
        std::int64_t                           selfId{};
    };

    using EventJob = std::variant<nlohmann::json, PendingFriendFileEvent>;

    void eventWorkerLoop();
    void dispatchEventNow(const nlohmann::json& eventJson);
    void heartbeatLoop(const std::stop_token& stopToken);

    PluginSettings         mSettings;
    CloverNT::Logger*      mLogger{nullptr};
    FileUrlRegistry        mFileRegistry;
    Protocol::ActionRouter mRouter;

    std::vector<std::unique_ptr<HttpServer>>      mServers;
    std::unique_ptr<HttpWebhookClient>            mWebhookClient;
    std::vector<std::unique_ptr<ReverseWsClient>> mReverseClients;

    std::atomic<std::uint64_t> mPacketsReceived{0};
    std::atomic<std::uint64_t> mPacketsSent{0};
    std::atomic<bool>          mStarted{false};

    std::mutex              mEventMutex;
    std::condition_variable mEventCv;
    std::deque<EventJob>    mEventQueue;
    bool                    mEventStopping{false};
    std::jthread            mEventThread;

    std::mutex                  mHbMutex;
    std::condition_variable_any mHbCv;
    std::jthread                mHeartbeatThread;
};

} // namespace CloverOneBot11::Transport
