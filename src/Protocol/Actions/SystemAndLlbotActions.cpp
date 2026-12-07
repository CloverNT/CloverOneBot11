#include <CloverOneBot11/Crypto/Codec.hpp>
#include <CloverOneBot11/Protocol/ActionContext.hpp>
#include <CloverOneBot11/Protocol/EventSerializer.hpp>
#include <CloverOneBot11/Protocol/QuickOperation.hpp>
#include <CloverOneBot11/Protocol/WireProto.hpp>

#include <algorithm>

#ifndef CLOVER_OB11_VERSION
    #define CLOVER_OB11_VERSION "1.0.0"
#endif

namespace CloverOneBot11::Protocol {

void registerSystemAndLlbotActions(ActionContext& ctx) {
    ctx.reg(".handle_quick_operation", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        context   = p.jsonField("context");
        const auto        operation = p.jsonField("operation");
        if (!context.is_object() || !operation.is_object()) {
            throw BadRequestError("Missing 'context' or 'operation' object");
        }
        executeQuickOperation(context, operation, [&c](const std::string_view subAction, nlohmann::json subParams) {
            c.router.enqueueBackgroundAction(std::string{subAction}, std::move(subParams), false);
        });
        return nullptr;
    });
    ctx.alias("handle_quick_operation", ".handle_quick_operation");

    ctx.reg("can_send_image", [](ActionContext& c, const nlohmann::json&) -> nlohmann::json {
        return nlohmann::json{{"yes", c.nt().system().canSendImage()}};
    });

    ctx.reg("can_send_record", [](ActionContext& c, const nlohmann::json&) -> nlohmann::json {
        return nlohmann::json{{"yes", c.nt().system().canSendRecord()}};
    });

    ctx.reg("get_status", [](ActionContext& c, const nlohmann::json&) -> nlohmann::json {
        const auto    st      = c.nt().system().getStatus();
        const auto    hooks   = c.router.runtimeHooks();
        std::uint64_t pktRecv = 0;
        std::uint64_t pktSent = 0;
        if (hooks.getPacketCounters) {
            const auto [r, s] = hooks.getPacketCounters();
            pktRecv           = r;
            pktSent           = s;
        }
        return buildStatusJson(st, pktRecv, pktSent);
    });

    ctx.reg("get_version_info", [](ActionContext& c, const nlohmann::json&) -> nlohmann::json {
        const auto ver = c.nt().system().getVersionInfo();
        return nlohmann::json{
                {"app_name", "CloverOneBot11"},
                {"app_version", CLOVER_OB11_VERSION},
                {"protocol_version", "v11"},
                {"nt_protocol", ver.runtimeMode},
                {"qq_version", ver.qqVersion},
                {"build_id", ver.buildId},
        };
    });

    ctx.reg("clean_cache", [](ActionContext& c, const nlohmann::json&) -> nlohmann::json {
        unwrapNt(c.nt().file().cleanCache().get(), "clean_cache");
        return nullptr;
    });

    ctx.reg("set_restart", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        delayMs = std::clamp(p.i32("delay", 0), 0, 60000);
        const auto        hooks   = c.router.runtimeHooks();
        if (hooks.requestRestart) {
            hooks.requestRestart(delayMs);
        }
        return nullptr;
    });

    ctx.reg("ocr_image", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        image = p.reqStrAny({"image", "file"});
        const auto        ocr   = unwrapNt(c.nt().emoji().ocrImage(image).get(), "ocr_image");
        nlohmann::json    texts = nlohmann::json::array();
        for (const auto& det: ocr.detections) {
            texts.push_back(nlohmann::json{
                    {"text", det.text},
                    {"confidence", det.confidence},
                    {"coordinates", nlohmann::json::array()},
            });
        }
        if (texts.empty() && !ocr.fullText.empty()) {
            texts.push_back(nlohmann::json{
                    {"text", ocr.fullText},
                    {"confidence", 100},
                    {"coordinates", nlohmann::json::array()},
            });
        }
        return nlohmann::json{
                {"texts", std::move(texts)},
                {"full_text", ocr.fullText},
                {"language", ""},
        };
    });
    ctx.alias(".ocr_image", "ocr_image");

    ctx.reg("fetch_custom_face", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        count = p.i32("count", 48);
        const auto        faces = unwrapNt(c.nt().emoji().getFavEmojis(count).get(), "fetch_custom_face");
        nlohmann::json    arr   = nlohmann::json::array();
        for (const auto& f: faces) {
            arr.push_back(!f.url.empty() ? f.url : f.filePath);
        }
        return arr;
    });

    ctx.reg("fetch_mface_key", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        auto              ids = p.strList("emoji_ids");
        if (ids.empty()) {
            ids.push_back(p.reqStr("emoji_id"));
        }
        const auto     pkgId = p.i32("emoji_package_id", 0);
        nlohmann::json keys  = nlohmann::json::array();
        for (const auto& id: ids) {
            const auto detail = unwrapNt(c.nt().emoji().fetchMarketFaceInfo(id, {}, pkgId).get(), "fetch_mface_key");
            keys.push_back(detail.key);
        }
        return keys;
    });

    ctx.reg("get_recent_contact", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        count   = p.i32("count", 20);
        const auto        recents = unwrapNt(c.nt().recent().getList(count).get(), "get_recent_contact");
        nlohmann::json    arr     = nlohmann::json::array();
        for (const auto& item: recents) {
            arr.push_back(nlohmann::json{
                    {"chatType", item.chatType},
                    {"peerUid", item.peerUid},
                    {"peerUin", std::to_string(item.peerUin)},
                    {"peerName", item.peerName},
                    {"remark", item.remark},
                    {"msgTime", std::to_string(item.msgTime)},
                    {"msgId", item.msgId},
                    {"unreadCnt", item.unreadCount},
                    {"pinned", item.pinned},
                    {"summary", item.summary},
            });
        }
        return arr;
    });
    ctx.alias("get_recent_contact_list", "get_recent_contact");

    ctx.reg("create_collection", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        text = p.reqStrAny({"rawData", "text", "brief"});
        const auto        cid  = unwrapNt(c.nt().collection().createTextCollection(text).get(), "create_collection");
        return nlohmann::json{{"cid", cid}};
    });

    ctx.reg("get_collection_list", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        category = p.i32("category", 0);
        const auto        count    = p.i32("count", 50);
        const auto        items = unwrapNt(c.nt().collection().getList(category, count).get(), "get_collection_list");
        nlohmann::json    arr   = nlohmann::json::array();
        for (const auto& item: items) {
            arr.push_back(nlohmann::json{
                    {"cid", item.cid},
                    {"category", item.category},
                    {"status", item.status},
                    {"create_time", item.createTime},
                    {"modify_time", item.modifyTime},
                    {"author_uin", item.authorUin},
                    {"author_name", item.authorName},
                    {"summary", item.summary},
            });
        }
        return arr;
    });

    ctx.reg("get_robot_uin_range", [](ActionContext& c, const nlohmann::json&) -> nlohmann::json {
        const auto     robots = unwrapNt(c.nt().robot().getAllRobots().get(), "get_robot_uin_range");
        nlohmann::json arr    = nlohmann::json::array();
        for (const auto& r: robots) {
            arr.push_back(nlohmann::json{
                    {"uin", r.uin},
                    {"uid", r.uid},
                    {"name", r.name},
                    {"desc", r.desc},
                    {"avatar_url", r.avatarUrl},
            });
        }
        return arr;
    });
    ctx.alias("get_all_robots", "get_robot_uin_range");

    ctx.reg("get_guild_service_profile", [](ActionContext& c, const nlohmann::json&) -> nlohmann::json {
        if (c.nt().isReady()) {
            if (auto prof = c.nt().guild().getSelfProfile().get()) {
                return nlohmann::json{
                        {"tiny_id", prof->tinyId.empty() ? "0" : prof->tinyId},
                        {"nickname", prof->nickname},
                        {"avatar_url", prof->avatarUrl},
                };
            }
        }
        return nlohmann::json{
                {"tiny_id", "0"},
                {"nickname", ""},
                {"avatar_url", ""},
        };
    });

    ctx.reg("get_guild_list", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto     list = unwrapNt(c.nt().guild().getGuildList(p.flag("no_cache", false)).get(), "get_guild_list");
        nlohmann::json arr  = nlohmann::json::array();
        for (const auto& g: list) {
            arr.push_back(nlohmann::json{
                    {"guild_id", g.guildId},
                    {"guild_name", g.guildName},
                    {"guild_display_id", g.guildNumber},
                    {"avatar_url", g.avatarUrl},
                    {"member_count", g.memberCount},
                    {"join_time", g.joinTime},
            });
        }
        return arr;
    });

    ctx.reg("get_guild_channel_list", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        guildId = p.reqStr("guild_id");
        const auto        list    = unwrapNt(c.nt().guild().getChannelList(guildId, p.flag("no_cache", false)).get(),
                                             "get_guild_channel_list");
        nlohmann::json    arr     = nlohmann::json::array();
        for (const auto& ch: list) {
            arr.push_back(nlohmann::json{
                    {"owner_guild_id", ch.guildId},
                    {"channel_id", ch.channelId},
                    {"channel_name", ch.channelName},
                    {"channel_type", ch.channelType},
                    {"category_id", ch.categoryId},
                    {"category_name", ch.categoryName},
            });
        }
        return arr;
    });

    auto handleGetRKey = [](ActionContext& c, const bool serverStyle) -> nlohmann::json {
        const auto reqBody  = buildHighwayDownloadRKeyReq();
        const auto respBody = unwrapNt(c.nt().system().callOidb(0x9067U, 202U, reqBody).get(), "get_rkey");
        const auto items    = parseHighwayDownloadRKeyResp(respBody);
        if (items.empty()) {
            throw std::runtime_error("get_rkey: empty RKey list returned by OIDB 0x9067_202");
        }

        nlohmann::json rkeys = nlohmann::json::array();
        std::string    privateRkey;
        std::string    groupRkey;
        std::uint64_t  expiredTime = 0;

        for (const auto& item: items) {
            if (item.type == "private" && privateRkey.empty()) {
                privateRkey = item.rkey;
                expiredTime = item.createdAt + item.ttlSec;
            } else if (item.type == "group" && groupRkey.empty()) {
                groupRkey = item.rkey;
                if (expiredTime == 0) {
                    expiredTime = item.createdAt + item.ttlSec;
                }
            }
            rkeys.push_back(nlohmann::json{
                    {"type", item.type},
                    {"rkey", item.rkey},
                    {"created_at", item.createdAt},
                    {"ttl", std::to_string(item.ttlSec)},
            });
        }

        if (serverStyle) {
            return nlohmann::json{
                    {"private_rkey", privateRkey},
                    {"group_rkey", groupRkey},
                    {"expired_time", expiredTime},
                    {"rkeys", std::move(rkeys)},
            };
        }
        return nlohmann::json{{"rkeys", std::move(rkeys)}};
    };

    ctx.reg("get_rkey", [handleGetRKey](ActionContext& c, const nlohmann::json&) { return handleGetRKey(c, false); });
    ctx.reg("get_rkey_server",
            [handleGetRKey](ActionContext& c, const nlohmann::json&) { return handleGetRKey(c, true); });

    ctx.reg("send_pb", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        cmd     = p.reqStrAny({"cmd", "command"});
        const auto        hexData = p.reqStrAny({"hex", "data"});
        const auto        timeout = static_cast<std::uint32_t>(std::clamp(p.i32("timeout", 10000), 500, 60000));
        const auto        bytes   = decodeHexBytes(hexData);
        if (!bytes) {
            throw BadRequestError("Invalid hex string in 'hex'/'data'");
        }
        const auto respBytes = unwrapNt(c.nt().system().sendMsfRequest(cmd, *bytes, timeout).get(), "send_pb");
        return nlohmann::json{
                {"cmd", cmd},
                {"hex", Crypto::toHexLower(respBytes)},
                {"data", Crypto::toHexLower(respBytes)},
        };
    });
    ctx.alias("send_packet", "send_pb");

    ctx.reg("debug", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        service  = p.reqStrAny({"interfaceName", "service"});
        const auto        method   = p.reqStrAny({"methodName", "method"});
        const auto        argsVal  = p.jsonField("args");
        const std::string argsJson = argsVal.is_array()
                                             ? argsVal.dump()
                                             : (argsVal.is_null() ? "[]" : nlohmann::json::array({argsVal}).dump());
        const auto        raw      = unwrapNt(c.nt().invokeKernel(service, method, argsJson).get(), "debug");
        auto              parsed   = nlohmann::json::parse(raw, nullptr, false);
        return parsed.is_discarded() ? nlohmann::json(raw) : parsed;
    });

    ctx.reg("get_config", [](ActionContext& c, const nlohmann::json&) -> nlohmann::json {
        const auto hooks = c.router.runtimeHooks();
        if (hooks.getConfig) {
            return settingsToJson(hooks.getConfig(), true);
        }
        return settingsToJson(makeDefaultPluginSettings(), true);
    });

    ctx.reg("set_config", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        if (!params.is_object() || params.empty()) {
            throw BadRequestError("Missing configuration object");
        }
        const auto hooks = c.router.runtimeHooks();
        if (!hooks.setConfig) {
            throw std::runtime_error("Runtime configuration persistence is not attached");
        }
        const auto nextSettings = parseAndMigrateConfigJson(params);
        hooks.setConfig(nextSettings);
        return nullptr;
    });

    ctx.reg("get_supported_actions",
            [](ActionContext& c, const nlohmann::json&) -> nlohmann::json { return c.router.supportedActions(); });
}

} // namespace CloverOneBot11::Protocol
