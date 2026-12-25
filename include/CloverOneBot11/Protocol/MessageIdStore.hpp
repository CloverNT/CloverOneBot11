#pragma once

#include <CloverNT/API/Events/NtEvents.hpp>
#include <CloverNT/API/Storage/SqliteDatabase.hpp>
#include <CloverNT/Nt/Segments.hpp>
#include <CloverNT/Nt/Types.hpp>

#include <cstddef>
#include <cstdint>
#include <list>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace CloverOneBot11::Protocol {

struct MessageIndexEntry {
    std::int32_t messageId{};
    std::string  msgId;
    std::int64_t msgSeq{};
    std::int64_t msgRandom{};
    std::int32_t chatType{};
    std::string  peerUid;
    std::int64_t groupId{};
    std::int64_t senderUin{};
    std::string  senderUid;
    std::int64_t timestamp{};
};

class MessageIdStore {
public:
    MessageIdStore()  = default;
    ~MessageIdStore() = default;

    MessageIdStore(const MessageIdStore&)            = delete;
    MessageIdStore& operator=(const MessageIdStore&) = delete;

    void attachDatabase(std::shared_ptr<CloverNT::Storage::SqliteDatabase> db);
    void detachDatabase() noexcept;
    void clear();
    void pruneDatabase(std::size_t maxRows = kMaxDbRows);

    [[nodiscard]] auto intern(std::int32_t     chatType,
                              std::string_view peerUid,
                              std::int64_t     groupId,
                              std::string_view msgId,
                              std::int64_t     msgSeq    = 0,
                              std::int64_t     msgRandom = 0,
                              std::int64_t     senderUin = 0,
                              std::string_view senderUid = {},
                              std::int64_t     timestamp = 0) -> std::int32_t;

    [[nodiscard]] auto internMessageEvent(const CloverNT::Event::MessageEvent& ev) -> std::int32_t;
    [[nodiscard]] auto internMessageRecord(const CloverNT::Nt::MessageRecord& rec) -> std::int32_t;
    [[nodiscard]] auto
    internSentMessage(const CloverNT::Nt::SendMessageResult& res, std::int64_t groupId, std::int64_t senderUin = 0)
            -> std::int32_t;

    [[nodiscard]] auto resolveMessageId(std::int32_t     chatType,
                                        std::string_view peerUid,
                                        std::int64_t     groupId,
                                        std::string_view msgId,
                                        std::int64_t     msgSeq    = 0,
                                        std::int64_t     msgRandom = 0,
                                        std::int64_t     senderUin = 0,
                                        std::string_view senderUid = {},
                                        std::int64_t     timestamp = 0) -> std::int32_t;

    [[nodiscard]] auto lookupById(std::int32_t messageId) const -> std::optional<MessageIndexEntry>;
    [[nodiscard]] auto lookupByRawId(std::string_view msgId) const -> std::optional<MessageIndexEntry>;
    [[nodiscard]] auto lookupByComposite(std::int32_t chatType, std::string_view peerUid, std::string_view msgId) const
            -> std::optional<MessageIndexEntry>;
    [[nodiscard]] auto lookupBySeq(std::int32_t chatType, std::string_view peerUid, std::int64_t msgSeq) const
            -> std::optional<MessageIndexEntry>;
    [[nodiscard]] auto lookupAny(std::string_view rawOrShortId) const -> std::optional<MessageIndexEntry>;
    [[nodiscard]] auto lookupPrivateAnchorBySeq(std::int64_t msgSeq) const -> std::string;

private:
    static constexpr std::size_t kMaxMemoryEntries = 16384U;
    static constexpr std::size_t kMaxDbRows        = 20'000'000U;
    static constexpr std::size_t kPruneInterval    = 4096U;

    void evictOldestLocked() const;
    void insertInMemoryLocked(MessageIndexEntry entry) const;
    void persistEntryLocked(const MessageIndexEntry& entry) const;
    void pruneDatabaseLocked(std::size_t maxRows) const;

    [[nodiscard]] auto queryDbByIdLocked(std::int32_t messageId) const -> std::optional<MessageIndexEntry>;
    [[nodiscard]] auto queryDbByRawIdLocked(std::string_view msgId) const -> std::optional<MessageIndexEntry>;
    [[nodiscard]] auto
    queryDbByCompositeLocked(std::int32_t chatType, std::string_view peerUid, std::string_view msgId) const
            -> std::optional<MessageIndexEntry>;
    [[nodiscard]] auto queryDbBySeqLocked(std::int32_t chatType, std::string_view peerUid, std::int64_t msgSeq) const
            -> std::optional<MessageIndexEntry>;
    [[nodiscard]] auto queryDbPrivateAnchorBySeqLocked(std::int64_t msgSeq) const -> std::string;

    mutable std::mutex                                 mMutex;
    std::shared_ptr<CloverNT::Storage::SqliteDatabase> mDb;
    mutable std::uint64_t                              mWritesUntilNextPrune{kPruneInterval};
    mutable std::list<std::int32_t>                                     mLru;
    mutable std::unordered_map<std::int32_t, std::list<std::int32_t>::iterator> mLruPos;
    mutable std::unordered_map<std::int32_t, MessageIndexEntry>         mByShortId;
    mutable std::unordered_map<std::string, std::int32_t>               mByCompositeKey;
    mutable std::unordered_map<std::string, std::int32_t>               mByRawMsgId;
    mutable std::unordered_map<std::string, std::int32_t>               mBySeqKey;
};

} // namespace CloverOneBot11::Protocol
