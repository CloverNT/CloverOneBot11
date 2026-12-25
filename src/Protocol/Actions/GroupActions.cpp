#include <CloverOneBot11/Protocol/ActionContext.hpp>
#include <CloverOneBot11/Protocol/CqCode.hpp>
#include <CloverOneBot11/Protocol/MessageConverter.hpp>

#include <algorithm>

namespace CloverOneBot11::Protocol {
namespace {

    [[nodiscard]] auto formatGroupInfoJson(const CloverNT::Nt::GroupInfo& g) -> nlohmann::json {
        return nlohmann::json{
                {"group_id", g.groupId},
                {"group_name", g.groupName},
                {"group_memo", g.description},
                {"group_create_time", static_cast<std::uint32_t>(g.createTime > 0 ? g.createTime : 0)},
                {"group_level", g.groupLevel},
                {"member_count", g.memberCount},
                {"max_member_count", g.maxMemberCount},
                {"group_remark", g.remark},
                {"owner_id", g.ownerUin},
                {"is_all_shut", g.wholeMuted},
        };
    }

    [[nodiscard]] auto formatGroupMemberJson(const CloverNT::Nt::GroupMemberInfo& m) -> nlohmann::json {
        return nlohmann::json{
                {"group_id", m.groupId},
                {"user_id", m.uin},
                {"uid", m.uid},
                {"nickname", m.nickname},
                {"card", m.card},
                {"sex", sexToOb11(m.sex)},
                {"age", m.age},
                {"area", m.area},
                {"join_time", m.joinTime},
                {"last_sent_time", m.lastSpeakTime},
                {"level", std::to_string(m.level)},
                {"qq_level", m.level},
                {"role", m.role.empty() ? "member" : m.role},
                {"unfriendly", m.unfriendly},
                {"title", m.specialTitle},
                {"title_expire_time", m.specialTitleExpireTime},
                {"card_changeable", m.cardChangeable},
                {"shut_up_timestamp", m.shutUpTimestamp},
        };
    }

} // namespace

void registerGroupActions(ActionContext& ctx) {
    ctx.reg("get_group_info", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId = p.reqI64("group_id");
        const bool        noCache = p.flag("no_cache", false);
        const auto        infoOpt = unwrapNt(c.nt().group().getInfo(groupId, noCache).get(), "get_group_info");
        if (!infoOpt) {
            throw std::runtime_error("Group not found");
        }
        return formatGroupInfoJson(*infoOpt);
    });

    ctx.reg("get_group_list", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const bool        noCache = p.flag("no_cache", false);
        const auto        list    = unwrapNt(c.nt().group().getList(noCache).get(), "get_group_list");
        nlohmann::json    arr     = nlohmann::json::array();
        for (const auto& g: list) {
            arr.push_back(formatGroupInfoJson(g));
        }
        return arr;
    });

    ctx.reg("get_group_member_info", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId = p.reqI64("group_id");
        const auto        userId  = p.reqI64("user_id");
        const bool        noCache = p.flag("no_cache", false);
        const auto        memOpt =
                unwrapNt(c.nt().group().getMemberInfo(groupId, userId, noCache).get(), "get_group_member_info");
        if (!memOpt) {
            throw std::runtime_error("Group member not found");
        }
        return formatGroupMemberJson(*memOpt);
    });

    ctx.reg("get_group_member_list", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId = p.reqI64("group_id");
        const bool        noCache = p.flag("no_cache", false);
        const auto     list = unwrapNt(c.nt().group().getMemberList(groupId, noCache).get(), "get_group_member_list");
        nlohmann::json arr  = nlohmann::json::array();
        for (const auto& m: list) {
            arr.push_back(formatGroupMemberJson(m));
        }
        return arr;
    });

    ctx.reg("search_group_member", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId = p.reqI64("group_id");
        const auto        keyword = p.reqStrAny({"keyword", "query", "key"});
        const auto        list = unwrapNt(c.nt().group().searchMembers(groupId, keyword).get(), "search_group_member");
        nlohmann::json    arr  = nlohmann::json::array();
        for (const auto& m: list) {
            arr.push_back(formatGroupMemberJson(m));
        }
        return arr;
    });

    ctx.reg("get_group_shut_list", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId = p.reqI64("group_id");
        const auto        list    = unwrapNt(c.nt().group().getShutUpMemberList(groupId).get(), "get_group_shut_list");
        nlohmann::json    arr     = nlohmann::json::array();
        for (const auto& m: list) {
            arr.push_back(formatGroupMemberJson(m));
        }
        return arr;
    });

    ctx.reg("get_group_at_all_remain", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId = p.reqI64("group_id");
        const auto        info = unwrapNt(c.nt().group().getRemainAtAllCount(groupId).get(), "get_group_at_all_remain");
        return nlohmann::json{
                {"can_at_all", info.canAtAll},
                {"remain_at_all_count_for_group", info.remainAtAllCountForGroup},
                {"remain_at_all_count_for_uin", info.remainAtAllCountForUin},
        };
    });

    ctx.reg("get_group_honor_info", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId = p.reqI64("group_id");
        const auto        type    = p.str("type", "all");
        const auto        honor   = unwrapNt(c.nt().group().getHonorInfo(groupId, type).get(), "get_group_honor_info");

        auto formatMember = [](const CloverNT::Nt::GroupHonorMember& m) {
            return nlohmann::json{
                    {"user_id", m.uin},
                    {"nickname", m.nickname},
                    {"avatar", m.avatarUrl},
                    {"description", m.description},
            };
        };
        auto formatList = [&formatMember](const std::vector<CloverNT::Nt::GroupHonorMember>& vec) {
            nlohmann::json arr = nlohmann::json::array();
            for (const auto& item: vec) {
                arr.push_back(formatMember(item));
            }
            return arr;
        };

        nlohmann::json out = {{"group_id", groupId}};
        if (honor.currentTalkative) {
            out["current_talkative"] = {
                    {"user_id", honor.currentTalkative->uin},
                    {"nickname", honor.currentTalkative->nickname},
                    {"avatar", honor.currentTalkative->avatarUrl},
                    {"day_count", honor.currentTalkative->dayCount},
            };
        }
        out["talkative_list"]     = formatList(honor.talkativeList);
        out["performer_list"]     = formatList(honor.performerList);
        out["legend_list"]        = formatList(honor.legendList);
        out["strong_newbie_list"] = formatList(honor.strongNewbieList);
        out["emotion_list"]       = formatList(honor.emotionList);
        return out;
    });

    ctx.reg("set_group_kick", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId   = p.reqI64("group_id");
        const auto        userId    = p.reqI64("user_id");
        const bool        rejectAdd = p.flag("reject_add_request", false);
        const auto        reason    = p.str("reason");
        unwrapNt(c.nt().group().kickMember(groupId, userId, rejectAdd, reason).get(), "set_group_kick");
        return nullptr;
    });

    ctx.reg("set_group_kick_members", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId = p.reqI64("group_id");
        auto              userIds = p.i64List("user_id");
        if (userIds.empty()) {
            userIds = p.i64List("user_ids");
        }
        if (userIds.empty()) {
            throw BadRequestError("Missing 'user_id' or 'user_ids' array");
        }
        const bool rejectAdd = p.flag("reject_add_request", false);
        const auto reason    = p.str("reason");
        for (const auto uid: userIds) {
            unwrapNt(c.nt().group().kickMember(groupId, uid, rejectAdd, reason).get(), "set_group_kick_members");
        }
        return nullptr;
    });

    ctx.reg("set_group_ban", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId  = p.reqI64("group_id");
        const auto        userId   = p.reqI64("user_id");
        const auto        duration = p.i32("duration", 30 * 60);
        unwrapNt(c.nt().group().muteMember(groupId, userId, std::max(0, duration)).get(), "set_group_ban");
        return nullptr;
    });

    ctx.reg("set_group_anonymous_ban", [](ActionContext&, const nlohmann::json&) -> nlohmann::json {
        throw std::runtime_error("QQNT does not support anonymous group chat");
    });
    ctx.alias("set_group_anonymous", "set_group_anonymous_ban");

    ctx.reg("set_group_whole_ban", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId = p.reqI64("group_id");
        const bool        enable  = p.flag("enable", true);
        unwrapNt(c.nt().group().muteAll(groupId, enable).get(), "set_group_whole_ban");
        return nullptr;
    });

    ctx.reg("set_group_admin", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId = p.reqI64("group_id");
        const auto        userId  = p.reqI64("user_id");
        const bool        enable  = p.flag("enable", true);
        unwrapNt(c.nt().group().setAdmin(groupId, userId, enable).get(), "set_group_admin");
        return nullptr;
    });

    ctx.reg("set_group_transfer", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId  = p.reqI64("group_id");
        const auto        targetId = p.reqI64Any({"user_id", "target_id"});
        unwrapNt(c.nt().group().transferGroup(groupId, targetId).get(), "set_group_transfer");
        return nullptr;
    });

    ctx.reg("set_group_card", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId = p.reqI64("group_id");
        const auto        userId  = p.reqI64("user_id");
        const auto        card    = p.str("card");
        unwrapNt(c.nt().group().setCard(groupId, userId, card).get(), "set_group_card");
        return nullptr;
    });

    ctx.reg("set_group_name", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId   = p.reqI64("group_id");
        const auto        groupName = p.reqStr("group_name");
        unwrapNt(c.nt().group().setName(groupId, groupName).get(), "set_group_name");
        return nullptr;
    });

    ctx.reg("set_group_remark", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId = p.reqI64("group_id");
        const auto        remark  = p.strAny({"remark", "group_remark"});
        unwrapNt(c.nt().group().setRemark(groupId, remark).get(), "set_group_remark");
        return nullptr;
    });

    ctx.reg("set_group_msg_mask", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId  = p.reqI64("group_id");
        const auto        maskType = static_cast<std::int32_t>(p.reqI64Any({"mask", "mask_type"}));
        unwrapNt(c.nt().group().setMsgMask(groupId, maskType).get(), "set_group_msg_mask");
        return nullptr;
    });

    ctx.reg("set_group_top", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId = p.reqI64("group_id");
        const bool        isTop   = p.flag("enable", p.flag("is_top", true));
        unwrapNt(c.nt().group().setTop(groupId, isTop).get(), "set_group_top");
        return nullptr;
    });

    ctx.reg("set_group_portrait", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId = p.reqI64("group_id");
        const auto        file    = p.reqStr("file");
        unwrapNt(c.nt().group().setAvatar(groupId, file).get(), "set_group_portrait");
        return nullptr;
    });
    ctx.alias("set_group_avatar", "set_group_portrait");

    ctx.reg("get_group_avatar", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId = p.reqI64("group_id");
        const auto        size    = p.i32("size", 640);
        return nlohmann::json{{"url", c.nt().avatar().getGroupAvatarUrl(groupId, size)}};
    });

    ctx.reg("ArkShareGroup", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId = p.reqI64("group_id");
        const auto        ark     = unwrapNt(c.nt().group().getShareCardArkJson(groupId).get(), "ArkShareGroup");
        return nlohmann::json{{"arkMsg", ark}};
    });

    ctx.reg("set_group_leave", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId   = p.reqI64("group_id");
        const bool        isDismiss = p.flag("is_dismiss", false);
        if (isDismiss) {
            unwrapNt(c.nt().group().dismiss(groupId).get(), "set_group_leave");
        } else {
            unwrapNt(c.nt().group().quit(groupId).get(), "set_group_leave");
        }
        return nullptr;
    });

    ctx.reg("set_group_special_title", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId  = p.reqI64("group_id");
        const auto        userId   = p.reqI64("user_id");
        const auto        title    = p.str("special_title");
        const auto        duration = p.i64("duration", -1);
        unwrapNt(c.nt().group().setSpecialTitle(groupId, userId, title, duration).get(), "set_group_special_title");
        return nullptr;
    });

    ctx.reg("set_group_sign", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId = p.reqI64("group_id");
        unwrapNt(c.nt().group().signIn(groupId).get(), "set_group_sign");
        return nullptr;
    });
    ctx.alias("send_group_sign", "set_group_sign");

    ctx.reg("get_essence_msg_list", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId   = p.reqI64("group_id");
        const auto        list      = unwrapNt(c.nt().group().getEssenceMessages(groupId).get(), "get_essence_msg_list");
        const auto        groupCode = std::to_string(groupId);
        const auto        groupPeer = CloverNT::Nt::Peer::groupPeer(groupCode);
        const auto        mediaOpts = c.router.mediaFormatOptions();
        nlohmann::json    arr       = nlohmann::json::array();

        for (const auto& e: list) {
            std::int64_t   senderTime = 0;
            std::int32_t   effMsgId   = 0;
            nlohmann::json content    = nlohmann::json::array();

            std::optional<CloverNT::Nt::MessageRecord> resolvedRec;
            std::string                                lookupMsgId = e.msgId;
            if (lookupMsgId.empty() && e.msgSeq > 0) {
                if (const auto indexed = c.router.messageIds().lookupBySeq(
                            static_cast<std::int32_t>(CloverNT::Nt::ChatType::Group), groupCode, e.msgSeq)) {
                    lookupMsgId = indexed->msgId;
                    effMsgId    = indexed->messageId;
                }
            }
            if (!lookupMsgId.empty()) {
                if (auto r = c.nt().message().getMessage(groupPeer, lookupMsgId).get(); r && r->has_value()) {
                    resolvedRec = std::move(**r);
                }
            }
            if (!resolvedRec && e.msgSeq > 0) {
                if (auto r = c.nt().message().getSingleMessageBySeq(groupPeer, e.msgSeq).get(); r && r->has_value()) {
                    resolvedRec = std::move(**r);
                }
            }
            if (resolvedRec) {
                senderTime = resolvedRec->timestamp;
                effMsgId   = c.router.recordMessageRecord(*resolvedRec);
                content    = segmentsToJsonArray(toOb11Segments(resolvedRec->segments,
                                                                resolvedRec->quote,
                                                                mediaOpts,
                                                                &c.router.messageIds(),
                                                                resolvedRec->chatType,
                                                                resolvedRec->peerUid,
                                                                resolvedRec->groupId));
            } else {
                if (effMsgId == 0) {
                    effMsgId = c.router.messageIds().resolveMessageId(
                            static_cast<std::int32_t>(CloverNT::Nt::ChatType::Group),
                            groupCode,
                            groupId,
                            e.msgId,
                            e.msgSeq,
                            e.msgRandom,
                            e.senderUin);
                }
                if (!e.contentSummary.empty()) {
                    content.push_back(nlohmann::json{
                            {"type", "text"},
                            {"data", {{"text", e.contentSummary}}},
                    });
                }
            }

            arr.push_back(nlohmann::json{
                    {"sender_id", e.senderUin},
                    {"sender_nick", e.senderName},
                    {"sender_time", senderTime},
                    {"operator_id", e.operatorUin},
                    {"operator_nick", e.operatorName},
                    {"operator_time", e.addTime},
                    {"message_id", effMsgId},
                    {"msg_seq", e.msgSeq},
                    {"msg_random", e.msgRandom},
                    {"content", std::move(content)},
            });
        }
        return arr;
    });

    auto handleEssenceMutate = [](ActionContext& c, const nlohmann::json& params, const bool isAdd) -> nlohmann::json {
        const ParamReader p{params};
        const auto        rawId   = p.reqStr("message_id");
        const auto        target  = c.router.resolveMessageTargetByAny(rawId);
        auto              groupId = p.i64("group_id", 0);
        if (groupId <= 0 && target) {
            groupId = target->groupId;
        }
        if (groupId <= 0) {
            throw std::runtime_error("Unable to resolve group_id for message_id=" + rawId);
        }
        const std::string effMsgId = (target && !target->msgId.empty()) ? target->msgId : rawId;
        if (!effMsgId.empty()) {
            if (isAdd) {
                unwrapNt(c.nt().group().addEssenceMessage(groupId, effMsgId).get(), "set_essence_msg");
            } else {
                unwrapNt(c.nt().group().removeEssenceMessage(groupId, effMsgId).get(), "delete_essence_msg");
            }
        } else if (target && target->msgSeq > 0) {
            if (isAdd) {
                unwrapNt(c.nt().group().addEssenceMessageBySeq(groupId, target->msgSeq, target->msgRandom).get(),
                         "set_essence_msg");
            } else {
                unwrapNt(c.nt().group().removeEssenceMessageBySeq(groupId, target->msgSeq, target->msgRandom).get(),
                         "delete_essence_msg");
            }
        } else {
            throw std::runtime_error("Unable to resolve target message for essence update: " + rawId);
        }
        return nullptr;
    };

    ctx.reg("set_essence_msg", [handleEssenceMutate](ActionContext& c, const nlohmann::json& params) {
        return handleEssenceMutate(c, params, true);
    });
    ctx.reg("delete_essence_msg", [handleEssenceMutate](ActionContext& c, const nlohmann::json& params) {
        return handleEssenceMutate(c, params, false);
    });

    ctx.reg("_send_group_notice", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId = p.reqI64("group_id");
        const auto        content = p.reqStr("content");
        const auto        image   = p.str("image");
        const bool        pinned  = p.flag("pinned", p.i32("pinned", 0) != 0);
        const auto        id =
                unwrapNt(c.nt().group().sendAnnouncement(groupId, content, image, pinned).get(), "_send_group_notice");
        return nlohmann::json{{"notice_id", id}};
    });
    ctx.alias("send_group_notice", "_send_group_notice");

    ctx.reg("_get_group_notice", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId = p.reqI64("group_id");
        const auto        list    = unwrapNt(c.nt().group().getAnnouncements(groupId).get(), "_get_group_notice");
        nlohmann::json    arr     = nlohmann::json::array();
        for (const auto& n: list) {
            nlohmann::json images = nlohmann::json::array();
            if (!n.imageId.empty()) {
                images.push_back(nlohmann::json{
                        {"id", n.imageId},
                        {"width", std::to_string(n.imageWidth)},
                        {"height", std::to_string(n.imageHeight)},
                });
            }
            arr.push_back(nlohmann::json{
                    {"notice_id", n.noticeId},
                    {"sender_id", n.senderUin},
                    {"publish_time", n.publishTime},
                    {"message",
                     {
                             {"text", n.content},
                             {"images", std::move(images)},
                     }},
            });
        }
        return arr;
    });
    ctx.alias("get_group_notice", "_get_group_notice");

    ctx.reg("_del_group_notice", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId  = p.reqI64("group_id");
        const auto        noticeId = p.reqStr("notice_id");
        unwrapNt(c.nt().group().deleteAnnouncement(groupId, noticeId).get(), "_del_group_notice");
        return nullptr;
    });
    ctx.alias("delete_group_notice", "_del_group_notice");
    ctx.alias("del_group_notice", "_del_group_notice");
}

} // namespace CloverOneBot11::Protocol
