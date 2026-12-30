// Locked texts in the notes (5.12): a password locked with a master password, so that the notes' file does not show
// it. The lock itself is lock.c's, plain C that another program can take as it is; here are its two menu items, its
// boxes and the master password the window holds for a while.
#include "parts.h"

#include "lock.h"
#include "lockbox.h"

#include <atomic>
#include <ctime>
#include <new>

namespace {

constexpr size_t kLockMost = 128;   // characters of a text to lock, and of a master password
constexpr wchar_t kNoLockMemory[] = L"Not enough memory to lock or open a text";
constexpr wchar_t kNotLocked[] = L"Not a whole locked text: a part of it is missing or changed";

// A secret gone from memory, not only from the text: all it has room for, as one moved from keeps a short text there.
template <class Text> void wipe(Text& secret) {
    secret.resize(secret.capacity());
    lock_wipe(secret.data(), secret.size() * sizeof(typename Text::value_type));
    secret.clear();
}

// The key of a master password and a start value (lock.h), made in 19 MiB that are given back at once: about 35 ms.
// False if that memory can't be had.
bool keyOf(uint8_t key[LOCK_KEY], const std::wstring& pass, const uint8_t salt[LOCK_SALT]) {
    std::unique_ptr<uint64_t[]> work(new (std::nothrow) uint64_t[LOCK_WORK / sizeof(uint64_t)]);
    if (!work) return false;
    std::string utf8 = toUtf8(pass);
    lock_key(key, work.get(), reinterpret_cast<const uint8_t*>(utf8.data()), utf8.size(), salt);
    wipe(utf8);
    return true;
}

// A start value that differs each time: the clock, a count and an address (lock.h). No secret, and no harm if two
// are the same: the same text then gets the same letters, another text another number of its own, and a file its own
// number too (5.14).
void startValue(uint8_t salt[LOCK_SALT]) {
    static std::atomic<uint64_t> count{0};   // the window's thread for a text, a worker for a file
    std::timespec now{};
    std::timespec_get(&now, TIME_UTC);
    const uint64_t seed[] = {uint64_t(now.tv_sec), uint64_t(now.tv_nsec), ++count, reinterpret_cast<uintptr_t>(&now)};
    lock_mix(salt, seed, sizeof seed);
}

// A locked text's letters as lock.h takes them; none if they are not a locked text of its form.
std::string lettersOf(std::wstring_view code) {
    std::string letters;
    for (wchar_t c : code) letters += c < 128 ? char(c) : '?';
    uint8_t salt[LOCK_SALT];
    return lock_salt(salt, letters.data(), letters.size()) ? letters : std::string();
}

}  // namespace

// What one of the lock's boxes is asked, and what it gives.
struct App::LockBox {
    int box;             // BOX_LOCK_TEXT, BOX_LOCK_NEW or BOX_LOCK_OPEN
    std::wstring text;   // what the text's field starts with; then what was typed, a text without the blanks at its ends
    bool keep;           // "Keep it until Kokodir closes", ticked
    bool other = false;  // a word's box (5.14): not the master password's, so nothing to keep, and longer to lock with
    bool shown = true;   // not a test's
    bool done = false;   // OK, on a text the box takes
};

INT_PTR CALLBACK App::lockBoxProc(HWND box, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_INITDIALOG) SetWindowLongPtrW(box, DWLP_USER, lp);
    auto* b = reinterpret_cast<LockBox*>(GetWindowLongPtrW(box, DWLP_USER));
    if (!b) return FALSE;
    // The text to lock, without the blanks at its ends, which are left out always (5.12).
    auto typed = [box] {
        std::wstring all = windowText(GetDlgItem(box, BOX_TEXT));
        std::wstring text(unblanked(all));
        wipe(all);
        return text;
    };
    // The text's box says how long the text is that it would lock, and its OK is gray until that is 1 to 128.
    auto count = [&] {
        std::wstring text = typed();
        size_t n = text.size();
        wipe(text);
        std::wstring says = digits(n) + (n == 1 ? L" character. " : L" characters. ") +
                            (n > kLockMost ? L"128 at most." : L"Blanks at the beginning and the end are left out.");
        SetDlgItemTextW(box, BOX_SAYS, says.c_str());
        EnableWindow(GetDlgItem(box, IDOK), n >= 1 && n <= kLockMost);
    };
    if (msg == WM_INITDIALOG) {
        if (b->box == BOX_LOCK_TEXT) {
            SetDlgItemTextW(box, BOX_TEXT, b->text.c_str());
            count();
        }
        if (b->other) {
            SetWindowTextW(box, L"Password for these files");
            SetDlgItemTextW(box, BOX_NAME, L"&Password:");
            ShowWindow(GetDlgItem(box, BOX_KEEP), SW_HIDE);
        }
        for (int field : {BOX_PASS, BOX_AGAIN}) SendDlgItemMessageW(box, field, EM_LIMITTEXT, kLockMost, 0);
        CheckDlgButton(box, BOX_KEEP, b->keep ? BST_CHECKED : BST_UNCHECKED);
        return b->shown;   // the first field gets the focus; in a test's box, never shown, none does
    }
    if (msg != WM_COMMAND) return FALSE;
    if (LOWORD(wp) == BOX_TEXT && HIWORD(wp) == EN_CHANGE) count();
    if (LOWORD(wp) != IDOK && LOWORD(wp) != IDCANCEL) return FALSE;
    if (LOWORD(wp) == IDOK) {
        // A master password is what was typed: none begins or ends with a blank, which its dots would not show. One
        // to lock with has 8 characters or more, a word's own 14, typed the same twice. The box says what is wrong,
        // in that field; a text's count has said it already, and no master password opens nothing.
        bool pass = b->box != BOX_LOCK_TEXT;
        std::wstring text = pass ? windowText(GetDlgItem(box, BOX_PASS)) : typed();
        std::wstring again = windowText(GetDlgItem(box, BOX_AGAIN));
        // Looked at where it is: a copy of the character would stay behind.
        auto blank = [&](size_t at) { return pass && !text.empty() && unblanked({&text[at], 1}).empty(); };
        bool first = blank(0), last = blank(text.size() - 1);
        bool brief = b->box == BOX_LOCK_NEW && text.size() < (b->other ? 14 : 8);
        bool differ = b->box == BOX_LOCK_NEW && text != again;
        if (first || last || brief || differ) {
            SetDlgItemTextW(box, BOX_SAYS, first ? L"No blank at the beginning" : last ? L"No blank at the end" :
                                           !brief ? L"The two differ" :
                                           b->other ? L"At least 14 characters" : L"At least 8 characters");
            bool second = differ && !first && !last && !brief;
            if (b->shown) SendMessageW(box, WM_NEXTDLGCTL, WPARAM(GetDlgItem(box, second ? BOX_AGAIN : BOX_PASS)), TRUE);
        } else if (!text.empty() && text.size() <= kLockMost) {
            b->keep = IsDlgButtonChecked(box, BOX_KEEP) == BST_CHECKED;
            b->text = std::move(text);
            b->done = true;
        }
        wipe(text);
        wipe(again);
        if (!b->done) return TRUE;
    }
    for (int field : {BOX_TEXT, BOX_PASS, BOX_AGAIN}) SetDlgItemTextW(box, field, L"");   // nothing typed stays in them
    if (b->shown) EndDialog(box, 0);   // a test's box is not a modal one: askLock ends it
    return TRUE;
}

// A test's box is made but never shown: the test fills it in and presses its buttons (7.2).
bool App::askLock(LockBox& b) {
    b.shown = !boxes_;
    if (b.shown) {
        ignoringHeldEnter(
            [&] { return DialogBoxParamW(nullptr, MAKEINTRESOURCEW(b.box), wnd_, lockBoxProc, LPARAM(&b)); });
    } else if (HWND box = CreateDialogParamW(nullptr, MAKEINTRESOURCEW(b.box), wnd_, lockBoxProc, LPARAM(&b))) {
        boxes_(box);
        DestroyWindow(box);
    }
    if (b.done && b.box != BOX_LOCK_TEXT && !b.other && lockKeep_ != b.keep) {   // a word's box has no tick to see
        lockKeep_ = b.keep;
        if (!lockPass_.empty()) lockUsed();   // one held follows the tick at once, whatever the one typed now opens
    }
    return b.done;
}

void App::lockUsed() {
    if (lockKeep_) KillTimer(wnd_, kLockTimer);
    else SetTimer(wnd_, kLockTimer, 10 * 60 * 1000, nullptr);
}

void App::forgetLock() {
    KillTimer(wnd_, kLockTimer);
    wipe(lockPass_);
}

// The master password to lock with: the one the window holds, or one asked for, typed twice, which it holds from then
// on, its 10 minutes too, also if nothing gets locked after. False: Cancel.
bool App::lockMaster() {
    if (lockPass_.empty()) {
        LockBox pass{BOX_LOCK_NEW, {}, lockKeep_};
        if (!askLock(pass)) return false;
        lockPass_ = std::move(pass.text);
        wipe(pass.text);
    }
    lockUsed();
    return true;
}

std::optional<std::wstring> App::unlock(std::wstring_view code, const wchar_t* cancelled) {
    std::string letters = lettersOf(code);
    uint8_t salt[LOCK_SALT], key[LOCK_KEY], text[LOCK_TEXT];
    size_t size = 0;
    if (!lock_salt(salt, letters.data(), letters.size())) {   // told before anything is asked
        warn(kNotLocked);
        return std::nullopt;
    }
    bool memory = true;
    auto opens = [&](const std::wstring& pass) {
        memory = keyOf(key, pass, salt);
        return memory && lock_open(text, &size, key, letters.data(), letters.size());
    };
    // With the master password the window holds; if it holds none, or another text's, with one asked for, which it
    // holds from then on if it opens this text. One that doesn't is never held: it may be mistyped.
    bool opened = !lockPass_.empty() && opens(lockPass_);
    if (!opened && memory) {
        LockBox pass{BOX_LOCK_OPEN, {}, lockKeep_};
        if (!askLock(pass)) {
            lock_wipe(key, sizeof key);   // the held one's, which did not open it
            setMessage(cancelled);
            return std::nullopt;
        }
        opened = opens(pass.text);
        if (opened) {
            wipe(lockPass_);
            lockPass_ = std::move(pass.text);
        } else if (memory) {
            warn(L"The master password does not open this locked text");
        }
        wipe(pass.text);
    }
    lock_wipe(key, sizeof key);
    if (!memory) warn(kNoLockMemory);
    if (!opened) return std::nullopt;
    lockUsed();
    // Its bytes are UTF-8, as they were locked here; another program's that are not are no text to give out, nor are
    // those with a 0 among them, where a line that runs and the clipboard's text would end. With room for the longest,
    // so that a short one is not kept inside the text itself, where a move would leave it behind.
    std::wstring wide(LOCK_TEXT, L'\0');
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, reinterpret_cast<const char*>(text), int(size),
                                wide.data(), int(wide.size()));
    lock_wipe(text, sizeof text);
    if (n <= 0 || wmemchr(wide.data(), 0, size_t(n))) {
        wipe(wide);
        warn(kNotLocked);
        return std::nullopt;
    }
    wide.resize(size_t(n));
    return wide;
}

void App::lockText() {
    if (notesReadOnly()) return;
    DWORD from = 0, to = 0;
    std::wstring note = notesPicked(notes_, from, to);
    // What is selected within one line fills the box in, without the blanks at its ends, and is what the locked text
    // takes the place of; with nothing so selected it goes in where the caret or the selection starts. A line's end
    // selected with the line, as three clicks select it, is no part of it: the box would start empty for that line.
    std::wstring_view picked = std::wstring_view(note).substr(from, to - from);
    if (picked.ends_with(L'\r')) picked.remove_suffix(1);
    std::wstring_view word = picked.find(L'\r') == picked.npos ? unblanked(picked) : std::wstring_view();
    size_t at = word.empty() ? from : size_t(word.data() - note.data());
    LockBox text{BOX_LOCK_TEXT, std::wstring(word), lockKeep_};
    if (!askLock(text)) return setMessage(L"Not locked");
    if (!lockMaster()) {   // held from here on: a second text is locked without it being asked for
        wipe(text.text);
        return setMessage(L"Not locked");
    }
    uint8_t salt[LOCK_SALT], key[LOCK_KEY];
    char code[LOCK_CODE];
    startValue(salt);
    bool memory = keyOf(key, lockPass_, salt);
    std::string utf8 = toUtf8(text.text);
    auto* bytes = reinterpret_cast<const uint8_t*>(utf8.data());
    size_t letters = memory ? lock_seal(code, key, salt, bytes, utf8.size()) : 0;
    lock_wipe(key, sizeof key);
    wipe(utf8);
    wipe(text.text);
    if (!letters) return warn(memory ? L"Not locked" : kNoLockMemory);
    // Another window may have saved the notes while a box was open, and this one read them as it came back.
    std::wstring after = windowText(notes_);
    std::erase(after, L'\n');
    if (after != note || notesReadOnly()) return warn(L"The notes changed meanwhile: nothing was locked");
    SendMessageW(notes_, EM_SETSEL, at, at + word.size());
    SendMessageW(notes_, EM_REPLACESEL, TRUE, LPARAM((L"%{" + std::wstring(code, code + letters) + L"}").c_str()));
    setMessage(L"Text locked");
}

void App::copyLocked() {
    DWORD from = 0, to = 0;
    const std::wstring note = notesPicked(notes_, from, to);
    const auto [at, size] = lockedAt(note, from, to);   // the one the caret or the selection is inside
    std::optional<std::wstring> text = unlock(size ? note.substr(at + 2, size - 3) : L"", L"Not copied");
    if (!text) return;
    if (copyText(wnd_, *text, true)) setMessage(L"Copied what was locked");
    else warn(L"Not copied");
    wipe(*text);
}
