#pragma once

#include <string>
#include <vector>

#include "common/mb_dict.h"
#include "common/settings.h"

namespace ebf {

enum class KeyAction {
    PassThrough, // Let the app handle the key normally
    Consume,     // Eat the key with no visible text/UI change
    Commit,      // Commit commitText (and optionally keepComposing with new codeBuffer)
    UpdateUI,    // Update composition preedit and candidate window
    Cancel,      // End/clear active composition
};

struct KeyResult {
    KeyAction action = KeyAction::PassThrough;
    std::wstring commitText;
    bool keepComposing = false;
};

class InputEngine {
public:
    InputEngine() = default;

    void SetDicts(const MBDict* erbiDict, const MBDict* quanpinDict, const MBDict* punctDict = nullptr);

    bool IsEnglishMode() const { return englishMode_; }
    void SetEnglishMode(bool english);
    void ToggleEnglishMode();

    bool IsFullWidthPunct() const { return fullWidthPunct_; }
    void SetFullWidthPunct(bool fullWidth);
    void ToggleFullWidthPunct();

    bool IsFullWidthChar() const { return fullWidthChar_; }
    void SetFullWidthChar(bool fullWidth);
    void ToggleFullWidthChar();

    bool IsAutoCommitUnique() const { return autoCommitUnique_; }
    void SetAutoCommitUnique(bool enabled) { autoCommitUnique_ = enabled; }

    void ApplySettings(const EbfSettings& settings, bool applyInitialModes);

    bool IsQuanPinMode() const { return quanpinMode_; }
    bool IsComposing() const { return quanpinMode_ || !codeBuffer_.empty(); }

    const std::string& GetCodeBuffer() const { return codeBuffer_; }
    std::wstring GetPreeditString() const;

    const std::vector<CandidateItem>& GetCandidates() const { return candidates_; }
    size_t GetSelectedIndex() const { return selectedIndex_; }
    size_t GetPageSize() const { return pageSize_; }
    void SetPageSize(size_t size);
    size_t GetCurrentPage() const;
    size_t GetPageCount() const;
    bool SetCurrentPage(size_t page);
    bool SetSelectedIndex(size_t index);
    KeyResult FinalizeSelection();
    KeyResult AbortComposition();

    void ResetComposition();
    void ShrinkBuffers();

    // Non-mutating check for TSF OnTestKeyDown.
    // `vk` is a Windows virtual-key code; `ch` is the translated ASCII char (0 if non-char).
    bool WillEatKey(unsigned int vk, char ch, bool ctrl, bool alt, bool win, bool shift) const;

    // Mutating handler for TSF OnKeyDown and unit tests.
    KeyResult HandleKey(unsigned int vk, char ch, bool ctrl, bool alt, bool win, bool shift);

    // Helper for simple ASCII character tests.
    KeyResult HandleChar(char ch);

private:
    const MBDict* ActiveDict() const;
    void RefreshCandidates();
    KeyResult CommitCandidateAt(size_t index);
    bool HasPunctMapping(char ch) const;
    std::wstring ResolvePunct(char ch, bool advanceToggle);
    std::wstring FormatPreeditForCommit() const;
    bool ShouldAutoCommitUnique() const;

    const MBDict* erbiDict_ = nullptr;
    const MBDict* quanpinDict_ = nullptr;
    const MBDict* punctDict_ = nullptr;

    bool englishMode_ = false;
    bool fullWidthPunct_ = true;
    bool fullWidthChar_ = false;
    bool autoCommitUnique_ = true;
    bool doubleQuoteOpen_ = true;
    bool singleQuoteOpen_ = true;
    bool quanpinMode_ = false;
    std::string codeBuffer_;
    std::vector<CandidateItem> candidates_;
    size_t selectedIndex_ = 0;
    size_t pageSize_ = 9;
};

} // namespace ebf
