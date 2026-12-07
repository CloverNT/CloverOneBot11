#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace CloverOneBot11::Protocol {

class ProtoWriter {
public:
    void writeVarint(std::uint32_t fieldNumber, std::uint64_t value);
    void writeBytes(std::uint32_t fieldNumber, std::span<const std::uint8_t> data);
    void writeString(std::uint32_t fieldNumber, std::string_view str);
    void writeSubMessage(std::uint32_t fieldNumber, const ProtoWriter& sub);

    [[nodiscard]] auto finish() && noexcept -> std::vector<std::uint8_t> {
        return std::move(mBuf);
    }
    [[nodiscard]] auto bytes() const noexcept -> std::span<const std::uint8_t> {
        return mBuf;
    }

private:
    void appendRawVarint(std::uint64_t v);

    std::vector<std::uint8_t> mBuf;
};

struct ProtoFieldView {
    std::uint32_t                 fieldNumber{};
    std::uint8_t                  wireType{};
    std::uint64_t                 varintValue{};
    std::span<const std::uint8_t> lengthDelimited{};
};

class ProtoReader {
public:
    explicit ProtoReader(std::span<const std::uint8_t> buf) noexcept : mBuf(buf) {}

    [[nodiscard]] auto next() noexcept -> std::optional<ProtoFieldView>;

private:
    [[nodiscard]] bool readRawVarint(std::uint64_t& out) noexcept;

    std::span<const std::uint8_t> mBuf;
    std::size_t                   mPos{0};
};

struct HighwayRKeyItem {
    std::string   type; // "private" | "group" | "audio" | "unknown"
    std::string   rkey; // e.g. "&rkey=..."
    std::uint64_t ttlSec{};
    std::uint32_t storeId{};
    std::uint32_t createdAt{};
    std::uint32_t rawType{};
};

[[nodiscard]] auto buildHighwayDownloadRKeyReq(std::span<const std::uint32_t> keyTypes = {})
        -> std::vector<std::uint8_t>;

[[nodiscard]] auto parseHighwayDownloadRKeyResp(std::span<const std::uint8_t> respBody) -> std::vector<HighwayRKeyItem>;

[[nodiscard]] auto decodeHexBytes(std::string_view hexStr) -> std::optional<std::vector<std::uint8_t>>;

} // namespace CloverOneBot11::Protocol
