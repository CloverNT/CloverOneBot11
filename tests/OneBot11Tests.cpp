#include <CloverOneBot11/Config.hpp>
#include <CloverOneBot11/Crypto/Codec.hpp>
#include <CloverOneBot11/Protocol/ActionRouter.hpp>
#include <CloverOneBot11/Protocol/CqCode.hpp>
#include <CloverOneBot11/Protocol/EventSerializer.hpp>
#include <CloverOneBot11/Protocol/JsonParams.hpp>
#include <CloverOneBot11/Protocol/MessageConverter.hpp>
#include <CloverOneBot11/Protocol/MessageIdStore.hpp>
#include <CloverOneBot11/Protocol/QuickOperation.hpp>
#include <CloverOneBot11/Protocol/WireProto.hpp>
#include <CloverOneBot11/Transport/FileUrlRegistry.hpp>
#include <CloverOneBot11/Transport/HttpCodec.hpp>
#include <CloverOneBot11/Transport/Socket.hpp>
#include <CloverOneBot11/Transport/TransportHub.hpp>
#include <CloverOneBot11/Transport/WebSocketCodec.hpp>

#include <gtest/gtest.h>

#if defined(_WIN32)
    #include <windows.h>
#else
    #include <CloverNT/Runtime/Kernel.h>

extern "C" {

    #define CLOVER_OB11_TEST_HOST_EXPORT __attribute__((visibility("default"), used))

CLOVER_OB11_TEST_HOST_EXPORT CloverHook CloverHookInline(CloverAddress, void*, int32_t, void** outOriginal) {
    if (outOriginal != nullptr) {
        *outOriginal = nullptr;
    }
    return 0;
}

CLOVER_OB11_TEST_HOST_EXPORT CloverHook
CloverHookImport(const char*, const char*, const char*, void*, int32_t, void** outOriginal) {
    if (outOriginal != nullptr) {
        *outOriginal = nullptr;
    }
    return 0;
}

CLOVER_OB11_TEST_HOST_EXPORT CloverBool CloverHookRemove(CloverHook) {
    return 0;
}

CLOVER_OB11_TEST_HOST_EXPORT CloverAddress CloverResolveHookTarget(CloverAddress addr) {
    return addr;
}

CLOVER_OB11_TEST_HOST_EXPORT void CloverHookQuiesce(CloverAddress, size_t, int32_t*, int32_t) {}

CLOVER_OB11_TEST_HOST_EXPORT CloverAddress CloverModuleBase(const char*) {
    return 0;
}

CLOVER_OB11_TEST_HOST_EXPORT size_t CloverModuleSize(const char*) {
    return 0;
}

CLOVER_OB11_TEST_HOST_EXPORT void CloverLogWrite(CloverLogLevel, const char*, const char*) {}

CLOVER_OB11_TEST_HOST_EXPORT void CloverConsoleEmit(const char*) {}

CLOVER_OB11_TEST_HOST_EXPORT CloverSubscription CloverDllLoadSubscribe(CloverDllLoadCallback, void*) {
    return 1;
}

CLOVER_OB11_TEST_HOST_EXPORT void CloverDllLoadUnsubscribe(CloverSubscription) {}

CLOVER_OB11_TEST_HOST_EXPORT CloverSubscription CloverEventSubscribe(const char*, CloverEventCallback, void*) {
    return 1;
}

CLOVER_OB11_TEST_HOST_EXPORT void CloverEventUnsubscribe(CloverSubscription) {}

CLOVER_OB11_TEST_HOST_EXPORT void CloverEventEmit(CloverEvent*) {}

CLOVER_OB11_TEST_HOST_EXPORT const char* CloverPluginsDirectory() {
    return "";
}

CLOVER_OB11_TEST_HOST_EXPORT const char* CloverQQVersion() {
    return "0.0.0";
}

CLOVER_OB11_TEST_HOST_EXPORT const char* CloverSelfVersion() {
    return "0.0.0";
}

} // extern "C"
#endif

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <future>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace CloverOneBot11;

TEST(CryptoCodecTests, Sha1HmacBase64AndWebSocketAcceptVectors) {
    EXPECT_EQ(Crypto::toHexLower(Crypto::sha1(std::string_view{""})), "da39a3ee5e6b4b0d3255bfef95601890afd80709");
    EXPECT_EQ(Crypto::toHexLower(Crypto::sha1(std::string_view{"abc"})), "a9993e364706816aba3e25717850c26c9cd0d89d");
    EXPECT_EQ(Crypto::toHexLower(
                      Crypto::sha1(std::string_view{"abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"})),
              "84983e441c3bd26ebaae4aa1f95129e5e54670f1");

    EXPECT_EQ(Crypto::hmacSha1Hex("Jefe", "what do ya want for nothing?"), "effcdf6ae5eb2fa2d27416d5f184df9c259a7c79");

    EXPECT_EQ(Transport::computeWebSocketAccept("dGhlIHNhbXBsZSBub25jZQ=="), "s3pPLMBiTxaQ9kYGzzhZRbK+xOo=");

    const std::string raw = "CloverNT OneBot v11 C++23 Adapter!";
    const auto        b64 = Crypto::base64Encode(raw);
    const auto        dec = Crypto::base64Decode(b64);
    EXPECT_EQ(std::string(reinterpret_cast<const char*>(dec.data()), dec.size()), raw);

    EXPECT_EQ(Crypto::verifyAccessToken("", "", ""), Crypto::AuthStatus::Authorized);
    EXPECT_EQ(Crypto::verifyAccessToken("sec-123", "", ""), Crypto::AuthStatus::MissingToken);
    EXPECT_EQ(Crypto::verifyAccessToken("sec-123", "Bearer wrong", ""), Crypto::AuthStatus::InvalidToken);
    EXPECT_EQ(Crypto::verifyAccessToken("sec-123", "Bearer sec-123", ""), Crypto::AuthStatus::Authorized);
    EXPECT_EQ(Crypto::verifyAccessToken("sec-123", "", "sec-123"), Crypto::AuthStatus::Authorized);
}

TEST(ConfigAndMigrationTests, HierarchicalConnectSchemaAndLegacyAutoMigration) {
    const auto defaults = makeDefaultPluginSettings();
    const auto jsonOut  = settingsToJson(defaults, true);
    ASSERT_TRUE(jsonOut.contains("ob11"));
    ASSERT_EQ(jsonOut["ob11"]["connect"].size(), 2U);
    bool       migrated  = true;
    const auto roundTrip = parseAndMigrateConfigJson(jsonOut, &migrated);
    EXPECT_FALSE(migrated);
    EXPECT_EQ(roundTrip.ob11.connect.size(), 2U);
    EXPECT_EQ(roundTrip.ob11.connect[0].type, "http");
    EXPECT_EQ(roundTrip.ob11.connect[1].type, "ws");

    const nlohmann::json legacyClover = {
            {"enabled", true},
            {"accessToken", "legacy-tok"},
            {"secret", "legacy-sec"},
            {"messagePostFormat", "string"},
            {"reportSelfMessage", true},
            {"enableHeartbeat", true},
            {"heartbeatIntervalMs", 15000},
            {"debugLog", true},
            {"httpEnabled", true},
            {"httpHost", "0.0.0.0"},
            {"httpPort", 5700},
            {"wsEnabled", true},
            {"wsHost", "127.0.0.1"},
            {"wsPort", 5701},
            {"httpPost", nlohmann::json::array({{{"enabled", true}, {"url", "http://127.0.0.1:8080/hook"}}})},
            {"reverseWs",
             nlohmann::json::array({{{"enabled", true},
                                     {"apiUrl", "ws://127.0.0.1:8081/api"},
                                     {"eventUrl", "ws://127.0.0.1:8081/event"}}})},
    };
    bool       cloverMigrated = false;
    const auto migratedCfg    = parseAndMigrateConfigJson(legacyClover, &cloverMigrated);
    EXPECT_TRUE(cloverMigrated);
    EXPECT_TRUE(migratedCfg.debug);
    EXPECT_EQ(migratedCfg.ob11.token, "legacy-tok");
    EXPECT_EQ(migratedCfg.ob11.messagePostFormat, "string");
    EXPECT_TRUE(migratedCfg.ob11.reportSelfMessage);
    EXPECT_EQ(migratedCfg.ob11.heartInterval, 15000);
    ASSERT_EQ(migratedCfg.ob11.connect.size(), 5U);
    EXPECT_EQ(migratedCfg.ob11.connect[0].type, "http");
    EXPECT_EQ(migratedCfg.ob11.connect[0].port, 5700);
    EXPECT_EQ(migratedCfg.ob11.connect[1].type, "ws");
    EXPECT_EQ(migratedCfg.ob11.connect[1].port, 5701);
    EXPECT_EQ(migratedCfg.ob11.connect[2].type, "http-post");
    EXPECT_EQ(migratedCfg.ob11.connect[2].secret, "legacy-sec");
    EXPECT_EQ(migratedCfg.ob11.connect[3].type, "ws-reverse");
    EXPECT_EQ(migratedCfg.ob11.connect[3].role, "api");
    EXPECT_EQ(migratedCfg.ob11.connect[4].type, "ws-reverse");
    EXPECT_EQ(migratedCfg.ob11.connect[4].role, "event");

    const nlohmann::json legacyLlbot = {
            {"enable", true},
            {"ob11",
             {
                     {"enableHttp", true},
                     {"httpPort", 3000},
                     {"enableWs", true},
                     {"wsPort", 3001},
                     {"enableHttpPost", true},
                     {"httpSecret", "ll-sec"},
                     {"httpHosts", nlohmann::json::array({"http://127.0.0.1:9000/ob11"})},
                     {"enableWsReverse", true},
                     {"wsReverseUrls", nlohmann::json::array({"ws://127.0.0.1:9001/ws"})},
                     {"enableLocalFile2Url", true},
             }},
    };
    bool       llbotMigrated = false;
    const auto fromLlbot     = parseAndMigrateConfigJson(legacyLlbot, &llbotMigrated);
    EXPECT_TRUE(llbotMigrated);
    EXPECT_TRUE(fromLlbot.ob11.enableLocalFile2Url);
    ASSERT_EQ(fromLlbot.ob11.connect.size(), 4U);
    EXPECT_EQ(fromLlbot.ob11.connect[2].type, "http-post");
    EXPECT_EQ(fromLlbot.ob11.connect[2].secret, "ll-sec");
    EXPECT_EQ(fromLlbot.ob11.connect[3].type, "ws-reverse");
}

TEST(CqCodeAndConverterTests, SinglePassUnescapeFlashFileAndMediaOptions) {
    EXPECT_EQ(Protocol::unescapeCqText("&amp;#91;hello&#93;"), "&#91;hello]");
    EXPECT_EQ(Protocol::unescapeCqParam("a&#44;b&amp;#44;c"), "a,b&#44;c");

    const std::string cqInput =
            "[CQ:reply,id=42][CQ:at,qq=10001]Hello &amp; &#91;World&#93;![CQ:face,id=14][CQ:image,file=a&#44;b.png]";
    const auto parsed = Protocol::parseCqString(cqInput);
    ASSERT_EQ(parsed.size(), 5U);
    const auto ntSegs   = Protocol::toNtSegments(parsed);
    const auto backOb11 = Protocol::toOb11Segments(ntSegs);
    EXPECT_EQ(Protocol::formatCqString(backOb11), cqInput);

    const std::vector<Protocol::Ob11Segment> flashIn = {
            Protocol::Ob11Segment{
                    .type = "flash_file",
                    .data = {{"file_set_id", "fs_998877"},
                             {"title", "Archive.7z"},
                             {"share_link", "https://qfile.qq.com/f/99"}},
            },
    };
    const auto flashNt = Protocol::toNtSegments(flashIn);
    ASSERT_EQ(flashNt.size(), 1U);
    EXPECT_EQ(flashNt[0].typeName(), "json");
    const auto flashBack = Protocol::toOb11Segments(flashNt);
    ASSERT_EQ(flashBack.size(), 1U);
    EXPECT_EQ(flashBack[0].type, "flash_file");
    EXPECT_EQ(flashBack[0].data["file_set_id"], "fs_998877");
    EXPECT_EQ(flashBack[0].data["title"], "Archive.7z");
    EXPECT_EQ(flashBack[0].data["share_link"], "https://qfile.qq.com/f/99");

    const auto tmpFile = std::filesystem::temp_directory_path() / "clover_ob11_media_test.png";
    {
        std::ofstream ofs(tmpFile, std::ios::binary | std::ios::trunc);
        ofs << "PNG_TEST_BYTES";
    }
    Transport::FileUrlRegistry reg;
    reg.setBaseOrigin("http://127.0.0.1:13579");

    Protocol::MediaFormatOptions mediaOpts{
            .enableLocalFile2Url = true,
            .enableBase64        = true,
            .localFileToUrl      = [&](std::string_view p) { return reg.toHttpUrl(p); },
    };
    const std::vector<CloverNT::Nt::MessageSegment> imgNt = {
            CloverNT::Nt::ToSegment(CloverNT::Nt::ImageSeg{
                    .file = "test.png",
                    .url  = "",
                    .path = tmpFile.string(),
                    .size = 14,
            }),
    };
    const auto rewritten = Protocol::toOb11Segments(imgNt, std::nullopt, mediaOpts);
    ASSERT_EQ(rewritten.size(), 1U);
    const std::string mappedUrl = rewritten[0].data.value("url", "");
    EXPECT_TRUE(mappedUrl.starts_with("http://127.0.0.1:13579/files/"));
    EXPECT_EQ(rewritten[0].data.value("file", ""), "base64://" + Crypto::base64Encode("PNG_TEST_BYTES"));

    std::error_code ec;
    std::filesystem::remove(tmpFile, ec);
}

TEST(WireProtoAndRKeyTests, EncodesAndDecodesHighwayOidb0x9067_202) {
    const auto reqBytes = Protocol::buildHighwayDownloadRKeyReq();
    EXPECT_FALSE(reqBytes.empty());

    auto makeRKeyEntry = [](std::string_view rkey, std::uint64_t ttl, std::uint32_t created, std::uint32_t type) {
        Protocol::ProtoWriter w;
        w.writeString(1, rkey);
        w.writeVarint(2, ttl);
        w.writeVarint(3, 1);
        w.writeVarint(4, created);
        w.writeVarint(5, type);
        return w;
    };
    Protocol::ProtoWriter dlResp;
    dlResp.writeSubMessage(1, makeRKeyEntry("&rkey=priv_abc", 7200, 1700001000U, 10U));
    dlResp.writeSubMessage(1, makeRKeyEntry("&rkey=grp_xyz", 7200, 1700001000U, 20U));

    Protocol::ProtoWriter rootResp;
    rootResp.writeSubMessage(4, dlResp);
    const auto respBytes = std::move(rootResp).finish();

    const auto items = Protocol::parseHighwayDownloadRKeyResp(respBytes);
    ASSERT_EQ(items.size(), 2U);
    EXPECT_EQ(items[0].type, "private");
    EXPECT_EQ(items[0].rkey, "&rkey=priv_abc");
    EXPECT_EQ(items[0].ttlSec, 7200U);
    EXPECT_EQ(items[1].type, "group");
    EXPECT_EQ(items[1].rkey, "&rkey=grp_xyz");

    const auto hexDecoded = Protocol::decodeHexBytes("0x08 96 01");
    ASSERT_TRUE(hexDecoded.has_value());
    ASSERT_EQ(hexDecoded->size(), 3U);
    EXPECT_EQ((*hexDecoded)[0], 0x08);
    EXPECT_EQ((*hexDecoded)[1], 0x96);
    EXPECT_EQ((*hexDecoded)[2], 0x01);
    EXPECT_FALSE(Protocol::decodeHexBytes("089").has_value());
}

TEST(EventAndQuickOpTests, ZeroFabricationEventsAndQuickOperations) {
    const CloverNT::Event::GroupDisbandEvent disbandByOther{
            .groupId = 123456, .operatorUin = 99999, .timestamp = 1700000002};
    const auto disbandOtherJson = Protocol::serializeGroupDisband(disbandByOther, 3829456380);
    EXPECT_EQ(disbandOtherJson["notice_type"], "group_decrease");
    EXPECT_EQ(disbandOtherJson["sub_type"], "kick_me");
    EXPECT_EQ(disbandOtherJson["operator_id"], 99999);

    const CloverNT::Event::GroupDisbandEvent disbandBySelf{
            .groupId = 123456, .operatorUin = 3829456380, .timestamp = 1700000003};
    EXPECT_EQ(Protocol::serializeGroupDisband(disbandBySelf, 3829456380)["sub_type"], "leave");

    const CloverNT::Event::FriendFileUploadEvent privFile{
            .userUin = 223344, .fileId = "{UUID-123}", .fileName = "doc.pdf", .fileSize = 1024, .fileHash = "deadbeef"};
    const auto unresolvedJson = Protocol::serializeFriendFileUpload(privFile, 3829456380);
    EXPECT_EQ(unresolvedJson["notice_type"], "offline_file");
    EXPECT_EQ(unresolvedJson["file"]["url"], "");
    EXPECT_EQ(unresolvedJson["file"]["file_id"], "{UUID-123}");
    EXPECT_EQ(unresolvedJson["file"]["md5"], "deadbeef");

    const auto resolvedJson =
            Protocol::serializeFriendFileUpload(privFile, 3829456380, "https://download.qq.com/real.pdf");
    EXPECT_EQ(resolvedJson["file"]["url"], "https://download.qq.com/real.pdf");

    const auto fdJson = Protocol::serializeFriendDelete(
            CloverNT::Event::FriendDeleteEvent{.userUin = 778899, .timestamp = 1700000010}, 3829456380);
    EXPECT_EQ(fdJson["notice_type"], "friend_delete");
    EXPECT_EQ(fdJson["user_id"], 778899);

    const auto offJson = Protocol::serializeBotOffline(3829456380, "下线通知", "账号在其他设备登录", 1700000011);
    EXPECT_EQ(offJson["notice_type"], "bot_offline");
    EXPECT_EQ(offJson["tag"], "下线通知");

    CloverNT::Nt::RuntimeStatusInfo rt{
            .online = true, .good = true, .messagesReceived = 5, .messagesSent = 3, .uptimeMs = 9000};
    const auto hbJson = Protocol::makeHeartbeatEvent(3829456380, rt, 5000, 12, 8, 1700000020);
    EXPECT_EQ(hbJson["status"], Protocol::buildStatusJson(rt, 12, 8));

    // 5. Quick Operation verification
    Protocol::MessageIdStore      msgIdStore;
    CloverNT::Event::MessageEvent msgEv{};
    msgEv.msgId        = "7412345678901234567";
    msgEv.msgSeq       = 42;
    msgEv.chatType     = static_cast<std::int32_t>(CloverNT::Nt::ChatType::Group);
    msgEv.peerUid      = "123456789";
    msgEv.groupId      = 123456789;
    msgEv.senderUin    = 22334455;
    msgEv.selfUin      = 3829456380;
    const auto arrJson = Protocol::serializeMessageEvent(msgEv, 0, true, false, {}, &msgIdStore);
    ASSERT_GT(arrJson["message_id"].get<std::int32_t>(), 0);
    EXPECT_EQ(arrJson["real_id"], arrJson["message_id"]);

    std::vector<std::pair<std::string, nlohmann::json>> triggered;
    Protocol::executeQuickOperation(
            arrJson,
            nlohmann::json{
                    {"reply", "pong"},
                    {"at_sender", true},
                    {"delete", true},
                    {"ban", true},
                    {"ban_duration", 600},
            },
            [&](std::string_view act, nlohmann::json p) { triggered.emplace_back(std::string{act}, std::move(p)); });
    ASSERT_EQ(triggered.size(), 3U);
    EXPECT_EQ(triggered[0].first, "send_group_msg");
    EXPECT_EQ(triggered[1].first, "delete_msg");
    EXPECT_EQ(triggered[1].second["message_id"], arrJson["message_id"]);
    EXPECT_EQ(triggered[2].first, "set_group_ban");
}

TEST(MessageIdStoreTests, DeterministicIdsSqlitePersistenceReplyAndForwardResolution) {
    const auto tmpDb = std::filesystem::temp_directory_path() / "clover_ob11_msg_index_test.sqlite3";
    auto       cleanupDbFiles = [&] {
        std::error_code ec;
        std::filesystem::remove(tmpDb, ec);
        std::filesystem::remove(tmpDb.string() + "-wal", ec);
        std::filesystem::remove(tmpDb.string() + "-shm", ec);
    };
    cleanupDbFiles();

    std::int32_t groupShortId   = 0;
    std::int32_t privateShortId = 0;
    {
        auto dbRes = CloverNT::Storage::SqliteDatabase::open(tmpDb);
        ASSERT_TRUE(dbRes.has_value()) << dbRes.error().message;

        Protocol::MessageIdStore store;
        store.attachDatabase(*dbRes);

        CloverNT::Nt::SendMessageResult sent{};
        sent.msgId     = "7499000011112222333";
        sent.msgSeq    = 0;
        sent.timestamp = 1700001234;
        sent.chatType  = static_cast<std::int32_t>(CloverNT::Nt::ChatType::Group);
        sent.peerUid   = "987654321";
        groupShortId   = store.internSentMessage(sent, 987654321, 3829456380);
        ASSERT_GE(groupShortId, 1'000'000);

        // Same message arriving with full metadata must reuse the exact same short ID and enrich msgSeq/msgRandom.
        CloverNT::Event::MessageEvent ev{};
        ev.msgId     = sent.msgId;
        ev.msgSeq    = 512;
        ev.msgRandom = 778899;
        ev.timestamp = 1700001234;
        ev.chatType  = static_cast<std::int32_t>(CloverNT::Nt::ChatType::Group);
        ev.peerUid   = "987654321";
        ev.groupId   = 987654321;
        ev.senderUin = 3829456380;
        ev.senderUid = "u_self_uid";
        EXPECT_EQ(store.internMessageEvent(ev), groupShortId);

        CloverNT::Nt::MessageRecord privRec{};
        privRec.msgId     = "7499000099998888777";
        privRec.msgSeq    = 88;
        privRec.timestamp = 1700001250;
        privRec.chatType  = static_cast<std::int32_t>(CloverNT::Nt::ChatType::Private);
        privRec.peerUid   = "u_friend_123";
        privRec.senderUin = 11223344;
        privateShortId    = store.internMessageRecord(privRec);
        ASSERT_GE(privateShortId, 1'000'000);
        EXPECT_NE(privateShortId, groupShortId);

        // Reply round-trip using the store
        CloverNT::Nt::QuotedMessage quote{};
        quote.msgId     = sent.msgId;
        quote.msgSeq    = 512;
        quote.senderUin = 3829456380;
        const auto obSegs = Protocol::toOb11Segments(
                {}, quote, {}, &store, static_cast<std::int32_t>(CloverNT::Nt::ChatType::Group), "987654321", 987654321);
        ASSERT_EQ(obSegs.size(), 1U);
        EXPECT_EQ(obSegs[0].type, "reply");
        EXPECT_EQ(obSegs[0].data["id"], std::to_string(groupShortId));

        const auto ntSegs = Protocol::toNtSegments(obSegs, &store);
        ASSERT_EQ(ntSegs.size(), 1U);
        const auto* rep = ntSegs[0].asIf<CloverNT::Nt::ReplySeg>();
        ASSERT_NE(rep, nullptr);
        EXPECT_EQ(rep->msgId, sent.msgId);
        EXPECT_EQ(rep->msgSeq, 512);

        // Forward reference node resolution using the store
        const nlohmann::json fwdInput = nlohmann::json::array({
                nlohmann::json{{"type", "node"}, {"data", {{"id", std::to_string(groupShortId)}}}},
        });
        const auto fwdNodes = Protocol::parseOb11ForwardNodes(fwdInput, &store);
        ASSERT_EQ(fwdNodes.size(), 1U);
        EXPECT_EQ(fwdNodes[0].msgId, sent.msgId);
        ASSERT_TRUE(fwdNodes[0].peer.has_value());
        EXPECT_EQ(fwdNodes[0].peer->chatType, static_cast<std::int32_t>(CloverNT::Nt::ChatType::Group));
        EXPECT_EQ(fwdNodes[0].peer->peerUid, "987654321");
        EXPECT_EQ(fwdNodes[0].senderUin, 3829456380);

        store.detachDatabase();
        ASSERT_TRUE((*dbRes)->close().has_value());
    }

    // Reopen persisted DB in a fresh store and test both warm-load and cold cache-miss SQLite queries.
    {
        auto dbRes = CloverNT::Storage::SqliteDatabase::open(tmpDb);
        ASSERT_TRUE(dbRes.has_value()) << dbRes.error().message;

        Protocol::MessageIdStore reloaded;
        reloaded.attachDatabase(*dbRes);

        const auto byShort = reloaded.lookupById(groupShortId);
        ASSERT_TRUE(byShort.has_value());
        EXPECT_EQ(byShort->msgId, "7499000011112222333");
        EXPECT_EQ(byShort->msgSeq, 512);
        EXPECT_EQ(byShort->msgRandom, 778899);
        EXPECT_EQ(byShort->groupId, 987654321);

        // Evict in-memory cache and verify SQLite fallback queries work cleanly.
        reloaded.clear();
        const auto bySeq = reloaded.lookupBySeq(
                static_cast<std::int32_t>(CloverNT::Nt::ChatType::Group), "987654321", 512);
        ASSERT_TRUE(bySeq.has_value());
        EXPECT_EQ(bySeq->messageId, groupShortId);

        reloaded.clear();
        const auto byAny = reloaded.lookupAny(std::to_string(privateShortId));
        ASSERT_TRUE(byAny.has_value());
        EXPECT_EQ(byAny->msgId, "7499000099998888777");
        EXPECT_EQ(byAny->peerUid, "u_friend_123");

        reloaded.clear();
        EXPECT_EQ(reloaded.lookupPrivateAnchorBySeq(88), "7499000099998888777");

        // Verify indexed pruning keeps the newest N rows and drops older ones.
        reloaded.pruneDatabase(1);
        reloaded.clear();
        EXPECT_FALSE(reloaded.lookupById(groupShortId).has_value());
        EXPECT_TRUE(reloaded.lookupById(privateShortId).has_value());

        reloaded.detachDatabase();
        ASSERT_TRUE((*dbRes)->close().has_value());
    }

    cleanupDbFiles();
}

TEST(ActionRegistryAndDialectTests, SupportsFullOb11AndLlbotDialectWithoutFabrication) {
    Protocol::ActionRouter router{true};
    const auto             actions = router.supportedActions();

    for (const char* expected: {"get_rkey",
                                "get_rkey_server",
                                "fetch_emoji_like",
                                "get_emoji_likes",
                                "unset_msg_emoji_like",
                                "join_group_emoji_chain",
                                "get_user_status",
                                "is_friend",
                                "set_friend_category",
                                "add_friend_category",
                                "rename_friend_category",
                                "delete_friend_category",
                                "get_qq_avatar",
                                "get_group_avatar",
                                "ArkSharePeer",
                                "ArkShareGroup",
                                "set_group_kick_members",
                                "set_group_transfer",
                                "set_group_msg_mask",
                                "set_group_top",
                                "rename_group_file",
                                "trans_group_file",
                                "get_qun_album_list",
                                "create_group_album",
                                "get_flash_file_list",
                                "get_flash_file_url",
                                "send_pb",
                                "debug",
                                "get_config",
                                "set_config",
                                "get_supported_actions"}) {
        EXPECT_NE(std::ranges::find(actions, expected), actions.end()) << "Missing action: " << expected;
    }

    EXPECT_EQ(std::ranges::find(actions, "nc_get_rkey"), actions.end());
    EXPECT_EQ(router.dispatch("nc_get_rkey", {})["retcode"], Protocol::RetCode::kNotFound);

    const auto anonResp = router.dispatch("set_group_anonymous_ban", {{"group_id", 123}});
    EXPECT_EQ(anonResp["status"], "failed");
    EXPECT_EQ(anonResp["retcode"], Protocol::RetCode::kInternalError);

    const auto dlResp = router.dispatch("download_file",
                                        {{"base64", Crypto::base64Encode("HELLO_LLBOT")}, {"name", "staged_test.txt"}});
    ASSERT_EQ(dlResp["retcode"], 0);
    const std::string stagedPath = dlResp["data"]["file"];
    EXPECT_FALSE(stagedPath.empty());
    EXPECT_EQ(Protocol::readFileAsBase64(stagedPath), Crypto::base64Encode("HELLO_LLBOT"));
    std::error_code ec;
    std::filesystem::remove(stagedPath, ec);
}

TEST(TransportIntegrationTests, MultiEndpointConnectLocalFileUrlAndDisableDrainEndToEnd) {
    const auto localSample = std::filesystem::temp_directory_path() / "clover_ob11_http_serve.txt";
    {
        std::ofstream ofs(localSample, std::ios::binary | std::ios::trunc);
        ofs << "LOCAL_FILE_SERVED_OK";
    }

    Transport::TcpSocket webhookListener;
    ASSERT_TRUE(webhookListener.bindAndListen("127.0.0.1", 0));
    const auto webhookPort = webhookListener.boundPort();

    std::promise<std::pair<std::string, std::string>> webhookMsgPromise;
    auto                                              webhookMsgFuture = webhookMsgPromise.get_future();
    std::promise<bool>                                webhookDisablePromise;
    auto                                              webhookDisableFuture = webhookDisablePromise.get_future();

    std::jthread webhookServerThread([&] {
        bool msgSeen     = false;
        bool disableSeen = false;
        for (int attempt = 0; attempt < 8 && !disableSeen; ++attempt) {
            auto client = webhookListener.accept(5000);
            if (!client)
                break;
            std::string carry;
            auto        req = Transport::readHttpRequest(*client, carry, 5000);
            if (!req)
                continue;
            EXPECT_EQ(req->header("X-Signature"), "sha1=" + Crypto::hmacSha1Hex("webhook-sec", req->body));
            const auto parsed = nlohmann::json::parse(req->body, nullptr, false);
            if (parsed.is_object() && parsed.value("post_type", "") == "message" && !msgSeen) {
                msgSeen = true;
                webhookMsgPromise.set_value({std::string{req->header("X-Signature")}, req->body});
                const std::string    quickReply = R"({"reply":"quick-ack","at_sender":false})";
                Transport::HeaderMap hdrs{{"Content-Type", "application/json"}, {"Connection", "close"}};
                (void) client->sendAll(Transport::serializeHttpResponse(200, hdrs, quickReply));
                continue;
            }
            if (parsed.is_object() && parsed.value("meta_event_type", "") == "lifecycle" &&
                parsed.value("sub_type", "") == "disable") {
                disableSeen = true;
                webhookDisablePromise.set_value(true);
            }
            Transport::HeaderMap hdrs{{"Connection", "close"}};
            (void) client->sendAll(Transport::serializeHttpResponse(204, hdrs));
        }
    });

    Transport::TcpSocket reverseWsListener;
    ASSERT_TRUE(reverseWsListener.bindAndListen("127.0.0.1", 0));
    const auto reverseWsPort = reverseWsListener.boundPort();

    std::promise<nlohmann::json> reverseApiReplyPromise;
    auto                         reverseApiReplyFuture = reverseApiReplyPromise.get_future();

    std::jthread reverseServerThread([&] {
        if (auto client = reverseWsListener.accept(5000)) {
            std::string carry;
            auto        req = Transport::readHttpRequest(*client, carry, 5000);
            if (!req)
                return;
            EXPECT_EQ(req->header("X-Client-Role"), "Universal");
            EXPECT_EQ(req->header("Authorization"), "Bearer token-xyz");
            (void) client->sendAll(Transport::makeWebSocketAcceptResponse(req->header("Sec-WebSocket-Key")));

            const auto firstMsg = Transport::readWebSocketMessage(*client, carry, false, 3000);
            if (firstMsg.status == Transport::WsReadStatus::Message && firstMsg.message) {
                const auto ev = nlohmann::json::parse(firstMsg.message->payload);
                EXPECT_EQ(ev["meta_event_type"], "lifecycle");
                EXPECT_EQ(ev["sub_type"], "connect");
            }

            const std::string apiCall = R"({"action":"get_version_info","params":{},"echo":"rws-99"})";
            (void) client->sendAll(Transport::encodeWebSocketText(apiCall, false));

            for (int i = 0; i < 4; ++i) {
                const auto nextMsg = Transport::readWebSocketMessage(*client, carry, false, 3000);
                if (nextMsg.status != Transport::WsReadStatus::Message || !nextMsg.message) {
                    break;
                }
                const auto parsed = nlohmann::json::parse(nextMsg.message->payload, nullptr, false);
                if (parsed.is_object() && parsed.contains("echo") && parsed["echo"] == "rws-99") {
                    reverseApiReplyPromise.set_value(parsed);
                    break;
                }
            }
        }
    });

    PluginSettings cfg;
    cfg.ob11.token               = "token-xyz";
    cfg.ob11.enableLocalFile2Url = true;
    cfg.ob11.heartInterval       = 0;
    cfg.ob11.connect             = {
            ConnectEndpointConfig{.type = "http", .enable = true, .host = "127.0.0.1", .port = 0},
            ConnectEndpointConfig{.type = "ws", .enable = true, .host = "127.0.0.1", .port = 0, .heartInterval = 0},
            ConnectEndpointConfig{
                    .type = "ws", .enable = true, .host = "127.0.0.1", .port = 0, .role = "event", .heartInterval = 0},
            ConnectEndpointConfig{
                    .type    = "http-post",
                    .enable  = true,
                    .url     = "http://127.0.0.1:" + std::to_string(webhookPort) + "/hook",
                    .secret  = "webhook-sec",
                    .timeout = 3000,
            },
            ConnectEndpointConfig{
                    .type              = "ws-reverse",
                    .enable            = true,
                    .url               = "ws://127.0.0.1:" + std::to_string(reverseWsPort) + "/onebot/v11/ws",
                    .heartInterval     = 0,
                    .reconnectInterval = 500,
            },
    };

    Transport::TransportHub hub{cfg, nullptr};
    hub.router().setSelfIdHint(3829456380);

    std::mutex                   quickSentMutex;
    std::promise<nlohmann::json> quickSentPromise;
    auto                         quickSentFuture = quickSentPromise.get_future();
    bool                         quickPromiseSet = false;

    hub.router().registerCustomAction("send_group_msg", [&](const nlohmann::json& p) -> nlohmann::json {
        std::lock_guard lk(quickSentMutex);
        if (!quickPromiseSet) {
            quickPromiseSet = true;
            quickSentPromise.set_value(p);
        }
        return nlohmann::json{{"message_id", 777}};
    });

    ASSERT_TRUE(hub.start());
    const auto serverPort = hub.httpBoundPort();
    ASSERT_GT(serverPort, 0);
    const auto wsPorts = hub.allWsBoundPorts();
    ASSERT_EQ(wsPorts.size(), 2U);
    EXPECT_EQ(wsPorts[0], serverPort);
    EXPECT_NE(wsPorts[1], serverPort);

    auto doHttp = [&](std::string_view     method,
                      std::string_view     target,
                      Transport::HeaderMap hdrs,
                      std::string_view     body = {}) {
        Transport::TcpSocket s;
        EXPECT_TRUE(s.connect("127.0.0.1", serverPort, 3000));
        hdrs["Host"]       = "127.0.0.1";
        hdrs["Connection"] = "close";
        EXPECT_TRUE(s.sendAll(Transport::serializeHttpRequest(method, target, hdrs, body)));
        std::string carry;
        return Transport::readHttpResponse(s, carry, 3000);
    };

    EXPECT_EQ(doHttp("GET", "/get_version_info", {})->statusCode, 401);
    EXPECT_EQ(doHttp("GET", "/get_version_info", {{"Authorization", "Bearer bad"}})->statusCode, 403);

    const auto r200 = doHttp("GET", "/get_version_info?access_token=token-xyz", {});
    ASSERT_TRUE(r200.has_value());
    EXPECT_EQ(r200->statusCode, 200);
    EXPECT_EQ(nlohmann::json::parse(r200->body)["data"]["protocol_version"], "v11");

    const auto rCfg = doHttp("POST", "/get_config?access_token=token-xyz", {}, "{}");
    ASSERT_TRUE(rCfg.has_value());
    EXPECT_EQ(nlohmann::json::parse(rCfg->body)["data"]["ob11"]["connect"].size(), 5U);

    const auto fileHttpUrl = hub.fileRegistry().toHttpUrl(localSample.string());
    ASSERT_FALSE(fileHttpUrl.empty());
    const auto parsedFileUrl = Transport::parseUrl(fileHttpUrl);
    ASSERT_TRUE(parsedFileUrl.has_value());
    const auto rFile = doHttp("GET", parsedFileUrl->path, {});
    ASSERT_TRUE(rFile.has_value());
    EXPECT_EQ(rFile->statusCode, 200);
    EXPECT_EQ(rFile->body, "LOCAL_FILE_SERVED_OK");
    EXPECT_EQ(doHttp("GET", "/files/0000000000000000000000000000000000000000", {})->statusCode, 404);

#if defined(_WIN32) && defined(CloverNT_HEADLESS_MODE)
    if (const HMODULE coreMod = ::GetModuleHandleW(L"CloverCore.dll")) {
        using InitFn = std::int32_t(__cdecl*)();
        if (const auto initFn = reinterpret_cast<InitFn>(::GetProcAddress(coreMod, "CloverCoreInitialize"))) {
            EXPECT_EQ(initFn(), 1);
            const auto loginState = CloverNT::Nt::Client().auth().getLoginState().get();
            EXPECT_TRUE(loginState.has_value()) << (loginState ? "" : loginState.error().message);
        }
    }
#endif

    Transport::TcpSocket fwsClient;
    ASSERT_TRUE(fwsClient.connect("127.0.0.1", serverPort, 3000));
    Transport::HeaderMap wsHdrs{
            {"Host", "127.0.0.1"},
            {"Upgrade", "websocket"},
            {"Connection", "Upgrade"},
            {"Sec-WebSocket-Version", "13"},
            {"Sec-WebSocket-Key", Transport::generateWebSocketKey()},
            {"Authorization", "Bearer token-xyz"},
    };
    ASSERT_TRUE(fwsClient.sendAll(Transport::serializeHttpRequest("GET", "/ws", wsHdrs)));
    std::string fwsCarry;
    ASSERT_EQ(Transport::readHttpResponse(fwsClient, fwsCarry, 3000)->statusCode, 101);

    const auto fwsLifecycle = Transport::readWebSocketMessage(fwsClient, fwsCarry, true, 3000);
    ASSERT_EQ(fwsLifecycle.status, Transport::WsReadStatus::Message);
    EXPECT_EQ(nlohmann::json::parse(fwsLifecycle.message->payload)["sub_type"], "connect");

    // Pipeline two API calls + Ping without waiting in between
    ASSERT_TRUE(fwsClient.sendAll(Transport::encodeWebSocketControl(Transport::WsOpcode::Ping, "hb", true)));
    ASSERT_TRUE(
            fwsClient.sendAll(Transport::encodeWebSocketText(R"({"action":"can_send_image","echo":{"seq":7}})", true)));
    ASSERT_TRUE(fwsClient.sendAll(
            Transport::encodeWebSocketText(R"({"action":"can_send_record","echo":{"seq":8}})", true)));

    int seenEchoes = 0;
    for (int i = 0; i < 2; ++i) {
        const auto resp = Transport::readWebSocketMessage(fwsClient, fwsCarry, true, 3000);
        ASSERT_EQ(resp.status, Transport::WsReadStatus::Message);
        const auto j = nlohmann::json::parse(resp.message->payload);
        EXPECT_EQ(j["retcode"], 0);
        seenEchoes += j["echo"]["seq"].get<int>();
    }
    EXPECT_EQ(seenEchoes, 15);

    const nlohmann::json groupMsgEvt = {
            {"time", 1700000100},
            {"self_id", 3829456380LL},
            {"post_type", "message"},
            {"message_type", "group"},
            {"sub_type", "normal"},
            {"message_id", 321},
            {"group_id", 987654321LL},
            {"user_id", 11223344LL},
            {"message", "ping"},
            {"raw_message", "ping"},
    };
    hub.publishEvent(groupMsgEvt);

    const auto fwsPushed = Transport::readWebSocketMessage(fwsClient, fwsCarry, true, 3000);
    ASSERT_EQ(fwsPushed.status, Transport::WsReadStatus::Message);
    EXPECT_EQ(nlohmann::json::parse(fwsPushed.message->payload)["message_id"], 321);

    ASSERT_EQ(reverseApiReplyFuture.wait_for(std::chrono::seconds(4)), std::future_status::ready);
    EXPECT_EQ(reverseApiReplyFuture.get()["data"]["app_name"], "CloverOneBot11");

    ASSERT_EQ(webhookMsgFuture.wait_for(std::chrono::seconds(4)), std::future_status::ready);
    const auto [sigHeader, rawWebhookBody] = webhookMsgFuture.get();
    EXPECT_EQ(sigHeader, "sha1=" + Crypto::hmacSha1Hex("webhook-sec", rawWebhookBody));

    ASSERT_EQ(quickSentFuture.wait_for(std::chrono::seconds(4)), std::future_status::ready);
    EXPECT_EQ(quickSentFuture.get()["message"][0]["data"]["text"], "quick-ack");

    fwsClient.shutdownAndClose();

    hub.stop();
    ASSERT_EQ(webhookDisableFuture.wait_for(std::chrono::seconds(4)), std::future_status::ready);
    EXPECT_TRUE(webhookDisableFuture.get());

    webhookListener.shutdownAndClose();
    reverseWsListener.shutdownAndClose();
    std::error_code ec;
    std::filesystem::remove(localSample, ec);
}
