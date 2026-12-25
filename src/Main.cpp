#include <CloverNT/API/Events/BuiltInEvents.hpp>
#include <CloverNT/API/Nt.hpp>
#include <CloverNT/API/Plugin/RegisterHelper.hpp>
#include <CloverOneBot11/Plugin.hpp>
#include <CloverOneBot11/Protocol/EventSerializer.hpp>

#include <atomic>
#include <chrono>
#include <string>
#include <vector>

#if defined(_WIN32)
    #include <windows.h>
#endif

namespace CloverOneBot11 {
namespace {

    std::atomic<bool> gProcessTerminating{false};

} // namespace

OneBot11Plugin::~OneBot11Plugin() noexcept {
    if (gProcessTerminating.load(std::memory_order_acquire)) {
        (void) mState.release();
        return;
    }
    (void) unload();
}

void OneBot11Plugin::attachHubHooks(Transport::TransportHub& hub) {
    Transport::TransportHub* hubPtr = &hub;
    hub.router().setRuntimeHooks(Protocol::RuntimeHooks{
            .getPacketCounters = [hubPtr] { return hubPtr->packetCounters(); },
            .getConfig =
                    [this]() -> PluginSettings {
                        if (!mState) {
                            return makeDefaultPluginSettings();
                        }
                        std::lock_guard lock(mState->hubMutex);
                        return mState->settings;
                    },
            .setConfig =
                    [this](const PluginSettings& next) {
                        if (!mState) {
                            return;
                        }
                        PluginSettings normalized = next;
                        normalizePluginSettings(normalized);
                        {
                            std::lock_guard lock(mState->hubMutex);
                            if (!mState->cfgPath.empty()) {
                                (void) savePluginSettingsToFile(mState->cfgPath, normalized);
                            }
                            mState->settings = normalized;
                        }
                        if (mState->logger) {
                            mState->logger->setMinLevel(normalized.debug ? CloverNT::LogLevel::Debug
                                                                         : CloverNT::LogLevel::Info);
                        }
                        scheduleReload(50);
                    },
            .requestRestart = [this](const std::int32_t delayMs) { scheduleReload(delayMs); },
    });
}

bool OneBot11Plugin::load() {
    mState         = std::make_unique<RuntimeState>();
    mState->logger = CloverNT::LoggerRegistry::getInstance().getOrCreate(name());

    mState->settings = loadPluginSettings(name(), &mState->cfgPath);

    if (mState->settings.debug && mState->logger) {
        mState->logger->setMinLevel(CloverNT::LogLevel::Debug);
    }

    if (!mState->settings.enable || !mState->settings.ob11.enable) {
        if (mState->logger) {
            mState->logger->info("Adapter disabled (config=\"{}\")", mState->cfgPath.string());
            mState->logger->flush();
        }
        return true;
    }

    if (auto dbRes = sqlite("message_index.db")) {
        mState->messageDb = std::move(*dbRes);
    } else if (mState->logger) {
        mState->logger->warn("Failed to open message_index.db ({}); falling back to in-memory message ID cache",
                             dbRes.error().message);
    }

    mState->hub = std::make_unique<Transport::TransportHub>(mState->settings, mState->logger.get());
    mState->hub->router().attachMessageIdDatabase(mState->messageDb);
    attachHubHooks(*mState->hub);

    bool alreadyReady = false;
    try {
        alreadyReady  = CloverNT::Nt::Client().isReady();
        const auto st = CloverNT::Nt::Client().system().getStatus();
        if (st.selfUin > 0) {
            mState->cachedSelfId.store(st.selfUin, std::memory_order_release);
            mState->hub->router().setSelfIdHint(st.selfUin);
        }
    } catch (...) {}

    mState->reloadWorker = std::jthread([this](const std::stop_token& st) { reloadLoop(st); });

    subscribeCoreEvents();
    exposeBridgeEndpoints();

    if (alreadyReady) {
        if (!ensureHubStarted()) {
            (void) unload();
            return false;
        }
    } else if (mState->logger) {
        mState->logger->info("Adapter armed; waiting for QQNT session Ready before opening transports (config=\"{}\")",
                             mState->cfgPath.string());
    }
    return true;
}

bool OneBot11Plugin::ensureHubStarted() {
    if (!mState) {
        return false;
    }
    std::lock_guard lock(mState->hubMutex);
    if (!mState->hub) {
        return false;
    }
    if (mState->hubStarted.load(std::memory_order_acquire)) {
        return true;
    }
    if (!mState->hub->start()) {
        if (mState->logger) {
            mState->logger->error("Adapter startup failed (config=\"{}\")", mState->cfgPath.string());
            mState->logger->flush();
        }
        return false;
    }
    mState->hubStarted.store(true, std::memory_order_release);
    if (mState->logger) {
        mState->logger->info(
                "Adapter started (httpPort={}, wsPort={}, format={}, endpoints={}, config=\"{}\")",
                mState->hub->httpBoundPort(),
                mState->hub->wsBoundPort(),
                mState->settings.ob11.messagePostFormat,
                mState->settings.ob11.connect.size(),
                mState->cfgPath.string());
    }
    return true;
}

void OneBot11Plugin::scheduleReload(const std::int32_t delayMs) {
    if (!mState) {
        return;
    }
    {
        std::lock_guard lock(mState->reloadMutex);
        mState->reloadPending = true;
        mState->reloadDelayMs = std::max(0, delayMs);
    }
    mState->reloadCv.notify_one();
}

void OneBot11Plugin::reloadLoop(const std::stop_token& stopToken) {
    while (!stopToken.stop_requested()) {
        std::int32_t delayMs = 0;
        {
            std::unique_lock lock(mState->reloadMutex);
            mState->reloadCv.wait(lock, stopToken, [this] { return mState->reloadPending; });
            if (stopToken.stop_requested()) {
                return;
            }
            mState->reloadPending = false;
            delayMs               = mState->reloadDelayMs;
        }
        if (delayMs > 0) {
            std::unique_lock lock(mState->reloadMutex);
            (void) mState->reloadCv.wait_for(lock, stopToken, std::chrono::milliseconds(delayMs), [] { return false; });
            if (stopToken.stop_requested()) {
                return;
            }
        }

        std::lock_guard hubLock(mState->hubMutex);
        const bool      wasStarted = mState->hubStarted.exchange(false, std::memory_order_acq_rel);
        if (mState->hub) {
            mState->hub->stop();
            mState->hub.reset();
        }

        if (!mState->cfgPath.empty()) {
            mState->settings = loadPluginSettings(name(), nullptr);
        }

        if (!mState->settings.enable || !mState->settings.ob11.enable) {
            if (mState->logger) {
                mState->logger->info("Adapter stopped via live config update.");
            }
            continue;
        }

        mState->hub = std::make_unique<Transport::TransportHub>(mState->settings, mState->logger.get());
        mState->hub->router().attachMessageIdDatabase(mState->messageDb);
        attachHubHooks(*mState->hub);
        if (const auto sid = mState->cachedSelfId.load(std::memory_order_acquire); sid > 0) {
            mState->hub->router().setSelfIdHint(sid);
        }

        bool shouldStart = wasStarted;
        if (!shouldStart) {
            try {
                shouldStart = CloverNT::Nt::Client().isReady();
            } catch (...) {}
        }
        if (shouldStart && mState->hub->start()) {
            mState->hubStarted.store(true, std::memory_order_release);
            if (mState->logger) {
                mState->logger->info("Adapter restarted (httpPort={}, wsPort={}, endpoints={})",
                                     mState->hub->httpBoundPort(),
                                     mState->hub->wsBoundPort(),
                                     mState->settings.ob11.connect.size());
            }
        }
    }
}

bool OneBot11Plugin::unload() {
    if (!mState) {
        return true;
    }
    try {
        mState->bridgeHandles.clear();
        mState->subscriptions.clear();
        mState->reloadWorker.request_stop();
        mState->reloadCv.notify_all();
        if (mState->reloadWorker.joinable()) {
            mState->reloadWorker.join();
        }
        {
            std::lock_guard lock(mState->hubMutex);
            mState->hubStarted.store(false, std::memory_order_release);
            if (mState->hub) {
                mState->hub->router().attachMessageIdDatabase(nullptr);
                mState->hub->stop();
                mState->hub.reset();
            }
            if (mState->messageDb) {
                (void) mState->messageDb->close();
                mState->messageDb.reset();
            }
        }
        if (mState->logger) {
            mState->logger->info("Adapter stopped.");
            mState->logger->flush();
        }
        mState.reset();
    } catch (...) {
        (void) mState.release();
    }
    return true;
}

void OneBot11Plugin::exposeBridgeEndpoints() {
    auto addHandle = [this](CloverNT::Expected<CloverNT::Bridge::ScopedHandle>&& res) {
        if (res && mState) {
            mState->bridgeHandles.push_back(std::move(*res));
        }
    };

    addHandle(bridge().handle(
            "getSupportedActions",
            [this]() -> std::vector<std::string> {
                if (!mState) {
                    return {};
                }
                std::lock_guard lock(mState->hubMutex);
                return mState->hub ? mState->hub->router().supportedActions() : std::vector<std::string>{};
            },
            CloverNT::Bridge::HandleOptions{.visibility = CloverNT::Bridge::Visibility::Public, .overwrite = true}));

    addHandle(bridge().handle(
            "dispatchJson",
            [this](const std::string& requestJson) -> std::string {
                if (!mState) {
                    return R"({"status":"failed","retcode":1200,"data":null,"message":"Adapter not running","wording":"Adapter not running"})";
                }
                std::lock_guard lock(mState->hubMutex);
                if (!mState->hub) {
                    return R"({"status":"failed","retcode":1200,"data":null,"message":"Adapter not running","wording":"Adapter not running"})";
                }
                return mState->hub->router().dispatchWsPayload(requestJson).dump();
            },
            CloverNT::Bridge::HandleOptions{.visibility = CloverNT::Bridge::Visibility::Public, .overwrite = true}));

    addHandle(bridge().handle(
            "getConfigJson",
            [this]() -> std::string {
                if (!mState) {
                    return settingsToJson(makeDefaultPluginSettings(), true).dump();
                }
                std::lock_guard lock(mState->hubMutex);
                return settingsToJson(mState->settings, true).dump();
            },
            CloverNT::Bridge::HandleOptions{.visibility = CloverNT::Bridge::Visibility::Public, .overwrite = true}));
}

void OneBot11Plugin::subscribeCoreEvents() {
    auto addSub = [this](CloverNT::Expected<CloverNT::Event::ScopedSubscription>&& res) {
        if (res && mState) {
            mState->subscriptions.push_back(std::move(*res));
        }
    };

    auto withHub = [this](auto&& fn) {
        if (!mState) {
            return;
        }
        std::lock_guard lock(mState->hubMutex);
        if (mState->hub) {
            fn(*mState->hub, mState->settings);
        }
    };

    addSub(events().monitor<CloverNT::Event::Events::Ready>([this](const CloverNT::Event::ReadyEvent& ev) {
        if (!mState) {
            return;
        }
        mState->cachedSelfId.store(ev.uin, std::memory_order_release);
        {
            std::lock_guard lock(mState->hubMutex);
            if (mState->hub) {
                mState->hub->router().setSelfIdHint(ev.uin);
            }
        }
        if (mState->logger) {
            mState->logger->info("Session bound (uin={}, mode={})", ev.uin, ev.runtimeMode);
        }
        (void) ensureHubStarted();
    }));

    addSub(events().monitor<CloverNT::Event::Events::PacketRecv>([withHub](const CloverNT::Nt::Packet&) {
        withHub([](Transport::TransportHub& hub, const PluginSettings&) { hub.notePacketReceived(); });
    }));

    addSub(events().monitor<CloverNT::Event::Events::PacketSend>([withHub](const CloverNT::Nt::Packet&) {
        withHub([](Transport::TransportHub& hub, const PluginSettings&) { hub.notePacketSent(); });
    }));

    addSub(events().monitor<CloverNT::Event::Events::Message>([withHub](const CloverNT::Event::MessageEvent& ev) {
        withHub([&ev](Transport::TransportHub& hub, const PluginSettings&) {
            const auto msgId = hub.router().recordMessage(ev);
            hub.publishEvent(Protocol::serializeMessageEvent(ev,
                                                             hub.router().currentSelfId(),
                                                             hub.router().arrayMessageFormat(),
                                                             false,
                                                             hub.router().mediaFormatOptions(),
                                                             &hub.router().messageIds(),
                                                             msgId));
        });
    }));

    addSub(events().monitor<CloverNT::Event::Events::MessageSent>([withHub](const CloverNT::Event::MessageEvent& ev) {
        withHub([&ev](Transport::TransportHub& hub, const PluginSettings& cfg) {
            const auto msgId = hub.router().recordMessage(ev);
            if (cfg.ob11.reportSelfMessage) {
                hub.publishEvent(Protocol::serializeMessageEvent(ev,
                                                                 hub.router().currentSelfId(),
                                                                 hub.router().arrayMessageFormat(),
                                                                 true,
                                                                 hub.router().mediaFormatOptions(),
                                                                 &hub.router().messageIds(),
                                                                 msgId));
            }
        });
    }));

    addSub(events().monitor<CloverNT::Event::Events::MessageRecalled>(
            [withHub](const CloverNT::Event::MessageRecalledEvent& ev) {
                withHub([&ev](Transport::TransportHub& hub, const PluginSettings&) {
                    const auto msgId = hub.router().messageIds().resolveMessageId(ev.chatType,
                                                                                  ev.peerUid,
                                                                                  ev.groupId,
                                                                                  ev.msgId,
                                                                                  ev.msgSeq,
                                                                                  0,
                                                                                  ev.senderUin,
                                                                                  ev.senderUid,
                                                                                  ev.timestamp);
                    hub.publishEvent(Protocol::serializeMessageRecalled(ev, hub.router().currentSelfId(), msgId));
                });
            }));

    addSub(events().monitor<CloverNT::Event::Events::GroupFileUpload>(
            [withHub](const CloverNT::Event::GroupFileUploadEvent& ev) {
                withHub([&ev](Transport::TransportHub& hub, const PluginSettings&) {
                    hub.publishEvent(Protocol::serializeGroupFileUpload(ev, hub.router().currentSelfId()));
                });
            }));

    addSub(events().monitor<CloverNT::Event::Events::FriendFileUpload>(
            [withHub](const CloverNT::Event::FriendFileUploadEvent& ev) {
                withHub([&ev](Transport::TransportHub& hub, const PluginSettings&) {
                    hub.publishFriendFileUpload(ev, hub.router().currentSelfId());
                });
            }));

    addSub(events().monitor<CloverNT::Event::Events::GroupAdminChange>(
            [withHub](const CloverNT::Event::GroupAdminChangeEvent& ev) {
                withHub([&ev](Transport::TransportHub& hub, const PluginSettings&) {
                    hub.publishEvent(Protocol::serializeGroupAdminChange(ev, hub.router().currentSelfId()));
                });
            }));

    addSub(events().monitor<CloverNT::Event::Events::GroupMemberDecrease>(
            [withHub](const CloverNT::Event::GroupMemberDecreaseEvent& ev) {
                withHub([&ev](Transport::TransportHub& hub, const PluginSettings&) {
                    hub.publishEvent(Protocol::serializeGroupMemberDecrease(ev, hub.router().currentSelfId()));
                });
            }));

    addSub(events().monitor<CloverNT::Event::Events::GroupDisband>(
            [withHub](const CloverNT::Event::GroupDisbandEvent& ev) {
                withHub([&ev](Transport::TransportHub& hub, const PluginSettings&) {
                    hub.publishEvent(Protocol::serializeGroupDisband(ev, hub.router().currentSelfId()));
                });
            }));

    addSub(events().monitor<CloverNT::Event::Events::GroupMemberIncrease>(
            [withHub](const CloverNT::Event::GroupMemberIncreaseEvent& ev) {
                withHub([&ev](Transport::TransportHub& hub, const PluginSettings&) {
                    hub.publishEvent(Protocol::serializeGroupMemberIncrease(ev, hub.router().currentSelfId()));
                });
            }));

    addSub(events().monitor<CloverNT::Event::Events::GroupMute>(
            [withHub](const CloverNT::Event::GroupMuteEvent& ev) {
                withHub([&ev](Transport::TransportHub& hub, const PluginSettings&) {
                    hub.publishEvent(Protocol::serializeGroupMute(ev, hub.router().currentSelfId()));
                });
            }));

    addSub(events().monitor<CloverNT::Event::Events::GroupWholeMute>(
            [withHub](const CloverNT::Event::GroupWholeMuteEvent& ev) {
                withHub([&ev](Transport::TransportHub& hub, const PluginSettings&) {
                    hub.publishEvent(Protocol::serializeGroupWholeMute(ev, hub.router().currentSelfId()));
                });
            }));

    addSub(events().monitor<CloverNT::Event::Events::FriendAdd>(
            [withHub](const CloverNT::Event::FriendAddEvent& ev) {
                withHub([&ev](Transport::TransportHub& hub, const PluginSettings&) {
                    hub.publishEvent(Protocol::serializeFriendAdd(ev, hub.router().currentSelfId()));
                });
            }));

    addSub(events().monitor<CloverNT::Event::Events::FriendDelete>(
            [withHub](const CloverNT::Event::FriendDeleteEvent& ev) {
                withHub([&ev](Transport::TransportHub& hub, const PluginSettings&) {
                    hub.publishEvent(Protocol::serializeFriendDelete(ev, hub.router().currentSelfId()));
                });
            }));

    addSub(events().monitor<CloverNT::Event::Events::GroupPoke>(
            [withHub](const CloverNT::Event::GroupPokeEvent& ev) {
                withHub([&ev](Transport::TransportHub& hub, const PluginSettings&) {
                    hub.publishEvent(Protocol::serializeGroupPoke(ev, hub.router().currentSelfId()));
                });
            }));

    addSub(events().monitor<CloverNT::Event::Events::FriendPoke>(
            [withHub](const CloverNT::Event::FriendPokeEvent& ev) {
                withHub([&ev](Transport::TransportHub& hub, const PluginSettings&) {
                    hub.publishEvent(Protocol::serializeFriendPoke(ev, hub.router().currentSelfId()));
                });
            }));

    addSub(events().monitor<CloverNT::Event::Events::GroupLuckyKing>(
            [withHub](const CloverNT::Event::GroupLuckyKingEvent& ev) {
                withHub([&ev](Transport::TransportHub& hub, const PluginSettings&) {
                    hub.publishEvent(Protocol::serializeGroupLuckyKing(ev, hub.router().currentSelfId()));
                });
            }));

    addSub(events().monitor<CloverNT::Event::Events::GroupHonorChange>(
            [withHub](const CloverNT::Event::GroupHonorChangeEvent& ev) {
                withHub([&ev](Transport::TransportHub& hub, const PluginSettings&) {
                    hub.publishEvent(Protocol::serializeGroupHonorChange(ev, hub.router().currentSelfId()));
                });
            }));

    addSub(events().monitor<CloverNT::Event::Events::GroupNameChange>(
            [withHub](const CloverNT::Event::GroupNameChangeEvent& ev) {
                withHub([&ev](Transport::TransportHub& hub, const PluginSettings&) {
                    hub.publishEvent(Protocol::serializeGroupNameChange(ev, hub.router().currentSelfId()));
                });
            }));

    addSub(events().monitor<CloverNT::Event::Events::GroupTitleChange>(
            [withHub](const CloverNT::Event::GroupTitleChangeEvent& ev) {
                withHub([&ev](Transport::TransportHub& hub, const PluginSettings&) {
                    hub.publishEvent(Protocol::serializeGroupTitleChange(ev, hub.router().currentSelfId()));
                });
            }));

    addSub(events().monitor<CloverNT::Event::Events::GroupCardChange>(
            [withHub](const CloverNT::Event::GroupCardChangeEvent& ev) {
                withHub([&ev](Transport::TransportHub& hub, const PluginSettings&) {
                    hub.publishEvent(Protocol::serializeGroupCardChange(ev, hub.router().currentSelfId()));
                });
            }));

    addSub(events().monitor<CloverNT::Event::Events::GroupEssenceChange>(
            [withHub](const CloverNT::Event::GroupEssenceChangeEvent& ev) {
                withHub([&ev](Transport::TransportHub& hub, const PluginSettings&) {
                    std::int32_t msgId = 0;
                    if (ev.groupId > 0 && ev.msgSeq > 0) {
                        if (const auto hit = hub.router().messageIds().lookupBySeq(
                                    static_cast<std::int32_t>(CloverNT::Nt::ChatType::Group),
                                    std::to_string(ev.groupId),
                                    ev.msgSeq)) {
                            msgId = hit->messageId;
                        }
                    }
                    hub.publishEvent(Protocol::serializeGroupEssenceChange(ev, hub.router().currentSelfId(), msgId));
                });
            }));

    addSub(events().monitor<CloverNT::Event::Events::GroupReaction>(
            [withHub](const CloverNT::Event::GroupReactionEvent& ev) {
                withHub([&ev](Transport::TransportHub& hub, const PluginSettings&) {
                    const auto msgId = hub.router().messageIds().resolveMessageId(
                            static_cast<std::int32_t>(CloverNT::Nt::ChatType::Group),
                            std::to_string(ev.groupId),
                            ev.groupId,
                            ev.msgId,
                            ev.msgSeq,
                            0,
                            0,
                            {},
                            ev.timestamp);
                    hub.publishEvent(Protocol::serializeGroupReaction(ev, hub.router().currentSelfId(), msgId));
                });
            }));

    addSub(events().monitor<CloverNT::Event::Events::FriendTyping>(
            [withHub](const CloverNT::Event::FriendTypingEvent& ev) {
                withHub([&ev](Transport::TransportHub& hub, const PluginSettings&) {
                    hub.publishEvent(Protocol::serializeFriendTyping(ev, hub.router().currentSelfId()));
                });
            }));

    addSub(events().monitor<CloverNT::Event::Events::ProfileLike>(
            [withHub](const CloverNT::Event::ProfileLikeEvent& ev) {
                withHub([&ev](Transport::TransportHub& hub, const PluginSettings&) {
                    hub.publishEvent(Protocol::serializeProfileLike(ev, hub.router().currentSelfId()));
                });
            }));

    addSub(events().monitor<CloverNT::Event::Events::KickedOffline>(
            [withHub](const CloverNT::Event::KickedOfflineEvent& ev) {
                withHub([&ev](Transport::TransportHub& hub, const PluginSettings&) {
                    hub.publishEvent(Protocol::serializeBotOffline(
                            hub.router().currentSelfId(), ev.tipsTitle, ev.tipsContent));
                });
            }));

    addSub(events().monitor<CloverNT::Event::Events::LoginDisconnected>(
            [withHub](const CloverNT::Event::LoginDisconnectedEvent& ev) {
                withHub([&ev](Transport::TransportHub& hub, const PluginSettings&) {
                    hub.publishEvent(
                            Protocol::serializeBotOffline(hub.router().currentSelfId(), "disconnected", ev.message));
                });
            }));

    addSub(events().monitor<CloverNT::Event::Events::FriendRequest>(
            [withHub](const CloverNT::Nt::FriendRequestInfo& ev) {
                withHub([&ev](Transport::TransportHub& hub, const PluginSettings&) {
                    hub.publishEvent(Protocol::serializeFriendRequest(ev, hub.router().currentSelfId()));
                });
            }));

    addSub(events().monitor<CloverNT::Event::Events::GroupRequest>(
            [withHub](const CloverNT::Nt::GroupRequestInfo& ev) {
                withHub([&ev](Transport::TransportHub& hub, const PluginSettings&) {
                    hub.publishEvent(Protocol::serializeGroupRequest(ev, hub.router().currentSelfId()));
                });
            }));
}

} // namespace CloverOneBot11

#if defined(_WIN32)
BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID lpReserved) {
    (void) hModule;
    if (ul_reason_for_call == DLL_PROCESS_DETACH && lpReserved != nullptr) {
        CloverOneBot11::gProcessTerminating.store(true, std::memory_order_release);
    }
    return TRUE;
}
#endif

CloverNT_REGISTER_PLUGIN(CloverOneBot11::OneBot11Plugin)
