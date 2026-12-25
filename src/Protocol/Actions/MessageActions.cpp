#include <CloverOneBot11/Protocol/ActionContext.hpp>
#include <CloverOneBot11/Protocol/CqCode.hpp>
#include <CloverOneBot11/Protocol/MessageConverter.hpp>

#include <algorithm>
#include <ranges>

namespace CloverOneBot11::Protocol {

void registerMessageActions(ActionContext& ctx) {
    ctx.reg("send_private_msg", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        userId     = p.reqI64("user_id");
        const auto        groupId    = p.i64("group_id", 0);
        const bool        autoEscape = p.flag("auto_escape", false);
        const auto        msgField   = p.jsonField("message");
        if (msgField.is_null()) {
            throw BadRequestError("Missing 'message' parameter");
        }
        const auto obSegs = parseOb11MessageInput(msgField, autoEscape);
        auto       ntSegs = toNtSegments(obSegs, &c.router.messageIds());
        if (ntSegs.empty()) {
            throw BadRequestError("Message content cannot be empty");
        }
        const auto res = (groupId > 0)
                                 ? unwrapNt(c.nt().message().sendTempMessage(groupId, userId, std::move(ntSegs)).get(),
                                            "send_private_msg")
                                 : unwrapNt(c.nt().message().sendPrivateMessage(userId, std::move(ntSegs)).get(),
                                            "send_private_msg");
        const auto msgId = c.router.recordSentMessage(res, groupId);
        return nlohmann::json{{"message_id", msgId}};
    });

    ctx.reg("send_group_msg", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId    = p.reqI64("group_id");
        const bool        autoEscape = p.flag("auto_escape", false);
        const auto        msgField   = p.jsonField("message");
        if (msgField.is_null()) {
            throw BadRequestError("Missing 'message' parameter");
        }
        const auto obSegs = parseOb11MessageInput(msgField, autoEscape);
        auto       ntSegs = toNtSegments(obSegs, &c.router.messageIds());
        if (ntSegs.empty()) {
            throw BadRequestError("Message content cannot be empty");
        }
        const auto res   = unwrapNt(c.nt().message().sendGroupMessage(groupId, std::move(ntSegs)).get(), "send_group_msg");
        const auto msgId = c.router.recordSentMessage(res, groupId);
        return nlohmann::json{{"message_id", msgId}};
    });

    ctx.reg("send_msg", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        std::string       msgType = p.str("message_type");
        const auto        groupId = p.i64("group_id", 0);
        const auto        userId  = p.i64("user_id", 0);
        if (msgType.empty()) {
            msgType = (groupId > 0) ? "group" : "private";
        }
        if (msgType == "group") {
            return c.exec("send_group_msg", params);
        }
        if (userId <= 0) {
            throw BadRequestError("Missing 'user_id' for private message");
        }
        return c.exec("send_private_msg", params);
    });

    ctx.reg("delete_msg", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        rawId = p.reqStr("message_id");
        if (const auto target = c.router.resolveMessageTargetByAny(rawId);
            target && !target->peerUid.empty() && !target->msgId.empty()) {
            const CloverNT::Nt::Peer peer{.chatType = target->chatType, .peerUid = target->peerUid, .guildId = {}};
            unwrapNt(c.nt().message().recallMessage(peer, target->msgId).get(), "delete_msg");
            return nullptr;
        }
        if (const auto groupId = p.i64("group_id", 0); groupId > 0) {
            unwrapNt(c.nt().message().recallMessage(CloverNT::Nt::Peer::groupPeer(std::to_string(groupId)), rawId).get(),
                     "delete_msg");
            return nullptr;
        }
        if (const auto userId = p.i64("user_id", 0); userId > 0) {
            if (const auto peer = c.router.resolvePrivatePeer(userId)) {
                unwrapNt(c.nt().message().recallMessage(*peer, rawId).get(), "delete_msg");
                return nullptr;
            }
        }
        throw std::runtime_error("Message not found: " + rawId);
    });

    ctx.reg("get_msg", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader                          p{params};
        const auto                                 rawId = p.reqStr("message_id");
        std::optional<CloverNT::Nt::MessageRecord> recOpt;

        if (const auto target = c.router.resolveMessageTargetByAny(rawId);
            target && !target->peerUid.empty() && !target->msgId.empty()) {
            const CloverNT::Nt::Peer peer{.chatType = target->chatType, .peerUid = target->peerUid, .guildId = {}};
            if (auto fetched = c.nt().message().getMessage(peer, target->msgId).get(); fetched && fetched->has_value()) {
                recOpt = std::move(**fetched);
            }
        }
        if (!recOpt) {
            if (const auto groupId = p.i64("group_id", 0); groupId > 0) {
                const auto peer = CloverNT::Nt::Peer::groupPeer(std::to_string(groupId));
                if (auto fetched = c.nt().message().getMessage(peer, rawId).get(); fetched && fetched->has_value()) {
                    recOpt = std::move(**fetched);
                }
            } else if (const auto userId = p.i64("user_id", 0); userId > 0) {
                if (const auto peer = c.router.resolvePrivatePeer(userId)) {
                    if (auto fetched = c.nt().message().getMessage(*peer, rawId).get();
                        fetched && fetched->has_value()) {
                        recOpt = std::move(**fetched);
                    }
                }
            }
        }
        if (!recOpt) {
            throw std::runtime_error("Message not found: " + rawId);
        }
        return formatOb11MessageRecord(*recOpt,
                                       c.router.currentSelfId(),
                                       c.router.arrayMessageFormat(),
                                       c.router.mediaFormatOptions(),
                                       &c.router.messageIds());
    });

    ctx.reg("get_forward_msg", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        std::string       resId = p.reqStrAny({"id", "message_id"});
        if (const auto target = c.router.resolveMessageTargetByAny(resId);
            target && !target->peerUid.empty() && !target->msgId.empty()) {
            const CloverNT::Nt::Peer peer{.chatType = target->chatType, .peerUid = target->peerUid, .guildId = {}};
            if (auto fetched = c.nt().message().getMessage(peer, target->msgId).get(); fetched && fetched->has_value()) {
                for (const auto& seg: (**fetched).segments) {
                    if (const auto* fwd = seg.asIf<CloverNT::Nt::ForwardSeg>(); fwd != nullptr && !fwd->resId.empty()) {
                        resId = fwd->resId;
                        break;
                    }
                }
            }
        }
        const auto items = unwrapNt(c.nt().message().getForwardMessages(resId).get(), "get_forward_msg");
        return formatOb11ForwardMessages(
                items, c.router.arrayMessageFormat(), c.router.mediaFormatOptions(), &c.router.messageIds());
    });

    ctx.reg("send_group_forward_msg", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId  = p.reqI64("group_id");
        const auto        messages = p.jsonField("messages");
        auto              nodes    = parseOb11ForwardNodes(messages, &c.router.messageIds());
        if (nodes.empty()) {
            throw BadRequestError("Missing or empty 'messages' forward node array");
        }
        const auto res =
                unwrapNt(c.nt().message()
                                 .sendGroupForwardMessage(
                                         groupId, std::move(nodes), p.str("prompt"), p.str("summary"), p.str("source"))
                                 .get(),
                         "send_group_forward_msg");
        const auto msgId = c.router.recordSentMessage(res, groupId);
        return nlohmann::json{
                {"message_id", msgId},
                {"forward_id", !res.forwardResId.empty() ? res.forwardResId : res.msgId},
                {"res_id", !res.forwardResId.empty() ? res.forwardResId : res.msgId},
        };
    });

    ctx.reg("send_private_forward_msg", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        userId   = p.reqI64("user_id");
        const auto        messages = p.jsonField("messages");
        auto              nodes    = parseOb11ForwardNodes(messages, &c.router.messageIds());
        if (nodes.empty()) {
            throw BadRequestError("Missing or empty 'messages' forward node array");
        }
        const auto res =
                unwrapNt(c.nt().message()
                                 .sendPrivateForwardMessage(
                                         userId, std::move(nodes), p.str("prompt"), p.str("summary"), p.str("source"))
                                 .get(),
                         "send_private_forward_msg");
        const auto msgId = c.router.recordSentMessage(res, 0);
        return nlohmann::json{
                {"message_id", msgId},
                {"forward_id", !res.forwardResId.empty() ? res.forwardResId : res.msgId},
                {"res_id", !res.forwardResId.empty() ? res.forwardResId : res.msgId},
        };
    });

    ctx.reg("send_forward_msg", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        msgType = p.str("message_type");
        const auto        groupId = p.i64("group_id", 0);
        if (msgType == "group" || (msgType.empty() && groupId > 0)) {
            return c.exec("send_group_forward_msg", params);
        }
        return c.exec("send_private_forward_msg", params);
    });

    ctx.reg("forward_friend_single_msg", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        userId = p.reqI64("user_id");
        const auto        rawId  = p.reqStr("message_id");
        const auto        src    = c.router.resolveMessageTargetByAny(rawId);
        if (!src || src->msgId.empty()) {
            throw std::runtime_error("Source message not found");
        }
        const auto dst = c.router.resolvePrivatePeer(userId);
        if (!dst) {
            throw std::runtime_error("Unable to resolve UID for target user");
        }
        const CloverNT::Nt::Peer srcPeer{.chatType = src->chatType, .peerUid = src->peerUid, .guildId = {}};
        unwrapNt(c.nt().message().forwardMessage(srcPeer, *dst, {src->msgId}).get(), "forward_friend_single_msg");
        return nullptr;
    });

    ctx.reg("forward_group_single_msg", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId = p.reqI64("group_id");
        const auto        rawId   = p.reqStr("message_id");
        const auto        src     = c.router.resolveMessageTargetByAny(rawId);
        if (!src || src->msgId.empty()) {
            throw std::runtime_error("Source message not found");
        }
        const CloverNT::Nt::Peer srcPeer{.chatType = src->chatType, .peerUid = src->peerUid, .guildId = {}};
        const auto               dstPeer = CloverNT::Nt::Peer::groupPeer(std::to_string(groupId));
        unwrapNt(c.nt().message().forwardMessage(srcPeer, dstPeer, {src->msgId}).get(), "forward_group_single_msg");
        return nullptr;
    });

    ctx.reg("get_group_msg_history", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId = p.reqI64("group_id");
        auto              seq     = p.i64("message_seq", 0);
        if (seq == 0 && p.has("message_id")) {
            if (const auto target = c.router.resolveMessageTargetByAny(p.str("message_id"));
                target && target->msgSeq > 0) {
                seq = target->msgSeq;
            } else {
                seq = p.i64("message_id", 0);
            }
        }
        const auto count        = p.i32("count", 20);
        const bool reverseOrder = p.flag("reverseOrder", p.flag("reverse_order", false));
        auto list = unwrapNt(c.nt().message().getGroupHistoryMessages(groupId, seq, count).get(), "get_group_msg_history");
        if (reverseOrder) {
            std::ranges::reverse(list);
        }
        nlohmann::json arr       = nlohmann::json::array();
        const auto     sid       = c.router.currentSelfId();
        const bool     fmt       = c.router.arrayMessageFormat();
        const auto     mediaOpts = c.router.mediaFormatOptions();
        for (const auto& r: list) {
            arr.push_back(formatOb11MessageRecord(r, sid, fmt, mediaOpts, &c.router.messageIds()));
        }
        return nlohmann::json{{"messages", std::move(arr)}};
    });

    ctx.reg("get_friend_msg_history", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        userId = p.reqI64("user_id");
        const auto        count  = p.i32("count", 20);
        std::string       anchorMsgId;
        if (const auto rawId = p.str("message_id"); !rawId.empty() && rawId != "0") {
            if (const auto entry = c.router.resolveMessageTargetByAny(rawId)) {
                anchorMsgId = entry->msgId;
            } else {
                anchorMsgId = rawId;
            }
        } else if (const auto seqStr = p.str("message_seq"); !seqStr.empty() && seqStr != "0") {
            if (const auto entry = c.router.resolveMessageTargetByAny(seqStr)) {
                anchorMsgId = entry->msgId;
            } else {
                anchorMsgId = c.router.lookupPrivateAnchorBySeq(p.i64("message_seq", 0));
                if (anchorMsgId.empty()) {
                    anchorMsgId = seqStr;
                }
            }
        }
        const bool reverseOrder = p.flag("reverseOrder", p.flag("reverse_order", false));
        auto       list         = unwrapNt(c.nt().message().getFriendHistoryMessages(userId, anchorMsgId, count).get(),
                                           "get_friend_msg_history");
        if (reverseOrder) {
            std::ranges::reverse(list);
        }
        nlohmann::json arr       = nlohmann::json::array();
        const auto     sid       = c.router.currentSelfId();
        const bool     fmt       = c.router.arrayMessageFormat();
        const auto     mediaOpts = c.router.mediaFormatOptions();
        for (const auto& r: list) {
            arr.push_back(formatOb11MessageRecord(r, sid, fmt, mediaOpts, &c.router.messageIds()));
        }
        return nlohmann::json{{"messages", std::move(arr)}};
    });

    ctx.reg("mark_msg_as_read", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        if (const auto groupId = p.i64("group_id", 0); groupId > 0) {
            unwrapNt(c.nt().message().markPeerRead(CloverNT::Nt::Peer::groupPeer(std::to_string(groupId))).get(),
                     "mark_msg_as_read");
            return nullptr;
        }
        if (const auto userId = p.i64("user_id", 0); userId > 0) {
            if (const auto peer = c.router.resolvePrivatePeer(userId)) {
                unwrapNt(c.nt().message().markPeerRead(*peer).get(), "mark_msg_as_read");
            }
            return nullptr;
        }
        const auto rawId = p.reqStr("message_id");
        if (const auto target = c.router.resolveMessageTargetByAny(rawId)) {
            const CloverNT::Nt::Peer peer{.chatType = target->chatType, .peerUid = target->peerUid, .guildId = {}};
            unwrapNt(c.nt().message().markPeerRead(peer).get(), "mark_msg_as_read");
        }
        return nullptr;
    });

    ctx.reg("mark_private_msg_as_read", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        userId = p.reqI64("user_id");
        const auto        peer   = c.router.resolvePrivatePeer(userId);
        if (!peer) {
            throw std::runtime_error("Unable to resolve UID for user_id");
        }
        unwrapNt(c.nt().message().markPeerRead(*peer).get(), "mark_private_msg_as_read");
        return nullptr;
    });

    ctx.reg("mark_group_msg_as_read", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId = p.reqI64("group_id");
        unwrapNt(c.nt().message().markPeerRead(CloverNT::Nt::Peer::groupPeer(std::to_string(groupId))).get(),
                 "mark_group_msg_as_read");
        return nullptr;
    });

    ctx.reg("_mark_all_as_read", [](ActionContext& c, const nlohmann::json&) -> nlohmann::json {
        unwrapNt(c.nt().message().markAllRead().get(), "_mark_all_as_read");
        return nullptr;
    });
    ctx.alias("mark_all_as_read", "_mark_all_as_read");

    ctx.reg("set_msg_emoji_like", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        rawId   = p.reqStr("message_id");
        const auto        emojiId = p.reqStrAny({"emoji_id", "emojiId"});
        const bool        set     = p.flag("set", p.flag("approve", true));
        if (const auto target = c.router.resolveMessageTargetByAny(rawId);
            target && !target->peerUid.empty() && !target->msgId.empty()) {
            const CloverNT::Nt::Peer peer{.chatType = target->chatType, .peerUid = target->peerUid, .guildId = {}};
            unwrapNt(c.nt().message().setEmojiLike(peer, target->msgId, emojiId, set).get(), "set_msg_emoji_like");
            return nullptr;
        }
        if (const auto groupId = p.i64("group_id", 0); groupId > 0) {
            unwrapNt(c.nt().message()
                             .setEmojiLike(CloverNT::Nt::Peer::groupPeer(std::to_string(groupId)), rawId, emojiId, set)
                             .get(),
                     "set_msg_emoji_like");
            return nullptr;
        }
        if (const auto userId = p.i64("user_id", 0); userId > 0) {
            if (const auto peer = c.router.resolvePrivatePeer(userId)) {
                unwrapNt(c.nt().message().setEmojiLike(*peer, rawId, emojiId, set).get(), "set_msg_emoji_like");
                return nullptr;
            }
        }
        throw std::runtime_error("Message not found: " + rawId);
    });

    ctx.reg("unset_msg_emoji_like", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        nlohmann::json copy = params.is_object() ? params : nlohmann::json::object();
        copy["set"]         = false;
        return c.exec("set_msg_emoji_like", copy);
    });

    ctx.reg("fetch_emoji_like", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        emojiId = p.reqStrAny({"emojiId", "emoji_id"});
        const auto        count   = std::clamp(p.i32("count", 50), 1, 200);

        std::optional<CloverNT::Nt::Peer> peerOpt;
        std::int64_t                      msgSeq = p.i64("message_seq", 0);

        if (p.has("message_id")) {
            const auto rawId = p.reqStr("message_id");
            if (const auto target = c.router.resolveMessageTargetByAny(rawId)) {
                peerOpt = CloverNT::Nt::Peer{.chatType = target->chatType, .peerUid = target->peerUid, .guildId = {}};
                if (msgSeq <= 0) {
                    msgSeq = target->msgSeq;
                }
            }
        }
        if (!peerOpt) {
            if (const auto groupId = p.i64("group_id", 0); groupId > 0) {
                peerOpt = CloverNT::Nt::Peer::groupPeer(std::to_string(groupId));
            } else if (const auto userId = p.i64("user_id", 0); userId > 0) {
                peerOpt = c.router.resolvePrivatePeer(userId);
            }
        }
        if (!peerOpt || msgSeq <= 0) {
            throw std::runtime_error("Unable to resolve target message peer and sequence for fetch_emoji_like");
        }

        const auto users =
                unwrapNt(c.nt().message().getEmojiLikesList(*peerOpt, msgSeq, emojiId, count).get(), "fetch_emoji_like");
        nlohmann::json list = nlohmann::json::array();
        for (const auto& u: users) {
            list.push_back(nlohmann::json{
                    {"tinyId", u.uid},
                    {"uid", u.uid},
                    {"uin", std::to_string(u.uin)},
                    {"user_id", u.uin},
                    {"nickName", u.nickName},
                    {"headUrl", u.uin > 0 ? c.nt().avatar().getUserAvatarUrl(u.uin, 100) : std::string{}},
            });
        }
        return nlohmann::json{
                {"result", 0},
                {"errMsg", ""},
                {"emojiLikesList", std::move(list)},
                {"cookie", ""},
                {"isLastPage", true},
                {"isFirstPage", true},
        };
    });
    ctx.alias("get_emoji_likes", "fetch_emoji_like");

    ctx.reg("join_friend_emoji_chain", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        userId  = p.reqI64("user_id");
        const auto        rawId   = p.reqStr("message_id");
        const auto        emojiId = static_cast<std::int32_t>(p.reqI64Any({"emoji_id", "emojiId"}));
        const auto        peer    = c.router.resolvePrivatePeer(userId);
        if (!peer) {
            throw std::runtime_error("Unable to resolve UID for user_id");
        }
        std::string msgId = rawId;
        if (const auto target = c.router.resolveMessageTargetByAny(rawId); target && !target->msgId.empty()) {
            msgId = target->msgId;
        }
        unwrapNt(c.nt().emoji().joinDragonEmoji(*peer, std::move(msgId), emojiId).get(), "join_friend_emoji_chain");
        return nullptr;
    });

    ctx.reg("join_group_emoji_chain", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId = p.reqI64("group_id");
        const auto        rawId   = p.reqStr("message_id");
        const auto        emojiId = static_cast<std::int32_t>(p.reqI64Any({"emoji_id", "emojiId"}));
        const auto        peer    = CloverNT::Nt::Peer::groupPeer(std::to_string(groupId));
        std::string       msgId   = rawId;
        if (const auto target = c.router.resolveMessageTargetByAny(rawId); target && !target->msgId.empty()) {
            msgId = target->msgId;
        }
        unwrapNt(c.nt().emoji().joinDragonEmoji(peer, std::move(msgId), emojiId).get(), "join_group_emoji_chain");
        return nullptr;
    });

    ctx.reg("group_poke", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId = p.reqI64("group_id");
        const auto        userId  = p.reqI64Any({"user_id", "target_id"});
        unwrapNt(c.nt().message().sendGroupPoke(groupId, userId).get(), "group_poke");
        return nullptr;
    });

    ctx.reg("friend_poke", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        userId = p.reqI64Any({"user_id", "target_id"});
        unwrapNt(c.nt().message().sendFriendPoke(userId).get(), "friend_poke");
        return nullptr;
    });

    ctx.reg("send_poke", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId = p.i64("group_id", 0);
        const auto        userId  = p.reqI64Any({"user_id", "target_id"});
        if (groupId > 0) {
            unwrapNt(c.nt().message().sendGroupPoke(groupId, userId).get(), "send_poke");
        } else {
            unwrapNt(c.nt().message().sendFriendPoke(userId).get(), "send_poke");
        }
        return nullptr;
    });

    ctx.reg("set_input_status", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        userId    = p.reqI64("user_id");
        const int         eventType = p.i32("event_type", 1);
        unwrapNt(c.nt().message().sendTypingStatus(userId, eventType == 1).get(), "set_input_status");
        return nullptr;
    });

    ctx.reg("voice_msg_to_text", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        rawId  = p.reqStr("message_id");
        const auto        target = c.router.resolveMessageTargetByAny(rawId);
        if (!target || target->msgId.empty()) {
            throw std::runtime_error("Voice message not found");
        }
        const CloverNT::Nt::Peer peer{.chatType = target->chatType, .peerUid = target->peerUid, .guildId = {}};
        const auto text = unwrapNt(c.nt().message().translateVoiceToText(peer, target->msgId).get(), "voice_msg_to_text");
        return nlohmann::json{{"text", text}};
    });
    ctx.alias("msg_voice_to_text", "voice_msg_to_text");

    ctx.reg("fetch_url_preview", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        auto              urls = p.strList("urls");
        if (urls.empty()) {
            urls.push_back(p.reqStr("url"));
        }
        const auto     previews = unwrapNt(c.nt().message().fetchUrlInfo(std::move(urls)).get(), "fetch_url_preview");
        nlohmann::json arr      = nlohmann::json::array();
        for (const auto& item: previews) {
            arr.push_back(nlohmann::json{
                    {"url", item.url},
                    {"title", item.title},
                    {"summary", item.summary},
                    {"image_url", item.imageUrl},
                    {"site_name", item.siteName},
            });
        }
        return arr;
    });
}

} // namespace CloverOneBot11::Protocol
