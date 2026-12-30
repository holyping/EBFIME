#include <windows.h>
#include <msctf.h>
#include <ctffunc.h>
#include <oleauto.h>
#include <psapi.h>

#include <chrono>
#include <cstdio>
#include <iostream>
#include <string>
#include <vector>

#include "common/input_engine.h"
#include "common/mb_dict.h"
#include "common/settings.h"

namespace {

int g_passed = 0;
int g_failed = 0;

void Check(bool cond, const char* msg) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::printf("[FAIL] %s\n", msg);
    }
}

std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), n, nullptr, nullptr);
    return out;
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    SetConsoleOutputCP(CP_UTF8);

    std::wstring erbiPath = (argc >= 2) ? argv[1] : L"cqlb.mb";
    std::wstring qpPath = (argc >= 3) ? argv[2] : L"quanpin.mb";
    std::wstring punctPath = (argc >= 4) ? argv[3] : L"punct.mb";

    ebf::MBDict erbi;
    ebf::MBDict qp;
    ebf::MBDict punct;
    Check(erbi.Load(erbiPath), "Load cqlb.mb");
    Check(qp.Load(qpPath), "Load quanpin.mb");
    Check(punct.Load(punctPath), "Load punct.mb");
    if (!erbi.IsLoaded() || !qp.IsLoaded() || !punct.IsLoaded()) {
        std::printf("Passed: %d, Failed: %d\n", g_passed, g_failed);
        return 1;
    }

    std::printf("Loaded cqlb.mb (%u entries), quanpin.mb (%u entries), punct.mb (%u entries)\n",
                erbi.EntryCount(), qp.EntryCount(), punct.EntryCount());

    // 1. Dictionary lookup & deduplication tests
    {
        auto rA = erbi.Query("a", 20);
        Check(!rA.empty(), "Erbi query 'a' non-empty");
        Check(rA[0].word == L"安" && rA[0].isExact, "Erbi query 'a' first exact match is '安'");

        auto rAComma = erbi.Query("a,", 20);
        Check(!rAComma.empty(), "Erbi query 'a,' non-empty");
        Check(rAComma[0].word == L"嫒", "Erbi query 'a,' first match is '嫒'");

        // Verify deduplication for 'a,' (since 嫒 appears as a,, a,r, a,rk)
        int aiCount = 0;
        for (const auto& item : rAComma) {
            if (item.word == L"嫒") ++aiCount;
        }
        Check(aiCount == 1, "Erbi query 'a,' deduplicates '嫒'");

        auto rQpA = qp.Query("a", 20);
        Check(!rQpA.empty(), "QuanPin query 'a' non-empty");
        Check(rQpA[0].word == L"啊", "QuanPin query 'a' first match is '啊'");
    }

    // 2. InputEngine punctuation rules (half-width mode)
    {
        ebf::InputEngine engine;
        engine.SetDicts(&erbi, &qp, &punct);
        engine.SetFullWidthPunct(false);

        // Idle + ',' -> PassThrough (does NOT trigger composition)
        Check(!engine.WillEatKey(VK_OEM_COMMA, ',', false, false, false, false),
              "Half-width WillEatKey idle ',' is false");
        auto res = engine.HandleChar(',');
        Check(res.action == ebf::KeyAction::PassThrough, "Half-width idle ',' returns PassThrough");
        Check(!engine.IsComposing(), "Half-width idle ',' does not enter composition");

        // Same for ';', '.', '/'
        Check(engine.HandleChar(';').action == ebf::KeyAction::PassThrough, "Half-width idle ';' PassThrough");
        Check(engine.HandleChar('.').action == ebf::KeyAction::PassThrough, "Half-width idle '.' PassThrough");
        Check(engine.HandleChar('/').action == ebf::KeyAction::PassThrough, "Half-width idle '/' PassThrough");

        // 'a' + ',' -> matches 'a,', stays composing
        res = engine.HandleChar('a');
        Check(res.action == ebf::KeyAction::UpdateUI, "'a' starts composition");
        Check(engine.GetPreeditString() == L"a", "Preedit is 'a'");

        res = engine.HandleChar(',');
        Check(res.action == ebf::KeyAction::UpdateUI, "'a' + ',' matches code 'a,' and stays composing");
        Check(engine.GetCodeBuffer() == "a,", "Code buffer is 'a,'");
        Check(!engine.GetCandidates().empty() && engine.GetCandidates()[0].word == L"嫒",
              "First candidate for 'a,' is '嫒'");

        // Test guaranteed no-match sequence: pick a punct char that extends to no match.
        std::string cur = engine.GetCodeBuffer();
        char noMatchPunct = 0;
        for (char p : {'.', '/', ';', ','}) {
            if (!erbi.HasAnyMatch(cur + p)) {
                noMatchPunct = p;
                break;
            }
        }
        Check(noMatchPunct != 0, "Found punctuation with no match after 'a,'");
        if (noMatchPunct != 0) {
            std::wstring expected = engine.GetCandidates()[0].word + static_cast<wchar_t>(noMatchPunct);
            res = engine.HandleChar(noMatchPunct);
            Check(res.action == ebf::KeyAction::Commit && !res.keepComposing,
                  "Half-width no-match trailing punct commits first candidate + punct");
            Check(res.commitText == expected, "Half-width committed text matches firstCandidate + punct");
            Check(!engine.IsComposing(), "Composition cleared after punct commit");
        }
    }

    // 2b. Full-width punctuation table (punct.mb) + Ctrl+. toggle
    {
        ebf::InputEngine engine;
        engine.SetDicts(&erbi, &qp, &punct);
        Check(engine.IsFullWidthPunct(), "Default mode is full-width punctuation");

        // Idle mapped punctuation commits full-width symbol without entering composition
        auto res = engine.HandleChar(',');
        Check(res.action == ebf::KeyAction::Commit && res.commitText == L"，", "Full-width idle ',' -> '，'");
        Check(!engine.IsComposing(), "Full-width idle ',' does not enter composition");
        Check(engine.HandleChar('.').commitText == L"。", "Full-width idle '.' -> '。'");
        Check(engine.HandleChar(';').commitText == L"；", "Full-width idle ';' -> '；'");
        Check(engine.HandleChar('?').commitText == L"？", "Full-width idle '?' -> '？'");
        Check(engine.HandleChar('<').commitText == L"《", "Full-width idle '<' -> '《'");
        Check(engine.HandleChar('>').commitText == L"》", "Full-width idle '>' -> '》'");
        Check(engine.HandleChar('\\').commitText == L"、", "Full-width idle '\\' -> '、'");
        Check(engine.HandleChar('^').commitText == L"……", "Full-width idle '^' -> '……'");
        Check(engine.HandleChar('_').commitText == L"——", "Full-width idle '_' -> '——'");

        // Paired quotes alternate open/close
        Check(engine.HandleChar('"').commitText == L"“", "Full-width '\"' 1st -> '“'");
        Check(engine.HandleChar('"').commitText == L"”", "Full-width '\"' 2nd -> '”'");
        Check(engine.HandleChar('"').commitText == L"“", "Full-width '\"' 3rd -> '“'");
        Check(engine.HandleChar('\'').commitText == L"‘", "Full-width '\'' 1st -> '‘'");
        Check(engine.HandleChar('\'').commitText == L"’", "Full-width '\'' 2nd -> '’'");

        // Composing 'a' + ',' still matches Erbi 'a,'
        engine.HandleChar('a');
        res = engine.HandleChar(',');
        Check(res.action == ebf::KeyAction::UpdateUI && engine.GetCodeBuffer() == "a,",
              "Full-width composing 'a' + ',' still enters Erbi 'a,'");
        // No-match trailing punct commits first candidate + full-width punct
        std::wstring expectedWord = engine.GetCandidates()[0].word;
        res = engine.HandleChar('.');
        Check(res.action == ebf::KeyAction::Commit && res.commitText == expectedWord + L"。",
              "Full-width composing 'a,' + '.' commits firstCandidate + '。'");

        // QuanPin `a + ',' commits 啊，
        engine.HandleChar('`');
        engine.HandleChar('a');
        res = engine.HandleChar(',');
        Check(res.action == ebf::KeyAction::Commit && res.commitText == L"啊，",
              "Full-width `a, commits '啊，'");

        // Ctrl + . toggles to half-width
        Check(engine.WillEatKey(VK_OEM_PERIOD, '.', true, false, false, false), "WillEatKey Ctrl+. is true");
        res = engine.HandleKey(VK_OEM_PERIOD, '.', true, false, false, false);
        Check(res.action == ebf::KeyAction::Consume && !engine.IsFullWidthPunct(),
              "Ctrl+. toggles to half-width");
        Check(engine.HandleChar(',').action == ebf::KeyAction::PassThrough,
              "After Ctrl+., idle ',' is PassThrough");
    }

    // 3. QuanPin mode via '`' (half-width punct check)
    {
        ebf::InputEngine engine;
        engine.SetDicts(&erbi, &qp, &punct);
        engine.SetFullWidthPunct(false);

        auto res = engine.HandleChar('`');
        Check(res.action == ebf::KeyAction::UpdateUI && engine.IsQuanPinMode(),
              "Backtick enters QuanPin mode");
        Check(engine.GetPreeditString() == L"`", "Preedit shows '`'");

        res = engine.HandleChar('a');
        Check(res.action == ebf::KeyAction::UpdateUI, "`a updates UI");
        Check(engine.GetPreeditString() == L"`a", "Preedit shows '`a'");
        Check(!engine.GetCandidates().empty() && engine.GetCandidates()[0].word == L"啊",
              "First candidate for `a is '啊'");

        // Space commits selected candidate
        res = engine.HandleChar(' ');
        Check(res.action == ebf::KeyAction::Commit && res.commitText == L"啊",
              "Space commits '啊' from QuanPin mode");
        Check(!engine.IsComposing() && !engine.IsQuanPinMode(),
              "QuanPin mode cleared after commit");

        // Double backtick commits literal '`'
        engine.HandleChar('`');
        res = engine.HandleChar('`');
        Check(res.action == ebf::KeyAction::Commit && res.commitText == L"`",
              "Double backtick commits literal '`'");

        // QuanPin + ',' commits first candidate + ','
        engine.HandleChar('`');
        engine.HandleChar('a');
        res = engine.HandleChar(',');
        Check(res.action == ebf::KeyAction::Commit && res.commitText == L"啊,",
              "`a, commits '啊,'");
    }

    // 4. Selection, Escape, Backspace, Enter, English mode
    {
        ebf::InputEngine engine;
        engine.SetDicts(&erbi, &qp);

        engine.HandleChar('a');
        auto res = engine.HandleChar('1');
        Check(res.action == ebf::KeyAction::Commit && res.commitText == L"安",
              "'1' commits first candidate '安'");

        engine.HandleChar('a');
        engine.HandleChar('o');
        res = engine.HandleChar('\b');
        Check(res.action == ebf::KeyAction::UpdateUI && engine.GetCodeBuffer() == "a",
              "Backspace pops last code char");
        res = engine.HandleChar('\b');
        Check(res.action == ebf::KeyAction::Cancel && !engine.IsComposing(),
              "Backspace on last char cancels composition");

        engine.HandleChar('a');
        res = engine.HandleChar('\r');
        Check(res.action == ebf::KeyAction::Commit && res.commitText == L"a",
              "Enter commits raw code");

        engine.ToggleEnglishMode();
        Check(engine.IsEnglishMode(), "ToggleEnglishMode enables English mode");
        Check(engine.HandleChar('a').action == ebf::KeyAction::PassThrough,
              "English mode passes through 'a'");
        engine.ToggleEnglishMode();
        Check(!engine.IsEnglishMode(), "ToggleEnglishMode returns to Chinese mode");
    }

    // 4b. Regression tests for CapsLock / '0' / unmapped symbol leaks during composition
    {
        ebf::InputEngine engine;
        engine.SetDicts(&erbi, &qp, &punct);

        // Idle + uppercase 'A' (CapsLock or Shift) -> PassThrough
        auto res = engine.HandleKey('A', 'A', false, false, false, false);
        Check(res.action == ebf::KeyAction::PassThrough, "Idle uppercase 'A' passes through");

        // Composing + '0' -> Consume (never leaks '0')
        engine.HandleChar('a');
        Check(engine.WillEatKey('0', '0', false, false, false, false), "Composing WillEatKey '0' is true");
        res = engine.HandleKey('0', '0', false, false, false, false);
        Check(res.action == ebf::KeyAction::Consume && engine.IsComposing(),
              "Composing '0' is consumed and stays composing");

        // Composing + uppercase 'A' -> commits first candidate + 'A'
        Check(engine.WillEatKey('A', 'A', false, false, false, true), "Composing WillEatKey uppercase 'A' is true");
        res = engine.HandleKey('A', 'A', false, false, false, true);
        Check(res.action == ebf::KeyAction::Commit && res.commitText == L"安A" && !engine.IsComposing(),
              "Composing uppercase 'A' commits '安A' and clears composition");

        // Composing + unmapped symbol '@' -> commits first candidate + '@'
        engine.HandleChar('a');
        Check(engine.WillEatKey('2', '@', false, false, false, true), "Composing WillEatKey '@' is true");
        res = engine.HandleKey('2', '@', false, false, false, true);
        Check(res.action == ebf::KeyAction::Commit && res.commitText == L"安@" && !engine.IsComposing(),
              "Composing '@' commits '安@' and clears composition");

        // Composing + '%' -> commits first candidate + '%'
        engine.HandleChar('a');
        res = engine.HandleKey('5', '%', false, false, false, true);
        Check(res.action == ebf::KeyAction::Commit && res.commitText == L"安%" && !engine.IsComposing(),
              "Composing '%' commits '安%' and clears composition");
    }

    // 4c. Unique terminal candidate auto-commit (no longer prefix extension)
    {
        Check(erbi.HasLongerMatch("a,s"), "HasLongerMatch('a,s') is true because 'a,sg' exists");
        Check(!erbi.HasLongerMatch("a,sg"), "HasLongerMatch('a,sg') is false");
        Check(erbi.HasLongerMatch("abr"), "HasLongerMatch('abr') is true");
        Check(!erbi.HasLongerMatch("abr/"), "HasLongerMatch('abr/') is false");

        ebf::InputEngine engine;
        engine.SetDicts(&erbi, &qp, &punct);

        // a,s stays composing (since a,sg exists); adding g auto-commits 媪
        engine.HandleChar('a');
        engine.HandleChar(',');
        auto res = engine.HandleChar('s');
        Check(res.action == ebf::KeyAction::UpdateUI && engine.IsComposing(),
              "'a,s' stays composing because 'a,sg' exists");
        res = engine.HandleChar('g');
        Check(res.action == ebf::KeyAction::Commit && res.commitText == L"媪" && !engine.IsComposing(),
              "'a,sg' auto-commits unique terminal candidate '媪'");

        // ao,z auto-commits 安
        engine.HandleChar('a');
        engine.HandleChar('o');
        engine.HandleChar(',');
        res = engine.HandleChar('z');
        Check(res.action == ebf::KeyAction::Commit && res.commitText == L"安" && !engine.IsComposing(),
              "'ao,z' auto-commits unique terminal candidate '安'");

        // abr stays composing; '/' (abr/) auto-commits 艾绒
        engine.HandleChar('a');
        engine.HandleChar('b');
        res = engine.HandleChar('r');
        Check(res.action == ebf::KeyAction::UpdateUI && engine.IsComposing(),
              "'abr' stays composing because 'abr/' and 'abrs' exist");
        res = engine.HandleChar('/');
        Check(res.action == ebf::KeyAction::Commit && res.commitText == L"艾绒" && !engine.IsComposing(),
              "'abr/' auto-commits unique terminal candidate '艾绒'");

        // aoxp has multiple 4-code candidates (安心 / 安详) -> stays composing
        engine.HandleChar('a');
        engine.HandleChar('o');
        engine.HandleChar('x');
        res = engine.HandleChar('p');
        Check(res.action == ebf::KeyAction::UpdateUI && engine.IsComposing() && engine.GetCandidates().size() >= 2,
              "'aoxp' with multiple candidates stays composing");
    }

    // 4d. Shift + Space full-width text mode (independent of Ctrl + . punctuation mode)
    {
        ebf::InputEngine engine;
        engine.SetDicts(&erbi, &qp, &punct);
        engine.SetFullWidthPunct(false); // half-width punctuation

        Check(!engine.IsFullWidthChar(), "Default full-width char mode is false (half-width)");
        Check(engine.WillEatKey(VK_SPACE, ' ', false, false, false, true),
              "WillEatKey Shift+Space is true");
        auto res = engine.HandleKey(VK_SPACE, ' ', false, false, false, true);
        Check(res.action == ebf::KeyAction::Consume && engine.IsFullWidthChar(),
              "Shift+Space toggles full-width char mode ON");
        Check(!engine.IsFullWidthPunct(),
              "Shift+Space does not affect Ctrl+. punctuation mode");

        // Chinese mode + full-width text + half-width punct
        res = engine.HandleKey(VK_SPACE, ' ', false, false, false, false);
        Check(res.action == ebf::KeyAction::Commit && res.commitText == L"\x3000",
              "Full-width Space commits U+3000");
        Check(engine.HandleChar('1').commitText == L"１", "Full-width '1' commits '１'");
        Check(engine.HandleChar('0').commitText == L"０", "Full-width '0' commits '０'");
        Check(engine.HandleChar('A').commitText == L"Ａ", "Full-width 'A' commits 'Ａ'");
        Check(engine.HandleChar(',').action == ebf::KeyAction::PassThrough,
              "Half-width ',' remains PassThrough even when full-width text is ON");

        // Composing 'a' + Enter commits full-width 'ａ'
        engine.HandleChar('a');
        res = engine.HandleChar('\r');
        Check(res.action == ebf::KeyAction::Commit && res.commitText == L"ａ",
              "Composing 'a' + Enter commits full-width 'ａ'");

        // Composing 'a' + uppercase 'A' commits '安Ａ'
        engine.HandleChar('a');
        res = engine.HandleKey('A', 'A', false, false, false, true);
        Check(res.action == ebf::KeyAction::Commit && res.commitText == L"安Ａ",
              "Composing 'a' + 'A' commits '安Ａ' in full-width text mode");

        // English mode + full-width text
        engine.ToggleEnglishMode();
        Check(engine.HandleChar('a').commitText == L"ａ", "English full-width 'a' -> 'ａ'");
        Check(engine.HandleChar('Z').commitText == L"Ｚ", "English full-width 'Z' -> 'Ｚ'");
        Check(engine.HandleChar('5').commitText == L"５", "English full-width '5' -> '５'");
        Check(engine.HandleKey(VK_SPACE, ' ', false, false, false, false).commitText == L"\x3000",
              "English full-width Space -> U+3000");
        Check(engine.HandleChar(',').action == ebf::KeyAction::PassThrough,
              "English full-width mode leaves ',' PassThrough");

        // Toggle back OFF via Shift+Space in English mode
        res = engine.HandleKey(VK_SPACE, ' ', false, false, false, true);
        Check(res.action == ebf::KeyAction::Consume && !engine.IsFullWidthChar(),
              "Shift+Space toggles full-width char mode OFF in English mode");
        Check(engine.HandleChar('a').action == ebf::KeyAction::PassThrough,
              "English half-width 'a' returns PassThrough");
    }

    // 4e. Settings persistence & autoCommitUnique toggle
    {
        constexpr wchar_t kTestKey[] = L"Software\\EBFIME_UnitTest";
        ebf::EbfSettings ws;
        ws.defaultEnglish = true;
        ws.defaultFullWidthPunct = false;
        ws.defaultFullWidthChar = true;
        ws.autoCommitUnique = false;
        ws.pageSize = 7;
        Check(ebf::SaveSettings(ws, kTestKey), "SaveSettings to test registry key succeeds");
        const ebf::EbfSettings rs = ebf::LoadSettings(kTestKey);
        Check(rs.defaultEnglish && !rs.defaultFullWidthPunct && rs.defaultFullWidthChar &&
              !rs.autoCommitUnique && rs.pageSize == 7 && rs.configVersion >= 1,
              "LoadSettings round-trips all fields accurately");
        RegDeleteKeyW(HKEY_CURRENT_USER, kTestKey);

        ebf::InputEngine engine;
        engine.SetDicts(&erbi, &qp, &punct);
        engine.SetAutoCommitUnique(false);
        engine.HandleChar('a');
        engine.HandleChar('o');
        engine.HandleChar(',');
        auto res = engine.HandleChar('z');
        Check(res.action == ebf::KeyAction::UpdateUI && engine.IsComposing(),
              "When autoCommitUnique is false, 'ao,z' stays composing");
    }

    // 5. Speed benchmark: 10,000 queries
    {
        const std::vector<std::string> probes = {
            "a", "a,", "ao", "b", "ba", "c", "d", "e", "f", "g",
            "h", "i", "j", "k", "l", "m", "n", "o", "p", "q",
            "r", "s", "t", "u", "v", "w", "x", "y", "z", "zh"
        };
        volatile size_t sink = 0;
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < 10000; ++i) {
            const auto& p = probes[static_cast<size_t>(i) % probes.size()];
            sink += erbi.HasAnyMatch(p) ? 1 : 0;
        }
        const auto t1 = std::chrono::steady_clock::now();
        const double msHas = std::chrono::duration<double, std::milli>(t1 - t0).count();

        const auto t2 = std::chrono::steady_clock::now();
        for (int i = 0; i < 1000; ++i) {
            const auto& p = probes[static_cast<size_t>(i) % probes.size()];
            auto res = erbi.Query(p, 9);
            sink += res.size();
        }
        const auto t3 = std::chrono::steady_clock::now();
        const double msQuery = std::chrono::duration<double, std::milli>(t3 - t2).count();

        std::printf("Benchmark: 10,000 HasAnyMatch = %.2f ms (%.3f us/op); 1,000 Query(9) = %.2f ms (%.2f us/op)\n",
                    msHas, (msHas * 1000.0) / 10000.0, msQuery, (msQuery * 1000.0) / 1000.0);
        Check(msHas < 50.0, "10,000 HasAnyMatch under 50 ms");
        (void)sink;
    }

    // 6. Memory, Handle, and COM Reference-Count Leak Stress Tests
    {
        // 6a. MBDict Load/Unload handle leak check (300 cycles)
        {
            ebf::MBDict tmp;
            if (tmp.Load(erbiPath)) {
                (void)tmp.Query("a,", 9);
                tmp.Unload();
            }
            DWORD hBefore = 0;
            GetProcessHandleCount(GetCurrentProcess(), &hBefore);
            for (int i = 0; i < 300; ++i) {
                if (tmp.Load(erbiPath)) {
                    (void)tmp.Query("a,", 9);
                    (void)tmp.HasLongerMatch("a,s");
                    tmp.Unload();
                }
            }
            DWORD hAfter = 0;
            GetProcessHandleCount(GetCurrentProcess(), &hAfter);
            std::printf("Leak Check [MBDict Handles]: before=%lu, after=%lu, delta=%ld\n",
                        hBefore, hAfter, static_cast<long>(hAfter) - static_cast<long>(hBefore));
            Check(hAfter == hBefore, "MBDict 300 Load/Unload cycles leak 0 handles");
        }

        // 6b. COM RefCount (DllCanUnloadNow) & Heap (PrivateUsage) stress test
        wchar_t exePath[MAX_PATH * 2]{};
        GetModuleFileNameW(nullptr, exePath, static_cast<DWORD>(sizeof(exePath) / sizeof(exePath[0])));
        std::wstring dllPath(exePath);
        const size_t slash = dllPath.find_last_of(L"\\/");
        dllPath = (slash != std::wstring::npos ? dllPath.substr(0, slash) : L".") + L"\\EBFIME64.dll";

        HMODULE hIme = LoadLibraryW(dllPath.c_str());
        if (hIme) {
            using DllGetClassObjectFn = HRESULT(STDAPICALLTYPE*)(REFCLSID, REFIID, void**);
            using DllCanUnloadNowFn = HRESULT(STDAPICALLTYPE*)();
            auto pfnGetClassObj = reinterpret_cast<DllGetClassObjectFn>(GetProcAddress(hIme, "DllGetClassObject"));
            auto pfnCanUnload = reinterpret_cast<DllCanUnloadNowFn>(GetProcAddress(hIme, "DllCanUnloadNow"));
            Check(pfnGetClassObj && pfnCanUnload, "Resolved DllGetClassObject and DllCanUnloadNow");
            Check(pfnCanUnload && pfnCanUnload() == S_OK, "Initial DllCanUnloadNow() == S_OK");

            static const CLSID kClsidEbfIme = {
                0x8d6d8f3a, 0x6e1e, 0x4b8a, {0x9c, 0x3f, 0x2b, 0x7f, 0x4e, 0x1a, 0x90, 0xd1}
            };
            static const GUID kGuidDisplayAttrInput = {
                0xc4b8e2d1, 0x5f7a, 0x4c9e, {0x8b, 0x3d, 0x1a, 0x6e, 0x9f, 0x2c, 0x73, 0xd4}
            };

            auto runComCycle = [&]() -> bool {
                IClassFactory* factory = nullptr;
                if (FAILED(pfnGetClassObj(kClsidEbfIme, IID_IClassFactory, reinterpret_cast<void**>(&factory))) || !factory) {
                    return false;
                }
                if (pfnCanUnload() != S_FALSE) {
                    factory->Release();
                    return false;
                }
                ITfTextInputProcessorEx* tip = nullptr;
                if (FAILED(factory->CreateInstance(nullptr, IID_ITfTextInputProcessorEx, reinterpret_cast<void**>(&tip))) || !tip) {
                    factory->Release();
                    return false;
                }

                const IID* sinkIids[] = {
                    &IID_ITfKeyEventSink,
                    &IID_ITfThreadMgrEventSink,
                    &IID_ITfCompositionSink,
                    &IID_ITfCompartmentEventSink,
                };
                for (const IID* iid : sinkIids) {
                    IUnknown* unk = nullptr;
                    if (SUCCEEDED(tip->QueryInterface(*iid, reinterpret_cast<void**>(&unk))) && unk) {
                        unk->Release();
                    }
                }

                ITfDisplayAttributeProvider* dap = nullptr;
                if (SUCCEEDED(tip->QueryInterface(IID_ITfDisplayAttributeProvider, reinterpret_cast<void**>(&dap))) && dap) {
                    IEnumTfDisplayAttributeInfo* en = nullptr;
                    if (SUCCEEDED(dap->EnumDisplayAttributeInfo(&en)) && en) {
                        ITfDisplayAttributeInfo* info = nullptr;
                        ULONG fetched = 0;
                        if (en->Next(1, &info, &fetched) == S_OK && info) {
                            BSTR desc = nullptr;
                            if (SUCCEEDED(info->GetDescription(&desc)) && desc) {
                                SysFreeString(desc);
                            }
                            info->Release();
                        }
                        IEnumTfDisplayAttributeInfo* clone = nullptr;
                        if (SUCCEEDED(en->Clone(&clone)) && clone) {
                            clone->Release();
                        }
                        en->Release();
                    }
                    ITfDisplayAttributeInfo* info2 = nullptr;
                    if (SUCCEEDED(dap->GetDisplayAttributeInfo(kGuidDisplayAttrInput, &info2)) && info2) {
                        BSTR desc = nullptr;
                        if (SUCCEEDED(info2->GetDescription(&desc)) && desc) {
                            SysFreeString(desc);
                        }
                        info2->Release();
                    }
                    dap->Release();
                }

                // Query ITfFunctionProvider & ITfFnConfigure (Windows 11 Settings -> Options)
                ITfFunctionProvider* fp = nullptr;
                if (SUCCEEDED(tip->QueryInterface(IID_ITfFunctionProvider, reinterpret_cast<void**>(&fp))) && fp) {
                    GUID typeGuid{};
                    fp->GetType(&typeGuid);
                    BSTR fpDesc = nullptr;
                    if (SUCCEEDED(fp->GetDescription(&fpDesc)) && fpDesc) {
                        SysFreeString(fpDesc);
                    }
                    IUnknown* fnUnk = nullptr;
                    if (SUCCEEDED(fp->GetFunction(GUID_NULL, IID_ITfFnConfigure, &fnUnk)) && fnUnk) {
                        ITfFnConfigure* cfg = nullptr;
                        if (SUCCEEDED(fnUnk->QueryInterface(IID_ITfFnConfigure, reinterpret_cast<void**>(&cfg))) && cfg) {
                            BSTR cfgName = nullptr;
                            if (SUCCEEDED(cfg->GetDisplayName(&cfgName)) && cfgName) {
                                SysFreeString(cfgName);
                            }
                            cfg->Release();
                        }
                        fnUnk->Release();
                    }
                    fp->Release();
                }

                tip->Release();
                factory->Release();
                return true;
            };

            // Warm-up
            Check(runComCycle(), "COM cycle warm-up succeeded");

            // Warm-up mode icon loading (IDI_MODE_CN = 102, IDI_MODE_EN = 103)
            {
                HICON h1 = static_cast<HICON>(LoadImageW(hIme, MAKEINTRESOURCEW(102), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR));
                HICON h2 = static_cast<HICON>(LoadImageW(hIme, MAKEINTRESOURCEW(103), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR));
                Check(h1 != nullptr && h2 != nullptr, "Taskbar mode icons IDI_MODE_CN (102) and IDI_MODE_EN (103) exist");
                if (h1) DestroyIcon(h1);
                if (h2) DestroyIcon(h2);
            }

            const DWORD gdiBefore = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
            const DWORD userBefore = GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);

            PROCESS_MEMORY_COUNTERS_EX pmcBefore{};
            pmcBefore.cb = sizeof(pmcBefore);
            K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmcBefore), sizeof(pmcBefore));

            for (int i = 0; i < 1000; ++i) {
                if (!runComCycle()) {
                    Check(false, "COM cycle failed during stress test");
                    break;
                }
                const int iconId = (i & 1) ? 103 : 102;
                HICON hIcon = static_cast<HICON>(LoadImageW(hIme, MAKEINTRESOURCEW(iconId), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR));
                if (hIcon) {
                    DestroyIcon(hIcon);
                }
            }

            // 20,000 typing cycles in InputEngine
            {
                ebf::InputEngine eng;
                eng.SetDicts(&erbi, &qp, &punct);
                for (int i = 0; i < 20000; ++i) {
                    eng.HandleChar('a');
                    eng.HandleChar(',');
                    eng.HandleChar('s');
                    eng.HandleChar('g'); // auto-commit 媪
                    eng.HandleChar('`');
                    eng.HandleChar('a');
                    eng.HandleChar(','); // commit 啊，
                    eng.HandleChar('a');
                    eng.HandleChar('\b'); // cancel
                }
            }

            const DWORD gdiAfter = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
            const DWORD userAfter = GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);

            PROCESS_MEMORY_COUNTERS_EX pmcAfter{};
            pmcAfter.cb = sizeof(pmcAfter);
            K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmcAfter), sizeof(pmcAfter));

            const long long memDelta = static_cast<long long>(pmcAfter.PrivateUsage) -
                                       static_cast<long long>(pmcBefore.PrivateUsage);
            std::printf("Leak Check [GDI Objects]: before=%lu, after=%lu, delta=%ld\n",
                        gdiBefore, gdiAfter, static_cast<long>(gdiAfter) - static_cast<long>(gdiBefore));
            std::printf("Leak Check [USER Objects/HICON]: before=%lu, after=%lu, delta=%ld\n",
                        userBefore, userAfter, static_cast<long>(userAfter) - static_cast<long>(userBefore));
            std::printf("Leak Check [COM+Engine PrivateUsage]: before=%zu KB, after=%zu KB, delta=%lld KB\n",
                        pmcBefore.PrivateUsage / 1024, pmcAfter.PrivateUsage / 1024, memDelta / 1024);

            Check(gdiAfter == gdiBefore, "0 leaked GDI objects after 1,000 icon + COM cycles");
            Check(userAfter == userBefore, "0 leaked USER/HICON objects after 1,000 icon + COM cycles");
            Check(pfnCanUnload() == S_OK, "After 1,000 COM cycles DllCanUnloadNow() == S_OK (0 leaked objects)");
            Check(memDelta < 512 * 1024, "PrivateUsage delta < 512 KB after 1,000 COM + 20,000 typing cycles");

            FreeLibrary(hIme);
        } else {
            std::printf("[INFO] Skipped EBFIME64.dll COM leak test (DLL not found next to ebf_tests.exe)\n");
        }
    }

    std::printf("Tests Passed: %d, Failed: %d\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
