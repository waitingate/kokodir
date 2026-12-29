// The notes under the folder tree (5.12): their file, held by a window only while it has a change of them to save, the
// notes in it, the strip of their tabs and their sort. Their lines run as commands.cpp runs them.
#include "parts.h"

#include <richedit.h>

#include <algorithm>

// Whether the notes' file holds text the box gives back as it got it: UTF-8, with no NUL. Another editor may have
// saved it as UTF-16 or in a code page: read as UTF-8 and written back, that text would be lost.
static bool keepsText(const std::string& bytes) {
    return bytes.find('\0') == std::string::npos &&
           (bytes.empty() || MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), int(bytes.size()), nullptr, 0));
}

// Deleted while the window is open, it is not made anew: read then as empty, it would empty the box, which holds the
// last copy of the notes. Only a start makes one (create).
constexpr wchar_t kNotesGone[] = L"The notes' file is gone: here they can only be read; copy them, then start Kokodir "
                                 L"again for a new one";

bool App::takeNotes(DWORD how) {
    notesFile_ = CreateFileW(notesPath_.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr, how, 0,
                             nullptr);
    return notesFile_ != INVALID_HANDLE_VALUE;
}

// The file is held from a change's start until it is saved, so no other window, on this PC or another that runs Kokodir
// from the same folder, writes it meanwhile (5.12). Taken only while it holds what this window last read or saved:
// another window may have saved there since, and this change would be made to notes that are no more. Null once it is
// held, else why it can't be.
const wchar_t* App::holdNotes() {
    if (notesFile_ != INVALID_HANDLE_VALUE) return nullptr;
    if (!takeNotes(OPEN_EXISTING))
        return GetLastError() == ERROR_SHARING_VIOLATION
                   ? L"The notes are being changed elsewhere: try again in a moment"
               : GetLastError() == ERROR_FILE_NOT_FOUND
                   ? kNotesGone
                   : L"Can't write the notes' file: the change is undone; check that its folder can be written to";
    std::string now;
    bool read = readAll(notesFile_, now);
    if (read && now == notesRead_) return nullptr;
    CloseHandle(std::exchange(notesFile_, INVALID_HANDLE_VALUE));
    return read ? L"The notes changed elsewhere: shown as they are now; make your change again"
                : L"The notes' file can't be read: here they can't be changed";
}

// The notes as their file holds them now: at the start, when the window comes to the front (and 2.5 s later), when
// their box gets the focus and after a save; not while this window holds the file, with a change to save. They can be
// changed here if the file can be written (another window may be changing them right then: it lets go two seconds
// after its last change) and holds text that can be kept; else the box only shows them, so that the editor that saved
// the file can save it as UTF-8 again. So it does too when the file opens but can't be read (another program locked it,
// a stick failed): the box would not hold what the file does, and a save would write over it. `tell` says in the
// status bar why they can only be read; `again` is readNotes'. Whether they can be changed here. Not read while a
// note's title is typed either: read meanwhile, another note could take its place. Whether the file can be written is
// asked only of notes that can only be read, or after a change was undone: opened to write, even for a moment, it
// would turn away a change another window starts right then. Elsewhere the first change finds out (holdNotes).
bool App::followNotes(bool tell, bool again) {
    if (notesFile_ != INVALID_HANDLE_VALUE || (titleBox_ && !again)) return true;
    bool writes = true;
    if (again || notesReadOnly()) {
        HANDLE file = CreateFileW(notesPath_.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                  nullptr, OPEN_EXISTING, 0, nullptr);
        writes = file != INVALID_HANDLE_VALUE || GetLastError() == ERROR_SHARING_VIOLATION;
        if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    }
    bool read = readNotes(again), utf8 = keepsText(notesRead_), kept = utf8 && notesKept_;
    bool may = writes && read && kept;
    SendMessageW(notes_, EM_SETREADONLY, !may, 0);
    bool gone = !read && GetFileAttributesW(notesPath_.c_str()) == INVALID_FILE_ATTRIBUTES &&
                GetLastError() == ERROR_FILE_NOT_FOUND;
    if (!may && tell)
        setMessage(gone    ? kNotesGone
                   : !read ? L"The notes' file can't be read: here they can't be changed"
                   : !utf8 ? L"The notes' file is not UTF-8 text: here it can only be read; save it as UTF-8 to "
                             L"change it"
                   : !kept ? L"The notes' file has characters the notes can't keep: here it can only be read; fix it "
                             L"in another editor"
                           : L"The notes' file can't be written: here it can only be read; check that its folder "
                             L"can be written to");
    return may;
}

// The notes' text from their file (UTF-8). A file that can't be read, or reads the same as the last time, changes
// nothing: the place read to stays. `again` shows it all the same, or the text last read if it can't be read, to undo
// a change in the box. The caret and the view stay where they were. Whether it could be read.
bool App::readNotes(bool again) {
    HANDLE file = CreateFileW(notesPath_.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                              OPEN_EXISTING, 0, nullptr);
    std::string bytes;
    bool read = file != INVALID_HANDLE_VALUE && readAll(file, bytes);
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    if (!read && again) bytes = notesRead_;
    else if (!read || (bytes == notesRead_ && !again)) return read;
    CHARRANGE sel{};
    SendMessageW(notes_, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&sel));
    LRESULT top = SendMessageW(notes_, EM_GETFIRSTVISIBLELINE, 0, 0);
    LONG across = notesAcross(notes_);
    // Not a byte order mark, which some editors put in front: unseen, it would be the start of the first line.
    std::string_view utf8 = bytes;
    if (utf8.starts_with("\xEF\xBB\xBF")) utf8.remove_prefix(3);
    std::wstring text(size_t(MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), nullptr, 0)), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), text.data(), int(text.size()));
    // A CR, an LF or both end a line, as the box takes them; but it drops CR CR LF, line ends and all (once a soft
    // line break). As LFs alone none goes.
    size_t kept = 0;
    for (size_t i = 0; i < text.size(); ++i)   // text[text.size()] is its terminating zero
        if (text[i] != L'\r' || text[i + 1] != L'\n') text[kept++] = text[i] == L'\r' ? L'\n' : text[i];
    text.resize(kept);
    // All the notes at once, a line end for each page break between two (5.12).
    std::wstring all = text;
    std::replace(all.begin(), all.end(), L'\f', L'\n');
    SetWindowTextW(notes_, all.c_str());
    // The box changes a few characters as it takes them: U+2028 into a line end, a bell or U+FFFD into a blank. Saved,
    // the change would be the file's, so unless it gives the text back (its line ends are CR LF) the file is only read.
    std::wstring back = windowText(notes_);
    std::erase(back, L'\r');
    notesKept_ = back == all;
    // Then the note shown before, or the last if there are fewer now; each kept as the box gives it back.
    std::wstring crLf;
    for (wchar_t c : text) {
        if (c == L'\n') crLf += L'\r';
        crLf += c;
    }
    std::vector<Note> was = std::exchange(notePages_, {});
    for (std::wstring& note : splitNotes(crLf))   // the title taken off first: a braced list runs in order
        notePages_.push_back({takeTitle(note), std::move(note)});
    if (notePages_.size() > size_t(kMaxNotes)) {   // the page breaks past the last are none the notes can keep
        notePages_.erase(notePages_.begin() + kMaxNotes, notePages_.end());
        notesKept_ = false;
    }
    if (was.size() == notePages_.size())   // the same notes, changed elsewhere: each keeps its place (5.12)
        for (size_t i = 0; i < was.size(); ++i) {
            notePages_[i].from = was[i].from;
            notePages_[i].to = was[i].to;
            notePages_[i].top = was[i].top;
            notePages_[i].across = was[i].across;
        }
    notePage_ = std::min(notePage_, int(notePages_.size()) - 1);
    SetWindowTextW(notes_, notePages_[size_t(notePage_)].text.c_str());
    SendMessageW(notes_, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&sel));
    SendMessageW(notes_, EM_LINESCROLL, 0, top - SendMessageW(notes_, EM_GETFIRSTVISIBLELINE, 0, 0));
    scrollAcross(notes_, across);
    showNotesBar();
    SendMessageW(notes_, EM_SETMODIFY, FALSE, 0);
    notesRead_ = std::move(bytes);
    return read;
}

std::wstring App::notesText() const {
    std::vector<std::wstring> notes;
    for (int i = 0; i < int(notePages_.size()); ++i) {
        const Note& note = notePages_[size_t(i)];
        notes.push_back(titled(note.title, i == notePage_ ? windowText(notes_) : note.text));
    }
    return joinNotes(notes);
}

// Another note in the box (5.12). One past the last is a new one, empty, up to kMaxNotes, after the notes are read
// again: a window that can only read them makes none, and the status bar says why. None chosen (-1), the note stays.
// The note left goes if it is empty and has no title, as others are there then; what that or the typing in it changed
// is saved at once.
void App::showNote(int note) {
    endNoteTitle(true, true);   // a click on another tab leaves the box open, with the focus: its title first
    if (note == int(notePages_.size()) && notesFile_ == INVALID_HANDLE_VALUE) {
        if (!followNotes(true)) return showNotesBar();
        note = int(notePages_.size());   // as read again
    }
    // A new one while the last is empty is that one: no empty note is made, nor written (a held Ctrl+PgDn there).
    if (note == int(notePages_.size()) && notePages_.back().title.empty() &&
        (note - 1 == notePage_ ? GetWindowTextLengthW(notes_) == 0 : notePages_.back().text.empty()))
        --note;
    if (note < 0 || note > int(notePages_.size()) || note == kMaxNotes || note == notePage_) return showNotesBar();
    bool changed = SendMessageW(notes_, EM_GETMODIFY, 0, 0) != 0;
    Note& left = notePages_[size_t(notePage_)];
    left.text = windowText(notes_);
    SendMessageW(notes_, EM_GETSEL, reinterpret_cast<WPARAM>(&left.from), reinterpret_cast<LPARAM>(&left.to));
    // The view as the character its first line starts with: lines are counted as they wrap, and the notes may have
    // another width when this one is shown again (5.12).
    left.top = SendMessageW(notes_, EM_LINEINDEX, WPARAM(SendMessageW(notes_, EM_GETFIRSTVISIBLELINE, 0, 0)), 0);
    left.across = notesAcross(notes_);
    if (note == int(notePages_.size())) notePages_.emplace_back();   // `left` goes with a vector that grows
    if (!notesReadOnly() && notePages_[size_t(notePage_)].text.empty() && notePages_[size_t(notePage_)].title.empty()) {
        notePages_.erase(notePages_.begin() + notePage_);
        note -= note > notePage_ ? 1 : 0;
        changed = true;
    }
    notePage_ = note;
    const Note& shown = notePages_[size_t(note)];   // with its caret and view where they were
    SetWindowTextW(notes_, shown.text.c_str());
    SendMessageW(notes_, EM_SETSEL, shown.from, shown.to);
    SendMessageW(notes_, EM_LINESCROLL, 0, SendMessageW(notes_, EM_EXLINEFROMCHAR, 0, shown.top) -
                                               SendMessageW(notes_, EM_GETFIRSTVISIBLELINE, 0, 0));
    scrollAcross(notes_, shown.across);
    SendMessageW(notes_, EM_SETMODIFY, changed, 0);
    // Saved if anything changed, and only then: saveNotes would end the read that the window coming to the front asked
    // for, two and a half seconds on (its timer).
    if (changed) saveNotes();
    showNotesBar();
}

// Each note's tab is its title, or its number; "+" is last. Only a tab that changed is set, so the strip stands still
// (5.12).
void App::showNotesBar() {
    std::vector<std::wstring> names;
    for (const Note& note : notePages_)
        names.push_back(note.title.empty() ? digits(names.size() + 1) : tabText(note.title));
    names.emplace_back(L"+");
    setTabNames(notesBar_, names, false);
    TabCtrl_SetCurSel(notesBar_, notePage_);
}

// The strip at another width (layout): the tree's, or at the bottom the window's (5.12). Windows leaves the tabs where
// they were, the shown note's perhaps past a narrower strip's end, and lays them side by side again once all fit. That
// tab is chosen anew, which brings it into view (chosen again as it is, it would stay there), and a title box goes
// where the tab is now: a folder tab wide, inside the strip.
void App::fitNotesBar() {
    TabCtrl_SetCurSel(notesBar_, -1);
    TabCtrl_SetCurSel(notesBar_, notePage_);
    RECT tab{}, bar{};
    if (!titleBox_ || !TabCtrl_GetItemRect(notesBar_, notePage_, &tab)) return;
    GetClientRect(notesBar_, &bar);
    int width = std::min(scale(150, dpi_), int(bar.right)), left = std::min(int(tab.left), int(bar.right) - width);
    SetWindowPos(titleBox_, nullptr, left, tab.top, width, tab.bottom - tab.top, SWP_NOZORDER | SWP_NOACTIVATE);
}

// Sort A to Z or Z to A on the notes' menu (5.12): the lines the selection touches, or all, as file names sort;
// Uppercase or Lowercase: the selection; the six of Delete from each line, the four of Sort by this column, the two of
// Move this column, Commas to tabs or Tabs to commas, and Delete duplicate lines, which says how many. One step that
// Ctrl+Z takes back, and the text is left selected, or the caret where the edit has it.
void App::editNotes(WORD item) {
    DWORD from = 0, to = 0;
    std::wstring text = notesPicked(notes_, from, to);
    auto lineOf = [&](size_t at) {   // the row its line starts in, counted from the first one in view
        return SendMessageW(notes_, EM_EXLINEFROMCHAR, 0, LPARAM(at ? text.rfind(L'\r', at - 1) + 1 : 0)) -
               SendMessageW(notes_, EM_GETFIRSTVISIBLELINE, 0, 0);
    };
    const LRESULT line = lineOf(from);
    const LONG across = notesAcross(notes_);
    const int order = item - kSortColumn;
    NoteEdit s = item < kSwapMarks        ? moveColumns(text, from, to, item > kMoveColumn)
                 : item == kSwapMarks     ? swapMarks(text, from, to)
                 : item == kDropRepeats   ? dropRepeats(text, from, to)
                 : item < kCutLines       ? sortColumn(text, from, to, order % 2, order < 2)
                 : item < kSortNotes      ? cutLines(text, from, to, LineCut(item - kCutLines))
                 : item <= kSortNotesDown ? sortLines(text, from, to, item == kSortNotesDown)
                                          : changeCase(text, from, to, item == kUpperNotes);
    const bool changes = text.compare(s.from, s.to - s.from, s.text) != 0;
    if (const wchar_t* why = changes ? holdNotes() : nullptr) {   // not made, then undone: the caret and the view stay
        followNotes(false, true);
        return warn(why);
    }
    const bool lines = s.at == std::wstring::npos;   // lines were selected, and stay so
    if (!lines) SendMessageW(notes_, WM_SETREDRAW, FALSE, 0);   // or all that is put in shows selected for a moment
    SendMessageW(notes_, EM_SETSEL, s.from, s.to);
    if (changes) SendMessageW(notes_, EM_REPLACESEL, TRUE, LPARAM(s.text.c_str()));
    if (lines) {
        SendMessageW(notes_, EM_SETSEL, s.from, s.from + s.text.size());
        if (!across) scrollAcross(notes_, 0);   // the box shows the selection's end, in a long line far to the right
    } else {   // its line stays where it was in view: the box shows the end of what was put in
        SendMessageW(notes_, EM_SETSEL, s.at, s.at);
        text.replace(s.from, s.to - s.from, s.text);
        SendMessageW(notes_, EM_LINESCROLL, 0, lineOf(s.at) - line);
        scrollAcross(notes_, across);
        // Where columns went or moved the caret is shown all the same: it can be left of the view now, or above it.
        if (item < kSwapMarks || item >= kCutLines + int(LineCut::column)) SendMessageW(notes_, EM_SCROLLCARET, 0, 0);
        SendMessageW(notes_, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(notes_, nullptr, TRUE);
    }
    if (item == kDropRepeats) {
        auto ends = [](std::wstring_view part) { return std::count(part.begin(), part.end(), L'\r'); };
        setMessage(digits(ends(std::wstring_view(text).substr(s.from, s.to - s.from)) - ends(s.text)) +
                   L" line(s) deleted");
    }
}

// Copy this column on the notes' menu (5.12): what This column would take out goes to the clipboard, a line for each
// line of the table.
void App::copyColumn() {
    DWORD from = 0, to = 0;
    const std::wstring all = notesPicked(notes_, from, to);
    const NoteEdit s = cutLines(all, from, to, LineCut::allButColumn);
    if (s.from == s.to) return;   // no column is meant there, and the item is gray
    std::wstring text;
    size_t lines = 1;
    for (wchar_t c : s.text) {
        text += c;
        if (c == L'\r') {
            text += L'\n';
            ++lines;
        }
    }
    if (copyText(wnd_, text)) setMessage(digits(lines) + L" line(s) copied");
    else warn(L"Can't put the column on the clipboard");
}

// Word wrap on the notes' menu (5.12): off, a line is as long as its text, and the box has a scroll bar along the bottom
// while one is wider than it. The box keeps the text, the selection, the undo list and the line at its top.
void App::switchNotesWrap() {
    SendMessageW(notes_, WM_HSCROLL, SB_LEFT, 0);   // or a note taller than the box would wrap and stay scrolled sideways
    SendMessageW(notes_, EM_SETOPTIONS, ECOOP_XOR, ECO_AUTOHSCROLL);
    bool wrap = notesWrap(notes_);
    SendMessageW(notes_, EM_SETTARGETDEVICE, 0, !wrap);
    SendMessageW(notes_, EM_SHOWSCROLLBAR, SB_HORZ, !wrap);
}

// Two seconds after the last change (kNotesTimer), at once after a change that couldn't hold their file (EN_CHANGE),
// every 5 s while one can't be written, and when the window goes (5.12). The file is held to write them and let go once
// they are as it holds them, for any window to change them then. A change that can't hold it is undone: the notes show
// as the file holds them, and the status bar says why. Whether they are as their file holds them.
bool App::saveNotes(bool quiet) {
    KillTimer(wnd_, kNotesTimer);
    bool changed = SendMessageW(notes_, EM_GETMODIFY, 0, 0) && !notesReadOnly();
    if (const wchar_t* why = changed ? holdNotes() : nullptr) {
        SendMessageW(notes_, EM_SETMODIFY, FALSE, 0);
        followNotes(false, true);
        warn(why);
        return false;
    }
    if (changed && !writeNotes(quiet)) {   // the file stays held: the change waits to be saved
        // Tried again by itself on this PC's own drives. On a share that stopped answering each try would hold the
        // window for Windows' timeout: there the next change, Ctrl+S or the close tries again.
        if (saveFailed_ && onLocalDrive(notesPath_)) {
            SetTimer(wnd_, kNotesTimer, 5000, nullptr);
            retrying_ = true;
        }
        return false;
    }
    if (notesFile_ != INVALID_HANDLE_VALUE) CloseHandle(std::exchange(notesFile_, INVALID_HANDLE_VALUE));
    return true;
}

// The notes to their held file. Whether they could be written. `quiet`: a failure again is not said again.
bool App::writeNotes(bool quiet) {
    std::string bytes = toUtf8(pairedOnly(notesText()));
    auto write = [&] {
        DWORD n = 0;
        // Room for more than the file has is asked for first: on a full disk it stays as it was, not half written over.
        FILE_ALLOCATION_INFO room{};
        room.AllocationSize.QuadPart = LONGLONG(bytes.size());
        if (bytes.size() > notesRead_.size() &&
            !SetFileInformationByHandle(notesFile_, FileAllocationInfo, &room, sizeof room) &&
            GetLastError() == ERROR_DISK_FULL)
            return false;
        SetFilePointer(notesFile_, 0, nullptr, FILE_BEGIN);
        if (!WriteFile(notesFile_, bytes.data(), DWORD(bytes.size()), &n, nullptr) || n != bytes.size() ||
            !SetEndOfFile(notesFile_))
            return false;
        // On the disk now, not some seconds later: a power cut then finds them whole. A server that can't do that has
        // the notes all the same.
        FlushFileBuffers(notesFile_);
        return true;
    };
    bool saved = write(), changed = false;
    // A file that can't be written any more (its share or stick went and came back) is opened afresh, once, and written
    // only if it holds what this window last read or saved: another window may have had it meanwhile, and saved there.
    // The start of these very notes over that is this window's own too: as far as the write that failed got them there.
    if (HANDLE dead = notesFile_; !saved) {
        std::string now;
        bool taken = takeNotes(OPEN_EXISTING), read = taken && readAll(notesFile_, now);
        size_t own = size_t(std::mismatch(now.begin(), now.end(), bytes.begin(), bytes.end()).first - now.begin());
        changed = taken && !(read && !now.compare(own, now.npos, notesRead_, std::min(own, notesRead_.size())));
        if (changed) CloseHandle(std::exchange(notesFile_, INVALID_HANDLE_VALUE));
        saved = taken && !changed && write();
        if (notesFile_ == INVALID_HANDLE_VALUE) notesFile_ = dead;   // not to be had: the old one stays this window's
        else CloseHandle(dead);
    }
    if (saved) {
        notesRead_ = std::move(bytes);   // what the file holds now
        SendMessageW(notes_, EM_SETMODIFY, FALSE, 0);
        lossTold_ = retrying_ = false;
        if (std::exchange(saveFailed_, false)) setMessage(L"Notes saved");   // the failure the status bar told is over
    } else if (changed) {
        saveFailed_ = false;   // not tried again by itself: what the file holds now is another window's
        warn(L"The notes' file changed elsewhere: not saved over it; copy what you typed, then close this window "
             L"twice");
    } else {
        saveFailed_ = true;
        if (!quiet) warn(L"Can't save the notes");
    }
    return saved;
}

// Change note title on the notes' menu (5.12): a box over the shown note's tab, a folder tab wide, holds its title, all
// of it selected, and takes 20 characters at most, so the tab stays short. Only where the notes can be changed:
// elsewhere the menu item is grayed. Its keys are onKey's, and the strip passes on what it tells (EN_KILLFOCUS).
void App::editNoteTitle() {
    if (titleBox_ || notesReadOnly()) return;
    titleBox_ = CreateWindowExW(0, L"EDIT", notePages_[size_t(notePage_)].title.c_str(),
                                WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL, 0, 0, 0, 0, notesBar_, nullptr,
                                GetModuleHandleW(nullptr), nullptr);
    if (!titleBox_) return;
    fitNotesBar();   // puts it over the tab
    SendMessageW(titleBox_, WM_SETFONT, SendMessageW(notesBar_, WM_GETFONT, 0, 0), FALSE);
    SendMessageW(titleBox_, EM_LIMITTEXT, 20, 0);
    SendMessageW(titleBox_, EM_SETSEL, 0, -1);
    SetFocus(titleBox_);
}

// Enter keeps the title typed and Esc the one before, as in a file's rename box, and both give the notes the focus
// back; so does the focus going elsewhere, keeping it. Blanks only are no title: the tab shows its number again.
// False if a title kept could not be saved: the status bar says why.
bool App::endNoteTitle(bool keep, bool focusNotes) {
    HWND box = std::exchange(titleBox_, nullptr);   // its own WM_KILLFOCUS, as it goes, finds none
    if (!box) return true;
    if (lastFocus_ == box) lastFocus_ = notes_;   // the focus comes back to the notes, not to a box that went (4.6)
    // As a box like the notes' gives it back, a line end as a blank: their file is read through such a box, and a
    // character it changes (U+2028, a bell) would leave the notes only to read from the next start (5.12).
    std::wstring title = windowText(box);
    if (HWND as = CreateWindowExW(0, MSFTEDIT_CLASS, L"", WS_CHILD | ES_MULTILINE, 0, 0, 0, 0, notesBar_, nullptr,
                                  GetModuleHandleW(nullptr), nullptr)) {
        SendMessageW(as, EM_SETTEXTMODE, TM_PLAINTEXT, 0);
        SetWindowTextW(as, title.c_str());
        title = windowText(as);
        DestroyWindow(as);
    }
    std::erase(title, L'\r');
    std::replace(title.begin(), title.end(), L'\n', L' ');
    title = std::wstring(trimmed(title, L" \t"));
    // Saved before the notes get the focus back, which reads them again: the title goes to the note it was typed for,
    // and is undone if another window saved the notes since they were read (5.12).
    bool titled = keep && title != notePages_[size_t(notePage_)].title, saved = true;
    if (titled) {
        notePages_[size_t(notePage_)].title = std::move(title);
        SendMessageW(notes_, EM_SETMODIFY, TRUE, 0);   // saved now, with the text
        lossTold_ = false;                             // as typed text (EN_CHANGE, which this does not send)
        saved = saveNotes();
    }
    if (focusNotes) SetFocus(notes_);
    DestroyWindow(box);
    if (titled) showNotesBar();
    return saved;
}
