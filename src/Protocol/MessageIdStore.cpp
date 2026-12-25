#include <CloverOneBot11/Protocol/JsonParams.hpp>
#include <CloverOneBot11/Protocol/MessageIdStore.hpp>

#include <algorithm>
#include <format>
#include <limits>
#include <utility>

namespace CloverOneBot11::Protocol {
namespace {

    constexpr std::uint32_t kMinShortId = 1'000'000u;
    constexpr std::uint32_t kShortSpan  = 0x7FFFFFFEu - kMinShortId;

    [[nodiscard]] auto makeCompositeKey(const std::int32_t     chatType,
                                        const std::string_view peerUid,
                                        const std::string_view msgId) -> std::string {
        return std::format("{}:{}:{}", chatType, peerUid, msgId);
    }

    [[nodiscard]] auto makeSeqKey(const std::int32_t     chatType,
                                  const std::string_view peerUid,
                                  const std::int64_t     msgSeq) -> std::string {
        return std::format("{}:{}:{}", chatType, peerUid, msgSeq);
    }

    [[nodiscard]] auto computeDeterministicMessageId(const std::string_view compositeKey) noexcept -> std::int32_t {
        std::uint64_t h = 0xCBF29CE484222325ull;
        for (const unsigned char ch: compositeKey) {
            h ^= ch;
            h *= 0x100000001B3ull;
        }
        h ^= h >> 30;
        h *= 0xBF58476D1CE4E5B9ull;
        h ^= h >> 27;
        h *= 0x94D049BB133111EBull;
        h ^= h >> 31;

        const auto folded = static_cast<std::uint32_t>((h ^ (h >> 32)) & 0xFFFFFFFFu);
        return static_cast<std::int32_t>(kMinShortId + (folded % kShortSpan));
    }

    [[nodiscard]] auto stepCollisionProbe(const std::int32_t cur) noexcept -> std::int32_t {
        const auto next = static_cast<std::uint32_t>(cur) * 1664525u + 1013904223u;
        return static_cast<std::int32_t>(kMinShortId + (next % kShortSpan));
    }

    [[nodiscard]] auto readRowEntry(const CloverNT::Storage::SqlRowView& row) -> MessageIndexEntry {
        MessageIndexEntry e{};
        e.messageId     = static_cast<std::int32_t>(row.columnInt64(0));
        e.chatType      = static_cast<std::int32_t>(row.columnInt64(1));
        const auto pUid = row.columnText(2);
        e.peerUid.assign(pUid.data(), pUid.size());
        e.groupId      = row.columnInt64(3);
        const auto mId = row.columnText(4);
        e.msgId.assign(mId.data(), mId.size());
        e.msgSeq        = row.columnInt64(5);
        e.msgRandom     = row.columnInt64(6);
        e.senderUin     = row.columnInt64(7);
        const auto sUid = row.columnText(8);
        e.senderUid.assign(sUid.data(), sUid.size());
        e.timestamp = row.columnInt64(9);
        return e;
    }

    constexpr std::string_view kInitSchemaSql =
            "CREATE TABLE IF NOT EXISTS ob11_message_index ("
            "  seq_order INTEGER PRIMARY KEY AUTOINCREMENT,"
            "  message_id INTEGER NOT NULL UNIQUE,"
            "  chat_type INTEGER NOT NULL,"
            "  peer_uid TEXT NOT NULL,"
            "  group_id INTEGER NOT NULL,"
            "  msg_id TEXT NOT NULL,"
            "  msg_seq INTEGER NOT NULL,"
            "  msg_random INTEGER NOT NULL,"
            "  sender_uin INTEGER NOT NULL,"
            "  sender_uid TEXT NOT NULL,"
            "  timestamp INTEGER NOT NULL"
            ");"
            "CREATE UNIQUE INDEX IF NOT EXISTS idx_ob11_msg_comp ON ob11_message_index(chat_type, peer_uid, msg_id);"
            "CREATE INDEX IF NOT EXISTS idx_ob11_msg_raw ON ob11_message_index(msg_id);"
            "CREATE INDEX IF NOT EXISTS idx_ob11_msg_seq ON ob11_message_index(chat_type, peer_uid, msg_seq);";

    constexpr std::string_view kUpsertSql =
            "INSERT INTO ob11_message_index "
            "(message_id, chat_type, peer_uid, group_id, msg_id, msg_seq, msg_random, sender_uin, sender_uid, "
            "timestamp) "
            "VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10) "
            "ON CONFLICT(message_id) DO UPDATE SET "
            "chat_type=excluded.chat_type, peer_uid=excluded.peer_uid, group_id=excluded.group_id, "
            "msg_id=excluded.msg_id, msg_seq=excluded.msg_seq, msg_random=excluded.msg_random, "
            "sender_uin=excluded.sender_uin, sender_uid=excluded.sender_uid, timestamp=excluded.timestamp;";

    constexpr std::string_view kSelectCols =
            "SELECT message_id, chat_type, peer_uid, group_id, msg_id, msg_seq, msg_random, sender_uin, sender_uid, "
            "timestamp FROM ob11_message_index ";

} // namespace

void MessageIdStore::attachDatabase(std::shared_ptr<CloverNT::Storage::SqliteDatabase> db) {
    std::lock_guard lock(mMutex);
    mDb                   = std::move(db);
    mWritesUntilNextPrune = kPruneInterval;
    if (!mDb || !mDb->isOpen()) {
        mDb.reset();
        return;
    }

    if (!mDb->exec(kInitSchemaSql)) {
        mDb.reset();
        return;
    }

    const auto loadSql = std::format(
            "SELECT message_id, chat_type, peer_uid, group_id, msg_id, msg_seq, msg_random, sender_uin, sender_uid, "
            "timestamp FROM ("
            "  SELECT * FROM ob11_message_index ORDER BY seq_order DESC LIMIT {}"
            ") ORDER BY seq_order ASC;",
            kMaxMemoryEntries);
    (void) mDb->forEachRow(loadSql, {}, [this](const CloverNT::Storage::SqlRowView& row) -> CloverNT::Expected<bool> {
        auto entry = readRowEntry(row);
        if (entry.messageId > 0 && !entry.msgId.empty()) {
            insertInMemoryLocked(std::move(entry));
        }
        return true;
    });
}

void MessageIdStore::detachDatabase() noexcept {
    std::lock_guard lock(mMutex);
    mDb.reset();
}

void MessageIdStore::clear() {
    std::lock_guard lock(mMutex);
    mLru.clear();
    mLruPos.clear();
    mByShortId.clear();
    mByCompositeKey.clear();
    mByRawMsgId.clear();
    mBySeqKey.clear();
}

void MessageIdStore::pruneDatabase(const std::size_t maxRows) {
    std::lock_guard lock(mMutex);
    pruneDatabaseLocked(maxRows);
}

void MessageIdStore::evictOldestLocked() const {
    if (mLru.empty()) {
        return;
    }
    const auto oldest = mLru.front();
    mLru.pop_front();
    mLruPos.erase(oldest);
    if (const auto oldIt = mByShortId.find(oldest); oldIt != mByShortId.end()) {
        const auto& e = oldIt->second;
        if (const auto cIt = mByCompositeKey.find(makeCompositeKey(e.chatType, e.peerUid, e.msgId));
            cIt != mByCompositeKey.end() && cIt->second == oldest) {
            mByCompositeKey.erase(cIt);
        }
        if (const auto rIt = mByRawMsgId.find(e.msgId); rIt != mByRawMsgId.end() && rIt->second == oldest) {
            mByRawMsgId.erase(rIt);
        }
        if (e.msgSeq != 0) {
            if (const auto sIt = mBySeqKey.find(makeSeqKey(e.chatType, e.peerUid, e.msgSeq));
                sIt != mBySeqKey.end() && sIt->second == oldest) {
                mBySeqKey.erase(sIt);
            }
        }
        mByShortId.erase(oldIt);
    }
}

void MessageIdStore::insertInMemoryLocked(MessageIndexEntry entry) const {
    const auto compKey = makeCompositeKey(entry.chatType, entry.peerUid, entry.msgId);
    if (const auto posIt = mLruPos.find(entry.messageId); posIt != mLruPos.end()) {
        mLru.splice(mLru.end(), mLru, posIt->second);
    } else {
        while (mLru.size() >= kMaxMemoryEntries) {
            evictOldestLocked();
        }
        mLru.push_back(entry.messageId);
        mLruPos[entry.messageId] = std::prev(mLru.end());
    }
    mByCompositeKey[compKey] = entry.messageId;
    mByRawMsgId[entry.msgId] = entry.messageId;
    if (entry.msgSeq != 0) {
        mBySeqKey[makeSeqKey(entry.chatType, entry.peerUid, entry.msgSeq)] = entry.messageId;
    }
    mByShortId[entry.messageId] = std::move(entry);
}

void MessageIdStore::persistEntryLocked(const MessageIndexEntry& entry) const {
    if (!mDb || !mDb->isOpen() || entry.messageId <= 0 || entry.msgId.empty()) {
        return;
    }
    (void) mDb->run(kUpsertSql,
                    {entry.messageId,
                     entry.chatType,
                     entry.peerUid,
                     entry.groupId,
                     entry.msgId,
                     entry.msgSeq,
                     entry.msgRandom,
                     entry.senderUin,
                     entry.senderUid,
                     entry.timestamp});
    if (mWritesUntilNextPrune > 0) {
        --mWritesUntilNextPrune;
    }
    if (mWritesUntilNextPrune == 0) {
        pruneDatabaseLocked(kMaxDbRows);
    }
}

void MessageIdStore::pruneDatabaseLocked(const std::size_t maxRows) const {
    mWritesUntilNextPrune = kPruneInterval;
    if (!mDb || !mDb->isOpen() || maxRows == 0) {
        return;
    }

    std::int64_t minSeq = 0;
    std::int64_t maxSeq = 0;
    bool         hasRow = false;
    (void) mDb->forEachRow("SELECT MIN(seq_order), MAX(seq_order) FROM ob11_message_index;",
                           {},
                           [&](const CloverNT::Storage::SqlRowView& row) -> CloverNT::Expected<bool> {
                               if (row.columnType(0) != CloverNT::Storage::SqlColumnType::Null &&
                                   row.columnType(1) != CloverNT::Storage::SqlColumnType::Null) {
                                   minSeq = row.columnInt64(0);
                                   maxSeq = row.columnInt64(1);
                                   hasRow = true;
                               }
                               return false;
                           });
    if (!hasRow || maxSeq < minSeq) {
        mWritesUntilNextPrune = std::max<std::uint64_t>(kPruneInterval, maxRows);
        return;
    }

    const auto span = static_cast<std::uint64_t>(maxSeq - minSeq) + 1ULL;
    if (span <= maxRows) {
        mWritesUntilNextPrune = std::max<std::uint64_t>(kPruneInterval, maxRows - span);
        return;
    }

    std::int64_t rowCount = 0;
    (void) mDb->forEachRow("SELECT COUNT(*) FROM ob11_message_index;",
                           {},
                           [&](const CloverNT::Storage::SqlRowView& row) -> CloverNT::Expected<bool> {
                               rowCount = row.columnInt64(0);
                               return false;
                           });
    if (rowCount <= 0 || static_cast<std::uint64_t>(rowCount) <= maxRows) {
        const auto remaining  = (rowCount > 0) ? (maxRows - static_cast<std::uint64_t>(rowCount)) : maxRows;
        mWritesUntilNextPrune = std::max<std::uint64_t>(kPruneInterval, remaining);
        return;
    }

    const auto   excess    = static_cast<std::int64_t>(static_cast<std::uint64_t>(rowCount) - maxRows);
    std::int64_t cutoffSeq = 0;
    (void) mDb->forEachRow("SELECT seq_order FROM ob11_message_index ORDER BY seq_order ASC LIMIT 1 OFFSET ?1;",
                           {excess - 1},
                           [&](const CloverNT::Storage::SqlRowView& row) -> CloverNT::Expected<bool> {
                               cutoffSeq = row.columnInt64(0);
                               return false;
                           });
    if (cutoffSeq > 0) {
        (void) mDb->run("DELETE FROM ob11_message_index WHERE seq_order <= ?1;", {cutoffSeq});
    }
}

auto MessageIdStore::queryDbByIdLocked(const std::int32_t messageId) const -> std::optional<MessageIndexEntry> {
    if (!mDb || !mDb->isOpen() || messageId <= 0) {
        return std::nullopt;
    }
    std::optional<MessageIndexEntry> out;
    const auto                       sql = std::string{kSelectCols} + "WHERE message_id = ?1 LIMIT 1;";
    (void) mDb->forEachRow(sql, {messageId}, [&](const CloverNT::Storage::SqlRowView& row) -> CloverNT::Expected<bool> {
        out = readRowEntry(row);
        return false;
    });
    return out;
}

auto MessageIdStore::queryDbByRawIdLocked(const std::string_view msgId) const -> std::optional<MessageIndexEntry> {
    if (!mDb || !mDb->isOpen() || msgId.empty()) {
        return std::nullopt;
    }
    std::optional<MessageIndexEntry> out;
    const auto sql = std::string{kSelectCols} + "WHERE msg_id = ?1 ORDER BY seq_order DESC LIMIT 1;";
    (void) mDb->forEachRow(sql, {msgId}, [&](const CloverNT::Storage::SqlRowView& row) -> CloverNT::Expected<bool> {
        out = readRowEntry(row);
        return false;
    });
    return out;
}

auto MessageIdStore::queryDbByCompositeLocked(const std::int32_t     chatType,
                                              const std::string_view peerUid,
                                              const std::string_view msgId) const -> std::optional<MessageIndexEntry> {
    if (!mDb || !mDb->isOpen() || msgId.empty()) {
        return std::nullopt;
    }
    std::optional<MessageIndexEntry> out;
    const auto sql = std::string{kSelectCols} + "WHERE chat_type = ?1 AND peer_uid = ?2 AND msg_id = ?3 LIMIT 1;";
    (void) mDb->forEachRow(
            sql, {chatType, peerUid, msgId}, [&](const CloverNT::Storage::SqlRowView& row) -> CloverNT::Expected<bool> {
                out = readRowEntry(row);
                return false;
            });
    return out;
}

auto MessageIdStore::queryDbBySeqLocked(const std::int32_t     chatType,
                                        const std::string_view peerUid,
                                        const std::int64_t     msgSeq) const -> std::optional<MessageIndexEntry> {
    if (!mDb || !mDb->isOpen() || peerUid.empty() || msgSeq <= 0) {
        return std::nullopt;
    }
    std::optional<MessageIndexEntry> out;
    const auto                       sql =
            std::string{kSelectCols} + "WHERE chat_type = ?1 AND peer_uid = ?2 AND msg_seq = ?3 ORDER BY seq_order DESC LIMIT 1;";
    (void) mDb->forEachRow(
            sql, {chatType, peerUid, msgSeq}, [&](const CloverNT::Storage::SqlRowView& row) -> CloverNT::Expected<bool> {
                out = readRowEntry(row);
                return false;
            });
    return out;
}

auto MessageIdStore::queryDbPrivateAnchorBySeqLocked(const std::int64_t msgSeq) const -> std::string {
    if (!mDb || !mDb->isOpen() || msgSeq <= 0) {
        return {};
    }
    std::string out;
    const auto  sql = "SELECT msg_id FROM ob11_message_index WHERE group_id = 0 AND msg_seq = ?1 "
                      "ORDER BY seq_order DESC LIMIT 1;";
    (void) mDb->forEachRow(sql, {msgSeq}, [&](const CloverNT::Storage::SqlRowView& row) -> CloverNT::Expected<bool> {
        const auto txt = row.columnText(0);
        out.assign(txt.data(), txt.size());
        return false;
    });
    return out;
}

auto MessageIdStore::intern(std::int32_t           chatType,
                            const std::string_view rawPeerUid,
                            std::int64_t           groupId,
                            const std::string_view msgId,
                            const std::int64_t     msgSeq,
                            const std::int64_t     msgRandom,
                            const std::int64_t     senderUin,
                            const std::string_view senderUid,
                            const std::int64_t     timestamp) -> std::int32_t {
    if (msgId.empty()) {
        return 0;
    }

    std::string peerUid{rawPeerUid};
    if (peerUid.empty() && groupId > 0) {
        peerUid = std::to_string(groupId);
        if (chatType == 0) {
            chatType = static_cast<std::int32_t>(CloverNT::Nt::ChatType::Group);
        }
    }
    if (groupId == 0 && chatType == static_cast<std::int32_t>(CloverNT::Nt::ChatType::Group) && !peerUid.empty()) {
        groupId = parseStrictInt64(peerUid, 0);
    }

    std::lock_guard   lock(mMutex);
    const std::string compKey = makeCompositeKey(chatType, peerUid, msgId);

    auto mergeExisting = [&](MessageIndexEntry& existing) -> std::int32_t {
        bool updated = false;
        if (msgSeq != 0 && existing.msgSeq != msgSeq) {
            if (existing.msgSeq != 0) {
                if (const auto oldSeqIt = mBySeqKey.find(makeSeqKey(existing.chatType, existing.peerUid, existing.msgSeq));
                    oldSeqIt != mBySeqKey.end() && oldSeqIt->second == existing.messageId) {
                    mBySeqKey.erase(oldSeqIt);
                }
            }
            existing.msgSeq                                                       = msgSeq;
            mBySeqKey[makeSeqKey(existing.chatType, existing.peerUid, msgSeq)]    = existing.messageId;
            updated                                                               = true;
        }
        if (msgRandom != 0 && existing.msgRandom == 0) {
            existing.msgRandom = msgRandom;
            updated            = true;
        }
        if (groupId != 0 && existing.groupId == 0) {
            existing.groupId = groupId;
            updated          = true;
        }
        if (senderUin != 0 && existing.senderUin == 0) {
            existing.senderUin = senderUin;
            updated            = true;
        }
        if (!senderUid.empty() && existing.senderUid.empty()) {
            existing.senderUid.assign(senderUid);
            updated = true;
        }
        if (timestamp > 0 && existing.timestamp == 0) {
            existing.timestamp = timestamp;
            updated            = true;
        }
        if (const auto posIt = mLruPos.find(existing.messageId); posIt != mLruPos.end()) {
            mLru.splice(mLru.end(), mLru, posIt->second);
        }
        if (updated) {
            persistEntryLocked(existing);
        }
        return existing.messageId;
    };

    if (const auto it = mByCompositeKey.find(compKey); it != mByCompositeKey.end()) {
        if (const auto refIt = mByShortId.find(it->second); refIt != mByShortId.end()) {
            return mergeExisting(refIt->second);
        }
    }

    if (auto dbHit = queryDbByCompositeLocked(chatType, peerUid, msgId); dbHit && dbHit->messageId > 0) {
        const auto id = dbHit->messageId;
        insertInMemoryLocked(std::move(*dbHit));
        if (const auto refIt = mByShortId.find(id); refIt != mByShortId.end()) {
            return mergeExisting(refIt->second);
        }
        return id;
    }

    if (peerUid.empty()) {
        if (const auto rawIt = mByRawMsgId.find(std::string{msgId}); rawIt != mByRawMsgId.end()) {
            if (const auto refIt = mByShortId.find(rawIt->second); refIt != mByShortId.end()) {
                return mergeExisting(refIt->second);
            }
        }
        if (auto dbRaw = queryDbByRawIdLocked(msgId); dbRaw && dbRaw->messageId > 0) {
            const auto id = dbRaw->messageId;
            insertInMemoryLocked(std::move(*dbRaw));
            if (const auto refIt = mByShortId.find(id); refIt != mByShortId.end()) {
                return mergeExisting(refIt->second);
            }
            return id;
        }
    }

    std::int32_t candidate = computeDeterministicMessageId(compKey);
    for (std::size_t probes = 0; probes < 65536U; ++probes) {
        bool occupiedByOther = false;
        if (const auto memIt = mByShortId.find(candidate); memIt != mByShortId.end()) {
            if (makeCompositeKey(memIt->second.chatType, memIt->second.peerUid, memIt->second.msgId) != compKey) {
                occupiedByOther = true;
            }
        } else if (mDb && mDb->isOpen()) {
            if (const auto dbHit = queryDbByIdLocked(candidate);
                dbHit && makeCompositeKey(dbHit->chatType, dbHit->peerUid, dbHit->msgId) != compKey) {
                occupiedByOther = true;
            }
        }
        if (!occupiedByOther) {
            break;
        }
        candidate = stepCollisionProbe(candidate);
    }

    MessageIndexEntry entry{
            .messageId = candidate,
            .msgId     = std::string{msgId},
            .msgSeq    = msgSeq,
            .msgRandom = msgRandom,
            .chatType  = chatType,
            .peerUid   = std::move(peerUid),
            .groupId   = groupId,
            .senderUin = senderUin,
            .senderUid = std::string{senderUid},
            .timestamp = timestamp,
    };
    persistEntryLocked(entry);
    insertInMemoryLocked(std::move(entry));
    return candidate;
}

auto MessageIdStore::internMessageEvent(const CloverNT::Event::MessageEvent& ev) -> std::int32_t {
    const auto shortId = intern(ev.chatType,
                                ev.peerUid,
                                ev.groupId,
                                ev.msgId,
                                ev.msgSeq,
                                ev.msgRandom,
                                ev.senderUin,
                                ev.senderUid,
                                ev.timestamp);
    if (ev.quote && !ev.quote->msgId.empty()) {
        (void) intern(ev.chatType,
                      ev.peerUid,
                      ev.groupId,
                      ev.quote->msgId,
                      ev.quote->msgSeq,
                      0,
                      ev.quote->senderUin,
                      ev.quote->senderUid,
                      ev.quote->timestamp);
    }
    for (const auto& seg: ev.segments) {
        if (const auto* rep = seg.asIf<CloverNT::Nt::ReplySeg>(); rep != nullptr && !rep->msgId.empty()) {
            (void) intern(ev.chatType,
                          ev.peerUid,
                          ev.groupId,
                          rep->msgId,
                          rep->msgSeq,
                          0,
                          rep->senderUin,
                          rep->senderUid,
                          0);
        }
    }
    return shortId;
}

auto MessageIdStore::internMessageRecord(const CloverNT::Nt::MessageRecord& rec) -> std::int32_t {
    const auto shortId = intern(rec.chatType,
                                rec.peerUid,
                                rec.groupId,
                                rec.msgId,
                                rec.msgSeq,
                                rec.msgRandom,
                                rec.senderUin,
                                rec.senderUid,
                                rec.timestamp);
    if (rec.quote && !rec.quote->msgId.empty()) {
        (void) intern(rec.chatType,
                      rec.peerUid,
                      rec.groupId,
                      rec.quote->msgId,
                      rec.quote->msgSeq,
                      0,
                      rec.quote->senderUin,
                      rec.quote->senderUid,
                      rec.quote->timestamp);
    }
    for (const auto& seg: rec.segments) {
        if (const auto* rep = seg.asIf<CloverNT::Nt::ReplySeg>(); rep != nullptr && !rep->msgId.empty()) {
            (void) intern(rec.chatType,
                          rec.peerUid,
                          rec.groupId,
                          rep->msgId,
                          rep->msgSeq,
                          0,
                          rep->senderUin,
                          rep->senderUid,
                          0);
        }
    }
    return shortId;
}

auto MessageIdStore::internSentMessage(const CloverNT::Nt::SendMessageResult& res,
                                       const std::int64_t                     groupId,
                                       const std::int64_t                     senderUin) -> std::int32_t {
    return intern(res.chatType, res.peerUid, groupId, res.msgId, res.msgSeq, 0, senderUin, {}, res.timestamp);
}

auto MessageIdStore::resolveMessageId(const std::int32_t     chatType,
                                      const std::string_view peerUid,
                                      const std::int64_t     groupId,
                                      const std::string_view msgId,
                                      const std::int64_t     msgSeq,
                                      const std::int64_t     msgRandom,
                                      const std::int64_t     senderUin,
                                      const std::string_view senderUid,
                                      const std::int64_t     timestamp) -> std::int32_t {
    if (!msgId.empty()) {
        return intern(chatType, peerUid, groupId, msgId, msgSeq, msgRandom, senderUin, senderUid, timestamp);
    }
    std::string effectivePeer{peerUid};
    auto        effectiveChat = chatType;
    if (effectivePeer.empty() && groupId > 0) {
        effectivePeer = std::to_string(groupId);
        if (effectiveChat == 0) {
            effectiveChat = static_cast<std::int32_t>(CloverNT::Nt::ChatType::Group);
        }
    }
    if (msgSeq > 0 && !effectivePeer.empty()) {
        if (const auto hit = lookupBySeq(effectiveChat, effectivePeer, msgSeq)) {
            return hit->messageId;
        }
    }
    return 0;
}

auto MessageIdStore::lookupById(const std::int32_t messageId) const -> std::optional<MessageIndexEntry> {
    if (messageId <= 0) {
        return std::nullopt;
    }
    std::lock_guard lock(mMutex);
    if (const auto it = mByShortId.find(messageId); it != mByShortId.end()) {
        return it->second;
    }
    if (auto dbHit = queryDbByIdLocked(messageId); dbHit && dbHit->messageId > 0) {
        auto copy = *dbHit;
        insertInMemoryLocked(std::move(*dbHit));
        return copy;
    }
    return std::nullopt;
}

auto MessageIdStore::lookupByRawId(const std::string_view msgId) const -> std::optional<MessageIndexEntry> {
    if (msgId.empty()) {
        return std::nullopt;
    }
    std::lock_guard lock(mMutex);
    if (const auto rawIt = mByRawMsgId.find(std::string{msgId}); rawIt != mByRawMsgId.end()) {
        if (const auto it = mByShortId.find(rawIt->second); it != mByShortId.end()) {
            return it->second;
        }
    }
    if (auto dbHit = queryDbByRawIdLocked(msgId); dbHit && dbHit->messageId > 0) {
        auto copy = *dbHit;
        insertInMemoryLocked(std::move(*dbHit));
        return copy;
    }
    return std::nullopt;
}

auto MessageIdStore::lookupByComposite(const std::int32_t     chatType,
                                       const std::string_view peerUid,
                                       const std::string_view msgId) const -> std::optional<MessageIndexEntry> {
    if (msgId.empty()) {
        return std::nullopt;
    }
    std::lock_guard lock(mMutex);
    if (const auto it = mByCompositeKey.find(makeCompositeKey(chatType, peerUid, msgId)); it != mByCompositeKey.end()) {
        if (const auto refIt = mByShortId.find(it->second); refIt != mByShortId.end()) {
            return refIt->second;
        }
    }
    if (auto dbHit = queryDbByCompositeLocked(chatType, peerUid, msgId); dbHit && dbHit->messageId > 0) {
        auto copy = *dbHit;
        insertInMemoryLocked(std::move(*dbHit));
        return copy;
    }
    return std::nullopt;
}

auto MessageIdStore::lookupBySeq(const std::int32_t     chatType,
                                 const std::string_view peerUid,
                                 const std::int64_t     msgSeq) const -> std::optional<MessageIndexEntry> {
    if (peerUid.empty() || msgSeq <= 0) {
        return std::nullopt;
    }
    std::lock_guard lock(mMutex);
    if (const auto it = mBySeqKey.find(makeSeqKey(chatType, peerUid, msgSeq)); it != mBySeqKey.end()) {
        if (const auto refIt = mByShortId.find(it->second); refIt != mByShortId.end()) {
            return refIt->second;
        }
    }
    if (auto dbHit = queryDbBySeqLocked(chatType, peerUid, msgSeq); dbHit && dbHit->messageId > 0) {
        auto copy = *dbHit;
        insertInMemoryLocked(std::move(*dbHit));
        return copy;
    }
    return std::nullopt;
}

auto MessageIdStore::lookupAny(const std::string_view rawOrShortId) const -> std::optional<MessageIndexEntry> {
    if (rawOrShortId.empty()) {
        return std::nullopt;
    }
    if (const auto byRaw = lookupByRawId(rawOrShortId)) {
        return byRaw;
    }
    const auto parsed = parseStrictInt64(rawOrShortId, 0);
    if (parsed > 0 && parsed <= std::numeric_limits<std::int32_t>::max()) {
        if (const auto byId = lookupById(static_cast<std::int32_t>(parsed))) {
            return byId;
        }
    }
    return std::nullopt;
}

auto MessageIdStore::lookupPrivateAnchorBySeq(const std::int64_t msgSeq) const -> std::string {
    if (msgSeq <= 0) {
        return {};
    }
    std::lock_guard lock(mMutex);
    for (const auto& [_, entry]: mByShortId) {
        if (entry.groupId == 0 && entry.msgSeq == msgSeq && !entry.msgId.empty()) {
            return entry.msgId;
        }
    }
    return queryDbPrivateAnchorBySeqLocked(msgSeq);
}

} // namespace CloverOneBot11::Protocol
