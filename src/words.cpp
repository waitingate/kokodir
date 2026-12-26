// Words (5.14): lines Kokodir does itself on the selected files, with no program looked for or started. What a line is
// and whether it may start is settled here on the window's thread, and so is its password. The files are read and
// written on one worker, piece by piece, which shares nothing with the window but the flag that stops it. The lock
// and the letters are lock.c's.
#include "parts.h"

#include "lock.h"
#include "lockbox.h"
#include "shell.h"

#include <algorithm>
#include <atomic>

namespace {

// Set by :stop and as the window goes; a run's worker looks before every item and every piece, and the window when a
// run is back, before it asks for anything (onWord). One run at a time (words_), so one flag.
std::atomic<bool> g_stopWord{false};
std::atomic<bool> g_wordRuns{false};   // a worker is at a run's files, or yet to remove its unfinished one

// The words in this order, and what the status bar says of each but the last: "Locking", "Locked", "Still locking".
enum : int { kLock, kLockWith, kUnlock, kCheck, kEncode, kDecode, kStop };
constexpr const wchar_t* kWords[] = {L":lock", L":lockwith", L":unlock", L":check", L":base64", L":unbase64", L":stop"};
constexpr const wchar_t* kDoes[] = {L"lock", L"lock", L"unlock", L"check", L"encod", L"decod"};
constexpr wchar_t kNotOpened[] = L" not opened by this password";

// `size` bytes, or what is left before the file's end: a piece is cut short only there. False: Windows' error.
bool readPiece(HANDLE file, char* to, DWORD size, DWORD& got) {
    for (got = 0; got < size;) {
        DWORD n = 0;
        if (!ReadFile(file, to + got, size - got, &n, nullptr)) return false;
        if (!n) break;
        got += n;
    }
    return true;
}

// All of it. A part written with no error said is written on from there: the next write says what is wrong.
bool writeAll(HANDLE file, const char* from, size_t size) {
    for (DWORD n = 0; size; from += n, size -= n)
        if (!WriteFile(file, from, DWORD(size), &n, nullptr) || !n) return false;
    return true;
}

// The name of the file a word makes from a selected one: with the word's ending after it, or without it for the words
// that read such a file; none for a name that does not end so.
std::wstring wordTarget(int word, const std::wstring& name) {
    const wchar_t* ending = word < kEncode ? L".klock" : L".b64";
    if (word <= kLockWith || word == kEncode) return name + ending;
    const std::wstring own = extensionOf(name);   // in small letters
    return name.substr(0, own == ending ? name.size() - own.size() : 0);
}

// `text` with these parts after it.
void add(std::wstring& text, std::initializer_list<std::wstring_view> parts) {
    for (std::wstring_view part : parts) text += part;
}

uint8_t* bytes(std::string& buffer) { return reinterpret_cast<uint8_t*>(buffer.data()); }

constexpr DWORD kPiece = 64 * 1024;
constexpr DWORD kLines = kPiece / LOCK_B64_BYTES;   // the whole lines a piece of bytes makes
constexpr wchar_t kZone[] = L":Zone.Identifier";    // where Windows keeps a file's download mark

// How an item's turn ended, and what the status bar says of it after a name: the item's, or from kTaken on the new
// file's. An ending, a line's number, or Windows' words, follow where they belong.
enum : int {
    kMade, kStopped, kShut, kFolder, kNotOurs, kCutShort, kBadLine, kNewer, kChanged, kMeanwhile, kNoMemory, kItsError,
    kTaken, kPartLeft, kNewError
};
constexpr const wchar_t* kHow[] = {L"",
                                   L"",
                                   L"",
                                   L" is a folder",
                                   L" is not a ",
                                   L" is cut short",
                                   L": line ",
                                   L" was made by a newer Kokodir",
                                   L" is changed or cut short",
                                   L" changed while it was read",
                                   L": not enough memory",
                                   L": ",
                                   L" is already here",
                                   L".part is already here: delete it first",
                                   L": "};

}   // namespace

// A run: the window gives it to a worker and gets it back at the end, to say what came of it, or to give it out once
// more with another password for the files that one did not open. Only one of the two has it at a time.
struct App::WordRun {
    HWND wnd;
    int word;
    std::wstring dir;
    std::vector<Item> items;
    std::vector<size_t> left;     // which of them are to do; after a go, those its password did not open
    std::wstring pass{};          // the worker's own copy, wiped at the end of a go
    bool asked = false;           // ...typed for these files at a box, which is asked once
    size_t made = 0, skipped = 0;
    std::wstring why{};           // why the first of those was
    bool stopped = false;         // by :stop or a close: the file at hand was given up
    // The file at hand.
    HANDLE source = INVALID_HANDLE_VALUE, target = INVALID_HANDLE_VALUE;
    std::wstring from{}, part{};
    std::string in = std::string(LOCK_PIECE + LOCK_CHECK + 1, '\0');
    std::string out = std::string((kLines + 1) * LOCK_B64_LINE, '\0');
    std::string again = std::string(LOCK_PIECE, '\0');   // a locked piece opened again
    uint8_t key[LOCK_KEY] = {}, head[LOCK_HEAD] = {};
    lock_sum sum{};         // the file's own number in the making: it holds the key's second half
    DWORD ahead = 0;        // the byte read beyond a piece is in `in`, for the next
    DWORD error = 0;        // Windows' own, of kItsError and kNewError
    size_t line = 0;        // the line that is no base64, of kBadLine
    ULONGLONG saidAt = 0;   // when the window was last told how far the run is

    int failed(int how) {
        error = GetLastError();
        if (!error) error = ERROR_WRITE_FAULT;   // nothing written and no error said: never "completed successfully"
        return how;
    }

    // Whether the run stops here. If not, the window is told how far item `at` is, 20 times a second at most: a run
    // on thousands of small files must not fill the window's queue, where the message of its end would find no room.
    bool stops(size_t at, uint64_t done, uint64_t all) {
        if (g_stopWord) return true;
        if (ULONGLONG now = GetTickCount64(); now - saidAt >= 50) {
            saidAt = now;
            WPARAM percent = all ? WPARAM(std::min<uint64_t>(done * 100 / all, 100)) : 100;
            PostMessageW(wnd, WM_APP_WORD, at * 101 + percent, kFromWorker);
        }
        return false;
    }

    // The next piece of a locked file or of one to lock, into `in`: `size` bytes, or fewer in the last. One byte more
    // is read to know whether it is the last, and kept for the piece after.
    bool piece(DWORD size, DWORD& got, bool& last) {
        if (ahead) in[0] = in[size];
        if (!readPiece(source, in.data() + ahead, size + 1 - ahead, got)) return false;
        got += ahead;
        last = got <= size;
        ahead = !last;
        if (!last) got = size;
        return true;
    }

    // Made only where no file of that name is.
    int makePart() {
        target = CreateFileW(part.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (target != INVALID_HANDLE_VALUE) return kMade;
        failed(kNewError);
        return error == ERROR_FILE_EXISTS ? kPartLeft : kNewError;
    }

    // :base64 and :unbase64: the item's bytes as letters, or back.
    int codes(const Item& it, size_t at) {
        if (int how = makePart(); how != kMade) return how;
        lock_b64_at where{};
        const bool decode = word == kDecode;
        for (uint64_t read = 0;;) {
            if (stops(at, read, it.size)) return kStopped;
            // Bytes go in pieces of whole lines, so that only the file's last line is a short one.
            const DWORD want = decode ? kPiece : kLines * LOCK_B64_BYTES;
            DWORD got = 0;
            if (!readPiece(source, in.data(), want, got)) return failed(kItsError);
            size_t n = 0;
            if (!decode) {
                n = lock_b64(out.data(), bytes(in), got);
            } else if (!lock_unb64(&where, bytes(out), &n, in.data(), got)) {
                line = where.line + 1;
                return kBadLine;
            }
            if (!writeAll(target, out.data(), n)) return failed(kNewError);
            read += got;
            // A short piece is the last: the end was read, and is not asked for again. A file grown since, where a
            // server lets one grow, would get letters after its filled-up last line.
            if (got < want) break;
        }
        return decode && !lock_b64_whole(&where) ? kCutShort : kMade;
    }

    // :lock and :lockwith. The item is read twice: for its own number, which the head needs before any piece, then
    // piece by piece. Nothing is made before the first reading is through, and the second must give its number again.
    int locks(const Item& it, size_t at) {
        uint8_t salt[LOCK_SALT];
        startValue(salt);
        if (!keyOf(key, pass, salt)) return kNoMemory;
        uint64_t read = 0;
        for (int reading = 1; reading <= 2; ++reading) {
            lock_sum_start(&sum, key);
            bool last = false;
            for (uint64_t count = 0; !last; ++count) {
                DWORD got = 0;
                if (stops(at, read, 2 * it.size)) return kStopped;
                if (!piece(LOCK_PIECE, got, last)) return failed(kItsError);
                lock_sum_add(&sum, bytes(in), got);
                read += got;
                if (reading == 1) continue;
                // A locked piece that does not open again to what was read is none to keep: told as a file that
                // changed.
                if (!lock_piece(bytes(out), bytes(again), key, head, count, last, bytes(in), got)) return kMeanwhile;
                if (!writeAll(target, out.data(), got + LOCK_CHECK)) return failed(kNewError);
            }
            if (reading == 2) break;
            lock_head(head, salt, &sum);
            if (SetFilePointer(source, 0, nullptr, FILE_BEGIN) == INVALID_SET_FILE_POINTER) return failed(kItsError);
            if (int how = makePart(); how != kMade) return how;
            if (!writeAll(target, reinterpret_cast<const char*>(head), sizeof head)) return failed(kNewError);
        }
        return lock_head_same(head, &sum) ? kMade : kMeanwhile;
    }

    // :unlock and :check. The first piece's check value tells whether the password is the file's: nothing is made
    // before it has opened, and each piece is written only once it has. At the end the file's own number must be that
    // of the bytes opened: a file made to open under more than one password has one number, and so fits one at most.
    int opens(const Item& it, size_t at) {
        DWORD got = 0;
        bool last = false;
        if (!readPiece(source, reinterpret_cast<char*>(head), LOCK_HEAD, got)) return failed(kItsError);
        if (int form = lock_head_form(head, got); form != 1) return form ? kNewer : kNotOurs;
        if (got < LOCK_HEAD) return kChanged;
        if (!keyOf(key, pass, head + LOCK_HEAD_SALT)) return kNoMemory;
        lock_sum_start(&sum, key);
        uint64_t read = LOCK_HEAD;
        for (uint64_t count = 0;; ++count) {
            if (stops(at, read, it.size)) return kStopped;
            if (!piece(LOCK_PIECE + LOCK_CHECK, got, last)) return failed(kItsError);
            if (!lock_piece_open(bytes(out), key, head, count, last, bytes(in), got)) return count ? kChanged : kShut;
            lock_sum_add(&sum, bytes(out), got - LOCK_CHECK);
            if (word == kUnlock) {
                if (int how = count ? kMade : makePart(); how != kMade) return how;
                if (!writeAll(target, out.data(), got - LOCK_CHECK)) return failed(kNewError);
            }
            read += got;
            if (last) return lock_head_same(head, &sum) ? kMade : kChanged;
        }
    }

    // The item's download mark and its date, onto the unfinished file, which is whole.
    int ends(const Item& it) {
        // The mark, as it is. A disk without streams has none to carry; one that is there and can't be read, or
        // written, leaves no new file: without it Windows would not warn about that one. Its path is longer than the
        // file's, and can be too long for Windows where the file's is not (verbatim).
        HANDLE mark = CreateFileW(verbatim(from + kZone).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0,
                                  nullptr);
        if (mark == INVALID_HANDLE_VALUE) {
            failed(kItsError);
            if (error == ERROR_SHARING_VIOLATION || error == ERROR_ACCESS_DENIED) return kItsError;
        } else {
            HANDLE copy = CreateFileW(verbatim(part + kZone).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
            int how = copy == INVALID_HANDLE_VALUE ? failed(kNewError) : kMade;
            for (DWORD got = 1; how == kMade && got;) {
                if (!readPiece(mark, in.data(), kPiece, got)) how = failed(kItsError);
                else if (!writeAll(copy, in.data(), got)) how = failed(kNewError);
            }
            if (how == kMade && !FlushFileBuffers(copy)) how = failed(kNewError);
            CloseHandle(mark);
            if (copy != INVALID_HANDLE_VALUE) CloseHandle(copy);
            if (how != kMade) return how;
        }
        // On the disk, then the date: last, as anything written after it would change it.
        return FlushFileBuffers(target) && SetFileTime(target, nullptr, nullptr, &it.modified) ? kMade : failed(kNewError);
    }

    // One selected item, to the new file `name` beside it.
    int file(const Item& it, size_t at, const std::wstring& name) {
        if (it.isDir()) return kFolder;
        if (name.empty()) return kNotOurs;
        from = joinPath(dir, it.name);
        const std::wstring to = joinPath(dir, name);
        part = to + L".part";
        // Before the item is read: a name that is taken, or an unfinished file a power cut left, is not written over.
        if (word != kCheck) {
            if (exists(to)) return kTaken;
            if (exists(part)) return kPartLeft;
        }
        // Shared for reading only: nobody writes to the item while it is read, and one being written to is not read.
        source = CreateFileW(from.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN,
                             nullptr);
        if (source == INVALID_HANDLE_VALUE) return failed(kItsError);
        target = INVALID_HANDLE_VALUE;
        ahead = 0;
        int how = word <= kLockWith ? locks(it, at) : word <= kCheck ? opens(it, at) : codes(it, at);
        lock_wipe(key, sizeof key);
        lock_wipe(&sum, sizeof sum);
        if (how == kMade && target != INVALID_HANDLE_VALUE) how = ends(it);
        CloseHandle(source);
        if (target == INVALID_HANDLE_VALUE) return how;   // :check, or nothing was begun
        CloseHandle(target);
        // Its name only now that it is whole, and by a rename that takes no name that is taken.
        if (how == kMade && !MoveFileExW(part.c_str(), to.c_str(), MOVEFILE_WRITE_THROUGH)) {
            failed(kNewError);
            how = error == ERROR_ALREADY_EXISTS ? kTaken : kNewError;
        }
        if (how != kMade) DeleteFileW(part.c_str());
        return how;
    }

    // A go, on the worker: the items that are left, one after another.
    void work() {
        for (size_t i : std::exchange(left, {})) {
            if (stopped) break;
            const std::wstring& name = items[i].name;
            const std::wstring makes = wordTarget(word, name);
            int how = g_stopWord ? kStopped : file(items[i], i, makes);
            stopped = how == kStopped;
            made += how == kMade;
            if (how == kShut) left.push_back(i);
            if (how > kShut && !skipped++) {
                add(why, {how < kTaken ? name : makes, kHow[how]});
                if (how == kNotOurs) add(why, {word < kEncode ? L".klock" : L".b64", L" file"});
                if (how == kBadLine) add(why, {digits(line), L" is not base64"});
                if (how == kItsError || how == kNewError) why += errorText(error);
            }
        }
        wipe(pass);
    }
};

// A line that is a word, or starts with a colon and is none: Kokodir's own either way, and nothing else looks at it.
// `notes`: a line of the notes, which asks first as their lines do.
bool App::word(const std::wstring& text, bool notes) {
    std::wstring_view line = trimmed(text, L" \t");
    if (!line.starts_with(L':')) return false;
    // A notes line is not left in the address bar (goToTyped). A typed one stays there when it goes no further, to be
    // put right (5.3); when it does, the path is back, as after a command that started.
    const std::wstring path = locationText(tab().path);
    if (notes) SetWindowTextW(address_, path.c_str());
    auto stays = [&](const wchar_t* why) {   // nullptr: said already
        if (why) warn(why);
        if (!notes) focusEdit(address_);
        return true;
    };
    int which = 0;
    std::wstring all = L"Not a word: Kokodir has ";
    for (; which <= kStop && line != kWords[which]; ++which) add(all, {kWords[which], which < kDecode ? L", " : L" and "});
    if (which > kStop) return stays(all.substr(0, all.size() - 5).c_str());
    const bool stop = which == kStop;
    if (words_.empty() == stop) return stays(stop ? L"Nothing is running" : (wordAtWork() + L": :stop stops it").c_str());
    auto goes = [&] {
        if (notes) return;
        SetWindowTextW(address_, locationText(tab().path).c_str());   // as it is now: a load can land while a box is up
        focusList();
    };
    if (stop) {   // never asked about; the run's end says that it stopped, if this still stopped a file (onWord)
        goes();
        g_stopWord = true;
        return true;
    }
    auto run = std::make_unique<WordRun>(wnd_, which, list_.dir(), list_.selectedItems());
    const std::vector<Item>& items = run->items;
    if (items.empty() || run->dir.empty()) return stays(L"Select files first");
    // A name Windows reads as another item's is none to work on, nor one to make (5.4): each says why itself.
    bool named = !refused(run->dir, items);
    for (size_t i = 0; named && (which == kDecode || which == kUnlock) && i < items.size(); ++i)
        named = !refused(joinPath(run->dir, wordTarget(which, items[i].name)));
    bool asks = notes || items.size() > kManyAtOnce;
    if (!named || (asks && !mayRun(false, std::wstring(line), {}, items.size(), notes))) return stays(nullptr);
    // The password of the words that lock: the master password, which :lock has asked for if none is held; or one
    // typed for these files, by :lockwith always, by :unlock and :check where none is held. Those two try the one
    // held on every file first, and ask for the files it did not open when the worker is through (onWord). Cancel:
    // the word went no further.
    if (which <= kCheck) {
        const bool typed = which == kLockWith || (which > kLockWith && lockPass_.empty());
        if (!(typed ? wordAsks(run.get()) : which > kLock || lockMaster())) {
            setMessage(std::wstring(L"Not ") + kDoes[which] + L"ed");
            return stays(nullptr);
        }
        if (!typed) {
            run->pass = lockPass_;
            lockUsed();
        }
    }
    goes();
    g_stopWord = false;
    words_.clear();
    for (const Item& it : run->items) {
        run->left.push_back(words_.size());
        words_.push_back(it.name);
    }
    wordAt_ = 0;
    word_ = which;
    wordTold_ = false;   // a run begun since a close was held is held for once more
    wordSaid_ = said_;   // what the status bar says now is the run's to replace
    wordWaits_ = 0;
    wordStart(std::move(run));
    return true;
}

// The password typed for a run's files, in the lock's box without its check box: used for the run and never the one
// the window holds, as it may be :lockwith's, which must lock no text afterwards. Asked once in a run. False: Cancel.
bool App::wordAsks(WordRun* run) {
    LockBox pass{run->word == kLockWith ? BOX_LOCK_NEW : BOX_LOCK_OPEN, {}, lockKeep_, true};
    run->asked = true;
    if (!askLock(pass)) return false;
    run->pass = std::move(pass.text);
    wipe(pass.text);
    return true;
}

// A close meanwhile doesn't end the process before the unfinished file is gone (holdProcess).
void App::wordStart(std::unique_ptr<WordRun> run) {
    g_wordRuns = true;
    inBackground([run = run.release(), hold = holdProcess()] {
        std::unique_ptr<WordRun> mine(run);
        mine->work();
        g_wordRuns = false;
        const HWND wnd = mine->wnd;
        post(wnd, WM_APP_WORD, 0, std::move(mine));
    });
}

// "Still locking report.pdf": the run that is on, and the file it is at.
std::wstring App::wordAtWork() const { return std::wstring(L"Still ") + kDoes[word_] + L"ing " + words_[wordAt_]; }

// A close during a run: held once, and said. Whether this close is held.
bool App::wordHoldsClose() {
    if (words_.empty() || std::exchange(wordTold_, true)) return false;
    setMessage(wordAtWork() + L": closing again stops it");
    return true;
}

// The window goes: a run stops with it as :stop stops it, and not at a close the window outlives (notes that can't be
// saved, Cancel at the tabs' question). The process stays until the unfinished file is removed (holdProcess).
void App::stopWord() { g_stopWord = true; }

// Windows ends the process once WM_ENDSESSION returns, and would leave the unfinished file, an unlocked one's text
// readable: waited for 3 s at most, as a window is called not responding after 5.
void App::wordEnds() {
    stopWord();
    for (int i = 0; g_wordRuns && i < 300; ++i) Sleep(10);
}

// A run's worker says how far the file at hand is (wParam: the file's place in the run, times 101, and its percent),
// or that it is through (lParam: the run). Said without a beep: a file skipped is no mistake of the user's.
void App::onWord(WPARAM wp, LPARAM lp) {
    const size_t files = words_.size();
    std::wstring says = kDoes[word_];
    says[0] &= wchar_t(~32);   // a capital in front
    if (lp == kFromWorker) {
        if (wp / 101 >= files) return;   // none of a run's: a stray message
        wordAt_ = wp / 101;
        add(says, {L"ing ", words_[wordAt_], L", ", digits(wp % 101), L"%"});
        if (files > 1) add(says, {L" (", digits(wordAt_ + 1), L" of ", digits(files), L")"});
        // What something else put in the status bar meanwhile (why a close was held, an error) stays for 3 s, to be
        // read: this comes 20 times a second.
        const ULONGLONG now = GetTickCount64();
        if (said_ != wordSaid_) {
            if (!wordWaits_) wordWaits_ = now + 3000;
            if (now < wordWaits_) return;
        }
        wordWaits_ = 0;
        setMessage(wordSaid_ = says);
        return;
    }
    if (!taken(WM_APP_WORD, lp)) return;
    std::unique_ptr<WordRun> run(reinterpret_cast<WordRun*>(lp));
    // Files the master password held did not open: one typed for them is tried on those, in a second go. Its box
    // comes when the worker is through, not when the user asked: never over a name being typed in the list, which the
    // file would get as the focus goes (4.2), nor over another box, nor over a menu or a drag out of the list, for
    // which a window of this thread holds the mouse; and not after :stop, which may have found the last file through.
    // Those files then count as not opened.
    if (!run->left.empty() && !g_stopWord && !run->asked && !list_.renaming() && !GetCapture() &&
        IsWindowEnabled(wnd_) && wordAsks(run.get()))
        return wordStart(std::move(run));
    const std::wstring made = digits(run->made);
    const size_t shut = run->left.size();
    if (run->stopped) {
        says.clear();
        add(says, {L"Stopped: ", made, L" of ", digits(files), L" files done"});
    } else if (files == 1 && !run->made) {
        says = shut ? words_[0] + L":" + kNotOpened : run->why;
    } else {
        if (files == 1) add(says, {L"ed ", words_[0]});
        else add(says, {L"ed ", made, run->made == 1 ? L" file" : L" files"});
        if (word_ == kLock) says += L" with the master password";
        if (shut) add(says, {L", ", digits(shut), kNotOpened});
        if (run->skipped)
            add(says, {L"; ", digits(run->skipped), run->skipped > 1 ? L" skipped, the first: " : L" skipped: ", run->why});
    }
    setMessage(says);
    words_.clear();
}
