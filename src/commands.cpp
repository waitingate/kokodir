// Lines that run (5.3, 5.12): typed in the address bar or the notes' own, with their codes filled in and asked about
// first where they must be; and the terminal and the new window, which start programs too.
#include "parts.h"

#include "shell.h"

#include <algorithm>

// While a question is up: an Enter that is a held key's repeat (bit 30, the key was down already) is no answer, so the
// key that asked can't answer as well.
LRESULT CALLBACK heldEnter(int code, WPARAM wp, LPARAM lp) {
    auto* m = reinterpret_cast<const MSG*>(lp);
    bool held = code >= 0 && m->message == WM_KEYDOWN && m->wParam == VK_RETURN && (m->lParam & (1 << 30));
    return held ? TRUE : CallNextHookEx(nullptr, code, wp, lp);
}

// What a question can't show whole and as it is (5.12).
constexpr size_t kShown = 500;
static bool cantShow(const std::wstring& line) { return line.size() > kShown || hasUnseen(line); }

void App::goToTyped(bool notes) {
    std::wstring text = windowText(address_);
    // Nothing typed, or only blanks and quotes: nowhere to go. The path comes back, as on Esc.
    if (text.find_first_not_of(L" \t\"") == std::wstring::npos) {
        showAddress();
        focusList();
        return;
    }
    // A word, or a line with a colon in front that is none (5.14): Kokodir's own, before anything in it is expanded
    // or looked up as a program.
    if (word(text, notes)) return;
    std::wstring typed = expandVars(text, true);   // only what the user typed has its %VARS% expanded (a command's too)
    // A line of the notes goes on from the address bar but is not left there, however it ends: Enter there would run it
    // unasked (5.12). A line typed by hand that goes no further stays, selected, to be put right (5.3).
    if (notes) showAddress();
    auto stop = [&] {
        if (!notes) focusEdit(address_);
    };
    std::wstring path = normalizePath(typed);
    if (isWebPage(typed) && !list_.opensHere(path.substr(0, path.find(L'\\'))))   // no folder of that name here (5.3)
        path = normalizePath(typed.insert(typed.find_first_not_of(L" \t\""), L"http://"));
    // "..", subfolder names and relative paths (".\x", "a\b") open here: Windows would use Explorer (4.4). So does a
    // shortcut's name, as its path would: only a .lnk's, as a program's name is the PATH's alone (5.3).
    bool relative = isRelativePath(path);
    // While a tab switch reads the tab's folder the list shows none, so a subfolder's name would pass for a
    // program's (5.3): what was typed waits until the folder is shown, then goes on (onLoaded). A move drops it.
    if (path != L".." && !path.empty() && !isAbsolutePath(path) && loading() && !list_.shows(tab().path)) {
        heldTyped_ = Typed{text, notes};
        return;
    }
    // GetFullPathName folds "." and ".." away, but it also drops the period or blank a name ends in ("data." would be
    // "data"): with such a name in it the path goes as named, as such a folder is read and its row opens (5.4).
    if (path == L"..") path = parentPath(tab().path);
    else if (!tab().path.empty() && (list_.opensHere(path) || relative))
        path = normalizePath(asNamed(joinPath(tab().path, path)));
    if (path.empty() || isAbsolutePath(path)) {
        // Checked on the loader's thread, so a dead share cannot freeze the window; a file opens then.
        open(path, Nav::New, {}, Origin::addressBar(notes));
        focusList();
        return;
    }
    // A command ("cmd", a web address...), run in the folder shown: a dead tab folder would hold up its start.
    // On This PC a relative place has no folder (Windows would open its own start folder in Explorer).
    if (relative && tab().path.empty()) {
        warn(L"Can't find \"" + text + L"\": open a folder first");
        return stop();   // left selected, like a bad path, so it can be corrected (5.3)
    }
    // Its codes filled in with the list's selection (5.12): what is shown is what they take. A folder's name has no
    // extension for %b and %e to drop. With one folder and one moment for the line as a question shows it and as it
    // runs, filled in again once its locked texts are opened.
    std::vector<std::wstring> names;
    std::vector<bool> folders;
    for (const Item& item : list_.selectedItems()) {
        names.push_back(item.name);
        folders.push_back(item.isDir());
    }
    SYSTEMTIME now;
    GetLocalTime(&now);
    auto filled = [&, shown = list_.dir()](const std::vector<std::wstring>* opened) {
        return fillCodes(typed, shown, names, knownFolder(FOLDERID_Profile), CP_ACP, &now, folders, opened);
    };
    Filled fill = filled(nullptr);
    if (!fill.error.empty()) {
        warn(fill.error);
        return stop();
    }
    // Where it runs, taken before the question: a reply that comes while it asks (Ctrl+O's saved tabs) may show another
    // tab. With no folder shown (This PC, a tab not available) the home folder, as for Ctrl+`: Windows would give the
    // program Kokodir's own working folder, System32 (5.3).
    std::wstring dir = terminalFolder();
    // The program would start in another folder, or be given other items: one whose name ends in a period, or a
    // device's, would be another to it (5.4).
    if (refused(dir, fill.items ? list_.selectedItems() : std::vector<Item>{})) return stop();
    // A line of the notes was not typed just now: not without a yes. Nor one that runs more than 15 times, or works on
    // all of a drive (5.12).
    bool asks = notes || fill.runs.size() > kManyAtOnce || !fill.whole.empty();
    // The question shows the first run: one of any that it would refuse to show stops them all.
    if (asks) {
        auto shown = std::ranges::find_if(fill.runs, cantShow);
        if (shown == fill.runs.end()) shown = fill.runs.begin();
        if (!mayRun(false, *shown, fill.whole, fill.runs.size(), notes)) return stop();
    }
    // Its locked texts are opened after the question, which showed *** for each: no message shows what they hold. All
    // are looked at first: no master password is asked for while one of them is no locked text.
    if (!fill.locks.empty()) {
        if (std::ranges::any_of(fill.locks, [](const std::wstring& code) { return lettersOf(code).empty(); })) {
            warn(kNotLocked);
            return stop();
        }
        std::vector<std::wstring> opened;
        for (size_t i = 0; i < fill.locks.size() && opened.size() == i; ++i)
            if (std::optional<std::wstring> held = unlock(fill.locks[i], L"Not run"))
                opened.push_back(std::move(*held));
        bool all = opened.size() == fill.locks.size();
        if (all) fill = filled(&opened);
        for (std::wstring& held : opened) wipe(held);
        if (all && !fill.error.empty()) warn(fill.error);
        if (!all || !fill.error.empty()) return stop();
    }
    // Finding the program reads every folder on the PATH, and starting it can wait on Windows (a UAC prompt): both on
    // a worker, so a folder on the PATH that doesn't answer can't hold the window (4.1). Its reply says Can't find, or
    // puts the path back and goes to the list (WM_APP_COMMAND). A close meanwhile doesn't stop it (holdProcess, 4.9).
    // A line with codes whose program is a console one (7zr, ffmpeg: its window closes as it ends, and what it said with
    // it) runs file by file, each run once the one before has ended: three 7zr adding to one archive (7zr a %e.7z %n)
    // would collide, and 16 ffmpeg at once would choke the PC. An exit code other than 0 is told once a run has ended
    // (WM_APP_ENDED). A run its user stops (Ctrl+C, or its window closed) stops those not started yet: Windows ends such
    // a program with 0xC000013A, and 7-Zip and ffmpeg, which catch it, with 255 (userStopped). Not a run of `cmd /k` or
    // `powershell -NoExit`, whose window stays open to be read: closing it is its end, and the next run goes on. Closing
    // Kokodir stops them too, after a word (queues_), from the Enter on: finding and starting the first can take a while.
    // A line without codes (cmd, python, ssh: used to talk to) is not waited for, nor a program with a window, which
    // shows its own errors (5.3).
    bool queued = fill.used && fill.runs.size() > 1;
    if (queued) {
        ++queues_;
        queueTold_ = false;   // a line begun since a close was held is held for once more
    }
    std::vector<std::wstring> toRun = std::exchange(fill.runs, {});   // the rest of `fill` is the line's check (runFilled)
    inBackground([wnd = wnd_, seq = ++commands_, runs = std::move(toRun), fill, text, typed, dir, queued,
                  counted = queued, hold = holdProcess(), standIn = consoleStandIn_]() mutable {
        bool used = fill.used;
        Ran ran = Ran::yes;   // each in turn, until one does not start
        std::wstring found;   // the line's program, found for its first run
        std::wstring named;   // what decided a refusal (CommandDone::named)
        bool told = false;    // the reply given, once the first run waited for has started
        ProgramsEnded end;
        end.runs = runs.size();
        // queues_ is told while runs are still to start: once the last has started, a close has none to stop.
        auto unqueue = [&] {
            if (std::exchange(queued, false)) PostMessageW(wnd, WM_APP_QUEUE, 0, kFromWorker);
        };
        for (size_t i = 0; i < runs.size() && ran == Ran::yes && !end.cut; ++i) {
            // The window closed, after a word when the line was counted in queues_: the runs not started stay so.
            if ((told || counted) && !IsWindow(wnd)) break;
            Started s;
            ran = used ? runFilled(wnd, runs[i], dir, fill, &s, &found, counted) : runCommand(wnd, runs[i], dir, &s);
            if (ran != Ran::yes && ran != Ran::no) named = s.program;   // what decided (CommandDone::named)
            // After the first run, told with the runs' end and its number: a program put in the folder shown, or one
            // Windows didn't start, with its reason.
            if (ran == Ran::planted && i > 0) end.planted = s.program;
            if (ran == Ran::failed && i > 0) end.why = s.program;
            if (ran != Ran::yes && (told || i > 0)) {   // told on its own, after the reply
                end.cut = i + 1;
                if (end.program.empty()) end.program = leafName(found);   // a window's program, none waited for
            }
            if (!s.process) continue;
            if (used && (consoleProcess(s.process, s.program) || (!standIn.empty() && samePath(s.program, standIn)))) {
                end.program = leafName(s.program);
                if (!std::exchange(told, true)) {
                    post(wnd, WM_APP_COMMAND, 0, std::make_unique<CommandDone>(CommandDone{seq, ran, text}));
                    hold.reset();   // started: a close doesn't wait for the runs, it stops those not started
                }
                if (i + 1 == runs.size()) unqueue();
                // Waited for serving this thread's COM meanwhile, as a thread of a single-threaded apartment must.
                DWORD index = 0, code = 0;
                if (FAILED(CoWaitForMultipleHandles(0, INFINITE, 1, &s.process, &index)))
                    WaitForSingleObject(s.process, INFINITE);
                GetExitCodeProcess(s.process, &code);
                ++end.ran;
                if (userStopped(s.program, code, typed) && !keepsWindowOpen(runs[i])) {   // stopped
                    end.stopped = true;
                    if (i + 1 < runs.size()) end.cut = i + 1;
                } else if (code && code != DWORD(STATUS_CONTROL_C_EXIT) && !end.failed++) {
                    end.code = code;
                }
            }
            CloseHandle(s.process);
        }
        // A run after the first that didn't start is told with the runs' end: the line did start.
        Ran said = end.cut > 1 ? Ran::yes : ran;
        if (!told) post(wnd, WM_APP_COMMAND, 0, std::make_unique<CommandDone>(CommandDone{seq, said, text, named}));
        unqueue();
        if (end.failed || end.cut) post(wnd, WM_APP_ENDED, 0, std::make_unique<ProgramsEnded>(std::move(end)));
    });
}

// A program there is one of in the folder shown too, which cmd or a launcher would take first (5.12).
static std::wstring plantedText(const std::wstring& name) {
    return L": \"" + name + L"\" is also in the folder shown, where it would be taken first; move it away, or write " +
           L".\\" + name + L" to run that one or the full path of the other";
}

// The reply of the worker that looked a typed command up and started it (goToTyped).
void App::onCommandDone(const CommandDone& c) {
    ++commandsDone_;
    bool untouched = c.seq == commands_ && windowText(address_) == c.text;   // one typed since decides what it shows
    if (c.ran != Ran::yes) {
        // Each with what to do instead.
        warn(c.ran == Ran::shell ? L"Not run: a shell gets only plain names from a code" +
                                        (c.named.empty() ? L"" : L" (" + c.named + L" in the line)") +
                                        L"; use %n rather than a path, rename the file or its folder, or start "
                                        L"the program directly, not through a shell"
             : c.ran == Ran::network
                 ? std::wstring(L"Not run: cmd and WSL can't start in a network folder, nor a shell's line with "
                                L"codes, which may start them; open it through a drive letter")
             : c.ran == Ran::planted ? L"Not run" + plantedText(c.named)
             : c.ran == Ran::failed
                 ? L"Couldn't start \"" + c.text + L"\": " + c.named
                 : L"Can't find \"" + c.text + L"\": check its name" +
                       (toolsUnused_ ? L" (kokodir-tools is off while Kokodir is directly in Downloads or on the "
                                       L"Desktop)"
                                     : L", or put the program in kokodir-tools"));
        // Left selected, like a bad path, so it can be corrected (5.3), unless the user went on meanwhile: a folder
        // on the PATH that doesn't answer makes the reply late.
        if (untouched && GetFocus() == address_) focusEdit(address_);
    } else if (untouched) {
        showAddress();
        if (GetFocus() == address_) focusList();
    }
}

// A line's console runs are over, and something about them is to be told (goToTyped).
// Said without a beep: the user made no mistake (4.9). A program may end with 1 when all went well (robocopy).
// Errors before a run that stopped the rest are told with it.
void App::onRunsEnded(const ProgramsEnded& e) {
    auto codeIn = [&](size_t of) {   // the first error's code, and in how many of `of` runs
        return L"code " + exitCodeText(e.code) +
               (of > 1 ? L" in " + digits(e.failed) + L" of " + digits(of) + L" runs" : L"");
    };
    std::wstring why = e.why.ends_with(L'.') ? e.why.substr(0, e.why.size() - 1) : e.why;
    const std::wstring at = digits(e.cut) + L" of " + digits(e.runs);
    std::wstring says;
    if (!e.cut) says = e.program + L" ended with " + codeIn(e.ran);
    else if (!e.planted.empty()) says = L"Not run from run " + at + plantedText(e.planted);   // as an archive unpacked
    else if (!e.why.empty()) says = L"Run " + at + L" didn't start: " + why + L"; the rest were not started";
    else says = e.program + (e.stopped ? L" was stopped at run " : L" didn't start for run ") + at +
                L": the rest were not started";
    if (e.cut && e.failed) says += L"; before it, " + codeIn(e.cut - 1);
    setMessage(says);
}

// Ctrl+` (5.3): a terminal in the folder shown. Finding the program reads the PATH, so it is found and started on a
// worker, as a typed command is (4.1).
void App::openTerminal() {
    std::wstring dir = terminalFolder();
    if (refused(dir)) return;   // it would open in another folder (5.4)
    inBackground([wnd = wnd_, dir, hold = holdProcess()] {   // a close doesn't stop it (4.9)
        PostMessageW(wnd, WM_APP_TERMINAL, WPARAM(startTerminal(wnd, terminalProgram(), dir)), kFromWorker);
    });
}

std::wstring App::terminalFolder() const {
    // While a tab switch reads the tab's folder the list shows none: that folder, though not read yet.
    const Tab& t = tabs_[size_t(active_)];
    auto reads = [&](const Pending& p) { return p.generation && p.tabId == t.id && p.nav == Nav::Switch; };
    if (list_.dir().empty() && !t.path.empty() && (!t.unavailable || reads(pending_) || reads(kept_))) return t.path;
    return list_.dir().empty() ? knownFolder(FOLDERID_Profile) : list_.dir();   // This PC, or a folder not available
}

// Open in new window (5.8): the folder in another Kokodir, a title bar down and right of this window and the same size,
// maximized if this one is. The place goes in its STARTUPINFO, where create there makes the window instead of at the
// saved place (startAsk).
App::NewWindow App::newWindow(const std::wstring& dir) const {
    NewWindow w;
    w.exe = exePath();
    w.commandLine = L"\"" + w.exe + L"\" " + tabArgument(dir);
    Placement p = placementOf(wnd_);
    RECT from = p.normal;
    w.maximized = IsZoomed(wnd_) != 0;
    if (!w.maximized) GetWindowRect(wnd_, &from);
    w.place = cascade(from, p.monitor.rcWork, GetSystemMetricsForDpi(SM_CYCAPTION, dpi_) + frameHeight());   // a title bar
    return w;
}

void App::openInNewWindow(const std::wstring& dir) {
    // On a worker thread: the exe may live on a server, which can be slow to answer. A close meanwhile doesn't stop it
    // (holdProcess, 4.9).
    inBackground([wnd = wnd_, w = newWindow(dir), hold = holdProcess()]() mutable {
        STARTUPINFOW si{};
        si.cb = sizeof si;
        si.dwFlags = STARTF_USEPOSITION | STARTF_USESIZE | STARTF_USESHOWWINDOW;
        si.dwX = DWORD(w.place.left);
        si.dwY = DWORD(w.place.top);
        si.dwXSize = DWORD(w.place.right - w.place.left);
        si.dwYSize = DWORD(w.place.bottom - w.place.top);
        si.wShowWindow = WORD(w.maximized ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL);
        PROCESS_INFORMATION pi{};
        // The exe named apart: read from the command line, its path could be no longer than MAX_PATH.
        if (!CreateProcessW(w.exe.c_str(), w.commandLine.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si,
                            &pi)) {
            PostMessageW(wnd, WM_APP_NEWWINDOW, GetLastError(), kFromWorker);
            return;
        }
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    });
}

// Ctrl+Enter in the notes (5.12): the line the caret is in goes into the address bar and on from there, as if typed.
void App::openNoteLine() {
    DWORD caret = 0, to = 0;
    std::wstring text = notesPicked(notes_, caret, to);
    size_t at = std::min<size_t>(caret, text.size());
    size_t start = at ? text.rfind(L'\r', at - 1) + 1 : 0;   // after the line end before the caret (none: 0)
    std::wstring line = text.substr(start, text.find(L'\r', at) - start);
    if (line.find_first_not_of(L" \t\"") == std::wstring::npos) return;   // a line of blanks and quotes goes nowhere
    SetWindowTextW(address_, line.c_str());
    goToTyped(true);
}

// The question before a line of the notes runs or opens a file (the user didn't type it: any program can write their
// file), and before any line that works on all of a drive or runs more than 15 times (5.12). Whether to go on.
bool App::mayRun(bool file, const std::wstring& what, const std::wstring& whole, size_t runs, bool notes) {
    // Only what the question shows whole, and as it is: not over 500 characters, and none that does not show. Also
    // when it doesn't ask: the notes show the line too, and what they show must be what runs. A typed line that asks
    // is held to the same, but the status bar doesn't blame the notes for it.
    if (cantShow(what)) {
        bool cut = what.size() > kShown;
        if (notes)
            warn(cut ? L"Too long to run from the notes: keep it under 500 characters"
                     : L"A character in it does not show: not run from the notes; delete it");
        else
            warn(cut ? L"Too long to show in the question: not run; keep it under 500 characters"
                     : L"A character in it does not show: not run; delete it");
        return false;
    }
    bool many = runs > kManyAtOnce;
    if (!askNotes_ && whole.empty() && !many) return true;
    std::wstring times = digits(runs);
    std::wstring question = !whole.empty() ? L"This line works on all of " + whole + L". Run it?"
                            : runs > 1     ? L"Run this line " + times + L" times, once for each selected item?"
                            : file         ? L"Open this file from the notes?"
                                           : L"Run this line from the notes?";
    // A word (5.14) is the same line for every item: there is no first of them to show.
    std::wstring shown = runs > 1 && !what.starts_with(L':') ? what + L"\n(the first of " + times + L")" : what;
    int answer = 0;
    if (answers_) {
        answer = answers_(question + L"\n" + shown);
    } else {
        std::wstring rows = inRows(shown, 80);   // a long path would run off the box's edge
        TASKDIALOG_BUTTON yes{IDOK, file ? L"Open" : L"Run"};
        TASKDIALOGCONFIG ask{};
        ask.cbSize = sizeof ask;
        ask.hwndParent = wnd_;
        ask.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_SIZE_TO_CONTENT;
        ask.dwCommonButtons = TDCBF_CANCEL_BUTTON;
        ask.pszWindowTitle = kAppName;
        ask.pszMainIcon = TD_WARNING_ICON;
        ask.pszMainInstruction = question.c_str();
        ask.pszContent = rows.c_str();
        ask.pButtons = &yes;
        ask.cButtons = 1;
        ask.nDefaultButton = whole.empty() ? IDOK : IDCANCEL;
        if (whole.empty() && !many) ask.pszVerificationText = L"Don't ask again";   // a question of the notes' own
        int button = 0;
        BOOL never = FALSE;
        ignoringHeldEnter([&] { return TaskDialogIndirect(&ask, &button, nullptr, &never); });
        answer = button != IDOK ? 0 : never ? 2 : 1;
    }
    if (answer == 2) {   // kept at once, as only this window knows of it (saveSettings)
        askNotes_ = false;
        if (!selfTest_) WritePrivateProfileStringW(L"Window", L"AskNotes", L"0", ini_.c_str());
    }
    if (!answer) setMessage(file ? L"Not opened" : L"Not run");
    return answer != 0;
}
