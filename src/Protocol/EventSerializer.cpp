#include <CloverOneBot11/Protocol/CqCode.hpp>
#include <CloverOneBot11/Protocol/EventSerializer.hpp>
#include <CloverOneBot11/Protocol/JsonParams.hpp>
#include <CloverOneBot11/Protocol/MessageConverter.hpp>

#include <chrono>
#include <string>

namespace CloverOneBot11::Protocol {
namespace {

    [[nodiscard]] auto effectiveTs(const std::int64_t ts) noexcept -> std::int64_t {
        return ts > 0 ? ts : nowUnixSeconds();
    }

} // namespace

auto nowUnixSeconds() noexcept -> std::int64_t {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
            .count();
}

auto buildStatusJson(const CloverNT::Nt::RuntimeStatusInfo& status,
                     const std::uint64_t                    packetsReceived,
                     const std::uint64_t                    packetsSent) -> nlohmann::json {
    return nlohmann::json{
            {"online", status.online},
            {"good", status.good},
            {"stat",
             {
                     {"packet_received", packetsReceived},
                     {"packet_sent", packetsSent},
                     {"packet_lost", 0},
                     {"message_received", status.messagesReceived},
                     {"message_sent", status.messagesSent},
                     {"disconnect_times", 0},
                     {"lost_times", 0},
                     {"last_message_time", status.lastMessageTime},
                     {"uptime_ms", status.uptimeMs},
             }},
    };
}

auto makeLifecycleEvent(const std::int64_t selfId, const std::string_view subType, const std::int64_t timestamp)
        -> nlohmann::json {
    return nlohmann::json{
            {"time", effectiveTs(timestamp)},
            {"self_id", selfId},
            {"post_type", "meta_event"},
            {"meta_event_type", "lifecycle"},
            {"sub_type", std::string{subType}},
    };
}

auto makeHeartbeatEvent(const std::int64_t                     selfId,
                        const CloverNT::Nt::RuntimeStatusInfo& status,
                        const std::int64_t                     intervalMs,
                        const std::uint64_t                    packetsReceived,
                        const std::uint64_t                    packetsSent,
                        const std::int64_t                     timestamp) -> nlohmann::json {
    return nlohmann::json{
            {"time", effectiveTs(timestamp)},
            {"self_id", selfId != 0 ? selfId : status.selfUin},
            {"post_type", "meta_event"},
            {"meta_event_type", "heartbeat"},
            {"interval", intervalMs},
            {"status", buildStatusJson(status, packetsReceived, packetsSent)},
    };
}

auto serializeMessageEvent(const CloverNT::Event::MessageEvent& ev,
                           const std::int64_t                   fallbackSelfId,
                           const bool                           arrayFormat,
                           const bool                           isSelfSent,
                           const MediaFormatOptions&            mediaOpts,
                           MessageIdStore* const                idStore,
                           const std::int32_t                   explicitMessageId) -> nlohmann::json {
    CloverNT::Nt::MessageRecord rec;
    rec.msgId       = ev.msgId;
    rec.msgSeq      = ev.msgSeq;
    rec.msgRandom   = ev.msgRandom;
    rec.timestamp   = effectiveTs(ev.timestamp);
    rec.chatType    = ev.chatType;
    rec.subType     = ev.subType;
    rec.peerUid     = ev.peerUid;
    rec.peerUin     = ev.peerUin;
    rec.groupId     = ev.groupId;
    rec.groupName   = ev.groupName;
    rec.senderUin   = ev.senderUin;
    rec.senderUid   = ev.senderUid;
    rec.senderName  = ev.senderName;
    rec.senderCard  = ev.senderCard;
    rec.senderRole  = ev.senderRole;
    rec.senderTitle = ev.senderTitle;
    rec.senderSex   = ev.senderSex;
    rec.senderAge   = ev.senderAge;
    rec.senderLevel = ev.senderLevel;
    rec.senderArea  = ev.senderArea;
    rec.rawText     = ev.rawText;
    rec.segments    = ev.segments;
    rec.quote       = ev.quote;

    const std::int32_t messageId =
            (explicitMessageId != 0) ? explicitMessageId : (idStore != nullptr ? idStore->internMessageEvent(ev) : 0);
    const std::int64_t selfId = ev.selfUin != 0 ? ev.selfUin : fallbackSelfId;
    auto               out    = formatOb11MessageRecord(rec, selfId, arrayFormat, mediaOpts, idStore, messageId);
    out["post_type"]          = isSelfSent ? "message_sent" : "message";
    if (rec.chatType == static_cast<std::int32_t>(CloverNT::Nt::ChatType::Group)) {
        out["anonymous"] = nullptr;
    }
    return out;
}

auto serializeMessageRecalled(const CloverNT::Event::MessageRecalledEvent& ev,
                              const std::int64_t                           selfId,
                              const std::int32_t                           messageId) -> nlohmann::json {
    const bool isGrp = (ev.chatType == static_cast<std::int32_t>(CloverNT::Nt::ChatType::Group)) || ev.groupId != 0;
    if (isGrp) {
        return nlohmann::json{
                {"time", effectiveTs(ev.timestamp)},
                {"self_id", selfId},
                {"post_type", "notice"},
                {"notice_type", "group_recall"},
                {"group_id", ev.groupId},
                {"user_id", ev.senderUin},
                {"operator_id", ev.operatorUin != 0 ? ev.operatorUin : ev.senderUin},
                {"message_id", messageId},
        };
    }
    return nlohmann::json{
            {"time", effectiveTs(ev.timestamp)},
            {"self_id", selfId},
            {"post_type", "notice"},
            {"notice_type", "friend_recall"},
            {"user_id", ev.senderUin},
            {"message_id", messageId},
    };
}

auto serializeGroupFileUpload(const CloverNT::Event::GroupFileUploadEvent& ev, const std::int64_t selfId)
        -> nlohmann::json {
    return nlohmann::json{
            {"time", effectiveTs(ev.timestamp)},
            {"self_id", selfId},
            {"post_type", "notice"},
            {"notice_type", "group_upload"},
            {"group_id", ev.groupId},
            {"user_id", ev.userUin},
            {"file",
             {
                     {"id", ev.fileId},
                     {"name", ev.fileName},
                     {"size", ev.fileSize},
                     {"busid", ev.busId},
             }},
    };
}

auto serializeFriendFileUpload(const CloverNT::Event::FriendFileUploadEvent& ev,
                               const std::int64_t                            selfId,
                               const std::string_view                        resolvedUrl) -> nlohmann::json {
    return nlohmann::json{
            {"time", effectiveTs(ev.timestamp)},
            {"self_id", selfId},
            {"post_type", "notice"},
            {"notice_type", "offline_file"},
            {"user_id", ev.userUin},
            {"file",
             {
                     {"name", ev.fileName},
                     {"size", ev.fileSize},
                     {"url", std::string{resolvedUrl}},
                     {"file_id", ev.fileId},
                     {"md5", ev.fileHash},
             }},
    };
}

auto serializeGroupAdminChange(const CloverNT::Event::GroupAdminChangeEvent& ev, const std::int64_t selfId)
        -> nlohmann::json {
    return nlohmann::json{
            {"time", effectiveTs(ev.timestamp)},
            {"self_id", selfId},
            {"post_type", "notice"},
            {"notice_type", "group_admin"},
            {"sub_type", ev.enabled ? "set" : "unset"},
            {"group_id", ev.groupId},
            {"user_id", ev.userUin},
    };
}

auto serializeGroupMemberDecrease(const CloverNT::Event::GroupMemberDecreaseEvent& ev, const std::int64_t selfId)
        -> nlohmann::json {
    std::string subType = ev.subType.empty() ? "leave" : ev.subType;
    if (subType == "kick" && selfId != 0 && ev.userUin == selfId) {
        subType = "kick_me";
    }
    return nlohmann::json{
            {"time", effectiveTs(ev.timestamp)},
            {"self_id", selfId},
            {"post_type", "notice"},
            {"notice_type", "group_decrease"},
            {"sub_type", std::move(subType)},
            {"group_id", ev.groupId},
            {"operator_id", ev.operatorUin != 0 ? ev.operatorUin : ev.userUin},
            {"user_id", ev.userUin},
    };
}

auto serializeGroupDisband(const CloverNT::Event::GroupDisbandEvent& ev, const std::int64_t selfId) -> nlohmann::json {
    const bool selfDismissed = (selfId != 0 && ev.operatorUin == selfId);
    return nlohmann::json{
            {"time", effectiveTs(ev.timestamp)},
            {"self_id", selfId},
            {"post_type", "notice"},
            {"notice_type", "group_decrease"},
            {"sub_type", selfDismissed ? "leave" : "kick_me"},
            {"group_id", ev.groupId},
            {"operator_id", ev.operatorUin},
            {"user_id", selfId},
    };
}

auto serializeGroupMemberIncrease(const CloverNT::Event::GroupMemberIncreaseEvent& ev, const std::int64_t selfId)
        -> nlohmann::json {
    const std::string subType = (ev.subType == "invite") ? "invite" : "approve";
    return nlohmann::json{
            {"time", effectiveTs(ev.timestamp)},
            {"self_id", selfId},
            {"post_type", "notice"},
            {"notice_type", "group_increase"},
            {"sub_type", subType},
            {"group_id", ev.groupId},
            {"operator_id", ev.operatorUin},
            {"user_id", ev.userUin},
    };
}

auto serializeGroupMute(const CloverNT::Event::GroupMuteEvent& ev, const std::int64_t selfId) -> nlohmann::json {
    return nlohmann::json{
            {"time", effectiveTs(ev.timestamp)},
            {"self_id", selfId},
            {"post_type", "notice"},
            {"notice_type", "group_ban"},
            {"sub_type", ev.durationSeconds > 0 ? "ban" : "lift_ban"},
            {"group_id", ev.groupId},
            {"operator_id", ev.operatorUin},
            {"user_id", ev.userUin},
            {"duration", ev.durationSeconds},
    };
}

auto serializeGroupWholeMute(const CloverNT::Event::GroupWholeMuteEvent& ev, const std::int64_t selfId)
        -> nlohmann::json {
    return nlohmann::json{
            {"time", effectiveTs(ev.timestamp)},
            {"self_id", selfId},
            {"post_type", "notice"},
            {"notice_type", "group_ban"},
            {"sub_type", ev.enabled ? "ban" : "lift_ban"},
            {"group_id", ev.groupId},
            {"operator_id", ev.operatorUin},
            {"user_id", 0},
            {"duration", ev.enabled ? -1 : 0},
    };
}

auto serializeFriendAdd(const CloverNT::Event::FriendAddEvent& ev, const std::int64_t selfId) -> nlohmann::json {
    return nlohmann::json{
            {"time", effectiveTs(ev.timestamp)},
            {"self_id", selfId},
            {"post_type", "notice"},
            {"notice_type", "friend_add"},
            {"user_id", ev.userUin},
    };
}

auto serializeFriendDelete(const CloverNT::Event::FriendDeleteEvent& ev, const std::int64_t selfId) -> nlohmann::json {
    return nlohmann::json{
            {"time", effectiveTs(ev.timestamp)},
            {"self_id", selfId},
            {"post_type", "notice"},
            {"notice_type", "friend_delete"},
            {"user_id", ev.userUin},
    };
}

auto serializeGroupPoke(const CloverNT::Event::GroupPokeEvent& ev, const std::int64_t selfId) -> nlohmann::json {
    return nlohmann::json{
            {"time", effectiveTs(ev.timestamp)},
            {"self_id", selfId},
            {"post_type", "notice"},
            {"notice_type", "notify"},
            {"sub_type", "poke"},
            {"group_id", ev.groupId},
            {"user_id", ev.senderUin},
            {"sender_id", ev.senderUin},
            {"target_id", ev.targetUin},
            {"action", ev.action},
            {"suffix", ev.suffix},
    };
}

auto serializeFriendPoke(const CloverNT::Event::FriendPokeEvent& ev, const std::int64_t selfId) -> nlohmann::json {
    return nlohmann::json{
            {"time", effectiveTs(ev.timestamp)},
            {"self_id", selfId},
            {"post_type", "notice"},
            {"notice_type", "notify"},
            {"sub_type", "poke"},
            {"user_id", ev.senderUin},
            {"sender_id", ev.senderUin},
            {"target_id", ev.targetUin},
            {"action", ev.action},
            {"suffix", ev.suffix},
    };
}

auto serializeGroupLuckyKing(const CloverNT::Event::GroupLuckyKingEvent& ev, const std::int64_t selfId)
        -> nlohmann::json {
    return nlohmann::json{
            {"time", effectiveTs(ev.timestamp)},
            {"self_id", selfId},
            {"post_type", "notice"},
            {"notice_type", "notify"},
            {"sub_type", "lucky_king"},
            {"group_id", ev.groupId},
            {"user_id", ev.senderUin},
            {"target_id", ev.targetUin},
    };
}

auto serializeGroupHonorChange(const CloverNT::Event::GroupHonorChangeEvent& ev, const std::int64_t selfId)
        -> nlohmann::json {
    return nlohmann::json{
            {"time", effectiveTs(ev.timestamp)},
            {"self_id", selfId},
            {"post_type", "notice"},
            {"notice_type", "notify"},
            {"sub_type", "honor"},
            {"group_id", ev.groupId},
            {"honor_type", ev.honorType},
            {"user_id", ev.userUin},
    };
}

auto serializeGroupNameChange(const CloverNT::Event::GroupNameChangeEvent& ev, const std::int64_t selfId)
        -> nlohmann::json {
    return nlohmann::json{
            {"time", effectiveTs(ev.timestamp)},
            {"self_id", selfId},
            {"post_type", "notice"},
            {"notice_type", "notify"},
            {"sub_type", "group_name"},
            {"group_id", ev.groupId},
            {"user_id", ev.operatorUin},
            {"name_new", ev.newName},
    };
}

auto serializeGroupTitleChange(const CloverNT::Event::GroupTitleChangeEvent& ev, const std::int64_t selfId)
        -> nlohmann::json {
    return nlohmann::json{
            {"time", effectiveTs(ev.timestamp)},
            {"self_id", selfId},
            {"post_type", "notice"},
            {"notice_type", "notify"},
            {"sub_type", "title"},
            {"group_id", ev.groupId},
            {"user_id", ev.userUin},
            {"title", ev.title},
    };
}

auto serializeGroupCardChange(const CloverNT::Event::GroupCardChangeEvent& ev, const std::int64_t selfId)
        -> nlohmann::json {
    return nlohmann::json{
            {"time", effectiveTs(ev.timestamp)},
            {"self_id", selfId},
            {"post_type", "notice"},
            {"notice_type", "group_card"},
            {"group_id", ev.groupId},
            {"user_id", ev.userUin},
            {"card_new", ev.newCard},
            {"card_old", ev.oldCard},
    };
}

auto serializeGroupEssenceChange(const CloverNT::Event::GroupEssenceChangeEvent& ev,
                                 const std::int64_t                              selfId,
                                 const std::int32_t                              messageId) -> nlohmann::json {
    return nlohmann::json{
            {"time", effectiveTs(ev.timestamp)},
            {"self_id", selfId},
            {"post_type", "notice"},
            {"notice_type", "essence"},
            {"sub_type", ev.added ? "add" : "delete"},
            {"group_id", ev.groupId},
            {"sender_id", ev.senderUin},
            {"operator_id", ev.operatorUin},
            {"message_id", messageId},
    };
}

auto serializeGroupReaction(const CloverNT::Event::GroupReactionEvent& ev,
                            const std::int64_t                         selfId,
                            const std::int32_t                         messageId) -> nlohmann::json {
    return nlohmann::json{
            {"time", effectiveTs(ev.timestamp)},
            {"self_id", selfId},
            {"post_type", "notice"},
            {"notice_type", "group_msg_emoji_like"},
            {"group_id", ev.groupId},
            {"user_id", ev.operatorUin},
            {"message_id", messageId},
            {"is_add", ev.added},
            {"likes",
             nlohmann::json::array({
                     nlohmann::json{
                             {"emoji_id", ev.emojiId},
                             {"count", ev.count},
                     },
             })},
    };
}

auto serializeFriendTyping(const CloverNT::Event::FriendTypingEvent& ev, const std::int64_t selfId) -> nlohmann::json {
    return nlohmann::json{
            {"time", effectiveTs(ev.timestamp)},
            {"self_id", selfId},
            {"post_type", "notice"},
            {"notice_type", "notify"},
            {"sub_type", "input_status"},
            {"user_id", ev.userUin},
            {"event_type", 1},
            {"status_text", "对方正在输入..."},
    };
}

auto serializeProfileLike(const CloverNT::Event::ProfileLikeEvent& ev, const std::int64_t selfId) -> nlohmann::json {
    return nlohmann::json{
            {"time", effectiveTs(ev.timestamp)},
            {"self_id", selfId},
            {"post_type", "notice"},
            {"notice_type", "notify"},
            {"sub_type", "profile_like"},
            {"operator_id", ev.operatorUin},
            {"operator_nick", ev.operatorNick},
            {"times", ev.count},
    };
}

auto serializeBotOffline(const std::int64_t     selfId,
                         const std::string_view tag,
                         const std::string_view message,
                         const std::int64_t     timestamp) -> nlohmann::json {
    return nlohmann::json{
            {"time", effectiveTs(timestamp)},
            {"self_id", selfId},
            {"post_type", "notice"},
            {"notice_type", "bot_offline"},
            {"user_id", selfId},
            {"tag", std::string{tag}},
            {"message", std::string{message}},
    };
}

auto serializeFriendRequest(const CloverNT::Nt::FriendRequestInfo& ev, const std::int64_t selfId) -> nlohmann::json {
    return nlohmann::json{
            {"time", effectiveTs(ev.timestamp)},
            {"self_id", selfId},
            {"post_type", "request"},
            {"request_type", "friend"},
            {"user_id", ev.initiatorUin},
            {"comment", ev.comment},
            {"flag", ev.flag},
    };
}

auto serializeGroupRequest(const CloverNT::Nt::GroupRequestInfo& ev, const std::int64_t selfId) -> nlohmann::json {
    return nlohmann::json{
            {"time", effectiveTs(ev.timestamp)},
            {"self_id", selfId},
            {"post_type", "request"},
            {"request_type", "group"},
            {"sub_type", ev.subType == "invite" ? "invite" : "add"},
            {"group_id", ev.groupId},
            {"user_id", ev.initiatorUin},
            {"invitor_id", ev.invitorUin},
            {"comment", ev.comment},
            {"flag", ev.flag},
    };
}

} // namespace CloverOneBot11::Protocol
