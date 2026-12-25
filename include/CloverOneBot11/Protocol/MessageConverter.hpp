#pragma once

#include <CloverNT/Nt/MessageBuilder.hpp>
#include <CloverNT/Nt/Segments.hpp>
#include <CloverNT/Nt/Types.hpp>
#include <CloverOneBot11/Protocol/CqCode.hpp>
#include <CloverOneBot11/Protocol/MessageIdStore.hpp>

#include <nlohmann/json.hpp>

#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace CloverOneBot11::Protocol {

struct MediaFormatOptions {
    bool                                         enableLocalFile2Url{false};
    bool                                         enableBase64{false};
    std::function<std::string(std::string_view)> localFileToUrl;
};

[[nodiscard]] auto toOb11Segments(std::span<const CloverNT::Nt::MessageSegment>     ntSegments,
                                  const std::optional<CloverNT::Nt::QuotedMessage>& quote     = std::nullopt,
                                  const MediaFormatOptions&                         mediaOpts = {},
                                  MessageIdStore*                                   idStore   = nullptr,
                                  std::int32_t                                      chatType  = 0,
                                  std::string_view                                  peerUid   = {},
                                  std::int64_t                                      groupId   = 0)
        -> std::vector<Ob11Segment>;

[[nodiscard]] auto toNtSegments(std::span<const Ob11Segment> obSegments, const MessageIdStore* idStore = nullptr)
        -> std::vector<CloverNT::Nt::MessageSegment>;

[[nodiscard]] auto parseOb11ForwardNodes(const nlohmann::json& messagesField, const MessageIdStore* idStore = nullptr)
        -> std::vector<CloverNT::Nt::ForwardNode>;

[[nodiscard]] auto formatOb11MessageRecord(const CloverNT::Nt::MessageRecord& rec,
                                           std::int64_t                       selfId,
                                           bool                               arrayFormat,
                                           const MediaFormatOptions&          mediaOpts         = {},
                                           MessageIdStore*                    idStore           = nullptr,
                                           std::int32_t                       explicitMessageId = 0) -> nlohmann::json;

[[nodiscard]] auto formatOb11ForwardMessages(std::span<const CloverNT::Nt::ForwardMessageItem> items,
                                             bool                                              arrayFormat,
                                             const MediaFormatOptions&                         mediaOpts = {},
                                             MessageIdStore*                                   idStore   = nullptr)
        -> nlohmann::json;

} // namespace CloverOneBot11::Protocol
