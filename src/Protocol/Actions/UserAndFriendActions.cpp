#include <CloverOneBot11/Protocol/ActionContext.hpp>

#include <algorithm>

namespace CloverOneBot11::Protocol {

void registerUserAndFriendActions(ActionContext& ctx) {
    ctx.reg("send_like", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        userId = p.reqI64("user_id");
        const auto        times  = std::clamp(p.i32("times", 1), 1, 20);
        unwrapNt(c.nt().friends().sendLike(userId, times).get(), "send_like");
        return nullptr;
    });

    ctx.reg("get_login_info", [](ActionContext& c, const nlohmann::json&) -> nlohmann::json {
        const auto info = unwrapNt(c.nt().auth().getSelfInfo().get(), "get_login_info");
        c.router.setSelfIdHint(info.uin);
        return nlohmann::json{
                {"user_id", info.uin},
                {"nickname", info.nickname},
        };
    });

    ctx.reg("set_qq_profile", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader          p{params};
        CloverNT::Nt::ProfilePatch patch;
        if (p.has("nickname")) {
            patch.nickname = p.str("nickname");
        }
        if (p.hasAny({"personal_note", "signature", "long_nick"})) {
            patch.signature = p.strAny({"personal_note", "signature", "long_nick"});
        }
        if (p.has("sex")) {
            patch.sex = parseSexCode(p.str("sex"));
        }
        if (p.has("birthday_year")) {
            patch.birthdayYear = p.i32("birthday_year");
        }
        if (p.has("birthday_month")) {
            patch.birthdayMonth = p.i32("birthday_month");
        }
        if (p.has("birthday_day")) {
            patch.birthdayDay = p.i32("birthday_day");
        }
        unwrapNt(c.nt().user().setSelfProfile(std::move(patch)).get(), "set_qq_profile");
        return nullptr;
    });

    ctx.reg("set_qq_avatar", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        file = p.reqStr("file");
        unwrapNt(c.nt().user().setSelfAvatar(file).get(), "set_qq_avatar");
        return nullptr;
    });

    ctx.reg("set_online_status", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader              p{params};
        CloverNT::Nt::OnlineStatusInfo st;
        st.status        = static_cast<std::int32_t>(p.i64Any({"status"}, 10));
        st.extStatus     = static_cast<std::int32_t>(p.i64Any({"ext_status", "extStatus"}, 0));
        st.batteryStatus = static_cast<std::int32_t>(p.i64Any({"battery_status", "batteryStatus"}, 0));
        st.customText    = p.strAny({"custom_text", "wording"});
        st.customFaceId  = static_cast<std::int32_t>(p.i64Any({"custom_face_id", "face_id"}, 0));
        unwrapNt(c.nt().user().setOnlineStatus(std::move(st)).get(), "set_online_status");
        return nullptr;
    });

    ctx.reg("set_diy_online_status", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader              p{params};
        CloverNT::Nt::OnlineStatusInfo st;
        st.status       = 10;
        st.extStatus    = 2000;
        st.customText   = p.reqStrAny({"wording", "custom_text"});
        st.customFaceId = static_cast<std::int32_t>(p.i64Any({"face_id", "faceId", "custom_face_id"}, 0));
        unwrapNt(c.nt().user().setOnlineStatus(std::move(st)).get(), "set_diy_online_status");
        return nullptr;
    });

    ctx.reg("get_user_status", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        userId  = p.i64("user_id", c.router.currentSelfId());
        const bool        noCache = p.flag("no_cache", false);
        if (userId <= 0) {
            throw BadRequestError("Missing 'user_id'");
        }
        const auto st = unwrapNt(c.nt().onlineStatus().getUserStatus(userId, noCache).get(), "get_user_status");
        return nlohmann::json{
                {"user_id", st.uin != 0 ? st.uin : userId},
                {"uid", st.uid},
                {"status", st.status},
                {"ext_status", st.extStatus},
                {"battery_status", st.batteryStatus},
                {"custom_text", st.customText},
                {"custom_face_id", st.customFaceId},
                {"term_desc", st.termDesc},
        };
    });

    ctx.reg("get_stranger_info", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        userId  = p.reqI64("user_id");
        const bool        noCache = p.flag("no_cache", false);
        const auto        profOpt = unwrapNt(c.nt().user().getProfile(userId, noCache).get(), "get_stranger_info");
        if (!profOpt) {
            throw std::runtime_error("User profile not found");
        }
        const auto& u = *profOpt;
        return nlohmann::json{
                {"user_id", u.uin},
                {"uid", u.uid},
                {"nickname", u.nickname},
                {"remark", u.remark},
                {"sex", sexToOb11(u.sex)},
                {"age", u.age},
                {"qid", u.qid},
                {"qqLevel", u.level},
                {"level", u.level},
                {"login_days", u.loginDays},
                {"long_nick", u.signature},
                {"reg_time", u.registerTime},
                {"is_vip", u.isVip},
                {"is_years_vip", false},
                {"birthday_year", u.birthdayYear},
                {"birthday_month", u.birthdayMonth},
                {"birthday_day", u.birthdayDay},
                {"country", u.country},
                {"province", u.province},
                {"city", u.city},
                {"is_buddy", u.isBuddy},
        };
    });

    ctx.reg("get_friend_list", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const bool        noCache = p.flag("no_cache", false);
        const auto        list    = unwrapNt(c.nt().friends().getList(noCache).get(), "get_friend_list");
        nlohmann::json    arr     = nlohmann::json::array();
        for (const auto& f: list) {
            arr.push_back(nlohmann::json{
                    {"user_id", f.uin},
                    {"uid", f.uid},
                    {"nickname", f.nickname},
                    {"remark", f.remark},
                    {"sex", sexToOb11(f.sex)},
                    {"age", f.age},
                    {"qid", f.qid},
                    {"level", f.level},
                    {"category_id", f.categoryId},
            });
        }
        return arr;
    });

    ctx.reg("get_friends_with_category", [](ActionContext& c, const nlohmann::json&) -> nlohmann::json {
        const auto     cats    = unwrapNt(c.nt().friends().getCategories().get(), "get_friends_with_category");
        const auto     friends = unwrapNt(c.nt().friends().getList(false).get(), "get_friends_with_category");
        nlohmann::json out     = nlohmann::json::array();
        for (const auto& cat: cats) {
            nlohmann::json buddyList = nlohmann::json::array();
            for (const auto& f: friends) {
                if (f.categoryId == cat.categoryId) {
                    buddyList.push_back(nlohmann::json{
                            {"user_id", f.uin},
                            {"uid", f.uid},
                            {"nickname", f.nickname},
                            {"remark", f.remark},
                            {"sex", sexToOb11(f.sex)},
                            {"age", f.age},
                    });
                }
            }
            out.push_back(nlohmann::json{
                    {"categoryId", cat.categoryId},
                    {"categorySortId", cat.sortId},
                    {"categoryName", cat.categoryName},
                    {"categoryMbCount", static_cast<int>(buddyList.size())},
                    {"buddyList", std::move(buddyList)},
            });
        }
        return out;
    });

    ctx.reg("is_friend", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        userId  = p.reqI64("user_id");
        const bool        isBuddy = unwrapNt(c.nt().friends().isBuddy(userId).get(), "is_friend");
        return nlohmann::json{{"is_friend", isBuddy}, {"yes", isBuddy}};
    });

    ctx.reg("set_friend_remark", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        userId = p.reqI64("user_id");
        const auto        remark = p.str("remark");
        unwrapNt(c.nt().friends().setRemark(userId, remark).get(), "set_friend_remark");
        return nullptr;
    });

    ctx.reg("set_friend_category", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        userId     = p.reqI64("user_id");
        const auto        categoryId = static_cast<std::int32_t>(p.reqI64Any({"category_id", "categoryId"}));
        unwrapNt(c.nt().friends().setCategory(userId, categoryId).get(), "set_friend_category");
        return nullptr;
    });

    ctx.reg("add_friend_category", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        name = p.reqStrAny({"name", "category_name", "categoryName"});
        unwrapNt(c.nt().friends().addCategory(name).get(), "add_friend_category");
        return nullptr;
    });

    ctx.reg("rename_friend_category", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        categoryId = static_cast<std::int32_t>(p.reqI64Any({"category_id", "categoryId"}));
        const auto        newName    = p.reqStrAny({"new_name", "name", "category_name", "categoryName"});
        unwrapNt(c.nt().friends().renameCategory(categoryId, newName).get(), "rename_friend_category");
        return nullptr;
    });

    ctx.reg("delete_friend_category", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        categoryId = static_cast<std::int32_t>(p.reqI64Any({"category_id", "categoryId"}));
        unwrapNt(c.nt().friends().deleteCategory(categoryId).get(), "delete_friend_category");
        return nullptr;
    });

    ctx.reg("set_friend_top", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        userId = p.reqI64("user_id");
        const bool        isTop  = p.flag("enable", p.flag("is_top", true));
        unwrapNt(c.nt().friends().setTop(userId, isTop).get(), "set_friend_top");
        return nullptr;
    });

    ctx.reg("set_friend_block", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        userId = p.reqI64("user_id");
        const bool        block  = p.flag("enable", p.flag("block", true));
        unwrapNt(c.nt().friends().setBlock(userId, block).get(), "set_friend_block");
        return nullptr;
    });
    ctx.alias("set_blacklist", "set_friend_block");

    ctx.reg("delete_friend", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        userId = p.reqI64("user_id");
        const bool        block  = p.flag("temp_block", p.flag("block", false));
        unwrapNt(c.nt().friends().deleteFriend(userId, block).get(), "delete_friend");
        return nullptr;
    });
    ctx.alias("delete_unidirectional_friend", "delete_friend");

    ctx.reg("get_profile_like", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        userId = p.i64("user_id", c.router.currentSelfId());
        const auto        start  = p.i32("start", 0);
        const auto        count  = std::clamp(p.i32("count", 20), 1, 100);
        if (userId <= 0) {
            throw BadRequestError("Missing 'user_id'");
        }
        const auto peerOpt = c.router.resolvePrivatePeer(userId);
        if (!peerOpt || peerOpt->peerUid.empty()) {
            throw std::runtime_error("Unable to resolve UID for user_id");
        }
        const nlohmann::json reqArgs = nlohmann::json::array({
                nlohmann::json{
                        {"friendUids", nlohmann::json::array({peerOpt->peerUid})},
                        {"basic", 1},
                        {"vote", 1},
                        {"favorite", 0},
                        {"userProfile", 1},
                        {"type", 2},
                        {"start", start},
                        {"limit", count},
                },
        });
        const auto           rawResp = unwrapNt(
                c.nt().invokeKernel("NodeIKernelProfileLikeService", "getBuddyProfileLike", reqArgs.dump()).get(),
                "get_profile_like");
        auto parsed = nlohmann::json::parse(rawResp, nullptr, false);
        if (parsed.is_discarded()) {
            return nlohmann::json{{"raw", rawResp}};
        }
        return parsed;
    });

    ctx.reg("get_qq_avatar", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        userId = p.reqI64("user_id");
        const auto        size   = p.i32("size", 640);
        return nlohmann::json{{"url", c.nt().avatar().getUserAvatarUrl(userId, size)}};
    });

    ctx.reg("ArkSharePeer", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        if (const auto groupId = p.i64("group_id", 0); groupId > 0) {
            const auto ark = unwrapNt(c.nt().group().getShareCardArkJson(groupId).get(), "ArkSharePeer");
            return nlohmann::json{{"arkMsg", ark}};
        }
        const auto userId = p.reqI64("user_id");
        const auto ark    = unwrapNt(c.nt().friends().getShareCardArkJson(userId).get(), "ArkSharePeer");
        return nlohmann::json{{"arkMsg", ark}};
    });

    ctx.reg("get_cookies", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        domain  = p.str("domain", "qun.qq.com");
        const auto        cookies = unwrapNt(c.nt().auth().getCookies(domain).get(), "get_cookies");
        return nlohmann::json{{"cookies", cookies}};
    });

    ctx.reg("get_csrf_token", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        domain = p.str("domain", "qun.qq.com");
        const auto        token  = unwrapNt(c.nt().auth().getCsrfToken(domain).get(), "get_csrf_token");
        return nlohmann::json{{"token", static_cast<std::int32_t>(token)}};
    });

    ctx.reg("get_credentials", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        domain = p.str("domain", "qun.qq.com");
        const auto        creds  = unwrapNt(c.nt().auth().getWebCredentials(domain).get(), "get_credentials");
        return nlohmann::json{
                {"cookies", creds.cookies},
                {"csrf_token", static_cast<std::int32_t>(creds.bkn)},
        };
    });

    ctx.reg("get_skey", [](ActionContext& c, const nlohmann::json&) -> nlohmann::json {
        const auto skey = unwrapNt(c.nt().auth().getSkey().get(), "get_skey");
        return nlohmann::json{{"skey", skey}};
    });

    ctx.reg("get_pskey", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        domains = p.strList("domains");
        if (!domains.empty()) {
            const auto mapRes = unwrapNt(c.nt().ticket().getPskeys(domains).get(), "get_pskey");
            return nlohmann::json{{"pskeys", mapRes}};
        }
        const auto domain = p.str("domain", "qun.qq.com");
        const auto pskey  = unwrapNt(c.nt().auth().getPskey(domain).get(), "get_pskey");
        return nlohmann::json{{"pskey", pskey}, {"domain", domain}};
    });

    ctx.reg("get_clientkey", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto ck = p.flag("force", false) ? unwrapNt(c.nt().ticket().forceFetchClientKey().get(), "get_clientkey")
                                               : unwrapNt(c.nt().auth().getClientKey().get(), "get_clientkey");
        return nlohmann::json{{"clientkey", ck.clientKey}, {"expire_time", ck.expireTime}};
    });
}

} // namespace CloverOneBot11::Protocol
