// Words (5.14): lines Kokodir does itself on the selected files, with no program looked for or started. What a line is
// and whether it may start is settled here on the window's thread. The files are read and written on one worker, piece
// by piece, which shares nothing with the window but the flag that stops it. The letters are lock.c's.
#include "parts.h"

#include "lock.h"
#include "shell.h"

#include <algorithm>
#include <atomic>

namespace {

// Set by :stop and as the window goes; a run's worker looks before every item and every piece. One run at a time
// (words_), so one flag.
std::atomic<bool> g_stopWord{false};

struct WordDone {   // a run's end, from its worker (word)
    size_t made = 0, skipped = 0;
    std::wstring why{};     // ...why the first of those was
    bool stopped = false;   // by :stop or a close: the file at hand was given up
};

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

// The name of the file a word makes from a selected one: with .b64 after it, or without it for :unbase64; none for a
// name that does not end so.
std::wstring wordTarget(bool decode, const std::wstring& name) {
    if (!decode) return name + L".b64";
    const size_t n = name.size();
    bool ends = n > 4 && name[n - 4] == L'.' && (name[n - 3] | 32) == L'b' && name[n - 2] == L'6' && name[n - 1] == L'4';
    return name.substr(0, ends ? n - 4 : 0);
}

// `text` with these parts after it.
void add(std::wstring& text, std::initializer_list<std::wstring_view> parts) {
    for (std::wstring_view part : parts) text += part;
}

constexpr DWORD kPiece = 64 * 1024;
constexpr DWORD kLines = kPiece / LOCK_B64_BYTES;   // the whole lines a piece of bytes makes
constexpr wchar_t kZone[] = L":Zone.Identifier";    // where Windows keeps a file's download mark

// How an item's turn ended, and what the status bar says of it after a name: the item's, or from kTaken on the new
// file's. A line's number, or Windows' words, follow where they belong.
enum : int { kMade, kStopped, kFolder, kNotB64, kCutShort, kBadLine, kItsError, kTaken, kPartLeft, kNewError };
constexpr const wchar_t* kHow[] = {L"",
                                   L"",
                                   L" is a folder",
                                   L" is not a .b64 file",
                                   L" is cut short",
                                   L": line ",
                                   L": ",
                                   L" is already here",
                                   L".part is already here: delete it first",
                                   L": "};

struct WordRun {   // a run on its worker
    HWND wnd;
    bool decode;
    std::wstring dir;
    std::string in = std::string(kPiece, '\0');
    std::string out = std::string((kLines + 1) * LOCK_B64_LINE, '\0');
    DWORD error = 0;        // Windows' own, of kItsError and kNewError
    size_t line = 0;        // the line that is no base64, of kBadLine
    ULONGLONG saidAt = 0;   // when the window was last told how far the run is

    int failed(int how) {
        error = GetLastError();
        if (!error) error = ERROR_WRITE_FAULT;   // nothing written and no error said: never "completed successfully"
        return how;
    }

    // The new file's bytes, the item's download mark and its date, into the unfinished file `made`.
    int fill(HANDLE source, HANDLE made, const std::wstring& from, const std::wstring& part, const Item& it, size_t at) {
        lock_b64_at where{};
        uint64_t read = 0;
        for (;;) {
            if (g_stopWord) return kStopped;
            // How far it is, 20 times a second at most: a run on thousands of small files must not fill the window's
            // queue, where the message of its end would find no room.
            if (ULONGLONG now = GetTickCount64(); now - saidAt >= 50) {
                saidAt = now;
                WPARAM percent = it.size ? WPARAM(std::min<uint64_t>(read * 100 / it.size, 100)) : 100;
                PostMessageW(wnd, WM_APP_WORD, at * 101 + percent, kFromWorker);
            }
            // Bytes go in pieces of whole lines, so that only the file's last line is a short one.
            const DWORD want = decode ? kPiece : kLines * LOCK_B64_BYTES;
            DWORD got = 0;
            if (!readPiece(source, in.data(), want, got)) return failed(kItsError);
            size_t n = 0;
            if (!decode) {
                n = lock_b64(out.data(), reinterpret_cast<const uint8_t*>(in.data()), got);
            } else if (!lock_unb64(&where, reinterpret_cast<uint8_t*>(out.data()), &n, in.data(), got)) {
                line = where.line + 1;
                return kBadLine;
            }
            if (!writeAll(made, out.data(), n)) return failed(kNewError);
            read += got;
            // A short piece is the last: the end was read, and is not asked for again. A file grown since, where a
            // server lets one grow, would get letters after its filled-up last line.
            if (got < want) break;
        }
        if (decode && !lock_b64_whole(&where)) return kCutShort;
        // The item's download mark, as it is. A disk without streams has none to carry; one that is there and can't
        // be read, or written, leaves no new file: without it Windows would not warn about that one.
        HANDLE mark = CreateFileW((from + kZone).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        if (mark == INVALID_HANDLE_VALUE) {
            failed(kItsError);
            if (error == ERROR_SHARING_VIOLATION || error == ERROR_ACCESS_DENIED) return kItsError;
        } else {
            HANDLE copy = CreateFileW((part + kZone).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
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
        return FlushFileBuffers(made) && SetFileTime(made, nullptr, nullptr, &it.modified) ? kMade : failed(kNewError);
    }

    // One selected item to the new file `target` beside it.
    int file(const Item& it, size_t at, const std::wstring& target) {
        if (it.isDir()) return kFolder;
        if (target.empty()) return kNotB64;
        const std::wstring from = joinPath(dir, it.name), to = joinPath(dir, target), part = to + L".part";
        // Before the item is read: a name that is taken, or an unfinished file a power cut left, is not written over.
        if (exists(to)) return kTaken;
        if (exists(part)) return kPartLeft;
        // Shared for reading only: nobody writes to the item while it is read, and one being written to is not read.
        HANDLE source = CreateFileW(from.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                    FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        if (source == INVALID_HANDLE_VALUE) return failed(kItsError);
        // Made only where no file of that name is.
        HANDLE made = CreateFileW(part.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (made == INVALID_HANDLE_VALUE) {
            failed(kNewError);
            CloseHandle(source);
            return error == ERROR_FILE_EXISTS ? kPartLeft : kNewError;
        }
        int how = fill(source, made, from, part, it, at);
        CloseHandle(source);
        CloseHandle(made);
        // Its name only now that it is whole, and by a rename that takes no name that is taken.
        if (how == kMade && !MoveFileExW(part.c_str(), to.c_str(), MOVEFILE_WRITE_THROUGH)) {
            failed(kNewError);
            how = error == ERROR_ALREADY_EXISTS ? kTaken : kNewError;
        }
        if (how != kMade) DeleteFileW(part.c_str());
        return how;
    }
};

}   // namespace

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
    bool decode = line == L":unbase64", stop = line == L":stop";
    if (!stop && !decode && line != L":base64") return stays(L"Not a word: Kokodir has :base64, :unbase64 and :stop");
    if (stop && words_.empty()) return stays(L"Nothing is running");
    std::vector<Item> items;
    const std::wstring dir = list_.dir();
    if (!stop) {
        if (!words_.empty()) return stays((wordAtWork() + L": :stop stops it").c_str());
        items = list_.selectedItems();
        if (items.empty() || dir.empty()) return stays(L"Select files first");
        // A name Windows reads as another item's is none to work on, nor one to make (5.4): each says why itself.
        bool named = !refused(dir, items);
        for (size_t i = 0; named && decode && i < items.size(); ++i)
            named = !refused(joinPath(dir, wordTarget(true, items[i].name)));
        bool asks = notes || items.size() > kManyAtOnce;
        if (!named || (asks && !mayRun(false, std::wstring(line), {}, items.size(), notes))) return stays(nullptr);
    }
    if (!notes) {
        SetWindowTextW(address_, path.c_str());
        focusList();
    }
    g_stopWord = stop;   // :stop is never asked about; the run's end says that it stopped (onWord)
    if (stop) return true;
    words_.clear();
    for (const Item& it : items) words_.push_back(it.name);
    wordAt_ = 0;
    wordDecodes_ = decode;
    wordTold_ = false;   // a run begun since a close was held is held for once more
    wordSaid_ = said_;   // what the status bar says now is the run's to replace
    wordWaits_ = 0;
    // A close meanwhile doesn't end the process before the unfinished file is gone (holdProcess).
    inBackground([wnd = wnd_, decode, dir, items = std::move(items), hold = holdProcess()] {
        WordRun run{wnd, decode, dir};
        auto done = std::make_unique<WordDone>();
        for (size_t i = 0; i < items.size() && !done->stopped; ++i) {
            const std::wstring& name = items[i].name;
            std::wstring target = wordTarget(decode, name);
            int how = g_stopWord ? kStopped : run.file(items[i], i, target);
            done->stopped = how == kStopped;
            done->made += how == kMade;
            if (how > kStopped && !done->skipped++) {
                add(done->why, {how < kTaken ? name : target, kHow[how]});
                if (how == kBadLine) add(done->why, {digits(run.line), L" is not base64"});
                if (how == kItsError || how == kNewError) done->why += errorText(run.error);
            }
        }
        post(wnd, WM_APP_WORD, 0, std::move(done));
    });
    return true;
}

// "Still encoding report.pdf": the run that is on, and the file it is at.
std::wstring App::wordAtWork() const {
    return (wordDecodes_ ? L"Still decoding " : L"Still encoding ") + words_[wordAt_];
}

// A close during a run: held once, and said. Whether this close is held.
bool App::wordHoldsClose() {
    if (words_.empty() || std::exchange(wordTold_, true)) return false;
    setMessage(wordAtWork() + L": closing again stops it");
    return true;
}

// The window goes: a run stops with it as :stop stops it, and not at a close the window outlives (notes that can't be
// saved, Cancel at the tabs' question). The process stays until the unfinished file is removed (holdProcess).
void App::stopWord() { g_stopWord = true; }

// A run's worker says how far the file at hand is (wParam: the file's place in the run, times 101, and its percent),
// or that the run is over (lParam: what it came to). Said without a beep: a file skipped is no mistake of the user's.
void App::onWord(WPARAM wp, LPARAM lp) {
    const size_t files = words_.size();
    std::wstring says = wordDecodes_ ? L"Decod" : L"Encod";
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
    std::unique_ptr<WordDone> done(reinterpret_cast<WordDone*>(lp));
    const std::wstring made = digits(done->made);
    if (done->stopped) {
        says.clear();
        add(says, {L"Stopped: ", made, L" of ", digits(files), L" files done"});
    } else if (files == 1) {
        if (done->made) add(says, {L"ed ", words_[0]});
        else says = done->why;
    } else {
        add(says, {L"ed ", made, done->made == 1 ? L" file" : L" files"});
        if (done->skipped)
            add(says, {L"; ", digits(done->skipped), done->skipped > 1 ? L" skipped, the first: " : L" skipped: ", done->why});
    }
    setMessage(says);
    words_.clear();
}
