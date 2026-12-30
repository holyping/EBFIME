#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "common/mb_format.h"

namespace ebf {

struct CandidateItem {
    std::wstring word;
    std::string code;
    std::string fullCode;
    uint32_t weight = 0;
    bool isExact = false;
};

class MBDict {
public:
    MBDict() = default;
    ~MBDict();

    MBDict(const MBDict&) = delete;
    MBDict& operator=(const MBDict&) = delete;

    bool Load(const std::wstring& path);
    void Unload();

    bool IsLoaded() const { return base_ != nullptr; }
    uint32_t EntryCount() const { return header_ ? header_->entryCount : 0; }
    uint32_t Flags() const { return header_ ? header_->flags : 0; }

    // Fast O(1) bucket + O(log K) binary search existence check, zero heap allocations.
    bool HasAnyMatch(std::string_view prefix) const;

    // Fast O(1) bucket + O(log K) check for whether any entry has code strictly longer than `prefix`.
    bool HasLongerMatch(std::string_view prefix) const;

    // Query exact matches only (sorted by weight DESC, original order ASC).
    std::vector<CandidateItem> QueryExact(std::string_view code, size_t maxResults = 16) const;

    // Query exact + prefix candidates sorted by exact-first, then weight DESC, codeLen ASC,
    // original order ASC, deduplicated by word.
    std::vector<CandidateItem> Query(std::string_view prefix, size_t maxResults = 90) const;

private:
    const char* GetCodePtr(uint32_t offset) const;
    const wchar_t* GetWordPtr(uint32_t offset) const;
    void FindPrefixRange(std::string_view prefix, uint32_t& outLo, uint32_t& outHi) const;

    void* fileHandle_ = nullptr;
    void* mapHandle_ = nullptr;
    const uint8_t* base_ = nullptr;
    size_t fileSize_ = 0;

    const MBHeader* header_ = nullptr;
    const MBEntry* entries_ = nullptr;
    const char* codePool_ = nullptr;
    size_t codePoolSize_ = 0;
    const uint8_t* wordPool_ = nullptr;
    size_t wordPoolSize_ = 0;
};

} // namespace ebf
