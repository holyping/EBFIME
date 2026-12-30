#include "common/mb_dict.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <unordered_set>

namespace ebf {

MBDict::~MBDict() {
    Unload();
}

void MBDict::Unload() {
    if (base_) {
        UnmapViewOfFile(base_);
        base_ = nullptr;
    }
    if (mapHandle_) {
        CloseHandle(static_cast<HANDLE>(mapHandle_));
        mapHandle_ = nullptr;
    }
    if (fileHandle_ && fileHandle_ != INVALID_HANDLE_VALUE) {
        CloseHandle(static_cast<HANDLE>(fileHandle_));
        fileHandle_ = nullptr;
    }
    fileSize_ = 0;
    header_ = nullptr;
    entries_ = nullptr;
    codePool_ = nullptr;
    codePoolSize_ = 0;
    wordPool_ = nullptr;
    wordPoolSize_ = 0;
}

bool MBDict::Load(const std::wstring& path) {
    Unload();

    HANDLE hFile = CreateFileW(
        path.c_str(),
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_RANDOM_ACCESS,
        nullptr);
    if (hFile == INVALID_HANDLE_VALUE) {
        return false;
    }

    LARGE_INTEGER liSize{};
    if (!GetFileSizeEx(hFile, &liSize) || liSize.QuadPart < static_cast<LONGLONG>(sizeof(MBHeader))) {
        CloseHandle(hFile);
        return false;
    }
    if (liSize.QuadPart > 512LL * 1024 * 1024) {
        CloseHandle(hFile);
        return false;
    }

    HANDLE hMap = CreateFileMappingW(hFile, nullptr, PAGE_READONLY, 0, 0, nullptr);
    if (!hMap) {
        CloseHandle(hFile);
        return false;
    }

    void* pView = MapViewOfFile(hMap, FILE_MAP_READ, 0, 0, 0);
    if (!pView) {
        CloseHandle(hMap);
        CloseHandle(hFile);
        return false;
    }

    fileHandle_ = hFile;
    mapHandle_ = hMap;
    base_ = static_cast<const uint8_t*>(pView);
    fileSize_ = static_cast<size_t>(liSize.QuadPart);

    const MBHeader* hdr = reinterpret_cast<const MBHeader*>(base_);
    if (std::memcmp(hdr->magic, kMBMagic, 4) != 0 || hdr->version != kMBVersion) {
        Unload();
        return false;
    }
    if (hdr->totalFileSize > fileSize_ ||
        hdr->entriesOffset < sizeof(MBHeader) ||
        hdr->entriesOffset > hdr->codePoolOffset ||
        hdr->codePoolOffset > hdr->wordPoolOffset ||
        hdr->wordPoolOffset > hdr->totalFileSize) {
        Unload();
        return false;
    }

    const size_t expectedEntriesBytes = static_cast<size_t>(hdr->entryCount) * sizeof(MBEntry);
    if (expectedEntriesBytes > static_cast<size_t>(hdr->codePoolOffset - hdr->entriesOffset)) {
        Unload();
        return false;
    }

    for (uint32_t i = 0; i < kMBBucketCount; ++i) {
        if (hdr->bucketStart[i] > hdr->entryCount) {
            Unload();
            return false;
        }
        if (i > 0 && hdr->bucketStart[i] < hdr->bucketStart[i - 1]) {
            Unload();
            return false;
        }
    }

    header_ = hdr;
    entries_ = reinterpret_cast<const MBEntry*>(base_ + hdr->entriesOffset);
    codePool_ = reinterpret_cast<const char*>(base_ + hdr->codePoolOffset);
    codePoolSize_ = static_cast<size_t>(hdr->wordPoolOffset - hdr->codePoolOffset);
    wordPool_ = base_ + hdr->wordPoolOffset;
    wordPoolSize_ = static_cast<size_t>(hdr->totalFileSize - hdr->wordPoolOffset);
    return true;
}

const char* MBDict::GetCodePtr(uint32_t offset) const {
    if (offset >= codePoolSize_) {
        return "";
    }
    return codePool_ + offset;
}

const wchar_t* MBDict::GetWordPtr(uint32_t offset) const {
    if (offset >= wordPoolSize_ || (offset & 1u) != 0) {
        return L"";
    }
    return reinterpret_cast<const wchar_t*>(wordPool_ + offset);
}

static int CompareCodePrefix(const char* code, size_t codeLen, std::string_view prefix) {
    const size_t n = std::min(codeLen, prefix.size());
    const int cmp = std::memcmp(code, prefix.data(), n);
    if (cmp != 0) {
        return cmp;
    }
    if (codeLen < prefix.size()) {
        return -1;
    }
    return 0; // code starts with prefix
}

void MBDict::FindPrefixRange(std::string_view prefix, uint32_t& outLo, uint32_t& outHi) const {
    outLo = 0;
    outHi = 0;
    if (!header_ || prefix.empty()) {
        return;
    }

    const uint8_t b = CharToBucket(prefix[0]);
    const uint32_t bucketLo = header_->bucketStart[b];
    const uint32_t bucketHi = header_->bucketStart[b + 1];
    if (bucketLo >= bucketHi) {
        return;
    }

    // Lower bound: first entry with code >= prefix (lexicographically)
    uint32_t l = bucketLo;
    uint32_t r = bucketHi;
    while (l < r) {
        const uint32_t m = l + ((r - l) >> 1);
        const MBEntry& e = entries_[m];
        const char* code = GetCodePtr(e.codeOffset);
        if (CompareCodePrefix(code, e.codeLen, prefix) < 0) {
            l = m + 1;
        } else {
            r = m;
        }
    }
    const uint32_t start = l;
    if (start >= bucketHi) {
        return;
    }

    const MBEntry& first = entries_[start];
    if (CompareCodePrefix(GetCodePtr(first.codeOffset), first.codeLen, prefix) != 0) {
        return;
    }

    // Upper bound: first entry that no longer starts with prefix
    l = start + 1;
    r = bucketHi;
    while (l < r) {
        const uint32_t m = l + ((r - l) >> 1);
        const MBEntry& e = entries_[m];
        const char* code = GetCodePtr(e.codeOffset);
        if (CompareCodePrefix(code, e.codeLen, prefix) == 0) {
            l = m + 1;
        } else {
            r = m;
        }
    }

    outLo = start;
    outHi = l;
}

bool MBDict::HasAnyMatch(std::string_view prefix) const {
    uint32_t lo = 0;
    uint32_t hi = 0;
    FindPrefixRange(prefix, lo, hi);
    return lo < hi;
}

bool MBDict::HasLongerMatch(std::string_view prefix) const {
    uint32_t lo = 0;
    uint32_t hi = 0;
    FindPrefixRange(prefix, lo, hi);
    if (lo >= hi) {
        return false;
    }
    // In lexicographical order, exact matches (codeLen == prefix.size()) come first,
    // and any longer prefix extension (codeLen > prefix.size()) sits at the end of [lo, hi).
    return entries_[hi - 1].codeLen > prefix.size();
}

std::vector<CandidateItem> MBDict::QueryExact(std::string_view code, size_t maxResults) const {
    std::vector<CandidateItem> results;
    if (!header_ || code.empty() || maxResults == 0) {
        return results;
    }

    uint32_t lo = 0;
    uint32_t hi = 0;
    FindPrefixRange(code, lo, hi);
    if (lo >= hi) {
        return results;
    }

    for (uint32_t i = lo; i < hi && results.size() < maxResults; ++i) {
        const MBEntry& e = entries_[i];
        if (e.codeLen != code.size()) {
            break;
        }
        if (static_cast<size_t>(e.codeOffset) + e.codeLen >= codePoolSize_ ||
            static_cast<size_t>(e.wordOffset) + (static_cast<size_t>(e.wordLen) + 1) * sizeof(wchar_t) > wordPoolSize_) {
            continue;
        }
        CandidateItem item;
        item.word.assign(GetWordPtr(e.wordOffset), e.wordLen);
        item.code.assign(GetCodePtr(e.codeOffset), e.codeLen);
        item.fullCode.assign(GetCodePtr(e.fullCodeOffset));
        item.weight = e.weight;
        item.isExact = true;
        results.push_back(std::move(item));
    }
    return results;
}

std::vector<CandidateItem> MBDict::Query(std::string_view prefix, size_t maxResults) const {
    std::vector<CandidateItem> results;
    if (!header_ || prefix.empty() || maxResults == 0) {
        return results;
    }

    uint32_t lo = 0;
    uint32_t hi = 0;
    FindPrefixRange(prefix, lo, hi);
    if (lo >= hi) {
        return results;
    }

    // Exact matches come first in lexicographical order because any string starting with
    // `prefix` and longer than `prefix` is strictly greater than `prefix`.
    uint32_t exactEnd = lo;
    while (exactEnd < hi && entries_[exactEnd].codeLen == prefix.size()) {
        ++exactEnd;
    }

    results.reserve(std::min<size_t>(maxResults, hi - lo));
    std::unordered_set<std::wstring> seenWords;
    seenWords.reserve(std::min<size_t>(maxResults * 2, 256));

    auto appendEntry = [&](uint32_t idx, bool isExact) {
        const MBEntry& e = entries_[idx];
        if (static_cast<size_t>(e.codeOffset) + e.codeLen >= codePoolSize_ ||
            static_cast<size_t>(e.wordOffset) + (static_cast<size_t>(e.wordLen) + 1) * sizeof(wchar_t) > wordPoolSize_) {
            return;
        }
        const wchar_t* wptr = GetWordPtr(e.wordOffset);
        std::wstring word(wptr, e.wordLen);
        if (!seenWords.insert(word).second) {
            return;
        }
        CandidateItem item;
        item.word = std::move(word);
        item.code.assign(GetCodePtr(e.codeOffset), e.codeLen);
        item.fullCode.assign(GetCodePtr(e.fullCodeOffset));
        item.weight = e.weight;
        item.isExact = isExact;
        results.push_back(std::move(item));
    };

    // 1. Exact matches (already sorted by weight DESC, original order ASC by mb_maker)
    for (uint32_t i = lo; i < exactEnd && results.size() < maxResults; ++i) {
        appendEntry(i, true);
    }

    if (results.size() >= maxResults || exactEnd >= hi) {
        return results;
    }

    // 2. Prefix matches (codeLen > prefix.size()), sorted by (weight DESC, codeLen ASC, index ASC).
    // Scan the entire prefix range and partial_sort only the top candidates needed (accounts for dedup).
    std::vector<uint32_t> prefixIndices;
    prefixIndices.reserve(hi - exactEnd);
    for (uint32_t i = exactEnd; i < hi; ++i) {
        prefixIndices.push_back(i);
    }

    auto cmpPrefix = [&](uint32_t a, uint32_t b) {
        const MBEntry& ea = entries_[a];
        const MBEntry& eb = entries_[b];
        if (ea.weight != eb.weight) {
            return ea.weight > eb.weight;
        }
        if (ea.codeLen != eb.codeLen) {
            return ea.codeLen < eb.codeLen;
        }
        return a < b;
    };

    const size_t topN = std::min<size_t>(prefixIndices.size(), std::max<size_t>(maxResults * 4, 256));
    if (topN < prefixIndices.size()) {
        std::partial_sort(prefixIndices.begin(), prefixIndices.begin() + static_cast<std::ptrdiff_t>(topN),
                          prefixIndices.end(), cmpPrefix);
    } else {
        std::sort(prefixIndices.begin(), prefixIndices.end(), cmpPrefix);
    }

    for (uint32_t idx : prefixIndices) {
        if (results.size() >= maxResults) {
            break;
        }
        appendEntry(idx, false);
    }

    return results;
}

} // namespace ebf
