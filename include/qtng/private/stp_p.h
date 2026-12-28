#ifndef QTNG_STP_P_H
#define QTNG_STP_P_H

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "qtng/utils/platform.h"

#include "qtng/config.h"
QTNG_NAMESPACE_BEGIN

namespace stp {

constexpr std::uint16_t kMagic = 0x5354;
constexpr std::uint8_t kVersion = 1;

constexpr std::uint8_t TypeData = 1;
constexpr std::uint8_t TypeAck = 2;
constexpr std::uint8_t TypeFin = 3;
constexpr std::uint8_t TypeRst = 4;

constexpr std::int32_t kHeaderSize = 8;
constexpr std::int32_t kAckHeadSize = 4;
constexpr std::int32_t kAckSnCount = 64;
constexpr std::int32_t kAckSize = kHeaderSize + kAckHeadSize + kAckSnCount * 4;
constexpr std::uint32_t kMaxPacketSize = 1024;
constexpr std::uint32_t kDefaultPacketSize = 1024;
constexpr std::uint32_t kMinPacketSize = static_cast<std::uint32_t>(kAckSize);
constexpr int kDefaultTimeoutMs = 50;

inline std::int32_t seqDiff(std::uint32_t a, std::uint32_t b)
{
    return static_cast<std::int32_t>(a - b);
}

struct Header
{
    std::uint16_t magic;
    std::uint8_t version;
    std::uint8_t type;
    std::uint32_t seq;
};

inline void writeHeader(std::uint8_t type, std::uint32_t seq, char *out)
{
    ngToBigEndian(kMagic, out);
    out[2] = static_cast<char>(kVersion);
    out[3] = static_cast<char>(type);
    ngToBigEndian(seq, out + 4);
}

inline bool decodeHeader(const char *data, std::int32_t size, Header *hdr)
{
    if (!data || !hdr || size < kHeaderSize) {
        return false;
    }
    hdr->magic = ngFromBigEndian<std::uint16_t>(data);
    if (hdr->magic != kMagic) {
        return false;
    }
    hdr->version = static_cast<std::uint8_t>(data[2]);
    if (hdr->version != kVersion) {
        return false;
    }
    hdr->type = static_cast<std::uint8_t>(data[3]);
    if (hdr->type < TypeData || hdr->type > TypeRst) {
        return false;
    }
    hdr->seq = ngFromBigEndian<std::uint32_t>(data + 4);
    return true;
}

inline std::string encodePacket(std::uint8_t type, std::uint32_t seq, const char *payload = nullptr,
                                std::int32_t len = 0)
{
    const std::size_t payloadLen = len > 0 ? static_cast<std::size_t>(len) : 0;
    std::string out(static_cast<std::size_t>(kHeaderSize) + payloadLen, '\0');
    writeHeader(type, seq, &out[0]);
    if (payload && payloadLen > 0) {
        std::memcpy(&out[static_cast<std::size_t>(kHeaderSize)], payload, payloadLen);
    }
    return out;
}

inline std::string encodeAck(const std::vector<std::uint32_t> &sns)
{
    std::string out(static_cast<std::size_t>(kAckSize), '\0');
    writeHeader(TypeAck, 0, &out[0]);
    const std::size_t count = sns.size() < static_cast<std::size_t>(kAckSnCount)
            ? sns.size()
            : static_cast<std::size_t>(kAckSnCount);
    ngToBigEndian(static_cast<std::uint16_t>(count), &out[kHeaderSize]);
    for (std::size_t i = 0; i < count; ++i) {
        ngToBigEndian(sns[i], &out[kHeaderSize + kAckHeadSize + static_cast<std::int32_t>(i) * 4]);
    }
    return out;
}

inline bool decodeAck(const char *data, std::int32_t size, std::vector<std::uint32_t> *sns)
{
    if (!data || !sns || size != kAckSize) {
        return false;
    }
    Header hdr;
    if (!decodeHeader(data, size, &hdr) || hdr.type != TypeAck) {
        return false;
    }
    const std::uint16_t count = ngFromBigEndian<std::uint16_t>(data + kHeaderSize);
    if (count > static_cast<std::uint16_t>(kAckSnCount)) {
        return false;
    }
    sns->clear();
    sns->reserve(count);
    for (std::uint16_t i = 0; i < count; ++i) {
        const std::uint32_t sn = ngFromBigEndian<std::uint32_t>(
                data + kHeaderSize + kAckHeadSize + static_cast<std::int32_t>(i) * 4);
        if (sn != 0) {
            sns->push_back(sn);
        }
    }
    return true;
}

}  // namespace stp

QTNG_NAMESPACE_END
#endif  // QTNG_STP_P_H
