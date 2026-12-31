#pragma once
// The main window: toolbar, tabs, tree, file list and status bar.
// All state is UI-thread only. Folders load on worker threads; only the newest result is used, and a tab
// changes only once its folder has loaded, so a failed or slow load never leaves it half-updated.

#include "filelist.h"
#include "shell.h"
#include "tree.h"

#include <optional>

enum class Nav { New, Back, Forward, Refresh, Switch };

struct ViewState {                  // what to select and scroll to after a folder loads
    std::vector<std::wstring> select;
    std::wstring focus;
    int top = -1;
    int focusRow = -1;              // where 'focus' was: when it is gone, the item in its place takes the focus
    bool rename = false;            // start renaming 'focus'
    bool yields = false;            // to what the user has selected by then (4.6)

    static ViewState selecting(const std::wstring& name, bool renames = false) {
        return {{name}, name, -1, -1, renames};
    }
    bool asks() const { return !select.empty() || !focus.empty(); }   // for an item, as a rename or new folder does
};

// Where a load was started from, when that changes what happens if it is not a folder.
struct Origin {
    bool typed = false;      // typed in the address bar: a file is opened instead
    std::wstring shortcut;   // opened from this shortcut: if it leads to a file, Windows opens the shortcut
    bool notes = false;      // a line of the notes, not typed by hand: asked about before a file is opened, and not
                             // left in the address bar

    static Origin addressBar(bool notes) { return {true, {}, notes}; }
    static Origin fromShortcut(std::wstring lnk) { return {false, std::move(lnk)}; }
};

struct Tab {
    int id = 0;                     // stable identity; indexes shift when tabs close
    std::wstring path;              // "" = This PC
    std::vector<std::wstring> back, forward;
    ViewState view;                 // remembered while the tab is in the background
    bool unavailable = true;        // not loaded here yet, or failed: no drops onto it (asking Windows could freeze)
};

// The main window's own messages. A worker's reply carries its object in lParam (post()).
enum : UINT {
    WM_APP_LOADED = WM_APP + 1, WM_APP_CLOSETAB, WM_APP_RENAME, WM_APP_ICONS, WM_APP_TREE,
    WM_APP_MIDDLECLICK, WM_APP_TABS_SAVED, WM_APP_TABS_READ, WM_APP_PRESSTAB, WM_APP_DRAGTAB, WM_APP_TREE_ICONS,
    WM_APP_BOOKMARKS, WM_APP_NEWWINDOW, WM_APP_BOOKMARKED, WM_APP_DELETED, WM_APP_COMMAND, WM_APP_TERMINAL,
    WM_APP_WANTICONS, WM_APP_LINKS, WM_APP_NEWFOLDER, WM_APP_REACHED, WM_APP_PICKED, WM_APP_PUT, WM_APP_ENDED,
    WM_APP_QUEUE, WM_APP_WORD, WM_APP_CHANGED
};

struct CommandDone {   // a typed command's reply from its worker (goToTyped)
    UINT seq;
    Ran ran;
    std::wstring text;   // as typed
    std::wstring named{};   // Ran::planted: the program found in the folder shown; Ran::shell: the shell the line
                            // names that took the stricter limits; Ran::failed: Windows' reason the program didn't
                            // start
};

struct ProgramsEnded {   // what a line's console runs came to, once over, if anything is to be told (goToTyped)
    std::wstring program;   // the file's name, "7zr.exe"
    DWORD code = 0;         // the first error's exit code
    size_t failed = 0;      // runs that ended with an error
    size_t ran = 0;         // runs that ended
    size_t runs = 0;        // runs the line has
    size_t cut = 0;         // the run, from 1, that stopped the rest: its user stopped it, or it couldn't start
    bool stopped = false;   // ...its user stopped it: its window closed, or Ctrl+C
    std::wstring planted{}; // ...it didn't start, as a program it names is in the folder shown (one a run put there)
    std::wstring why{};     // ...or as Windows didn't start it: Windows' reason
};

struct PutDone {   // Move or Copy picked items here, its reply from its worker (putPicked)
    std::vector<std::wstring> names;   // the picked items it put, which are picked no more once it is done
};

struct Deleted {   // a delete's reply from its worker (deleteSelection, deleteNode)
    UINT visit;      // the list's visit to the folder when it began (FileList::visit)
    ViewState view;  // what to select there afterwards
    std::wstring node{};   // a tree node's: the folder it was in, whose nodes are read again
};

struct LinksFound {   // shortcuts to files opened with other items, and files on a server, looked for (openFound)
    std::vector<std::wstring> there;     // those whose file is there, to open
    std::vector<std::wstring> folders;   // a shortcut's "file" that is a folder after all, to show in a tab
    std::wstring why;                    // the first file that isn't, and why
};

struct FolderMade {   // New folder's reply from its worker (newFolder)
    UINT visit;          // the list's visit to the folder when it began (FileList::visit)
    std::wstring name;   // the folder it made
};

void showKeys(HWND owner);   // F1's help box: the main keys (main.cpp; kokodir --help shows the command line)
void showCommands(HWND owner);   // the notes' Commands and codes: how to run a line on the selected files

class App {
public:
    // Opens the command line's folders as tabs (or the home folder).
    bool create(HINSTANCE instance, const CommandLine& cmd);
    bool handleKey(const MSG& msg);   // called for every message before dispatch

    // Self-test (in kokodir-test.exe only): drives the app from inside (no global keyboard input) and logs results.
    static std::wstring prepareSelfTest();   // makes a fresh test folder, returns its path
    static bool launchProbe();               // this exe is what a step starts (under another name): true, and it's done
    void startSelfTest(const std::wstring& dir, const std::wstring& logPath);
    int exitCode() const { return exitCode_; }

private:
    // Setup
    struct StartAsk {                  // what the program that started this one asked of its window (startAsk)
        struct Place { int x, y, width, height; };
        bool quiet = false;            // no focus
        bool maximized = false;
        std::optional<Place> place;    // a place and size on a monitor
    };
    static StartAsk startAsk();
    static LRESULT CALLBACK wndProc(HWND, UINT, WPARAM, LPARAM);
    void applyFont();
    void applyColors(bool highContrast);
    void applyFrame();   // the tabs in the title bar where Windows allows it (5.1)
    int frameHeight() const;   // the frame's thickness at the window's top: a maximized window reaches that far past it
    LRESULT titleBarHit(WPARAM wp, LPARAM lp) const;   // WM_NCHITTEST's answer, the tabs in the title bar
    RECT captionButtons() const;   // Windows' caption buttons in the client area's coordinates; empty if not known
    void layout();
    void drawLines(HDC dc);   // a pale line in each gap between the tree, the notes and the list (5.2)
    void showTree(bool show);
    void showIcons(bool icons);

    // Messages
    LRESULT onMessage(UINT msg, WPARAM wp, LPARAM lp);
    bool closeWith(int answer);   // what the answer to "Save these tabs...?" means for the window (5.7)
    bool saveTabsAt(const std::wstring& tabsDir);   // the close's save, here and now: whether every tab was saved
    // One coalesced refresh, once no rename or load is in progress (onTimer). It is about the folder `dir`, and with
    // `above` the folder that one is in too: if neither is shown by then, it is of no use. None: whichever is shown
    // then. `view`: what to select, if the list is still on this visit to its folder.
    void queueRefresh(std::optional<std::wstring> dir, bool above = false, ViewState view = {});
    void onFolderChanged(const std::wstring& item);   // a notice from the folder's watch, about that item
    void onTimer(UINT_PTR id);
    void onMiddleClick(HWND from, POINT screenPt);
    LRESULT onNotify(NMHDR* nm);
    void onContextMenu(HWND from, POINT pt);
    void onTabMenu();
    // Item menus: the verbs Kokodir does itself instead of handing them to Windows (4.4). False: Windows does it.
    struct MenuItems {            // what the list's menu was opened on: it is modal, and a load can land meanwhile
        std::wstring dir;
        std::vector<std::wstring> names;   // not rows: a load keeps them selected, but rows above them come and go
        bool opensHere = false;   // a folder or shortcut among them: Open and the new-tab verbs open them here
    };
    MenuItems menuItems() const;
    bool itemVerb(const std::wstring& verb, const MenuItems& m);
    void renameRow(int row);   // F2 and Rename in the list
    std::vector<OwnItem> itemOwnItems(const MenuItems& m, const std::vector<Item>& items);   // above Windows' items
    void ranCommand();   // a command of Windows' menu runs on the list's folder
    bool backgroundVerb(const std::wstring& verb, const std::wstring& dir);   // the empty space's menu (5.8)
    bool nodeVerb(const std::wstring& verb, const std::wstring& path, bool shortcut);   // a tree node's menu

    // Keyboard
    struct Key {
        UINT message;   // WM_KEYDOWN, WM_SYSKEYDOWN or WM_CHAR
        WPARAM code;    // virtual key, or the character
        HWND focus;
        bool ctrl, shift, alt;
        bool repeat = false;   // a held key's repeat: the key was down already
    };
    bool onKey(const Key& key);
    void focusList();

    // Navigation
    void open(const std::wstring& path, Nav nav, ViewState view = {}, Origin origin = {});
    // A folder's read on a worker, its file types and sort with it; posted back as WM_APP_LOADED. `tabsOwn`: the tab's
    // own folder, which may turn out to be a file (4.3).
    void read(UINT generation, const std::wstring& path, bool tabsOwn, SortKey key, bool ascending);
    void onLoaded(Listing&& listing, UINT generation);
    struct Pending;
    void onLoadFailed(const Listing& listing, const Pending& p);
    // The address bar, title, buttons and tabs, for the current tab's folder. With `sameFolder` (a load that lands
    // on the folder shown), what the user is typing in the address bar stays (5.3).
    void showLocation(bool sameFolder = false);
    void showHistory();   // Back and Forward grayed when there is nowhere to go
    void showAddress();   // the tab's folder in the address bar, in place of what was typed there
    void goBack();
    void goForward();
    bool goUp();   // false: at This PC, nowhere to go
    // The Home folder (5.1): the one chosen with the Home button's menu, else the user folder. goHome opens it here;
    // setHome chooses one ("" for the user folder again) and saves it in kokodir.ini.
    std::wstring home() const;
    void goHome();
    void setHome(const std::wstring& path);
    void onHomeMenu(POINT screenPt);
    void homeChoice(int cmd, const std::wstring& here);   // what Home's menu chose, for the folder shown as it opened
    Menu moreMenu();             // the "…" button's (5.1); a line does what its key does
    void moreChoice(int cmd);
    bool refresh(ViewState view = {});   // false: a load was in progress, so none was started
    // F5 and the Refresh button: the list (unless it is loading already) and the tree (5.5); the status bar says so.
    void refreshAll() { bool list = refresh(); tree_.refresh(); if (list) setMessage(L"Refreshed"); }
    // A folder read is in flight for this window: the newest, or a tab switch's that a move took over (kept_).
    bool loading() const { return pending_.generation != 0 || kept_.generation != 0; }
    void showTab() { open(tab().path, Nav::Switch, tab().view); }   // the current tab's folder into the list
    void showUnavailable(const std::wstring& path, DWORD error);   // the tab's folder can't be read (4.3)
    std::vector<std::wstring> tabFolders() const;
    void goToTyped(bool notes = false);   // what the address bar holds; `notes`: a line of the notes put it there
    void activate(bool inNewTab);   // Enter / double-click on the selection
    // Each a file to open and the file it leads to (itself, or a shortcut's): opened once a worker found that there.
    void openFound(std::vector<std::pair<std::wstring, std::wstring>> links);
    bool openShortcut(const std::wstring& path, bool inNewTab, bool keyed = false);   // false: refused
    void openTargetLocation(const std::wstring& lnk);   // a shortcut's Open file location: its target's folder, here
    void renameNode(const std::wstring& path);                // a tree node's Rename, done in the file list
    void openNode(const std::wstring& path, bool inNewTab, bool shortcut, bool keyed = false);   // folder or shortcut
    ViewState currentView() const;
    void rememberView();   // the tab leaves the screen: keep its selection and scroll for when it comes back

    // Tabs
    Tab& tab() { return tabs_[size_t(active_)]; }
    Tab makeTab(const std::wstring& path);
    void newTab(std::wstring path, bool switchTo);   // by value: adding the tab can move the one 'path' is in
    void closeTab(int index);
    void closeOtherTabs(int index);
    void keepClosed(int index);   // a tab about to close, for reopenTab
    void reopenTab();             // Ctrl+Shift+T
    void switchTab(int index);
    void moveTab(int to);   // the current tab: Ctrl+Shift+PgUp / PgDn, or dragged along the bar
    void dragTab(int over, int x);
    std::optional<std::wstring> tabDropTarget(const POINT* screenPt);
    std::optional<std::wstring> listDropTarget(const POINT* screenPt, const std::vector<std::wstring>& dragged);
    bool mayDropOn(const std::wstring& dir);   // whether a drag's drop may go there now (reached_)
    void onReached(const std::wstring& dir, bool answers);   // a worker asked a folder's server for a drag (mayDropOn)
    void dragEnded();
    void treeWhyGone();
    void showTabs();
    void bookmarkTab(int index);   // the tab's folder as a shortcut in Bookmarks (the tab's menu)
    void onDeleted(UINT visit, ViewState view);   // a delete's reply from its worker (deleteSelection)

    // Saved tabs (Bookmarks\Tabs)
    void saveTabs();       // Ctrl+S: a shortcut per tab in Bookmarks\Tabs
    void openSavedTabs();  // Ctrl+O: their folders as tabs after the open ones
    void addSavedTabs(const std::vector<std::wstring>& folders);

    // File commands
    // Windows' shell takes a name that ends in a period or a blank for another one ("report." for "report"), and has no
    // item for a device's name ("CON"): true, with the status bar saying why, when the path, or one of the items in
    // it, has one. Such a name is not handed on (5.4).
    bool refused(const std::wstring& path, const std::vector<Item>& items = {});
    // Its server answers within 1 s (or it is on this PC); says when not. On This PC (""): each drive's, among `items`.
    bool reaches(const std::wstring& dir, const std::vector<Item>& items = {});
    void deleteSelection(bool permanently);
    void deleteNode(const std::wstring& path, bool permanently);   // a tree node's Delete, on its menu
    void newFolder();
    void copyPaths();                 // Ctrl+Shift+C (5.4)
    void onCommandDone(const CommandDone& c);    // a typed command's reply: why it did not start, or the list again
    void onRunsEnded(const ProgramsEnded& e);    // a line's console runs: what the status bar says of them
    void openTerminal();              // Ctrl+` (5.3)
    std::wstring terminalFolder() const;   // ...the folder it opens in

    // Status and settings
    void showStatus();
    void setMessage(const std::wstring& text);
    // "Loading..." or "not available", on top of what setMessage said: a load that lands puts that back (onLoaded).
    void showLoadMessage(const std::wstring& text);
    std::wstring message() const;   // what the status bar says now
    void warn(const std::wstring& text);   // an error: in the status bar, with a beep
    struct NewWindow {                 // Open in new window (5.8): what is started
        std::wstring exe;
        std::wstring commandLine;      // the exe again, on the folder
        RECT place{};                  // in screen coordinates, as STARTUPINFO takes it
        bool maximized = false;
    };
    NewWindow newWindow(const std::wstring& dir) const;
    void openInNewWindow(const std::wstring& dir);
    void loadSettings(const CommandLine& cmd, const StartAsk& ask, bool quiet);   // quiet: the window takes no focus
    int iniNumber(const wchar_t* key, int fallback) const;   // a window number from kokodir.ini, bounded
    std::pair<SortKey, bool> savedSort() const;   // the list's sort as saved: column, and whether ascending
    void saveSettings();
    bool takeNotes(DWORD how);   // their file to write, unless another window holds it
    const wchar_t* holdNotes();   // takes it for a change, if it is as last read: else why not
    bool followNotes(bool tell, bool again = false);   // reads them again, and says if they can be changed here
    bool readNotes(bool again);   // from their file: whether it could be read
    // To it, if they changed (5.12): whether they are as it holds them. `quiet`: a retry, whose failure was said.
    bool saveNotes(bool quiet = false);
    bool writeNotes(bool quiet);   // to their held file: whether they could be
    bool notesReadOnly() const { return GetWindowLongPtrW(notes_, GWL_STYLE) & ES_READONLY; }
    void openNoteLine();   // Ctrl+Enter in the notes: the caret's line, as if typed in the address bar
    void editNotes(WORD item);   // a line of Lines or Table on their menu
    void copyColumn();           // but for this one, Table's Copy this column
    void switchNotesWrap();      // the menu's Word wrap: long lines wrap, or run on past the edge
    std::wstring notesText() const;   // every note, the one shown as the box has it now, as the file keeps them
    void showNote(int note);          // another note in the box (5.12): past the last, a new one
    void showNotesBar();              // the strip over them: a title or number for each, "+" last, the one shown chosen
    void fitNotesBar();               // the strip at another width: the shown note's tab in view, a title box over it
    void editNoteTitle();             // the menu's Change note title: a box over the shown note's tab
    bool endNoteTitle(bool keep, bool focusNotes);   // the box gone (if open), what it holds the title if `keep`
    // Asks before a line of the notes runs or opens that; `whole`: what a code makes it work on all of, `runs`: how many
    // times it runs, `notes`: from the notes, not typed (5.12).
    bool mayRun(bool file, const std::wstring& what, const std::wstring& whole = {}, size_t runs = 1, bool notes = true);
    // Locked texts (5.12, locked.cpp).
    struct LockBox;
    static INT_PTR CALLBACK lockBoxProc(HWND box, UINT msg, WPARAM wp, LPARAM lp);
    bool askLock(LockBox& box);   // one of the lock's boxes, until its OK or Cancel: whether OK
    void lockText();              // the menu's Lock a text...
    void copyLocked();            // ...or, on a locked text, its Copy this locked text
    // What a locked text holds, its letters given from "lock:" on: opened with the master password held, or with one
    // asked for. None, and the status bar says why; `cancelled` is what it says after Cancel.
    std::optional<std::wstring> unlock(std::wstring_view code, const wchar_t* cancelled);
    void lockUsed();     // the master password held was used: it is wiped 10 minutes from now, if it is not kept
    bool lockMaster();   // the master password to lock with is held, asked for if it was not
    void forgetLock();   // ...which the timer does, and the window as it goes

    // Self-test (selftest.cpp)
    struct SelfTest;
    std::shared_ptr<SelfTest> selfTest_;   // shared_ptr: it can be destroyed where SelfTest isn't defined
    void selfTestTick();
    void selfTestLog(const std::wstring& line);   // appends to the log file at once
    void selfTestKey(WPARAM vk, bool ctrl = false, bool shift = false, bool alt = false);
    void selfTestType(const std::wstring& text);

    static constexpr UINT_PTR kRefreshTimer = 1, kStatusTimer = 2, kLoadingTimer = 3, kTreeTimer = 4, kNotesTimer = 5,
                              kStartTimer = 6, kCatchUpTimer = 7, kLockTimer = 8, kSelfTestTimer = 50;
    int exitCode_ = 1;   // a run that never finishes (closed by hand, no window) has not passed

    HWND wnd_ = nullptr, back_ = nullptr, forward_ = nullptr, up_ = nullptr, refresh_ = nullptr, home_ = nullptr,
         view_ = nullptr,   // icons or details (5.4)
         more_ = nullptr,   // "…": a menu of what has no button (5.1)
         address_ = nullptr, filter_ = nullptr, tabBar_ = nullptr, plus_ = nullptr, status_ = nullptr, tips_ = nullptr,
         lastFocus_ = nullptr;
    FileList list_;
    FolderTree tree_;
    Com<IDropTarget> listDrop_;     // files dropped on the list go to a folder row, or the folder shown
    Com<IDropTarget> tabDrop_;      // files dropped on a tab go to its folder
    Com<IDropTarget> treeDrop_;     // and on a folder in the tree, to that folder
    Com<IDropTarget> addressDrop_;  // text dropped on the address bar is put there (5.3)
    // Picked items (5.13): files and folders picked from anywhere, to be put in one folder at once. Kept by where they
    // are, as shell IDs (no copies, and nothing asked of a disk or a server again), each once, while the window is open;
    // counted at the status bar's right end.
    struct PickedItem {
        Pidl id;
        std::wstring name;   // its parsing name: its path, where it has one
    };
    std::vector<PickedItem> picked_;
    bool putting_ = false;          // a Move or Copy of them is on its way: no second one meanwhile
    void pick(IDataObject* data);
    void putPicked(bool move, const std::wstring& dir);   // Move or Copy picked items here, 'dir' shown as it was chosen
    void clearPicked();
    void showPicked();              // "3 items picked" at the status bar's right end, or no such part
    void pickedMenu(POINT screenPt);   // a click on that: what can be done with them
    void pickedChoice(UINT id, const std::wstring& dir);   // what that menu chose, into the folder shown as it opened
    // Words (5.14, words.cpp).
    struct WordRun;
    bool word(const std::wstring& text, bool notes);   // a typed line that is one, or starts as one: done with here
    bool wordAsks(WordRun* run);                       // the password typed for a run's files
    void wordStart(std::unique_ptr<WordRun> run);      // a run goes to its worker
    void onWord(WPARAM wp, LPARAM lp);                 // its run's progress, and its end
    bool wordHoldsClose();                             // a close during a run: held once
    void stopWord();                                   // the window goes: the run stops
    void wordEnds();                                   // ...and Windows with it: its unfinished file goes first
    std::wstring wordAtWork() const;
    std::vector<std::wstring> words_;   // the items of the run that is on, in its order; none while none is
    size_t wordAt_ = 0;                 // ...which of them it is at
    int word_ = 0;                      // ...and which word's it is
    bool wordTold_ = false;             // a close was held once for it: the next one goes on
    std::wstring wordSaid_;             // what it last said of how far it is: another text in the status bar is not its
    ULONGLONG wordWaits_ = 0;           // ...and stays until then (5.14)
    int dropTab_ = -1;              // tab highlighted during a drag
    int tabWidth_ = 0;              // the tab bar's tabs' (showTabs)
    // A drop on a folder that isn't on a drive of this PC's own waits for a worker to find its server answering: its
    // drop target, asked for on the window thread, would wait for one that stopped (4.1). Once in each drag.
    std::vector<std::wstring> reachChecks_;   // folders a worker is asking about, each once at most
    std::vector<std::wstring> reached_;       // folders whose server answered while this drag is on
    std::vector<std::wstring> unreached_;     // and those whose server said they aren't there: asked no more
    bool dragOn_ = false;                     // a drag is over the list or the tab bar
    const wchar_t* treeWhy_ = nullptr;        // why a tree node refused the drag, as the status bar says (5.5)
    int wheel_ = 0;                 // mouse wheel turned over the tab bar, not yet a whole step (WHEEL_DELTA)
    Font font_, arrowFont_, notesFont_;
    UINT dpi_ = 96;
    int rowHeight_ = 0, tabHeight_ = 0;
    // The tabs in the title bar (applyFrame): the frame over their row, which is captionHeight_ high (layout).
    bool captionTabs_ = false;
    int captionHeight_ = 0;
    BOOL(WINAPI* dwmDefWindowProc_)(HWND, UINT, WPARAM, LPARAM, LRESULT*) = nullptr;   // Windows' caption buttons
    int treeWidth_ = 220;           // in 96-DPI units
    RECT lines_[2] = {};            // where drawLines draws (layout)
    int bodyBottom_ = 0;            // where the tree, the notes and the list end, over the status bar (layout)
    static constexpr int kSplitterWidth = 5;   // in 96-DPI units
    bool treeShown_ = true;         // Ctrl+B hides the tree and the splitter (5.5)
    enum Splitter { kNoSplitter, kTreeSplitter, kNotesSplitter };   // tree | list, and the line over the notes
    Splitter splitterAt(POINT p) const;
    // The notes under the tree (5.12): a rich edit box, and its file, held from a change until it is saved so that no
    // other window writes it meanwhile. Where the file can't be kept or written, the notes are only shown, or none.
    HWND notes_ = nullptr;
    // Several notes in their file, a page break between each and the next (5.12): the box shows one, and a strip of
    // tabs over it names or numbers them. Each note's title, its text as the box gives it back (a line ends in CR LF),
    // and where its caret and view were; the one shown's are the box's own until another is shown.
    HWND notesBar_ = nullptr;
    HWND titleBox_ = nullptr;   // over the shown note's tab while its title is typed (editNoteTitle)
    // At most: a file with more is only read. A million tabs took the strip 40 seconds to make.
    static constexpr int kMaxNotes = 1000;
    struct Note {
        std::wstring title, text;
        DWORD from = 0, to = 0;   // the selection, as EM_GETSEL gives it
        LRESULT top = 0;          // the character the first line in view starts with
        LONG across = 0;          // how far its lines are scrolled sideways, where they don't wrap
    };
    std::vector<Note> notePages_{Note{}};
    int notePage_ = 0;              // the one shown, which kokodir.ini keeps (NotesPage, from 1)
    std::wstring notesPath_;
    HANDLE notesFile_ = INVALID_HANDLE_VALUE;   // held from a change until it is saved (holdNotes)
    std::string notesRead_;         // the file as last read or saved: the same again leaves the box as it is (readNotes)
    bool notesKept_ = true;         // ...and the box gave its text back as it got it: else the file is only read
    bool notesEmpty_ = true;        // so they show their name (hintProc)
    bool notesShown_ = true;        // Ctrl+M hides them; under the tree they go with it too
    bool notesBottom_ = false;      // Ctrl+Shift+M: across the bottom of the window, not under the tree (5.12)
    bool askNotes_ = true;          // a line of them asks before it runs a command or opens a file (5.12)
    std::function<int(const std::wstring&)> answers_;   // a test's answer to that, or "Open N files?", for the user
    std::wstring lockPass_;         // the master password last used to lock or open a text, in memory only (5.12)
    bool lockKeep_ = false;         // ...kept until the window closes, not wiped after 10 minutes (LockKeep)
    std::function<void(HWND)> boxes_;   // a test's hands for the lock's boxes, which are never shown then
    std::wstring consoleStandIn_;   // a test's program, counted as a console one: Windows' would show a window
    int queues_ = 0;                // lines with codes and several runs, with runs still to start (goToTyped)
    bool queueTold_ = false;        // a close was held once for them: the next one stops their runs not started
    int notesHeight_ = 190;         // in 96-DPI units; their splitter sets it
    bool notesVisible() const { return notes_ && notesShown_ && (treeShown_ || notesBottom_); }
    bool hintedFilter_ = false, hintedUp_ = false;   // the two things Explorer users don't expect, said once (5.4)
    bool enterInNotes_ = false;   // the Enter last pressed was pressed in the notes: its repeats type lines there (5.9)
    bool heldInMenu_ = false;     // no key was pressed since a menu was up: one held on may have chosen from it (5.9)
    Splitter dragging_ = kNoSplitter;   // the splitter being moved
    bool asking_ = false;          // the "Save these tabs?" box is up: a second WM_CLOSE is ignored (5.7)
    bool saveFailed_ = false;      // the notes couldn't be written: tried again by themselves (5.12)
    bool retrying_ = false;        // ...kNotesTimer is that try, which says nothing new; a change since makes it a save
    bool lossTold_ = false;        // a close was held back once since the last change: the notes can't be saved (5.12)
    bool keepMaximized_ = false;   // a start with no focus showed not maximized what is saved so: it stays saved (5.11)
    bool filterEmpty_ = true;       // the filter box is empty, so it shows its funnel (hintProc)
    bool refreshQueued_ = false;
    // A change told of in the folder shown that no read has shown yet, and when (onLoaded reads it again); when a read
    // last showed a change; the reads since the notice.
    ULONGLONG noticedAt_ = 0, changedAt_ = 0;
    int staleReads_ = 0;
    struct QueuedRefresh {          // what it is for (queueRefresh)
        std::optional<std::wstring> dir;
        bool above = false;
        UINT visit = 0;             // the list's visit that `view` belongs to (FileList::visit)
        ViewState view;
    } queued_;
    struct Made {                   // a command of Windows' menu ran on the list's folder (ranCommand)
        UINT visit = 0;
        std::vector<std::wstring> selected;
        ULONGLONG until = 0;
    } made_;
    std::wstring said_;             // what setMessage last said
    std::wstring loadMessage_;      // a load's own message, said instead while set (showLoadMessage)
    bool firstFolder_ = true;   // no folder shown yet: the first says "F1 shows the keys" (5.10)

    std::vector<Tab> tabs_;
    std::vector<std::pair<int, Tab>> closed_;   // the tabs closed last and where they were, the newest at the back
    int active_ = 0;
    int nextTabId_ = 1;

    struct Pending {
        UINT generation = 0;
        Nav nav = Nav::New;
        ViewState view;
        int tabId = 0;
        Origin origin;
        std::wstring filter;        // the filter box before this load cleared it: a failed one puts it back
        const wchar_t* hint = nullptr;   // said in the status bar once this load lands (a navigation clears messages)
    } pending_;
    // A tab switch a move took over: its read goes on, and the tab shows what it finds as soon as it is back, as the
    // switch would have (4.2). Until then it counts as loading.
    Pending kept_;
    // What goToTyped was given while a tab switch read the tab's folder: it goes on once that folder is shown
    // (onLoaded). A newer request, or that read failing, drops it.
    struct Typed {
        std::wstring text;
        bool notes;
    };
    std::optional<Typed> heldTyped_;
    UINT generation_ = 0;
    UINT readAhead_ = 0;          // the first tab's read, begun as the window was made: the first open takes it over
    std::wstring readAheadPath_;  // ...and its folder
    UINT commands_ = 0;       // commands typed in the address bar: an older one's reply leaves the box alone
    UINT commandsDone_ = 0;   // ...whose replies came back (self-test)
    bool toolsUnused_ = false;   // the exe is directly in Downloads or on the Desktop: no kokodir-tools (5.3)
    int loadsDone_ = 0;     // folder reads that reported back (self-test)
    int loadsWasted_ = 0;   // ...of which a newer load had replaced, yet they read the whole folder (self-test)
    UINT uncountedLoad_ = 0;   // a read the self-test leaves stuck on a network timeout: in neither count
    int bookmarkNotices_ = 0;   // changes the Bookmarks watch passed on (self-test)
    int propertiesAsked_ = 0;   // Alt+Enters that got as far as asking Windows for the properties (self-test)
    int linksDone_ = 0;   // openFound's replies, done with (self-test)
    int newFoldersDone_ = 0;   // New folder's replies, done with (self-test)
    int deletesStarted_ = 0;   // Delete's workers started (self-test)
    int bookmarksDone_ = 0;   // Bookmark this folder's replies, done with (self-test)
    int tabSavesDone_ = 0;    // Ctrl+S's replies, done with (self-test)
    int tabReadsDone_ = 0;    // Ctrl+O's replies, done with (self-test)
    int beeps_ = 0;           // warn()'s beeps, counted in a self-test too, which makes no sound (self-test)

    struct Rename {                 // done after the edit box has closed
        std::wstring path, name;
        UINT visit = 0;             // the list's visit to the folder it was typed in (FileList::visit)
    } rename_;

    FolderWatch watch_;
    UINT watchNumber_ = 0;         // which of its message numbers the watch has (onLoaded)
    FolderWatch bookmarksWatch_;   // the Bookmarks node follows its folder whatever the list shows (5.5)
    std::wstring ini_;
    std::map<std::wstring, std::wstring> iniValues_;   // its [Window] section, read once (create)
    std::wstring chosenHome_;    // Home as chosen, "" for the user folder (home)
    bool homeStarting_ = false;  // the first tab is a chosen Home, not yet read: if it can't be, the user folder
};
