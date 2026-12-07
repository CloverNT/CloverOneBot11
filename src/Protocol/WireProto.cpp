#include <CloverOneBot11/Protocol/WireProto.hpp>

#include <array>
#include <cctype>

namespace CloverOneBot11::Protocol {
namespace {

    [[nodiscard]] constexpr int hexNibble(const char c) noexcept {
        if (c >= '0' && c <= '9')
            return c - '0';
        if (c >= 'a' && c <= 'f')
            return 10 + (c - 'a');
        if (c >= 'A' && c <= 'F')
            return 10 + (c - 'A');
        return -1;
    }

    [[nodiscard]] auto mapRKeyTypeName(const std::uint32_t rawType) -> std::string {
        switch (rawType) {
        case 2:
            return "audio";
        case 10:
            return "private";
        case 20:
            return "group";
        default:
            return "unknown";
        }
    }

} // namespace

void ProtoWriter::appendRawVarint(std::uint64_t v) {
    while (v >= 0x80U) {
        mBuf.push_back(static_cast<std::uint8_t>((v & 0x7FU) | 0x80U));
        v >>= 7U;
    }
    mBuf.push_back(static_cast<std::uint8_t>(v & 0x7FU));
}

void ProtoWriter::writeVarint(const std::uint32_t fieldNumber, const std::uint64_t value) {
    appendRawVarint((static_cast<std::uint64_t>(fieldNumber) << 3U) | 0U);
    appendRawVarint(value);
}

void ProtoWriter::writeBytes(const std::uint32_t fieldNumber, const std::span<const std::uint8_t> data) {
    appendRawVarint((static_cast<std::uint64_t>(fieldNumber) << 3U) | 2U);
    appendRawVarint(data.size());
    mBuf.insert(mBuf.end(), data.begin(), data.end());
}

void ProtoWriter::writeString(const std::uint32_t fieldNumber, const std::string_view str) {
    writeBytes(fieldNumber,
               std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(str.data()), str.size()));
}

void ProtoWriter::writeSubMessage(const std::uint32_t fieldNumber, const ProtoWriter& sub) {
    writeBytes(fieldNumber, sub.bytes());
}

bool ProtoReader::readRawVarint(std::uint64_t& out) noexcept {
    out                = 0;
    unsigned int shift = 0;
    while (mPos < mBuf.size() && shift < 64U) {
        const std::uint8_t b = mBuf[mPos++];
        out |= static_cast<std::uint64_t>(b & 0x7FU) << shift;
        if ((b & 0x80U) == 0U) {
            return true;
        }
        shift += 7U;
    }
    return false;
}

auto ProtoReader::next() noexcept -> std::optional<ProtoFieldView> {
    if (mPos >= mBuf.size()) {
        return std::nullopt;
    }
    std::uint64_t tag = 0;
    if (!readRawVarint(tag) || tag == 0) {
        mPos = mBuf.size();
        return std::nullopt;
    }
    ProtoFieldView f;
    f.fieldNumber = static_cast<std::uint32_t>(tag >> 3U);
    f.wireType    = static_cast<std::uint8_t>(tag & 0x07U);

    switch (f.wireType) {
    case 0: { // Varint
        if (!readRawVarint(f.varintValue)) {
            mPos = mBuf.size();
            return std::nullopt;
        }
        return f;
    }
    case 1: { // 64-bit fixed
        if (mPos + 8U > mBuf.size()) {
            mPos = mBuf.size();
            return std::nullopt;
        }
        std::uint64_t v = 0;
        for (std::size_t i = 0; i < 8U; ++i) {
            v |= static_cast<std::uint64_t>(mBuf[mPos + i]) << (i * 8U);
        }
        mPos += 8U;
        f.varintValue = v;
        return f;
    }
    case 2: { // Length-delimited
        std::uint64_t len = 0;
        if (!readRawVarint(len) || len > (mBuf.size() - mPos)) {
            mPos = mBuf.size();
            return std::nullopt;
        }
        f.lengthDelimited = mBuf.subspan(mPos, static_cast<std::size_t>(len));
        mPos += static_cast<std::size_t>(len);
        return f;
    }
    case 5: { // 32-bit fixed
        if (mPos + 4U > mBuf.size()) {
            mPos = mBuf.size();
            return std::nullopt;
        }
        std::uint32_t v = 0;
        for (std::size_t i = 0; i < 4U; ++i) {
            v |= static_cast<std::uint32_t>(mBuf[mPos + i]) << (i * 8U);
        }
        mPos += 4U;
        f.varintValue = v;
        return f;
    }
    default:
        mPos = mBuf.size();
        return std::nullopt;
    }
}

auto buildHighwayDownloadRKeyReq(std::span<const std::uint32_t> keyTypes) -> std::vector<std::uint8_t> {
    static constexpr std::array<std::uint32_t, 3> kDefaultTypes{2U, 10U, 20U};
    if (keyTypes.empty()) {
        keyTypes = kDefaultTypes;
    }

    // NTV2RichMediaReq {
    //   1: MultiMediaReqHead {
    //     1: CommonHead { 1: request_id=1, 2: command=202 }
    //     2: SceneInfo  { 101: request_type=2, 102: business_type=1, 200: scene_type=0 }
    //     3: ClientMeta { 1: agent_type=2 }
    //   }
    //   4: DownloadRKeyReq { 1: repeated int32 types }
    // }
    ProtoWriter common;
    common.writeVarint(1, 1);
    common.writeVarint(2, 202);

    ProtoWriter scene;
    scene.writeVarint(101, 2);
    scene.writeVarint(102, 1);
    scene.writeVarint(200, 0);

    ProtoWriter client;
    client.writeVarint(1, 2);

    ProtoWriter reqHead;
    reqHead.writeSubMessage(1, common);
    reqHead.writeSubMessage(2, scene);
    reqHead.writeSubMessage(3, client);

    ProtoWriter dlRkeyReq;
    for (const auto t: keyTypes) {
        dlRkeyReq.writeVarint(1, t);
    }

    ProtoWriter root;
    root.writeSubMessage(1, reqHead);
    root.writeSubMessage(4, dlRkeyReq);
    return std::move(root).finish();
}

auto parseHighwayDownloadRKeyResp(const std::span<const std::uint8_t> respBody) -> std::vector<HighwayRKeyItem> {
    std::vector<HighwayRKeyItem> out;
    ProtoReader                  rootReader(respBody);

    while (const auto topField = rootReader.next()) {
        if (topField->fieldNumber != 4 || topField->wireType != 2) {
            continue;
        }
        ProtoReader dlRespReader(topField->lengthDelimited);
        while (const auto rkeyEntryField = dlRespReader.next()) {
            if (rkeyEntryField->fieldNumber != 1 || rkeyEntryField->wireType != 2) {
                continue;
            }
            HighwayRKeyItem item;
            ProtoReader     itemReader(rkeyEntryField->lengthDelimited);
            while (const auto sub = itemReader.next()) {
                if (sub->fieldNumber == 1 && sub->wireType == 2) {
                    item.rkey.assign(reinterpret_cast<const char*>(sub->lengthDelimited.data()),
                                     sub->lengthDelimited.size());
                } else if (sub->fieldNumber == 2 && sub->wireType == 0) {
                    item.ttlSec = sub->varintValue;
                } else if (sub->fieldNumber == 3 && sub->wireType == 0) {
                    item.storeId = static_cast<std::uint32_t>(sub->varintValue);
                } else if (sub->fieldNumber == 4 && sub->wireType == 0) {
                    item.createdAt = static_cast<std::uint32_t>(sub->varintValue);
                } else if (sub->fieldNumber == 5 && sub->wireType == 0) {
                    item.rawType = static_cast<std::uint32_t>(sub->varintValue);
                    item.type    = mapRKeyTypeName(item.rawType);
                }
            }
            if (!item.rkey.empty()) {
                if (item.type.empty()) {
                    item.type = mapRKeyTypeName(item.rawType);
                }
                out.push_back(std::move(item));
            }
        }
    }
    return out;
}

auto decodeHexBytes(std::string_view hexStr) -> std::optional<std::vector<std::uint8_t>> {
    while (!hexStr.empty() && std::isspace(static_cast<unsigned char>(hexStr.front()))) {
        hexStr.remove_prefix(1);
    }
    if (hexStr.starts_with("0x") || hexStr.starts_with("0X")) {
        hexStr.remove_prefix(2);
    }

    std::vector<std::uint8_t> out;
    out.reserve(hexStr.size() / 2);

    int high = -1;
    for (const char ch: hexStr) {
        if (std::isspace(static_cast<unsigned char>(ch)) || ch == ':' || ch == '-') {
            continue;
        }
        const int nib = hexNibble(ch);
        if (nib < 0) {
            return std::nullopt;
        }
        if (high < 0) {
            high = nib;
        } else {
            out.push_back(static_cast<std::uint8_t>((high << 4) | nib));
            high = -1;
        }
    }
    if (high >= 0) {
        return std::nullopt;
    }
    return out;
}

} // namespace CloverOneBot11::Protocol
