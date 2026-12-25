#include <CloverNT/Nt/Services.hpp>
#include <CloverOneBot11/Protocol/JsonParams.hpp>
#include <CloverOneBot11/Protocol/MessageConverter.hpp>

#include <chrono>
#include <concepts>
#include <format>
#include <string>
#include <string_view>
#include <type_traits>

namespace CloverOneBot11::Protocol {
namespace {

    [[nodiscard]] auto escapeXmlAttr(const std::string_view text) -> std::string {
        std::string out;
        out.reserve(text.size());
        for (const char ch: text) {
            switch (ch) {
            case '&':
                out.append("&amp;");
                break;
            case '<':
                out.append("&lt;");
                break;
            case '>':
                out.append("&gt;");
                break;
            case '"':
                out.append("&quot;");
                break;
            default:
                out.push_back(ch);
                break;
            }
        }
        return out;
    }

    void applyMediaOptions(nlohmann::json&           data,
                           const std::string_view    localPathCandidate,
                           const MediaFormatOptions& mediaOpts) {
        const std::string curUrl           = data.value("url", "");
        const bool        hasRemoteHttpUrl = curUrl.starts_with("http://") || curUrl.starts_with("https://");

        std::string localRef{localPathCandidate};
        if (localRef.empty() && curUrl.starts_with("file://")) {
            localRef = curUrl;
        }

        if (mediaOpts.enableLocalFile2Url && mediaOpts.localFileToUrl && !hasRemoteHttpUrl && !localRef.empty()) {
            if (auto mapped = mediaOpts.localFileToUrl(localRef); !mapped.empty()) {
                data["url"] = std::move(mapped);
            }
        }

        if (mediaOpts.enableBase64 && !localRef.empty()) {
            if (auto b64 = readFileAsBase64(localRef, 32ULL * 1024ULL * 1024ULL); !b64.empty()) {
                if (!hasRemoteHttpUrl) {
                    data["file"] = "base64://" + b64;
                }
                data["base64"] = std::move(b64);
            }
        }
    }

    [[nodiscard]] auto tryExtractFlashFileSegment(const std::string_view jsonText) -> std::optional<Ob11Segment> {
        if (!jsonText.contains("flash")) {
            return std::nullopt;
        }
        const auto doc = nlohmann::json::parse(jsonText, nullptr, false);
        if (!doc.is_object()) {
            return std::nullopt;
        }
        const auto app = doc.value("app", "");
        if (app != "com.tencent.qq.flash_transfer" && app != "com.tencent.flashtransfer") {
            return std::nullopt;
        }

        std::string fileSetId;
        std::string title = doc.value("prompt", "");
        std::string shareLink;

        if (doc.contains("meta") && doc["meta"].is_object()) {
            for (const auto& [_, sub]: doc["meta"].items()) {
                if (!sub.is_object()) {
                    continue;
                }
                if (fileSetId.empty()) {
                    fileSetId = sub.value("fileSetId", sub.value("file_set_id", sub.value("fileset_id", "")));
                }
                if (shareLink.empty()) {
                    shareLink = sub.value("shareLink", sub.value("share_link", sub.value("jumpUrl", "")));
                }
                if (const auto t = sub.value("title", sub.value("name", "")); !t.empty()) {
                    title = t;
                }
            }
        }
        if (fileSetId.empty() && shareLink.empty()) {
            return std::nullopt;
        }

        nlohmann::json data = {
                {"file_set_id", fileSetId},
                {"title", title},
        };
        if (!shareLink.empty()) {
            data["share_link"] = shareLink;
        }
        return Ob11Segment{.type = "flash_file", .data = std::move(data)};
    }

    [[nodiscard]] auto buildFlashFileArkJson(const std::string& fileSetId, std::string title, std::string shareLink)
            -> std::string {
        if ((title.empty() || shareLink.empty()) && !fileSetId.empty()) {
            try {
                auto& nt = CloverNT::Nt::Client();
                if (nt.isReady()) {
                    if (auto info = nt.flashTransfer().getFileSetInfo(fileSetId).get(); info && info->has_value()) {
                        if (title.empty()) {
                            title = (*info)->name;
                        }
                        if (shareLink.empty()) {
                            shareLink = (*info)->shareLink;
                        }
                    }
                    if (shareLink.empty()) {
                        if (auto link = nt.flashTransfer().getShareLink(fileSetId).get(); link && !link->empty()) {
                            shareLink = std::move(*link);
                        }
                    }
                }
            } catch (...) {}
        }
        if (title.empty()) {
            title = "QQ闪传文件";
        }
        nlohmann::json ark{
                {"app", "com.tencent.qq.flash_transfer"},
                {"config", {{"autosize", 1}, {"forward", 1}, {"type", "normal"}}},
                {"desc", "QQ闪传"},
                {"meta",
                 {{"detail",
                   {
                           {"fileSetId", fileSetId},
                           {"title", title},
                           {"shareLink", shareLink},
                           {"jumpUrl", shareLink},
                   }}}},
                {"prompt", std::format("[闪传]{}", title)},
                {"ver", "1.0.0.0"},
                {"view", "detail"},
        };
        return ark.dump();
    }

} // namespace

auto toOb11Segments(const std::span<const CloverNT::Nt::MessageSegment> ntSegments,
                    const std::optional<CloverNT::Nt::QuotedMessage>&   quote,
                    const MediaFormatOptions&                           mediaOpts,
                    MessageIdStore* const                               idStore,
                    const std::int32_t                                  chatType,
                    const std::string_view                              peerUid,
                    const std::int64_t                                  groupId) -> std::vector<Ob11Segment> {
    std::vector<Ob11Segment> out;
    out.reserve(ntSegments.size() + (quote.has_value() ? 1U : 0U));

    auto resolveReplyIdString = [&](const std::string& msgId,
                                    const std::int64_t msgSeq,
                                    const std::int64_t senderUin,
                                    const std::string& senderUid,
                                    const std::int64_t timestamp) -> std::string {
        if (idStore != nullptr) {
            if (const auto shortId = idStore->resolveMessageId(
                        chatType, peerUid, groupId, msgId, msgSeq, 0, senderUin, senderUid, timestamp);
                shortId != 0) {
                return std::to_string(shortId);
            }
        }
        return msgId;
    };

    bool hasExplicitReply = false;
    for (const auto& s: ntSegments) {
        if (s.is<CloverNT::Nt::ReplySeg>()) {
            hasExplicitReply = true;
            break;
        }
    }

    if (quote && !hasExplicitReply) {
        const auto replyId =
                resolveReplyIdString(quote->msgId, quote->msgSeq, quote->senderUin, quote->senderUid, quote->timestamp);
        if (!replyId.empty()) {
            out.push_back(Ob11Segment{
                    .type = "reply",
                    .data = nlohmann::json::object({{"id", replyId}}),
            });
        }
    }

    for (const auto& seg: ntSegments) {
        seg.visit([&]<class SegT>(const SegT& s) {
            using T             = std::remove_cvref_t<SegT>;
            nlohmann::json data = nlohmann::json::object();

            if constexpr (std::same_as<T, CloverNT::Nt::TextSeg>) {
                data["text"] = s.text;
                out.push_back(Ob11Segment{.type = "text", .data = std::move(data)});
            } else if constexpr (std::same_as<T, CloverNT::Nt::AtSeg>) {
                data["qq"] = (s.uin != 0) ? std::to_string(s.uin) : (!s.uid.empty() ? s.uid : std::string{"0"});
                if (!s.name.empty()) {
                    data["name"] = s.name;
                }
                out.push_back(Ob11Segment{.type = "at", .data = std::move(data)});
            } else if constexpr (std::same_as<T, CloverNT::Nt::AtAllSeg>) {
                (void) s;
                data["qq"] = "all";
                out.push_back(Ob11Segment{.type = "at", .data = std::move(data)});
            } else if constexpr (std::same_as<T, CloverNT::Nt::FaceSeg>) {
                data["id"] = std::to_string(s.id);
                if (s.isLarge) {
                    data["sub_type"] = 1;
                }
                out.push_back(Ob11Segment{.type = "face", .data = std::move(data)});
            } else if constexpr (std::same_as<T, CloverNT::Nt::MarketFaceSeg>) {
                data["emoji_id"]         = s.emojiId;
                data["emoji_package_id"] = s.emojiPackageId;
                data["key"]              = s.key;
                if (!s.summary.empty()) {
                    data["summary"] = s.summary;
                }
                out.push_back(Ob11Segment{.type = "mface", .data = std::move(data)});
            } else if constexpr (std::same_as<T, CloverNT::Nt::ReplySeg>) {
                const auto replyId = resolveReplyIdString(s.msgId, s.msgSeq, s.senderUin, s.senderUid, 0);
                data["id"]         = !replyId.empty() ? replyId : std::string{"0"};
                out.push_back(Ob11Segment{.type = "reply", .data = std::move(data)});
            } else if constexpr (std::same_as<T, CloverNT::Nt::ImageSeg>) {
                const std::string fileVal = !s.file.empty() ? s.file : (!s.md5.empty() ? s.md5 : s.fileUuid);
                data["file"]              = fileVal;
                if (!s.url.empty()) {
                    data["url"] = s.url;
                }
                if (!s.summary.empty()) {
                    data["summary"] = s.summary;
                }
                if (s.subType != 0) {
                    data["sub_type"] = s.subType;
                }
                if (s.size > 0) {
                    data["file_size"] = std::to_string(s.size);
                }
                applyMediaOptions(data, s.path, mediaOpts);
                out.push_back(Ob11Segment{.type = "image", .data = std::move(data)});
            } else if constexpr (std::same_as<T, CloverNT::Nt::VoiceSeg>) {
                data["file"] = !s.file.empty() ? s.file : s.fileUuid;
                if (!s.url.empty()) {
                    data["url"] = s.url;
                }
                if (!s.path.empty()) {
                    data["path"] = s.path;
                }
                if (s.magic) {
                    data["magic"] = "1";
                }
                if (s.size > 0) {
                    data["file_size"] = std::to_string(s.size);
                }
                applyMediaOptions(data, s.path, mediaOpts);
                out.push_back(Ob11Segment{.type = "record", .data = std::move(data)});
            } else if constexpr (std::same_as<T, CloverNT::Nt::VideoSeg>) {
                data["file"] = !s.file.empty() ? s.file : s.fileUuid;
                if (!s.url.empty()) {
                    data["url"] = s.url;
                }
                if (!s.path.empty()) {
                    data["path"] = s.path;
                }
                if (s.size > 0) {
                    data["file_size"] = std::to_string(s.size);
                }
                applyMediaOptions(data, s.path, mediaOpts);
                out.push_back(Ob11Segment{.type = "video", .data = std::move(data)});
            } else if constexpr (std::same_as<T, CloverNT::Nt::FileSeg>) {
                data["file"] = !s.name.empty() ? s.name : s.file;
                if (!s.fileId.empty()) {
                    data["file_id"] = s.fileId;
                }
                if (!s.url.empty()) {
                    data["url"] = s.url;
                }
                if (s.size > 0) {
                    data["file_size"] = std::to_string(s.size);
                }
                if (!s.path.empty()) {
                    data["path"] = s.path;
                }
                applyMediaOptions(data, s.path, mediaOpts);
                out.push_back(Ob11Segment{.type = "file", .data = std::move(data)});
            } else if constexpr (std::same_as<T, CloverNT::Nt::JsonSeg>) {
                const std::string_view rawJson = s.data.empty() ? std::string_view{"{}"} : std::string_view{s.data};
                if (auto flashSeg = tryExtractFlashFileSegment(rawJson)) {
                    out.push_back(std::move(*flashSeg));
                } else {
                    data["data"] = std::string{rawJson};
                    out.push_back(Ob11Segment{.type = "json", .data = std::move(data)});
                }
            } else if constexpr (std::same_as<T, CloverNT::Nt::XmlSeg>) {
                data["data"] = s.data;
                if (s.serviceId != 0) {
                    data["id"] = std::to_string(s.serviceId);
                }
                out.push_back(Ob11Segment{.type = "xml", .data = std::move(data)});
            } else if constexpr (std::same_as<T, CloverNT::Nt::MarkdownSeg>) {
                data["content"] = s.content;
                out.push_back(Ob11Segment{.type = "markdown", .data = std::move(data)});
            } else if constexpr (std::same_as<T, CloverNT::Nt::DiceSeg>) {
                data["result"] = std::to_string(s.value > 0 ? s.value : 1);
                out.push_back(Ob11Segment{.type = "dice", .data = std::move(data)});
            } else if constexpr (std::same_as<T, CloverNT::Nt::RpsSeg>) {
                data["result"] = std::to_string(s.value > 0 ? s.value : 1);
                out.push_back(Ob11Segment{.type = "rps", .data = std::move(data)});
            } else if constexpr (std::same_as<T, CloverNT::Nt::PokeSeg>) {
                data["type"] = std::to_string(s.pokeType);
                data["id"]   = std::to_string(s.pokeId);
                if (!s.name.empty()) {
                    data["name"] = s.name;
                }
                out.push_back(Ob11Segment{.type = "poke", .data = std::move(data)});
            } else if constexpr (std::same_as<T, CloverNT::Nt::LocationSeg>) {
                data["lat"]     = std::format("{}", s.lat);
                data["lon"]     = std::format("{}", s.lon);
                data["title"]   = s.title;
                data["content"] = s.address;
                out.push_back(Ob11Segment{.type = "location", .data = std::move(data)});
            } else if constexpr (std::same_as<T, CloverNT::Nt::MusicSeg>) {
                data["type"] = s.platform;
                if (!s.id.empty()) {
                    data["id"] = s.id;
                }
                if (!s.url.empty()) {
                    data["url"] = s.url;
                }
                if (!s.audio.empty()) {
                    data["audio"] = s.audio;
                }
                if (!s.title.empty()) {
                    data["title"] = s.title;
                }
                if (!s.content.empty()) {
                    data["content"] = s.content;
                }
                if (!s.image.empty()) {
                    data["image"] = s.image;
                }
                out.push_back(Ob11Segment{.type = "music", .data = std::move(data)});
            } else if constexpr (std::same_as<T, CloverNT::Nt::ContactSeg>) {
                data["type"] = s.contactType.empty() ? std::string{"qq"} : s.contactType;
                data["id"]   = std::to_string(s.id);
                out.push_back(Ob11Segment{.type = "contact", .data = std::move(data)});
            } else if constexpr (std::same_as<T, CloverNT::Nt::ForwardSeg>) {
                data["id"] = s.resId;
                out.push_back(Ob11Segment{.type = "forward", .data = std::move(data)});
            } else if constexpr (std::same_as<T, CloverNT::Nt::RawSeg>) {
                data["text"] = !s.summary.empty() ? s.summary : s.payload;
                out.push_back(Ob11Segment{.type = "text", .data = std::move(data)});
            }
        });
    }

    return out;
}

auto toNtSegments(const std::span<const Ob11Segment> obSegments, const MessageIdStore* const idStore)
        -> std::vector<CloverNT::Nt::MessageSegment> {
    CloverNT::Nt::MessageBuilder builder;

    for (const auto& seg: obSegments) {
        const ParamReader d{seg.data};
        if (seg.type == "text") {
            builder.text(d.str("text"));
        } else if (seg.type == "at") {
            const auto qq   = d.str("qq");
            const auto name = d.str("name");
            if (qq == "all" || qq == "0") {
                builder.atAll();
            } else if (const auto uin = parseStrictInt64(qq, 0); uin > 0) {
                builder.at(uin, name);
            } else if (!qq.empty()) {
                builder.atUid(qq, name);
            }
        } else if (seg.type == "face") {
            const auto id      = d.i32("id", 0);
            const bool isLarge = d.i32("sub_type", 0) != 0;
            builder.face(id, isLarge);
        } else if (seg.type == "mface" || seg.type == "marketface") {
            builder.marketFace(d.str("emoji_id"), d.i32("emoji_package_id", 0), d.str("key"), d.str("summary"));
        } else if (seg.type == "reply") {
            const auto   rawId       = d.str("id");
            std::int64_t resolvedSeq = d.i64("seq", 0);
            std::string  resolvedMsgId;
            if (idStore != nullptr && !rawId.empty()) {
                if (const auto entry = idStore->lookupAny(rawId)) {
                    resolvedMsgId = entry->msgId;
                    if (resolvedSeq == 0) {
                        resolvedSeq = entry->msgSeq;
                    }
                }
            }
            if (resolvedMsgId.empty()) {
                resolvedMsgId = rawId;
            }
            if (!resolvedMsgId.empty()) {
                builder.reply(std::move(resolvedMsgId), resolvedSeq);
            }
        } else if (seg.type == "image") {
            auto file = d.strAny({"file", "url", "path"});
            builder.image(std::move(file), d.str("summary"), d.i32("sub_type", 0));
        } else if (seg.type == "record") {
            auto file = d.strAny({"file", "url", "path"});
            builder.voice(std::move(file), d.flag("magic", false));
        } else if (seg.type == "video") {
            auto file = d.strAny({"file", "url", "path"});
            builder.video(std::move(file), d.str("thumb"));
        } else if (seg.type == "file") {
            auto file = d.strAny({"file", "path", "url"});
            builder.file(std::move(file), d.str("name"));
        } else if (seg.type == "flash_file") {
            const auto fileSetId = d.strAny({"file_set_id", "fileset_id", "id"});
            builder.json(buildFlashFileArkJson(fileSetId, d.str("title"), d.strAny({"share_link", "url"})));
        } else if (seg.type == "json") {
            builder.json(d.str("data", "{}"));
        } else if (seg.type == "xml") {
            builder.xml(d.str("data"), d.i32("id", 60));
        } else if (seg.type == "markdown") {
            builder.markdown(d.strAny({"content", "data"}));
        } else if (seg.type == "dice") {
            builder.dice(static_cast<std::int32_t>(d.i64Any({"result", "value"}, 0)));
        } else if (seg.type == "rps") {
            builder.rps(static_cast<std::int32_t>(d.i64Any({"result", "value"}, 0)));
        } else if (seg.type == "poke") {
            builder.poke(d.i32("type", 1), d.i32("id", 0), d.i32("strength", 0));
        } else if (seg.type == "shake") {
            builder.poke(1, -1, 0);
        } else if (seg.type == "location") {
            builder.location(d.f64("lat"), d.f64("lon"), d.str("title"), d.str("content"));
        } else if (seg.type == "music") {
            const auto platform = d.str("type");
            if (platform == "custom") {
                builder.customMusic(d.str("url"), d.str("audio"), d.str("title"), d.str("content"), d.str("image"));
            } else {
                builder.music(platform, d.str("id"));
            }
        } else if (seg.type == "share") {
            const auto  rawUrl  = d.str("url");
            const auto  url     = escapeXmlAttr(rawUrl);
            const auto  title   = escapeXmlAttr(d.str("title", rawUrl));
            const auto  content = escapeXmlAttr(d.str("content"));
            const auto  image   = escapeXmlAttr(d.str("image"));
            std::string xml     = "<?xml version='1.0' encoding='UTF-8' standalone='yes' ?>"
                                  "<msg serviceID=\"1\" templateID=\"1\" action=\"web\" brief=\"[分享] " +
                                  title + "\" url=\"" + url + "\"><item layout=\"2\">";
            if (!image.empty()) {
                xml += "<picture cover=\"" + image + "\" />";
            }
            xml += "<title>" + title + "</title><summary>" + content + "</summary></item></msg>";
            builder.xml(std::move(xml), 1);
        } else if (seg.type == "contact") {
            builder.contact(d.str("type", "qq"), d.i64("id", 0));
        } else if (seg.type == "forward") {
            if (seg.data.is_object() && seg.data.contains("content") && seg.data["content"].is_array()) {
                const auto nodes = parseOb11ForwardNodes(seg.data["content"], idStore);
                builder.forward(nodes);
            } else {
                builder.forwardResId(d.str("id"));
            }
        } else if (seg.type == "node" || seg.type == "custom_node") {
            const auto nodes = parseOb11ForwardNodes(
                    nlohmann::json::array({nlohmann::json{{"type", seg.type}, {"data", seg.data}}}), idStore);
            if (!nodes.empty()) {
                builder.forward(nodes);
            }
        }
    }

    return builder.build();
}

auto parseOb11ForwardNodes(const nlohmann::json& messagesField, const MessageIdStore* const idStore)
        -> std::vector<CloverNT::Nt::ForwardNode> {
    std::vector<CloverNT::Nt::ForwardNode> nodes;
    if (!messagesField.is_array()) {
        return nodes;
    }

    const auto nowSec =
            std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
                    .count();

    std::int64_t defaultSelfUin = 0;
    std::string  defaultSelfNick;
    try {
        auto& nt = CloverNT::Nt::Client();
        if (nt.isReady()) {
            if (auto selfInfo = nt.auth().getSelfInfo().get()) {
                defaultSelfUin  = selfInfo->uin;
                defaultSelfNick = selfInfo->nickname;
            }
        }
    } catch (...) {}

    nodes.reserve(messagesField.size());
    for (const auto& item: messagesField) {
        if (!item.is_object()) {
            continue;
        }
        const nlohmann::json& rawObj = (item.contains("data") && item["data"].is_object()) ? item["data"] : item;
        const ParamReader     d{rawObj};

        CloverNT::Nt::ForwardNode node{};
        node.timestamp = d.i64("time", nowSec);

        // Reference node by message ID
        if (rawObj.contains("id") && !rawObj.contains("content") && !rawObj.contains("message")) {
            const auto rawId = d.str("id");
            if (idStore != nullptr && !rawId.empty()) {
                if (const auto entry = idStore->lookupAny(rawId)) {
                    node.msgId = entry->msgId;
                    if (!entry->peerUid.empty()) {
                        node.peer = CloverNT::Nt::Peer{
                                .chatType = entry->chatType,
                                .peerUid  = entry->peerUid,
                                .guildId  = {},
                        };
                    }
                    if (entry->senderUin != 0) {
                        node.senderUin = entry->senderUin;
                    }
                    if (!entry->senderUid.empty()) {
                        node.senderUid = entry->senderUid;
                    }
                    if (entry->timestamp > 0 && !rawObj.contains("time")) {
                        node.timestamp = entry->timestamp;
                    }
                }
            }
            if (node.msgId.empty()) {
                node.msgId = rawId;
            }
            nodes.push_back(std::move(node));
            continue;
        }

        node.senderUin  = d.i64Any({"user_id", "uin"}, defaultSelfUin);
        node.senderUid  = d.str("uid");
        node.senderName = d.strAny({"nickname", "name"}, defaultSelfNick);

        const nlohmann::json* contentPtr = nullptr;
        if (rawObj.contains("content")) {
            contentPtr = &rawObj["content"];
        } else if (rawObj.contains("message")) {
            contentPtr = &rawObj["message"];
        }

        if (contentPtr != nullptr) {
            const bool isNestedNodeArray = contentPtr->is_array() && !contentPtr->empty() &&
                                           (*contentPtr)[0].is_object() &&
                                           ((*contentPtr)[0].value("type", "") == "node" ||
                                            (*contentPtr)[0].value("type", "") == "custom_node");
            if (isNestedNodeArray) {
                const auto                   nested = parseOb11ForwardNodes(*contentPtr, idStore);
                CloverNT::Nt::MessageBuilder nestedBuilder;
                nestedBuilder.forward(nested);
                node.segments = nestedBuilder.build();
            } else {
                const auto obSegs = parseOb11MessageInput(*contentPtr, false);
                node.segments     = toNtSegments(obSegs, idStore);
            }
        }

        nodes.push_back(std::move(node));
    }

    return nodes;
}

auto formatOb11MessageRecord(const CloverNT::Nt::MessageRecord& rec,
                             const std::int64_t                 selfId,
                             const bool                         arrayFormat,
                             const MediaFormatOptions&          mediaOpts,
                             MessageIdStore* const              idStore,
                             const std::int32_t                 explicitMessageId) -> nlohmann::json {
    const std::int32_t messageId =
            (explicitMessageId != 0) ? explicitMessageId : (idStore != nullptr ? idStore->internMessageRecord(rec) : 0);
    const auto obSegs =
            toOb11Segments(rec.segments, rec.quote, mediaOpts, idStore, rec.chatType, rec.peerUid, rec.groupId);
    const auto rawCq  = formatCqString(obSegs);
    const bool isGrp  = (rec.chatType == static_cast<std::int32_t>(CloverNT::Nt::ChatType::Group));
    const bool isTemp = (rec.chatType == static_cast<std::int32_t>(CloverNT::Nt::ChatType::Temp)) ||
                        (rec.subType == "temp" || rec.subType == "group_temp");

    std::string subType;
    if (isGrp) {
        subType = "normal";
    } else if (isTemp) {
        subType = "group";
    } else if (rec.subType.empty() || rec.subType == "friend" || rec.subType == "self") {
        subType = "friend";
    } else {
        subType = "other";
    }

    nlohmann::json sender = {
            {"user_id", rec.senderUin},
            {"nickname", rec.senderName},
            {"sex", sexToOb11(rec.senderSex)},
            {"age", rec.senderAge},
    };
    if (isGrp) {
        sender["card"]  = rec.senderCard;
        sender["role"]  = rec.senderRole.empty() ? "member" : rec.senderRole;
        sender["title"] = rec.senderTitle;
        sender["level"] = std::to_string(rec.senderLevel);
        sender["area"]  = rec.senderArea;
    } else if (isTemp && rec.groupId != 0) {
        sender["group_id"] = rec.groupId;
    }

    nlohmann::json out = {
            {"time", rec.timestamp},
            {"self_id", selfId},
            {"message_type", isGrp ? "group" : "private"},
            {"sub_type", std::move(subType)},
            {"message_id", messageId},
            {"real_id", messageId},
            {"real_seq", std::to_string(rec.msgSeq)},
            {"message_seq", rec.msgSeq},
            {"user_id", rec.senderUin},
            {"message", arrayFormat ? segmentsToJsonArray(obSegs) : nlohmann::json(rawCq)},
            {"raw_message", rawCq},
            {"font", 0},
            {"sender", std::move(sender)},
    };
    if (isGrp) {
        out["group_id"] = rec.groupId;
    } else {
        if (rec.peerUin != 0) {
            out["target_id"] = rec.peerUin;
        }
        if (isTemp) {
            out["temp_source"] = 0;
            if (rec.groupId != 0) {
                out["group_id"] = rec.groupId;
            }
        }
    }
    return out;
}

auto formatOb11ForwardMessages(const std::span<const CloverNT::Nt::ForwardMessageItem> items,
                               const bool                                              arrayFormat,
                               const MediaFormatOptions&                               mediaOpts,
                               MessageIdStore* const                                   idStore) -> nlohmann::json {
    nlohmann::json messages = nlohmann::json::array();
    for (const auto& item: items) {
        const auto obSegs = toOb11Segments(item.segments, std::nullopt, mediaOpts, idStore);
        const auto rawCq  = formatCqString(obSegs);
        messages.push_back(nlohmann::json{
                {"type", "node"},
                {"data",
                 {
                         {"user_id", item.senderUin},
                         {"nickname", item.senderName},
                         {"name", item.senderName},
                         {"uin", std::to_string(item.senderUin)},
                         {"time", item.timestamp},
                         {"content", arrayFormat ? segmentsToJsonArray(obSegs) : nlohmann::json(rawCq)},
                 }},
        });
    }
    return nlohmann::json{{"messages", std::move(messages)}};
}

} // namespace CloverOneBot11::Protocol
