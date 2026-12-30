#pragma once

#include <cstdint>

namespace ebf {

constexpr char kMBMagic[4] = {'E', 'B', 'F', 'M'};
constexpr uint32_t kMBVersion = 1;
constexpr uint32_t kMBFlagErbi = 0;
constexpr uint32_t kMBFlagQuanPin = 1;
constexpr uint32_t kMBFlagPunct = 2;
constexpr uint32_t kMBBucketCount = 32;

#pragma pack(push, 1)
struct MBHeader {
    char magic[4];
    uint32_t version;
    uint32_t entryCount;
    uint32_t flags;
    uint32_t entriesOffset;
    uint32_t codePoolOffset;
    uint32_t wordPoolOffset;
    uint32_t totalFileSize;
    uint32_t bucketStart[kMBBucketCount];
};

struct MBEntry {
    uint32_t codeOffset;     // byte offset in codePool (null-terminated ASCII)
    uint32_t fullCodeOffset; // byte offset in codePool (null-terminated ASCII)
    uint32_t wordOffset;     // byte offset in wordPool (null-terminated UTF-16LE)
    uint32_t weight;         // higher = ranked earlier
    uint16_t codeLen;        // length of code in chars
    uint16_t wordLen;        // length of word in wchar_t units
};
#pragma pack(pop)

static_assert(sizeof(MBHeader) == 4 * 8 + 4 * kMBBucketCount, "MBHeader size mismatch");
static_assert(sizeof(MBEntry) == 20, "MBEntry size mismatch");

inline uint8_t CharToBucket(char c) {
    if (c >= 'a' && c <= 'z') {
        return static_cast<uint8_t>(c - 'a');
    }
    if (c >= 'A' && c <= 'Z') {
        return static_cast<uint8_t>(c - 'A');
    }
    switch (c) {
    case ';': return 26;
    case ',': return 27;
    case '.': return 28;
    case '/': return 29;
    default:  return 30;
    }
}

inline bool IsErbiCodeChar(char c) {
    return (c >= 'a' && c <= 'z') || c == ';' || c == ',' || c == '.' || c == '/';
}

inline bool IsErbiPunctChar(char c) {
    return c == ';' || c == ',' || c == '.' || c == '/';
}

} // namespace ebf
