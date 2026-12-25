#pragma once

#include <CloverNT/API/CloverNT.hpp>
#include <CloverNT/API/Storage/SqliteDatabase.hpp>
#include <CloverOneBot11/Config.hpp>
#include <CloverOneBot11/Transport/TransportHub.hpp>

#include <atomic>
#include <condition_variable>
#include <filesystem>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace CloverOneBot11 {

class OneBot11Plugin final : public CloverNT::Plugin::PluginBase {
public:
    OneBot11Plugin() = default;
    ~OneBot11Plugin() noexcept;

    [[nodiscard]] bool load();
    [[nodiscard]] bool unload();

private:
    struct RuntimeState {
        std::shared_ptr<CloverNT::Logger>                  logger;
        std::shared_ptr<CloverNT::Storage::SqliteDatabase> messageDb;
        mutable std::mutex                                 hubMutex;
        std::unique_ptr<Transport::TransportHub>           hub;
        std::vector<CloverNT::Event::ScopedSubscription> subscriptions;
        std::vector<CloverNT::Bridge::ScopedHandle>      bridgeHandles;
        PluginSettings                                   settings{};
        std::filesystem::path                            cfgPath;
        std::atomic<bool>                                hubStarted{false};
        std::atomic<std::int64_t>                        cachedSelfId{0};

        std::mutex                  reloadMutex;
        std::condition_variable_any reloadCv;
        bool                        reloadPending{false};
        std::int32_t                reloadDelayMs{0};
        std::jthread                reloadWorker;
    };

    void attachHubHooks(Transport::TransportHub& hub);
    bool ensureHubStarted();
    void scheduleReload(std::int32_t delayMs);
    void reloadLoop(const std::stop_token& stopToken);
    void subscribeCoreEvents();
    void exposeBridgeEndpoints();

    std::unique_ptr<RuntimeState> mState;
};

} // namespace CloverOneBot11
