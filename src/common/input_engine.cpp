#include "common/input_engine.h"

#include <windows.h>

#include <algorithm>

namespace ebf {

namespace {

std::wstring AsciiToWide(const std::string& s) {
    std::wstring out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        out.push_back(static_cast<wchar_t>(c));
    }
    return out;
}

char ToLowerAscii(char c) {
    if (c >= 'A' && c <= 'Z') {
        return static_cast<char>(c - 'A' + 'a');
    }
    return c;
}

bool IsLowerLetter(char c) {
    return c >= 'a' && c <= 'z';
}

bool IsPunctCode(char c) {
    return c == ';' || c == ',' || c == '.' || c == '/';
}

bool IsAlnumOrSpace(char c) {
    return c == ' ' || (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

wchar_t ToFullWidthAlnumOrSpace(char c) {
    if (c == ' ') {
        return L'\x3000'; // Ideographic space '　'
    }
    if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) {
        return static_cast<wchar_t>(0xFF01 + (static_cast<unsigned char>(c) - 0x21));
    }
    return static_cast<wchar_t>(static_cast<unsigned char>(c));
}

} // namespace

void InputEngine::SetDicts(const MBDict* erbiDict, const MBDict* quanpinDict, const MBDict* punctDict) {
    erbiDict_ = erbiDict;
    quanpinDict_ = quanpinDict;
    punctDict_ = punctDict;
}

void InputEngine::SetEnglishMode(bool english) {
    if (englishMode_ != english) {
        englishMode_ = english;
        ResetComposition();
    }
}

void InputEngine::ToggleEnglishMode() {
    SetEnglishMode(!englishMode_);
}

void InputEngine::SetFullWidthPunct(bool fullWidth) {
    fullWidthPunct_ = fullWidth;
}

void InputEngine::ToggleFullWidthPunct() {
    fullWidthPunct_ = !fullWidthPunct_;
}

void InputEngine::SetFullWidthChar(bool fullWidth) {
    fullWidthChar_ = fullWidth;
}

void InputEngine::ToggleFullWidthChar() {
    fullWidthChar_ = !fullWidthChar_;
}

void InputEngine::ApplySettings(const EbfSettings& settings, bool applyInitialModes) {
    autoCommitUnique_ = settings.autoCommitUnique;
    SetPageSize(settings.pageSize);
    if (applyInitialModes) {
        englishMode_ = settings.defaultEnglish;
        fullWidthPunct_ = settings.defaultFullWidthPunct;
        fullWidthChar_ = settings.defaultFullWidthChar;
        ResetComposition();
    }
}

std::wstring InputEngine::FormatPreeditForCommit() const {
    std::wstring pre = GetPreeditString();
    if (!fullWidthChar_) {
        return pre;
    }
    for (wchar_t& wc : pre) {
        if ((wc >= L'0' && wc <= L'9') || (wc >= L'A' && wc <= L'Z') || (wc >= L'a' && wc <= L'z')) {
            wc = static_cast<wchar_t>(0xFF01 + (wc - 0x21));
        }
    }
    return pre;
}

bool InputEngine::HasPunctMapping(char ch) const {
    if (!fullWidthPunct_ || !punctDict_ || !punctDict_->IsLoaded() || ch == 0) {
        return false;
    }
    const char buf[1] = {ch};
    return !punctDict_->QueryExact(std::string_view(buf, 1), 1).empty();
}

std::wstring InputEngine::ResolvePunct(char ch, bool advanceToggle) {
    if (fullWidthPunct_ && punctDict_ && punctDict_->IsLoaded() && ch != 0) {
        const char buf[1] = {ch};
        const auto matches = punctDict_->QueryExact(std::string_view(buf, 1), 2);
        if (!matches.empty()) {
            if (matches.size() >= 2 && ch == '"') {
                const std::wstring& picked = doubleQuoteOpen_ ? matches[0].word : matches[1].word;
                if (advanceToggle) doubleQuoteOpen_ = !doubleQuoteOpen_;
                return picked;
            }
            if (matches.size() >= 2 && ch == '\'') {
                const std::wstring& picked = singleQuoteOpen_ ? matches[0].word : matches[1].word;
                if (advanceToggle) singleQuoteOpen_ = !singleQuoteOpen_;
                return picked;
            }
            return matches[0].word;
        }
    }
    return std::wstring(1, static_cast<wchar_t>(ch));
}

std::wstring InputEngine::GetPreeditString() const {
    std::wstring pre;
    if (quanpinMode_) {
        pre.push_back(L'`');
    }
    for (unsigned char c : codeBuffer_) {
        pre.push_back(static_cast<wchar_t>(c));
    }
    return pre;
}

void InputEngine::SetPageSize(size_t size) {
    if (size >= 1 && size <= 10) {
        pageSize_ = size;
    }
}

size_t InputEngine::GetCurrentPage() const {
    if (candidates_.empty()) {
        return 0;
    }
    return selectedIndex_ / pageSize_;
}

size_t InputEngine::GetPageCount() const {
    if (candidates_.empty()) {
        return 0;
    }
    return (candidates_.size() + pageSize_ - 1) / pageSize_;
}

bool InputEngine::SetCurrentPage(size_t page) {
    const size_t totalPages = GetPageCount();
    if (totalPages == 0 || page >= totalPages) {
        return false;
    }
    selectedIndex_ = page * pageSize_;
    return true;
}

bool InputEngine::SetSelectedIndex(size_t index) {
    if (!IsComposing() || index >= candidates_.size()) {
        return false;
    }
    selectedIndex_ = index;
    return true;
}

KeyResult InputEngine::FinalizeSelection() {
    KeyResult res;
    if (!IsComposing()) {
        return res;
    }
    if (!candidates_.empty()) {
        return CommitCandidateAt(selectedIndex_);
    }
    if (!codeBuffer_.empty()) {
        res.action = KeyAction::Commit;
        res.commitText = FormatPreeditForCommit();
        ResetComposition();
        return res;
    }
    ResetComposition();
    res.action = KeyAction::Cancel;
    return res;
}

KeyResult InputEngine::AbortComposition() {
    KeyResult res;
    if (!IsComposing()) {
        return res;
    }
    ResetComposition();
    res.action = KeyAction::Cancel;
    return res;
}

void InputEngine::ResetComposition() {
    quanpinMode_ = false;
    codeBuffer_.clear();
    candidates_.clear();
    selectedIndex_ = 0;
}

void InputEngine::ShrinkBuffers() {
    ResetComposition();
    codeBuffer_.shrink_to_fit();
    candidates_.shrink_to_fit();
}

const MBDict* InputEngine::ActiveDict() const {
    return quanpinMode_ ? quanpinDict_ : erbiDict_;
}

void InputEngine::RefreshCandidates() {
    candidates_.clear();
    selectedIndex_ = 0;
    const MBDict* dict = ActiveDict();
    if (!dict || !dict->IsLoaded() || codeBuffer_.empty()) {
        return;
    }
    candidates_ = dict->Query(codeBuffer_, 90);
}

bool InputEngine::ShouldAutoCommitUnique() const {
    if (!autoCommitUnique_ || quanpinMode_ || codeBuffer_.empty() || candidates_.size() != 1) {
        return false;
    }
    if (!erbiDict_ || !erbiDict_->IsLoaded()) {
        return false;
    }
    return !erbiDict_->HasLongerMatch(codeBuffer_);
}

KeyResult InputEngine::CommitCandidateAt(size_t index) {
    KeyResult res;
    if (index < candidates_.size()) {
        res.action = KeyAction::Commit;
        res.commitText = candidates_[index].word;
    } else if (!codeBuffer_.empty()) {
        res.action = KeyAction::Commit;
        res.commitText = GetPreeditString();
    } else {
        res.action = KeyAction::Cancel;
    }
    ResetComposition();
    return res;
}

bool InputEngine::WillEatKey(unsigned int vk, char ch, bool ctrl, bool alt, bool win, bool shift) const {
    // Shift + Space toggles full-width / half-width text (letters, digits, space)
    if (shift && !ctrl && !alt && !win && vk == VK_SPACE) {
        return true;
    }

    // Ctrl + . toggles full-width / half-width punctuation mode (independent of Shift + Space)
    if (ctrl && !alt && !win && !shift && vk == VK_OEM_PERIOD) {
        return true;
    }

    if (ctrl || alt || win) {
        return false;
    }

    if (englishMode_) {
        if (fullWidthChar_) {
            if (!shift && vk == VK_SPACE) return true;
            if (IsAlnumOrSpace(ch)) return true;
        }
        return false;
    }

    const bool composing = IsComposing();

    // Unshifted backtick toggles QuanPin mode
    if (!shift && ch == '`') {
        return true;
    }

    // Unshifted a-z
    if (!shift && ch >= 'a' && ch <= 'z') {
        return true;
    }

    // Full-width text mode when idle: space, digits 0-9, uppercase A-Z
    if (!composing && fullWidthChar_) {
        if (!shift && vk == VK_SPACE) return true;
        if (!shift && ch >= '0' && ch <= '9') return true;
        if (ch >= 'A' && ch <= 'Z') return true;
    }

    // Unshifted Erbi punctuation: ; , . /
    if (!shift && IsPunctCode(ch)) {
        // When composing, always eat; when idle, only eat if full-width mapping exists.
        return composing || HasPunctMapping(ch);
    }

    if (composing) {
        // While composing, handle navigation & selection keys
        if (vk == VK_SPACE || vk == VK_RETURN || vk == VK_ESCAPE || vk == VK_BACK ||
            vk == VK_PRIOR || vk == VK_NEXT || vk == VK_UP || vk == VK_DOWN ||
            vk == VK_LEFT || vk == VK_RIGHT) {
            return true;
        }

        if (!shift && ch >= '0' && ch <= '9') {
            return true;
        }

        if (!shift && (ch == '-' || ch == '=')) {
            return true;
        }

        // Eat any other printable ASCII char (e.g. uppercase A-Z, @, #, +, |) so it cannot leak into composition.
        if (ch >= 0x21 && ch <= 0x7E) {
            return true;
        }
    }

    // Other punctuation mapped in punct.mb (supports shifted chars like ! ? : " ' < > ( ) etc.)
    if (ch != 0 && !(ch >= 'a' && ch <= 'z') && !(ch >= '0' && ch <= '9') &&
        ch != '`' && !IsPunctCode(ch) && HasPunctMapping(ch)) {
        return true;
    }

    return false;
}

KeyResult InputEngine::HandleKey(unsigned int vk, char ch, bool ctrl, bool alt, bool win, bool shift) {
    KeyResult res;

    // Shift + Space toggles full-width / half-width text (letters, digits, space)
    if (shift && !ctrl && !alt && !win && vk == VK_SPACE) {
        ToggleFullWidthChar();
        res.action = IsComposing() ? KeyAction::UpdateUI : KeyAction::Consume;
        return res;
    }

    // Ctrl + . toggles full-width / half-width punctuation mode (independent of Shift + Space)
    if (ctrl && !alt && !win && !shift && vk == VK_OEM_PERIOD) {
        ToggleFullWidthPunct();
        res.action = KeyAction::Consume;
        return res;
    }

    if (ctrl || alt || win) {
        return res;
    }

    if (englishMode_) {
        if (fullWidthChar_) {
            if (!shift && vk == VK_SPACE) {
                res.action = KeyAction::Commit;
                res.commitText = L"\x3000";
                return res;
            }
            if (IsAlnumOrSpace(ch)) {
                res.action = KeyAction::Commit;
                res.commitText.assign(1, ToFullWidthAlnumOrSpace(ch));
                return res;
            }
        }
        return res;
    }

    const bool composing = IsComposing();

    // 1. Backtick (`) switches to QuanPin mode
    if (!shift && ch == '`') {
        if (!composing) {
            quanpinMode_ = true;
            codeBuffer_.clear();
            candidates_.clear();
            selectedIndex_ = 0;
            res.action = KeyAction::UpdateUI;
            return res;
        }
        if (quanpinMode_ && codeBuffer_.empty()) {
            // Double backtick commits literal '`'
            ResetComposition();
            res.action = KeyAction::Commit;
            res.commitText = L"`";
            return res;
        }
        // Composing with code -> commit first candidate + '`'
        std::wstring first = candidates_.empty() ? AsciiToWide(codeBuffer_) : candidates_[0].word;
        first.push_back(L'`');
        ResetComposition();
        res.action = KeyAction::Commit;
        res.commitText = std::move(first);
        return res;
    }

    // 2. Letters a-z (unshifted)
    if (!shift && ch >= 'a' && ch <= 'z') {
        const char lower = ToLowerAscii(ch);
        if (quanpinMode_) {
            codeBuffer_.push_back(lower);
            RefreshCandidates();
            res.action = KeyAction::UpdateUI;
            return res;
        }

        // Erbi mode
        if (codeBuffer_.empty()) {
            codeBuffer_.push_back(lower);
            RefreshCandidates();
            if (ShouldAutoCommitUnique()) {
                res.action = KeyAction::Commit;
                res.commitText = candidates_[0].word;
                ResetComposition();
                return res;
            }
            res.action = KeyAction::UpdateUI;
            return res;
        }

        std::string trial = codeBuffer_;
        trial.push_back(lower);
        const bool hasMatch = (erbiDict_ && erbiDict_->IsLoaded() && erbiDict_->HasAnyMatch(trial));
        if (hasMatch) {
            codeBuffer_.push_back(lower);
            RefreshCandidates();
            if (ShouldAutoCommitUnique()) {
                res.action = KeyAction::Commit;
                res.commitText = candidates_[0].word;
                ResetComposition();
                return res;
            }
            res.action = KeyAction::UpdateUI;
            return res;
        }

        // No match: auto-commit (顶字上屏) first candidate and start a new code with `lower`
        if (!candidates_.empty()) {
            res.action = KeyAction::Commit;
            res.commitText = candidates_[0].word;
            res.keepComposing = true;
            codeBuffer_.assign(1, lower);
            RefreshCandidates();
            if (ShouldAutoCommitUnique()) {
                res.commitText.append(candidates_[0].word);
                res.keepComposing = false;
                ResetComposition();
            }
            return res;
        }

        // Fallback if current buffer had no candidates either
        codeBuffer_.push_back(lower);
        RefreshCandidates();
        res.action = KeyAction::UpdateUI;
        return res;
    }

    // 3. Erbi punctuation code chars: ; , . /
    if (!shift && IsPunctCode(ch)) {
        if (!composing) {
            if (HasPunctMapping(ch)) {
                res.action = KeyAction::Commit;
                res.commitText = ResolvePunct(ch, true);
                return res;
            }
            // Half-width mode: never start composition with punctuation
            return res; // PassThrough
        }

        if (codeBuffer_.empty() && quanpinMode_) {
            // In bare QuanPin mode (`) with no pinyin letters, exit and emit/pass punctuation
            ResetComposition();
            if (HasPunctMapping(ch)) {
                res.action = KeyAction::Commit;
                res.commitText = ResolvePunct(ch, true);
            } else {
                res.action = KeyAction::PassThrough;
            }
            return res;
        }

        if (!quanpinMode_) {
            std::string trial = codeBuffer_;
            trial.push_back(ch);
            if (erbiDict_ && erbiDict_->IsLoaded() && erbiDict_->HasAnyMatch(trial)) {
                codeBuffer_.push_back(ch);
                RefreshCandidates();
                if (ShouldAutoCommitUnique()) {
                    res.action = KeyAction::Commit;
                    res.commitText = candidates_[0].word;
                    ResetComposition();
                    return res;
                }
                res.action = KeyAction::UpdateUI;
                return res;
            }
        }

        // No match with trailing punctuation (or in QuanPin mode):
        // commit first candidate + mapped punctuation together!
        std::wstring first = candidates_.empty() ? AsciiToWide(codeBuffer_) : candidates_[0].word;
        first.append(ResolvePunct(ch, true));
        ResetComposition();
        res.action = KeyAction::Commit;
        res.commitText = std::move(first);
        return res;
    }

    if (!composing) {
        if (fullWidthChar_) {
            if (!shift && vk == VK_SPACE) {
                res.action = KeyAction::Commit;
                res.commitText = L"\x3000";
                return res;
            }
            if (!shift && ch >= '0' && ch <= '9') {
                res.action = KeyAction::Commit;
                res.commitText.assign(1, ToFullWidthAlnumOrSpace(ch));
                return res;
            }
            if (ch >= 'A' && ch <= 'Z') {
                res.action = KeyAction::Commit;
                res.commitText.assign(1, ToFullWidthAlnumOrSpace(ch));
                return res;
            }
        }
        if (ch != 0 && !(ch >= 'a' && ch <= 'z') && !(ch >= '0' && ch <= '9') &&
            ch != '`' && HasPunctMapping(ch)) {
            res.action = KeyAction::Commit;
            res.commitText = ResolvePunct(ch, true);
            return res;
        }
        return res; // PassThrough
    }

    // 4. Selection & navigation keys while composing
    switch (vk) {
    case VK_SPACE:
        if (candidates_.empty()) {
            res.action = KeyAction::Commit;
            res.commitText = FormatPreeditForCommit();
            ResetComposition();
            return res;
        }
        return CommitCandidateAt(selectedIndex_);

    case VK_RETURN:
        res.action = KeyAction::Commit;
        res.commitText = FormatPreeditForCommit();
        ResetComposition();
        return res;

    case VK_ESCAPE:
        ResetComposition();
        res.action = KeyAction::Cancel;
        return res;

    case VK_BACK:
        if (!codeBuffer_.empty()) {
            codeBuffer_.pop_back();
            if (codeBuffer_.empty() && !quanpinMode_) {
                ResetComposition();
                res.action = KeyAction::Cancel;
            } else {
                RefreshCandidates();
                res.action = KeyAction::UpdateUI;
            }
        } else if (quanpinMode_) {
            ResetComposition();
            res.action = KeyAction::Cancel;
        }
        return res;

    case VK_PRIOR: { // PageUp
        const size_t page = GetCurrentPage();
        if (page > 0) {
            selectedIndex_ = (page - 1) * pageSize_;
        }
        res.action = KeyAction::UpdateUI;
        return res;
    }

    case VK_NEXT: { // PageDown
        const size_t page = GetCurrentPage();
        if (page + 1 < GetPageCount()) {
            selectedIndex_ = (page + 1) * pageSize_;
        }
        res.action = KeyAction::UpdateUI;
        return res;
    }

    case VK_UP:
    case VK_LEFT:
        if (selectedIndex_ > 0) {
            --selectedIndex_;
        }
        res.action = KeyAction::UpdateUI;
        return res;

    case VK_DOWN:
    case VK_RIGHT:
        if (!candidates_.empty() && selectedIndex_ + 1 < candidates_.size()) {
            ++selectedIndex_;
        }
        res.action = KeyAction::UpdateUI;
        return res;

    default:
        break;
    }

    // Number keys 0..9 (1..9 select candidate, 0 consumed while composing)
    if (!shift && ch >= '1' && ch <= '9') {
        const size_t slot = static_cast<size_t>(ch - '1');
        const size_t idx = GetCurrentPage() * pageSize_ + slot;
        if (idx < candidates_.size()) {
            return CommitCandidateAt(idx);
        }
        res.action = KeyAction::Consume;
        return res;
    }
    if (!shift && ch == '0') {
        res.action = KeyAction::Consume;
        return res;
    }

    // '-' / '=' page navigation
    if (!shift && ch == '-') {
        const size_t page = GetCurrentPage();
        if (page > 0) {
            selectedIndex_ = (page - 1) * pageSize_;
        }
        res.action = KeyAction::UpdateUI;
        return res;
    }
    if (!shift && ch == '=') {
        const size_t page = GetCurrentPage();
        if (page + 1 < GetPageCount()) {
            selectedIndex_ = (page + 1) * pageSize_;
        }
        res.action = KeyAction::UpdateUI;
        return res;
    }

    // Other printable ASCII while composing (including uppercase A-Z or unmapped symbols like @ # + |):
    // commit first candidate + mapped/raw char and clear composition cleanly.
    if (ch >= 0x21 && ch <= 0x7E && !(ch >= 'a' && ch <= 'z') && !(ch >= '0' && ch <= '9') &&
        ch != '`') {
        std::wstring first = candidates_.empty() ? AsciiToWide(codeBuffer_) : candidates_[0].word;
        if (ch >= 'A' && ch <= 'Z') {
            first.push_back(fullWidthChar_ ? ToFullWidthAlnumOrSpace(ch) : static_cast<wchar_t>(ch));
        } else {
            first.append(ResolvePunct(ch, true));
        }
        ResetComposition();
        res.action = KeyAction::Commit;
        res.commitText = std::move(first);
        return res;
    }

    return res; // PassThrough
}

KeyResult InputEngine::HandleChar(char ch) {
    unsigned int vk = 0;
    if (ch == ' ') vk = VK_SPACE;
    else if (ch == '\r' || ch == '\n') vk = VK_RETURN;
    else if (ch == '\b') vk = VK_BACK;
    else if (ch == 27) vk = VK_ESCAPE;
    else if (ch >= 'a' && ch <= 'z') vk = static_cast<unsigned int>('A' + (ch - 'a'));
    else if (ch >= 'A' && ch <= 'Z') vk = static_cast<unsigned int>(ch);
    else if (ch >= '0' && ch <= '9') vk = static_cast<unsigned int>(ch);
    return HandleKey(vk, ch, false, false, false, false);
}

} // namespace ebf
