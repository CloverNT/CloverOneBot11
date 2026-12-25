#pragma once

#include <CloverNT/API/Events/NtEvents.hpp>
#include <CloverNT/Nt/Types.hpp>
#include <CloverOneBot11/Protocol/MessageConverter.hpp>

#include <nlohmann/json.hpp>

#include <cstdint>
#include <string_view>

namespace CloverOneBot11::Protocol {

[[nodiscard]] auto nowUnixSeconds() noexcept -> std::int64_t;

[[nodiscard]] auto buildStatusJson(const CloverNT::Nt::RuntimeStatusInfo& status,
                                   std::uint64_t                          packetsReceived = 0,
                                   std::uint64_t                          packetsSent     = 0) -> nlohmann::json;

[[nodiscard]] auto makeLifecycleEvent(std::int64_t selfId, std::string_view subType, std::int64_t timestamp = 0)
        -> nlohmann::json;

[[nodiscard]] auto makeHeartbeatEvent(std::int64_t                           selfId,
                                      const CloverNT::Nt::RuntimeStatusInfo& status,
                                      std::int64_t                           intervalMs,
                                      std::uint64_t                          packetsReceived = 0,
                                      std::uint64_t                          packetsSent     = 0,
                                      std::int64_t                           timestamp       = 0) -> nlohmann::json;

[[nodiscard]] auto serializeMessageEvent(const CloverNT::Event::MessageEvent& ev,
                                         std::int64_t                         fallbackSelfId,
                                         bool                                 arrayFormat,
                                         bool                                 isSelfSent        = false,
                                         const MediaFormatOptions&            mediaOpts         = {},
                                         MessageIdStore*                      idStore           = nullptr,
                                         std::int32_t                         explicitMessageId = 0) -> nlohmann::json;

// Notice Events
[[nodiscard]] auto serializeMessageRecalled(const CloverNT::Event::MessageRecalledEvent& ev,
                                            std::int64_t                                 selfId,
                                            std::int32_t                                 messageId = 0)
        -> nlohmann::json;
[[nodiscard]] auto serializeGroupFileUpload(const CloverNT::Event::GroupFileUploadEvent& ev, std::int64_t selfId)
        -> nlohmann::json;
[[nodiscard]] auto serializeFriendFileUpload(const CloverNT::Event::FriendFileUploadEvent& ev,
                                             std::int64_t                                  selfId,
                                             std::string_view resolvedUrl = {}) -> nlohmann::json;
[[nodiscard]] auto serializeGroupAdminChange(const CloverNT::Event::GroupAdminChangeEvent& ev, std::int64_t selfId)
        -> nlohmann::json;
[[nodiscard]] auto serializeGroupMemberDecrease(const CloverNT::Event::GroupMemberDecreaseEvent& ev,
                                                std::int64_t selfId) -> nlohmann::json;
[[nodiscard]] auto serializeGroupDisband(const CloverNT::Event::GroupDisbandEvent& ev, std::int64_t selfId)
        -> nlohmann::json;
[[nodiscard]] auto serializeGroupMemberIncrease(const CloverNT::Event::GroupMemberIncreaseEvent& ev,
                                                std::int64_t selfId) -> nlohmann::json;
[[nodiscard]] auto serializeGroupMute(const CloverNT::Event::GroupMuteEvent& ev, std::int64_t selfId) -> nlohmann::json;
[[nodiscard]] auto serializeGroupWholeMute(const CloverNT::Event::GroupWholeMuteEvent& ev, std::int64_t selfId)
        -> nlohmann::json;
[[nodiscard]] auto serializeFriendAdd(const CloverNT::Event::FriendAddEvent& ev, std::int64_t selfId) -> nlohmann::json;
[[nodiscard]] auto serializeFriendDelete(const CloverNT::Event::FriendDeleteEvent& ev, std::int64_t selfId)
        -> nlohmann::json;
[[nodiscard]] auto serializeGroupPoke(const CloverNT::Event::GroupPokeEvent& ev, std::int64_t selfId) -> nlohmann::json;
[[nodiscard]] auto serializeFriendPoke(const CloverNT::Event::FriendPokeEvent& ev, std::int64_t selfId)
        -> nlohmann::json;
[[nodiscard]] auto serializeGroupLuckyKing(const CloverNT::Event::GroupLuckyKingEvent& ev, std::int64_t selfId)
        -> nlohmann::json;
[[nodiscard]] auto serializeGroupHonorChange(const CloverNT::Event::GroupHonorChangeEvent& ev, std::int64_t selfId)
        -> nlohmann::json;
[[nodiscard]] auto serializeGroupNameChange(const CloverNT::Event::GroupNameChangeEvent& ev, std::int64_t selfId)
        -> nlohmann::json;
[[nodiscard]] auto serializeGroupTitleChange(const CloverNT::Event::GroupTitleChangeEvent& ev, std::int64_t selfId)
        -> nlohmann::json;
[[nodiscard]] auto serializeGroupCardChange(const CloverNT::Event::GroupCardChangeEvent& ev, std::int64_t selfId)
        -> nlohmann::json;
[[nodiscard]] auto serializeGroupEssenceChange(const CloverNT::Event::GroupEssenceChangeEvent& ev,
                                               std::int64_t                                    selfId,
                                               std::int32_t                                    messageId = 0)
        -> nlohmann::json;
[[nodiscard]] auto serializeGroupReaction(const CloverNT::Event::GroupReactionEvent& ev,
                                          std::int64_t                               selfId,
                                          std::int32_t                               messageId = 0) -> nlohmann::json;
[[nodiscard]] auto serializeFriendTyping(const CloverNT::Event::FriendTypingEvent& ev, std::int64_t selfId)
        -> nlohmann::json;
[[nodiscard]] auto serializeProfileLike(const CloverNT::Event::ProfileLikeEvent& ev, std::int64_t selfId)
        -> nlohmann::json;
[[nodiscard]] auto
serializeBotOffline(std::int64_t selfId, std::string_view tag, std::string_view message, std::int64_t timestamp = 0)
        -> nlohmann::json;

// Request Events
[[nodiscard]] auto serializeFriendRequest(const CloverNT::Nt::FriendRequestInfo& ev, std::int64_t selfId)
        -> nlohmann::json;
[[nodiscard]] auto serializeGroupRequest(const CloverNT::Nt::GroupRequestInfo& ev, std::int64_t selfId)
        -> nlohmann::json;

} // namespace CloverOneBot11::Protocol
