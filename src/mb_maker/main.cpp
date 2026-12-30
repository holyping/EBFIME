#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

#include "common/mb_dict.h"
#include "common/mb_format.h"

namespace {

std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int needed = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string out(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), needed, nullptr, nullptr);
    return out;
}

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    const int needed = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), needed);
    return out;
}

std::string ToLowerAscii(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return s;
}

std::string Trim(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && (s[start] == ' ' || s[start] == '\t' || s[start] == '\r' || s[start] == '\n')) {
        ++start;
    }
    size_t end = s.size();
    while (end > start && (s[end - 1] == ' ' || s[end - 1] == '\t' || s[end - 1] == '\r' || s[end - 1] == '\n')) {
        --end;
    }
    return s.substr(start, end - start);
}

bool ReadFileAllBytes(const std::wstring& path, std::vector<uint8_t>& outBytes) {
    FILE* f = _wfopen(path.c_str(), L"rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    const long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size < 0) {
        fclose(f);
        return false;
    }
    outBytes.resize(static_cast<size_t>(size));
    if (size > 0) {
        const size_t read = fread(outBytes.data(), 1, static_cast<size_t>(size), f);
        if (read != static_cast<size_t>(size)) {
            fclose(f);
            return false;
        }
    }
    fclose(f);
    return true;
}

std::string ReadTextAsUtf8(const std::wstring& path, bool& ok) {
    ok = false;
    std::vector<uint8_t> bytes;
    if (!ReadFileAllBytes(path, bytes)) {
        return {};
    }
    ok = true;
    if (bytes.size() >= 2 && bytes[0] == 0xFF && bytes[1] == 0xFE) {
        // UTF-16 LE BOM
        const size_t charCount = (bytes.size() - 2) / 2;
        std::wstring ws(reinterpret_cast<const wchar_t*>(bytes.data() + 2), charCount);
        return WideToUtf8(ws);
    }
    if (bytes.size() >= 3 && bytes[0] == 0xEF && bytes[1] == 0xBB && bytes[2] == 0xBF) {
        // UTF-8 BOM
        return std::string(reinterpret_cast<const char*>(bytes.data() + 3), bytes.size() - 3);
    }
    return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
}

int CmdConvertQuanPin(const std::wstring& inPath, const std::wstring& outPath) {
    bool ok = false;
    const std::string text = ReadTextAsUtf8(inPath, ok);
    if (!ok) {
        std::fwprintf(stderr, L"Failed to read input file: %ls\n", inPath.c_str());
        return 1;
    }

    FILE* out = _wfopen(outPath.c_str(), L"wb");
    if (!out) {
        std::fwprintf(stderr, L"Failed to open output file: %ls\n", outPath.c_str());
        return 1;
    }

    // Write UTF-8 BOM to match cqlb.txt
    const uint8_t bom[3] = {0xEF, 0xBB, 0xBF};
    fwrite(bom, 1, 3, out);

    size_t converted = 0;
    size_t skipped = 0;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t nl = text.find('\n', pos);
        if (nl == std::string::npos) nl = text.size();
        std::string line = Trim(text.substr(pos, nl - pos));
        pos = nl + 1;

        if (line.empty()) continue;

        // Expected format: "A"="啊"
        const size_t q1 = line.find('"');
        const size_t q2 = (q1 != std::string::npos) ? line.find('"', q1 + 1) : std::string::npos;
        const size_t eq = (q2 != std::string::npos) ? line.find('=', q2 + 1) : std::string::npos;
        const size_t q3 = (eq != std::string::npos) ? line.find('"', eq + 1) : std::string::npos;
        const size_t q4 = (q3 != std::string::npos) ? line.find('"', q3 + 1) : std::string::npos;

        if (q1 == std::string::npos || q2 == std::string::npos || eq == std::string::npos ||
            q3 == std::string::npos || q4 == std::string::npos) {
            ++skipped;
            continue;
        }

        std::string code = ToLowerAscii(Trim(line.substr(q1 + 1, q2 - q1 - 1)));
        std::string word = Trim(line.substr(q3 + 1, q4 - q3 - 1));
        if (code.empty() || word.empty()) {
            ++skipped;
            continue;
        }

        std::string outLine = word + "\t" + code + "\t1\t" + code + "\n";
        fwrite(outLine.data(), 1, outLine.size(), out);
        ++converted;
    }

    fclose(out);
    std::printf("Converted %zu entries (skipped %zu lines).\n", converted, skipped);
    return converted > 0 ? 0 : 1;
}

struct BuildEntry {
    std::wstring word;
    std::string code;
    std::string fullCode;
    uint32_t weight = 1;
    uint32_t order = 0;
};

int CmdBuild(const std::wstring& inPath, const std::wstring& outPath, uint32_t flags) {
    const auto t0 = std::chrono::steady_clock::now();

    bool ok = false;
    const std::string text = ReadTextAsUtf8(inPath, ok);
    if (!ok) {
        std::fwprintf(stderr, L"Failed to read input file: %ls\n", inPath.c_str());
        return 1;
    }

    std::vector<BuildEntry> entries;
    entries.reserve(130000);

    size_t skipped = 0;
    size_t pos = 0;
    uint32_t seq = 0;
    while (pos < text.size()) {
        size_t nl = text.find('\n', pos);
        if (nl == std::string::npos) nl = text.size();
        std::string line = text.substr(pos, nl - pos);
        pos = nl + 1;

        while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) {
            line.pop_back();
        }
        if (line.empty()) continue;

        // Split by '\t': word \t code \t weight \t fullCode
        std::vector<std::string> parts;
        parts.reserve(4);
        size_t p = 0;
        while (p <= line.size()) {
            size_t tab = line.find('\t', p);
            if (tab == std::string::npos) {
                parts.push_back(line.substr(p));
                break;
            }
            parts.push_back(line.substr(p, tab - p));
            p = tab + 1;
        }

        if (parts.size() < 2) {
            ++skipped;
            continue;
        }

        BuildEntry be;
        be.word = Utf8ToWide(parts[0]);
        be.code = ToLowerAscii(Trim(parts[1]));
        if (parts.size() >= 3 && !Trim(parts[2]).empty()) {
            try {
                be.weight = static_cast<uint32_t>(std::stoul(Trim(parts[2])));
            } catch (...) {
                be.weight = 1;
            }
        }
        if (parts.size() >= 4 && !Trim(parts[3]).empty()) {
            be.fullCode = ToLowerAscii(Trim(parts[3]));
        } else {
            be.fullCode = be.code;
        }
        be.order = seq++;

        if (be.word.empty() || be.code.empty()) {
            ++skipped;
            continue;
        }

        entries.push_back(std::move(be));
    }

    if (entries.empty()) {
        std::fprintf(stderr, "No valid entries found.\n");
        return 1;
    }

    // Sort by (code ASC, weight DESC, original order ASC)
    std::sort(entries.begin(), entries.end(), [](const BuildEntry& a, const BuildEntry& b) {
        if (a.code != b.code) return a.code < b.code;
        if (a.weight != b.weight) return a.weight > b.weight;
        return a.order < b.order;
    });

    // Build pools with deduplication
    std::unordered_map<std::string, uint32_t> codeOffsets;
    codeOffsets.reserve(entries.size());
    std::string codePool;
    codePool.reserve(entries.size() * 6);

    auto internCode = [&](const std::string& c) -> uint32_t {
        auto it = codeOffsets.find(c);
        if (it != codeOffsets.end()) return it->second;
        const uint32_t off = static_cast<uint32_t>(codePool.size());
        codePool.append(c.data(), c.size());
        codePool.push_back('\0');
        codeOffsets.emplace(c, off);
        return off;
    };

    std::unordered_map<std::wstring, uint32_t> wordOffsets;
    wordOffsets.reserve(entries.size() / 2 + 16);
    std::vector<uint8_t> wordPool;
    wordPool.reserve(entries.size() * 4);

    auto internWord = [&](const std::wstring& w) -> uint32_t {
        auto it = wordOffsets.find(w);
        if (it != wordOffsets.end()) return it->second;
        // Keep 2-byte alignment for UTF-16LE
        if ((wordPool.size() & 1u) != 0) wordPool.push_back(0);
        const uint32_t off = static_cast<uint32_t>(wordPool.size());
        const size_t bytesLen = w.size() * sizeof(wchar_t);
        wordPool.resize(off + bytesLen + sizeof(wchar_t), 0);
        if (bytesLen > 0) {
            std::memcpy(wordPool.data() + off, w.data(), bytesLen);
        }
        wordOffsets.emplace(w, off);
        return off;
    };

    std::vector<ebf::MBEntry> mbEntries;
    mbEntries.reserve(entries.size());
    for (const BuildEntry& be : entries) {
        ebf::MBEntry me{};
        me.codeOffset = internCode(be.code);
        me.fullCodeOffset = internCode(be.fullCode);
        me.wordOffset = internWord(be.word);
        me.weight = be.weight;
        me.codeLen = static_cast<uint16_t>(std::min<size_t>(be.code.size(), 65535));
        me.wordLen = static_cast<uint16_t>(std::min<size_t>(be.word.size(), 65535));
        mbEntries.push_back(me);
    }

    // Pad codePool so wordPoolOffset is 2-byte aligned
    while ((codePool.size() & 1u) != 0) {
        codePool.push_back('\0');
    }

    // Build bucket table using first character of each entry's code
    ebf::MBHeader hdr{};
    std::memcpy(hdr.magic, ebf::kMBMagic, 4);
    hdr.version = ebf::kMBVersion;
    hdr.entryCount = static_cast<uint32_t>(mbEntries.size());
    hdr.flags = flags;
    hdr.entriesOffset = sizeof(ebf::MBHeader);
    hdr.codePoolOffset = hdr.entriesOffset + static_cast<uint32_t>(mbEntries.size() * sizeof(ebf::MBEntry));
    hdr.wordPoolOffset = hdr.codePoolOffset + static_cast<uint32_t>(codePool.size());
    hdr.totalFileSize = hdr.wordPoolOffset + static_cast<uint32_t>(wordPool.size());

    // Bucket start indices via binary/linear scan on sorted buckets
    // Note: entries are sorted lexicographically by ASCII code, so we verify bucket monotonicity.
    // To guarantee bucket contiguity for CharToBucket(), re-sort by (CharToBucket(code[0]), code, weight DESC, order).
    std::vector<size_t> orderIdx(entries.size());
    for (size_t i = 0; i < entries.size(); ++i) orderIdx[i] = i;
    std::sort(orderIdx.begin(), orderIdx.end(), [&](size_t a, size_t b) {
        const uint8_t ba = ebf::CharToBucket(entries[a].code[0]);
        const uint8_t bb = ebf::CharToBucket(entries[b].code[0]);
        if (ba != bb) return ba < bb;
        return a < b;
    });

    std::vector<ebf::MBEntry> finalEntries(mbEntries.size());
    for (uint32_t i = 0; i < ebf::kMBBucketCount; ++i) {
        hdr.bucketStart[i] = static_cast<uint32_t>(orderIdx.size());
    }
    for (size_t i = 0; i < orderIdx.size(); ++i) {
        const size_t src = orderIdx[i];
        finalEntries[i] = mbEntries[src];
        const uint8_t b = ebf::CharToBucket(entries[src].code[0]);
        if (hdr.bucketStart[b] > static_cast<uint32_t>(i)) {
            hdr.bucketStart[b] = static_cast<uint32_t>(i);
        }
    }
    // Fill empty buckets backward from the end sentinel
    hdr.bucketStart[ebf::kMBBucketCount - 1] = hdr.entryCount;
    for (int i = static_cast<int>(ebf::kMBBucketCount) - 2; i >= 0; --i) {
        if (hdr.bucketStart[i] > hdr.bucketStart[i + 1]) {
            hdr.bucketStart[i] = hdr.bucketStart[i + 1];
        }
    }

    FILE* out = _wfopen(outPath.c_str(), L"wb");
    if (!out) {
        std::fwprintf(stderr, L"Failed to open output file: %ls\n", outPath.c_str());
        return 1;
    }

    fwrite(&hdr, sizeof(hdr), 1, out);
    fwrite(finalEntries.data(), sizeof(ebf::MBEntry), finalEntries.size(), out);
    fwrite(codePool.data(), 1, codePool.size(), out);
    fwrite(wordPool.data(), 1, wordPool.size(), out);
    fclose(out);

    const auto t1 = std::chrono::steady_clock::now();
    const double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    std::printf("Built %u entries (skipped %zu) -> %u bytes in %.1f ms.\n",
                hdr.entryCount, skipped, hdr.totalFileSize, ms);
    return 0;
}

int CmdQuery(const std::wstring& mbPath, const std::string& prefix) {
    ebf::MBDict dict;
    if (!dict.Load(mbPath)) {
        std::fwprintf(stderr, L"Failed to load mb file: %ls\n", mbPath.c_str());
        return 1;
    }

    const auto t0 = std::chrono::steady_clock::now();
    const auto results = dict.Query(prefix, 20);
    const auto t1 = std::chrono::steady_clock::now();
    const double us = std::chrono::duration<double, std::micro>(t1 - t0).count();

    std::printf("Query '%s' -> %zu results in %.1f us (total entries: %u)\n",
                prefix.c_str(), results.size(), us, dict.EntryCount());
    for (size_t i = 0; i < results.size(); ++i) {
        const auto& r = results[i];
        const std::string w8 = WideToUtf8(r.word);
        std::printf("  %2zu. %s  code=%s  full=%s  w=%u  %s\n",
                    i + 1, w8.c_str(), r.code.c_str(), r.fullCode.c_str(),
                    r.weight, r.isExact ? "[exact]" : "[prefix]");
    }
    return 0;
}

void PrintUsage() {
    std::puts("超强两笔输入法 码表制作器 (ebf_mb_maker)");
    std::puts("Usage:");
    std::puts("  ebf_mb_maker --convert-quanpin <QuanPin.txt.bak> <QuanPin.txt>");
    std::puts("  ebf_mb_maker --build <cqlb.txt|QuanPin.txt|punct.txt> <output.mb> [--quanpin|--punct]");
    std::puts("  ebf_mb_maker --query <file.mb> <prefix>");
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    SetConsoleOutputCP(CP_UTF8);
    if (argc < 2) {
        PrintUsage();
        return 1;
    }

    const std::wstring cmd = argv[1];
    if (cmd == L"--convert-quanpin" && argc >= 4) {
        return CmdConvertQuanPin(argv[2], argv[3]);
    }
    if (cmd == L"--build" && argc >= 4) {
        uint32_t flags = ebf::kMBFlagErbi;
        for (int i = 4; i < argc; ++i) {
            const std::wstring arg(argv[i]);
            if (arg == L"--quanpin") {
                flags = ebf::kMBFlagQuanPin;
            } else if (arg == L"--punct") {
                flags = ebf::kMBFlagPunct;
            }
        }
        return CmdBuild(argv[2], argv[3], flags);
    }
    if (cmd == L"--query" && argc >= 4) {
        return CmdQuery(argv[2], WideToUtf8(argv[3]));
    }

    PrintUsage();
    return 1;
}
