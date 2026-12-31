#pragma once
// Folder contents and path rules, with no UI, so all of it is unit-tested. Paths are plain Win32 paths
// ("C:\Users", "\\server\share\dir"); "" is This PC, the list of drives.

#include "util.h"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <type_traits>

#include <shellapi.h>

// ---------------------------------------------------------------- paths

std::wstring joinPath(const std::wstring& dir, const std::wstring& name);
std::wstring parentPath(const std::wstring& path);   // "" when the parent is This PC
std::wstring leafName(const std::wstring& path);
std::wstring displayName(const std::wstring& path);  // leaf name, or "This PC"
std::wstring locationText(const std::wstring& path); // for the address bar: the path, or "This PC"
// Name of the child of 'ancestor' that leads to 'descendant', or "" if it is not inside.
std::wstring childToward(std::wstring ancestor, std::wstring descendant);
bool samePath(const std::wstring& a, const std::wstring& b);
bool isDirectory(const std::wstring& path);
bool exists(const std::wstring& path);           // a file or a folder is there
bool isAbsolutePath(const std::wstring& path);   // "C:\..." or "\\server\...", not a command like "cmd"
bool isRelativePath(const std::wstring& text);   // ".", "..\x", "sub\deeper": a place here, not a command
bool isWebPage(const std::wstring& typed);       // "www.example.com/page": a web address without its http://
// Cleans up a path; "" for This PC. Leaves %VARS% alone: a folder may really be named "%TEMP%".
std::wstring normalizePath(std::wstring text);
// Whether a name in the path ends in a period or a blank ("data.", as WSL can make one). Windows drops that end from a
// plain path, which then names another item ("data") or none, and the shell takes such a name for that other item too.
bool losesNameEnd(const std::wstring& path);
// The path with "\\?\" in front when a name in it ends so, as a folder is read by: there Windows takes each name as it
// is, and "." and ".." go by name (normalizePath, joinPath). Otherwise as it is.
std::wstring asNamed(const std::wstring& path);
// Any full path with "\\?\" in front, which Windows takes past its 260 letters, whatever the PC's setting for long paths.
std::wstring verbatim(const std::wstring& path);
// The names in the path that some Windows take for a device ("CON", "com1", "COM0", "nul.txt"), in order. Its shell
// has no item for a file or folder of such a name, which WSL or a checkout made on Linux can give one; which of them
// this Windows takes so is its shell's to say (takenForDevice).
std::vector<std::wstring> deviceLikeNames(const std::wstring& path);

// ---------------------------------------------------------------- typed text and the command line

// Windows' %VARIABLES%: only for what the user typed (5.3), and a bookmark's fields. `dates`: a typed command's,
// whose date patterns (%{%Y%m%d}) are left alone.
std::wstring expandVars(const std::wstring& text, bool dates = false);
// A program's exit code as people know it: 2, or 0xC0000005 for one of Windows' own (its top bit set).
std::wstring exitCodeText(DWORD code);
std::wstring resolveArgument(const std::wstring& arg); // a command-line folder, relative to the current one
std::wstring parentProcessName();   // the program this one was started from ("powershell.exe"), lower case; "" if unknown
// Whether the text before the cursor on a console's row is PowerShell's own prompt ("PS C:\Users\me> "), where an Enter
// typed into its input starts a fresh line: not a script's question, nor text typed after the prompt.
bool isPowerShellPrompt(std::wstring_view text);

// The command line: kokodir [switches] [folders...] (see 5.10 in docs/SPEC.md).
struct CommandLine {
    std::vector<std::wstring> folders;   // -t= / --tab= folders and plain folders, in order, each once
    bool help = false;                   // -h, --help or -?
    bool selfTest = false;               // --selftest
    std::wstring error;                  // a mistake to show with the help
};
CommandLine parseCommandLine(const std::vector<std::wstring>& args);
// "--tab=" and the folder, for a Kokodir started on it (Open in new window, 5.8), quoted so that the command-line rules
// give it back whole.
std::wstring tabArgument(const std::wstring& folder);
std::vector<std::wstring> commandLineWords(const std::wstring& line);   // as Windows splits it (CommandLineToArgvW)

// ---------------------------------------------------------------- a command's codes

// A command typed in the address bar or run from the notes has codes for the list's selection filled in (5.12): %f each
// selected item's path, %F all of them, %n each one's name, %N all names, %b each name without its extension, %e the
// first one's (one run), %d the folder shown (`dir`), %p its name, %{%Y-%m-%d} the moment it runs in date's own
// conversions, %{lock:...} what a locked text holds, %% a percent sign: as Linux file managers have them. What that
// makes of the line:
struct Filled {
    std::vector<std::wstring> runs;   // the lines to run: one for each selected item with %f, %n or %b; else the one
    std::wstring error{};             // why it can't run, for the status bar
    bool used = false;                // codes went in
    bool items = false;               // ...and the selected items with them
    // What a shell or a launcher as the line's program may start: a word after it that names another (cmd /c
    // powershell), which would split a value at a blank again, the one that takes least (wsl, which takes no "\"
    // either), none if none does; and the bare words that cmd or a launcher would take from the folder it starts in,
    // the folder shown, before the PATH (runFilled looks there).
    std::wstring innerWord{};
    bool quoted = false;              // quotes typed right after cmd's /c or /k, which it takes off (cmdArguments)
    std::vector<std::wstring> lookups{};
    int plain = 3;                    // the least plain of the values: 3 letters, digits and . _ - : alone, 2 with \ too,
                                      // 1 with blanks as well, 0 more
    std::wstring whole{};             // the drive, share or home folder that a word with a value in it names all of
    std::vector<std::wstring> locks{};   // its locked texts, each from "lock:" up to its "}", in the line's order
};
// `names`: the selected items' names in `dir`, and `folders` which of them are folders (none if empty). `codePage`: the
// one an older program reads its command line in, the system's (fitsCodePage). `now`: the moment a date's pattern
// gives, local time if none. `opened`: what the line's locked texts hold, one for each of Filled::locks; without them
// *** stands for each, as the question before the line runs shows it.
Filled fillCodes(const std::wstring& line, const std::wstring& dir, const std::vector<std::wstring>& names,
                 const std::wstring& home, UINT codePage = CP_ACP, const SYSTEMTIME* now = nullptr,
                 const std::vector<bool>& folders = {}, const std::vector<std::wstring>* opened = nullptr);
// How much of a shell a program is, which reads its arguments as commands: 0 none; 1 one that takes a "\" and a blank
// in quotes as they are (cmd, a .bat or .cmd file), unless its line names another shell (Filled::innerWord); 2 one
// that splits its words again at a blank (PowerShell, a .ps1 file, Windows Terminal and the launchers, whose cmd
// would); 3 one that takes neither (bash and the other Unix shells, wsl and WSL's distributions, ssh, mintty,
// conhost). A value less plain than that is not for it (Filled::plain).
int shellOf(const std::wstring& program);
// Whether a command's window stays open for its output to be read until the user closes it: cmd /k, powershell
// -NoExit. Closing it then ends it as Ctrl+C would, and is no stop of the runs after it (5.3).
bool keepsWindowOpen(const std::wstring& line);
// cmd's arguments as it must get them: after /c, /k or /r it takes the quotes off a first word that is no program's
// name ("a b.txt": it would run "a"), so such a word goes in one more pair, which it takes off instead. Not for quotes
// typed there (Filled::quoted), which are cmd's to take off.
std::wstring cmdArguments(const std::wstring& args);
// Whether a run ended as one its user stopped: Windows' code for Ctrl+C or a closed window, from any program; 255
// from 7-Zip and ffmpeg, which catch Ctrl+C. Others end with 255 for errors of their own (ssh that can't connect).
bool userStopped(const std::wstring& program, DWORD code, const std::wstring& line = L"");
// Whether the program, as found on the PATH, can't stay in a network folder it is started in: cmd (and a .bat or .cmd
// file it runs) goes on in C:\Windows, wsl and WSL's bash (System32's) in a folder of their own, where the names they
// are given are other files. Git's bash takes one as it is.
bool leavesNetworkFolder(const std::wstring& program);
// Whether a drive's file system, as Windows names it (GetVolumeInformation), is one Windows has itself: NTFS, ReFS,
// FAT, exFAT, UDF, CDFS. A drive a program serves names its own ("FUSE-rclone") and may wait on a server.
bool windowsFileSystem(const std::wstring& name);
// Whether a program that reads its command line in a code page (CP_ACP: the system's) gets the character as itself.
// Windows hands it the nearest one there is, which for a full-width quote is a plain one, and in Japan a backslash for
// the yen sign: an argument would end where the text shows no end.
bool fitsCodePage(wchar_t c, UINT codePage);
// Whether a text holds a character that does not show where it is asked about: a control character other than a tab,
// or one that turns the writing round (U+202E: "exe.txt" for "txt.exe").
bool hasUnseen(const std::wstring& text);
// The text in rows of `width`, for a box that breaks lines only at blanks (a long path has none).
std::wstring inRows(std::wstring_view text, size_t width);
// The notes' file holds one note or several, a page break (U+000C) between each and the next (5.12). Joined, a page
// break inside a note becomes a blank: it would start another note when the file is read.
std::vector<std::wstring> splitNotes(std::wstring_view text);
std::wstring joinNotes(const std::vector<std::wstring>& notes);
// A note's title, as the file keeps it (5.12): a first line "title: " and the title, before the note's text; an empty
// one too for a note whose own first line starts so, so that line stays its text. Taken off a note read; put on one to
// be written, a line end in the title as a blank. Lines end in CR LF.
std::wstring takeTitle(std::wstring& note);
std::wstring titled(std::wstring title, const std::wstring& text);
// The text without the blanks round it (a CR too: a line of the notes, as their box gives them, ends in one).
std::wstring_view trimmed(std::wstring_view s, const wchar_t* blanks = L" \t\r");
// A text to lock without the blanks at its ends (5.12): a space, a tab, U+3000. A double-click selects the one after
// a word and a paste brings one along; locked with it, a password would be wrong unseen. No master password begins
// or ends with one of them.
inline std::wstring_view unblanked(std::wstring_view s) { return trimmed(s, L" \t\u3000"); }
// The locked text (5.12) that the places `from` to `to` of a text are inside, from "%{lock:" to its "}" on that line:
// where it starts and how long it is; 0 long for none. A place just before it or after it is inside, and a line's end
// ("\r") that a selection ends with, as three clicks on a line select it, is no part of the selection.
std::pair<size_t, size_t> lockedAt(std::wstring_view text, size_t from, size_t to);
// Pointer to the extension inside name (".txt"), or to the terminating zero. As Windows finds one: none with a blank or
// a backslash after its period ("Mr. Smith"), or a program's name typed so would pass for a document (5.3).
const wchar_t* extPtr(const std::wstring& name);
// A note's lines sorted as file names sort (5.12): the lines [from, to) touches, or all when it is empty. `text`'s lines
// end in CR, as the notes' box keeps them. A to Z as Explorer orders names (StrCmpLogicalW: numbers in them by value,
// case aside), blank lines last; Z to A the other way round, blank lines still last. Lines that sort alike keep their
// order.
struct NoteEdit {   // what takes the place of a part of a note
    size_t from = 0, to = 0;   // the part's place in `text`; sorted lines' last line end is left out
    std::wstring text;
    size_t at = std::wstring::npos;   // where the caret goes; npos: what was put in is selected
    size_t lines = 0;   // how many went (dropRepeats) or are to be copied (allButColumn), line ends in cells aside
};
NoteEdit sortLines(std::wstring_view text, size_t from, size_t to, bool descending);
// [from, to) of a note in capital or small letters (5.12), as long as before. A locked text in it, or partly in it,
// stays as it is: in other letters it would never open again.
NoteEdit changeCase(std::wstring_view text, size_t from, size_t to, bool upper);
// A table in a note (5.12): the lines around the caret, or around what is selected in one line, up to an empty one; or
// the lines that a longer selection touches, whole with the line ends that their cells in quotes hold.
struct NoteTable {
    size_t from = 0, to = 0;      // its place
    size_t line = 0;              // where the line with the caret starts
    size_t caret = 0;             // where what is selected starts
    size_t first = 0, last = 0;   // the columns meant, if any: not with several lines selected, or all of one's cells
    bool columns = false;
    wchar_t mark = 0;             // what parts its cells: tabs, or commas where it has none; 0: it has neither
};
NoteTable tableAt(std::wstring_view text, size_t from, size_t to);
// Something deleted from each line of a note (5.12): the first or last word or character of the lines sortLines would
// sort; or, in the table that the caret or the cells selected in one line are in, their columns, or all the others.
// Without such a table nothing: an empty part, for nothing. A line of one cell, such as a title, stays; allButColumn
// leaves what Copy this column copies, those columns alone, and an empty line of each line without such a cell.
enum class LineCut { firstWord, lastWord, firstChar, lastChar, column, otherColumns, allButColumn };
NoteEdit cutLines(std::wstring_view text, size_t from, size_t to, LineCut cut);
// That table's lines sorted by the column meant, or by the first of those selected (5.12): cells that are numbers by
// value, then the others as sortLines has them, lines without such a cell last. With `header` its first line stays on
// top; lines of one cell above that do in any case. Nothing where no column is meant.
NoteEdit sortColumn(std::wstring_view text, size_t from, size_t to, bool descending, bool header);
// That table with the columns meant before its others, or behind them (5.12). A line too short gets the empty cells it
// lacks there, so that the columns stay in step; one of a single cell, such as a title, stays.
NoteEdit moveColumns(std::wstring_view text, size_t from, size_t to, bool toEnd);
// That table, or the lines that a longer selection touches, with commas between the cells instead of tabs, or tabs
// instead of commas (5.12), and quotes where a cell needs them there.
NoteEdit swapMarks(std::wstring_view text, size_t from, size_t to);
// The lines sortLines would sort without those that look the same as one before them (5.12). Blank lines stay.
NoteEdit dropRepeats(std::wstring_view text, size_t from, size_t to);

// ---------------------------------------------------------------- reading a folder

inline const std::wstring kNoTypeName;   // Item::typeText's ""; a local static would need a guard (winpthreads)

struct Item {
    std::wstring name;    // file name, or "C:\" for a drive
    // Text to show instead of name: a drive's, as Windows names it. A pointer, as type is: an empty string in every
    // item of a folder of 100,000 files cost 1.6 MB more.
    std::shared_ptr<const std::wstring> label;
    // The type name shown, from the shell: the loader fills it (fillTypes), the list what is left. Shared by the items
    // of one type: a copy in each cost 140 bytes an item, 1.4 MB for 10,000. Null while unknown; the shell can name
    // a type "", and that is known.
    std::shared_ptr<const std::wstring> type;
    uint64_t size = 0;
    FILETIME modified{};
    DWORD attrs = 0;
    int icon = -1;        // its type's system image list index (a drive's own), from the loader; -1 while unknown

    bool isDir() const { return (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0; }
    const std::wstring& shown() const { return label ? *label : name; }
    const std::wstring& typeText() const { return type ? *type : kNoTypeName; }   // "" while unknown too
};

enum class SortKey { Name = 0, Modified = 1, Type = 2, Size = 3 };

struct Listing {
    std::wstring path;
    std::vector<Item> items;
    DWORD error = 0;      // Win32 error code, 0 on success
    bool isFile = false;  // with an error: the path exists but is a file
    FILETIME written{};   // the folder's own last write, as it was before the read (folderWritten)
    std::wstring file{};  // the file a tab's read found in the folder's place, in this folder (listTabFolder)
    std::optional<std::pair<SortKey, bool>> sorted{};   // how the items are sorted, if they are: key, ascending
};

// Reads a folder; blocking, so off the UI thread. Once `stop` says true it ends with ERROR_OPERATION_ABORTED.
// `most`: past that many items the read ends as Windows' "not enough memory", far past any real folder's: a server or
// file system that lists without end (a loop) would take all the memory there is.
Listing listFolder(const std::wstring& path, bool showHidden, const std::function<bool()>& stop = nullptr,
                   size_t most = 4'000'000);
// The same for a tab's own folder, which may be a file (kokodir C:\src\main.cpp): then the folder it is in, with `file`
// naming it, as explorer /select shows it (5.10).
Listing listTabFolder(const std::wstring& path, bool showHidden, const std::function<bool()>& stop = nullptr);
std::vector<std::wstring> driveRoots();   // "C:\" and so on, for the drive letters in use
FILETIME folderWritten(const std::wstring& path);   // the folder's own last-write time (zero if unknown): it changes with its contents

// ---------------------------------------------------------------- sorting and filtering (sorting.cpp)

// Folders always come first; names compare the way Explorer does ("file2" < "file10").
void sortItems(std::vector<Item>& items, SortKey key, bool ascending);

// A filter as typed, made ready for many items: a case-insensitive substring, or a wildcard match when it contains * or
// ?, in one pattern or several separated by ';' ("*.jpg; *.png").
class ItemFilter {
public:
    explicit ItemFilter(const std::wstring& text);
    bool matches(const Item& item);

private:
    std::wstring text_;
    std::vector<std::wstring> patterns_;   // in lower case; none for a plain substring
    std::wstring name_;                    // the item's name in lower case: its room is kept from item to item
};

// After deleting 'rows' (ascending), the row of the item that takes the first one's place, else the one before.
int rowAfterDeleting(const std::vector<int>& rows, int count);

// ---------------------------------------------------------------- text

// What the shell says about a path (or an extension probe with SHGFI_USEFILEATTRIBUTES): none when it fails.
std::optional<SHFILEINFOW> fileInfo(const std::wstring& path, DWORD attrs, UINT flags);
std::string toUtf8(const std::wstring& text);
// The text with a half of a surrogate pair that has no other half as "?": UTF-8 has no form for one, and would get
// U+FFFD in its place, which the notes' box makes a blank as their file is read (5.12).
std::wstring pairedOnly(std::wstring text);
// A whole number in plain digits, as std::to_wstring writes it: without the printf that pulls in, 12 KB of the exe.
template <class N>
std::wstring digits(N n) {
    static_assert(std::is_integral_v<N>);
    wchar_t text[24], *end = text + 24, *at = end;
    auto u = static_cast<std::make_unsigned_t<N>>(n);
    if constexpr (std::is_signed_v<N>)
        if (n < 0) u = static_cast<std::make_unsigned_t<N>>(0) - u;
    do *--at = wchar_t(L'0' + u % 10); while (u /= 10);
    if constexpr (std::is_signed_v<N>)
        if (n < 0) *--at = L'-';
    return std::wstring(at, end);
}
std::wstring toLower(std::wstring s);
std::wstring extensionOf(const std::wstring& name);  // lower case with the dot, "" if none
bool isShortcut(const std::wstring& name);           // .lnk or .url
std::wstring formatSize(uint64_t bytes);   // "1,234 KB", as in Explorer's Size column
std::wstring byteSize(uint64_t bytes);     // "1.20 MB"
std::wstring formatTime(const FILETIME& ft);
std::wstring errorText(DWORD error);
// An ini file's section as GetPrivateProfileSectionW gives it, "key=value" each ending in a zero: keys in lower case,
// as the file's are matched, and of a key there twice the first. Blanks round both, and quotes round a value, go, as
// GetPrivateProfileStringW drops them.
std::map<std::wstring, std::wstring> parseIniSection(std::wstring_view text);
// The text of an ini file read as bytes, not UTF-16: one saved as UTF-8 with its mark (Notepad's way) as UTF-8, the
// mark dropped, else in the system's code page, as Windows reads it. Read in the code page, the mark would join the
// first section's name, and that section would be lost.
std::wstring iniText(std::string_view bytes);
// All of a file's bytes, read from its start. False when it can't be read whole, or holds 2 GB or more: the notes and
// the ini file are never near that, and a larger size read as its low half would read a part as all of it.
bool readAll(HANDLE file, std::string& bytes);

// ---------------------------------------------------------------- drops

// The keys a folder's drop target is told (5.8): a plain drag that could move files goes on as a right-button drag, so
// Windows asks with its menu (Copy here, Move here...) instead of moving them at once. Ctrl, Shift or Alt held says
// what to do, and a drag that can only copy has nothing to ask.
DWORD dropKeys(DWORD keys, DWORD allowed);
// Why a drop into 'dir' would leave the 'dragged' files where they are (4.8): 'dir' is the folder one of them is in
// (source), or one of them or a folder inside one (itself: a folder can't go into itself). None when it is neither.
enum class DropBack { source, itself };
std::optional<DropBack> dropBack(const std::wstring& dir, const std::vector<std::wstring>& dragged);
