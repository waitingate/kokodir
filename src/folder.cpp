// Paths, folder reading, sorting and filtering (folder.h): the part with no UI, which the unit tests cover.
#include "folder.h"

#include <tlhelp32.h>

#include <algorithm>
#include <set>

namespace {

bool isSep(wchar_t c) { return c == L'\\' || c == L'/'; }
bool isDriveRoot(const std::wstring& p) { return p.size() == 3 && p[1] == L':' && p[2] == L'\\'; }
bool isUnc(const std::wstring& p) { return p.size() > 2 && p[0] == L'\\' && p[1] == L'\\'; }

bool equalNoCase(const wchar_t* a, int an, const wchar_t* b, int bn) {
    return CompareStringOrdinal(a, an, b, bn, TRUE) == CSTR_EQUAL;
}

// Relative to the current folder, with "." and ".." resolved; the path itself if Windows cannot.
std::wstring fullPath(const std::wstring& p) {
    // Most paths fit on the stack; a longer one gets the size Windows asks for (with its terminating zero), not 64 KB
    // for every path, which a drag of 10,000 files had to fill one by one.
    wchar_t small[MAX_PATH];
    DWORD n = GetFullPathNameW(p.c_str(), MAX_PATH, small, nullptr);
    if (n > 0 && n < MAX_PATH) return std::wstring(small, n);
    if (n == 0) return p;
    std::wstring buf(n, L'\0');
    DWORD m = GetFullPathNameW(p.c_str(), n, buf.data(), nullptr);
    return m > 0 && m < n ? buf.substr(0, m) : p;
}

bool isVerbatim(const std::wstring& p) {   // "\\?\..." or "\\.\..."
    return p.size() > 4 && isUnc(p) && (p[2] == L'?' || p[2] == L'.') && p[3] == L'\\';
}

bool isVerbatimUnc(const std::wstring& p) {   // "\\?\UNC\server\share..."
    return isVerbatim(p) && p.size() > 8 && equalNoCase(p.c_str() + 4, 4, L"UNC\\", 4);
}

// "\\?\C:\x" and "\\?\UNC\server\share" (or with "\\.\") the plain way, which is what the rest of the program takes
// apart and all the shell's commands understand. What has no plain way stays ("\\?\Volume{...}"), and so does a "\\?\"
// path with a name that ends in a period or a blank: the plain way would drop that end and name another item ("data.").
// Behind "\\.\" Windows drops it all the same, so there the plain way names the item Windows opens.
std::wstring plainPath(const std::wstring& p) {
    if (!isVerbatim(p)) return p;
    std::wstring plain = isVerbatimUnc(p) ? L"\\\\" + p.substr(8) : p.substr(4);
    if (p[2] == L'?' && losesNameEnd(plain)) return p;
    return isAbsolutePath(plain) || (plain.size() == 2 && plain[1] == L':') ? plain : p;
}

// Where the root of such a path ends, "\\?\" and the first name after it or the share after "\\?\UNC\": at the
// backslash after it, or npos when it has none.
size_t verbatimRoot(const std::wstring& p) {
    size_t root = p.find(L'\\', 4);
    if (root != std::wstring::npos && equalNoCase(p.c_str() + 4, int(root - 4), L"UNC", 3))
        for (int i = 0; i < 2 && root != std::wstring::npos; ++i) root = p.find(L'\\', root + 1);
    return root;
}

// "." and ".." in such a path, taken by name: Windows takes them so in a plain path only (GetFullPathName). Never
// above its root.
std::wstring withoutDots(const std::wstring& p) {
    size_t root = verbatimRoot(p);
    if (root == std::wstring::npos) return p;
    std::vector<std::wstring_view> names;
    for (size_t from = root + 1, end; from <= p.size(); from = end + 1) {
        end = std::min(p.find(L'\\', from), p.size());
        std::wstring_view name(p.data() + from, end - from);
        if (name == L"..") {
            if (!names.empty()) names.pop_back();
        } else if (!name.empty() && name != L".") {
            names.push_back(name);
        }
    }
    std::wstring out = p.substr(0, root + 1);
    for (size_t i = 0; i < names.size(); ++i) (out += i ? L"\\" : L"") += names[i];
    return out;
}

const wchar_t kBlanks[] = L" \t\r";   // "\r": a line of the notes, as their box gives them, ends in one
// What puts a code's word in quotes when a value holds it: a blank, and what a program built with Cygwin or MSYS2 (Git's
// ls, rsync) reads in a word without quotes as a quote (') or a pattern of names ([1], {a,b}).
const wchar_t kQuoteFor[] = L" \t'[{";

}  // namespace

const wchar_t* extPtr(const std::wstring& name) {
    size_t dot = name.find_last_of(L'.');
    bool none = dot == std::wstring::npos || name.find_first_of(L" \\", dot) != std::wstring::npos;
    return name.c_str() + (none ? name.size() : dot);
}

std::wstring_view trimmed(std::wstring_view s, const wchar_t* blanks) {
    size_t from = s.find_first_not_of(blanks);
    return from == s.npos ? std::wstring_view() : s.substr(from, s.find_last_not_of(blanks) - from + 1);
}

std::pair<size_t, size_t> lockedAt(std::wstring_view text, size_t from, size_t to) {
    if (to > from && to <= text.size() && text[to - 1] == L'\r') --to;   // a line's end, selected with the line
    size_t at = text.rfind(L"%{lock:", from), end = at == text.npos ? at : text.find_first_of(L"}\r\n", at);
    bool inside = end != text.npos && text[end] == L'}' && to <= end + 1;
    return {at, inside ? end + 1 - at : 0};
}

// ---------------------------------------------------------------- paths

std::wstring joinPath(const std::wstring& dir, const std::wstring& name) {
    if (dir.empty()) return name;
    // A name from the root ("\Windows", as typed): on the folder's own drive or share, as Explorer takes it.
    if (!name.empty() && isSep(name[0]) && !isUnc(name)) {
        // "C:\" or "\\server\share", and for a "\\?\" path its root with that front ("\\?\C:").
        std::wstring root = isVerbatim(dir) ? dir.substr(0, verbatimRoot(dir)) : dir;
        while (!parentPath(root).empty()) root = parentPath(root);
        if (isSep(root.back())) root.pop_back();
        return root + name;
    }
    std::wstring joined = isSep(dir.back()) ? dir + name : dir + L'\\' + name;
    return isVerbatim(dir) ? withoutDots(joined) : joined;   // "." and ".." go by name there, never past its root (5.3)
}

std::wstring parentPath(const std::wstring& path) {
    if (path.empty() || isDriveRoot(path)) return L"";
    size_t pos = path.find_last_of(L'\\');
    if (pos == std::wstring::npos) return L"";
    if (isUnc(path)) {
        // "\\server\share" is the top of a network path, and so is "\\?\UNC\server\share".
        size_t shareSep = path.find(L'\\', isVerbatimUnc(path) ? 8 : 2);
        if (shareSep == std::wstring::npos || pos <= shareSep) return L"";
    }
    // The plain way where there is one ("\\?\C:\data." is in C:\): the shell's commands take no "\\?\" path.
    std::wstring parent = plainPath(path.substr(0, pos));
    if (parent.size() == 2 && parent[1] == L':') parent += L'\\';
    return parent;
}

std::wstring leafName(const std::wstring& path) {
    if (path.empty() || isDriveRoot(path)) return path;
    size_t pos = path.find_last_of(L'\\');
    return pos == std::wstring::npos ? path : path.substr(pos + 1);
}

std::wstring displayName(const std::wstring& path) {
    return path.empty() ? L"This PC" : leafName(path);
}

std::wstring locationText(const std::wstring& path) {
    return path.empty() ? L"This PC" : path;
}

std::wstring childToward(std::wstring ancestor, std::wstring descendant) {
    // Without a "\\?\" front: "\\?\C:\data." is in C:\, where Up goes from it.
    for (std::wstring* p : {&ancestor, &descendant})
        if (isVerbatim(*p) && (*p)[2] == L'?') *p = isVerbatimUnc(*p) ? L"\\\\" + p->substr(8) : p->substr(4);
    if (ancestor.empty()) {
        if (descendant.size() >= 2 && descendant[1] == L':') return descendant.substr(0, 2) + L'\\';
        return L"";
    }
    std::wstring prefix = ancestor;
    if (!isSep(prefix.back())) prefix += L'\\';
    int n = int(prefix.size());
    if (descendant.size() <= prefix.size() || !equalNoCase(descendant.c_str(), n, prefix.c_str(), n))
        return L"";
    size_t end = descendant.find(L'\\', prefix.size());
    return descendant.substr(prefix.size(), end == std::wstring::npos ? std::wstring::npos : end - prefix.size());
}

bool samePath(const std::wstring& a, const std::wstring& b) {
    return equalNoCase(a.c_str(), int(a.size()), b.c_str(), int(b.size()));
}

bool isDirectory(const std::wstring& path) {
    DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

bool exists(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

bool isAbsolutePath(const std::wstring& path) {
    return (path.size() >= 3 && path[1] == L':' && path[2] == L'\\') || isUnc(path);
}

bool isRelativePath(const std::wstring& text) {
    if (text.empty() || isAbsolutePath(text)) return false;
    if (text[0] == L'.') return true;   // ".", ".\sub", "..\other", "..\"
    // Only the first word counts ("notepad a\b.txt" stays a command); a colon marks a web address ("https:\\x").
    size_t end = text.find_first_of(L" \t");   // npos when the text is one word
    return text.find(L'\\') < end && text.find(L':') >= end;
}

std::wstring normalizePath(std::wstring p) {
    // Blanks and quotes round it go, but for a "\\?\" path's end, where a blank is the last name's own: from a quote on.
    p.erase(0, p.find_first_not_of(L" \t\""));
    size_t last = p.find_last_not_of(L" \t\"") + 1;
    p.resize(p.starts_with(L"\\\\?\\") ? std::min(p.find(L'"', last), p.size()) : last);
    if (p.empty() || equalNoCase(p.c_str(), -1, L"This PC", -1)) return L"";
    std::replace(p.begin(), p.end(), L'/', L'\\');
    p = plainPath(p);
    // "D:" is "D:\", and "D:work" is "D:\work": from the drive's root, as Explorer takes "D:". Windows would go from a
    // folder it keeps for each drive (on C:, Kokodir's working folder, System32), and "D:work" would run as a command.
    if (p.size() >= 2 && p[1] == L':' && (p.size() == 2 || p[2] != L'\\')) p.insert(2, 1, L'\\');
    // Resolves "." and "..". GetFullPathName would also drop a name's end in a "\\?\" path ("data." would be "data")
    // and climb past its root. Without a name that ".." took away, the plain way may be there again.
    if (isAbsolutePath(p)) p = isVerbatim(p) ? plainPath(withoutDots(p)) : fullPath(p);
    while (p.size() > 3 && p.back() == L'\\') p.pop_back();
    if (p.size() >= 2 && p[1] == L':') p[0] = towupper(p[0]);
    return p;
}

bool losesNameEnd(const std::wstring& path) {
    for (size_t from = 0, end; from < path.size(); from = end + 1) {
        end = std::min(path.find(L'\\', from), path.size());
        std::wstring_view name(path.data() + from, end - from);
        if (name != L"." && name != L".." && !name.empty() && (name.back() == L'.' || name.back() == L' ')) return true;
    }
    return false;
}

std::wstring verbatim(const std::wstring& path) {
    if (isVerbatim(path)) return path;
    return isUnc(path) ? L"\\\\?\\UNC\\" + path.substr(2) : L"\\\\?\\" + path;
}

std::wstring asNamed(const std::wstring& path) { return losesNameEnd(path) ? verbatim(path) : path; }

std::vector<std::wstring> deviceLikeNames(const std::wstring& path) {
    std::vector<std::wstring> found;
    if (isVerbatim(path) || path.starts_with(L"\\\\.\\")) return found;   // there each name is taken as it is
    size_t from = 0;   // a share's server and share are no names of files
    if (isUnc(path)) {
        size_t share = path.find(L'\\', 2);
        from = share == path.npos ? path.size() : std::min(path.find(L'\\', share + 1), path.size());
    }
    for (size_t end; from < path.size(); from = end + 1) {
        end = std::min(path.find(L'\\', from), path.size());
        std::wstring name = path.substr(from, end - from);
        if (name.empty() || name.find_first_of(L":/") != name.npos) continue;   // "C:", or a web link's: no file's
        // What comes before the first period, as Windows reads a device's name: "con" in "con.txt".
        std::wstring base = toLower(name.substr(0, name.find(L'.')));
        bool numbered = base.size() == 4 && (base.starts_with(L"com") || base.starts_with(L"lpt")) &&
                        ((base[3] >= L'0' && base[3] <= L'9') || base[3] == L'\u00B9' || base[3] == L'\u00B2' ||
                         base[3] == L'\u00B3');
        if (numbered || base == L"con" || base == L"prn" || base == L"aux" || base == L"nul" || base == L"conin$" ||
            base == L"conout$" || base == L"clock$")
            found.push_back(name);
    }
    return found;
}

// ---------------------------------------------------------------- typed text and the command line

std::wstring expandVars(const std::wstring& text, bool dates) {
    // A typed command's date patterns (5.12) are left alone: "%{%Y%m%d}" holds "%Y%" and "%m%", which a Windows variable
    // of one letter would take. Only what could be one, with no blank, tab or quote before its "}" (as codeSize reads
    // it). Their percent signs wait as U+FFFF, a noncharacter no text has, until the rest is expanded.
    std::wstring in = text;
    for (size_t open = 0; dates && (open = in.find(L"%{", open)) != std::wstring::npos;) {
        size_t close = in.find_first_of(L"} \t\"", open + 2);
        if (close == std::wstring::npos) break;
        if (in[close] == L'}')
            std::replace(in.begin() + std::ptrdiff_t(open) + 2, in.begin() + std::ptrdiff_t(close), L'%', L'\xFFFF');
        open = close;
    }
    std::wstring buf(32768, L'\0');
    DWORD n = ExpandEnvironmentStringsW(in.c_str(), buf.data(), DWORD(buf.size()));
    std::wstring out = n > 0 && n <= buf.size() ? std::wstring(buf.c_str()) : in;
    if (dates) std::replace(out.begin(), out.end(), L'\xFFFF', L'%');
    return out;
}

std::wstring exitCodeText(DWORD code) {
    if (code < 0x80000000) return digits(code);
    if (code >= 0xFFFFFF00) return L"-" + digits(0x100000000ull - code);   // exit(-1): -1, as cmd shows it
    std::wstring hex = L"0x";
    for (int shift = 28; shift >= 0; shift -= 4) hex += L"0123456789ABCDEF"[(code >> shift) & 15];
    return hex;
}

std::wstring resolveArgument(const std::wstring& arg) {
    // Clean it first (quotes, spaces, "D:" -> "D:\", as in Explorer), then resolve against the working folder only
    // what is still relative, so a quoted "D:\" from cmd (it arrives as D:") is not taken as D:'s current folder.
    std::wstring a = normalizePath(arg);
    return a.empty() || isAbsolutePath(a) ? a : normalizePath(fullPath(a));
}

std::wstring parentProcessName() {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return L"";
    DWORD me = GetCurrentProcessId(), parent = 0;
    std::wstring name;
    PROCESSENTRY32W e{};
    e.dwSize = sizeof e;
    for (BOOL ok = Process32FirstW(snap, &e); ok; ok = Process32NextW(snap, &e))
        if (e.th32ProcessID == me) parent = e.th32ParentProcessID;
    for (BOOL ok = parent && Process32FirstW(snap, &e); ok; ok = Process32NextW(snap, &e))
        if (e.th32ProcessID == parent) name = toLower(e.szExeFile);
    CloseHandle(snap);
    return name;
}

bool isPowerShellPrompt(std::wstring_view text) { return text.starts_with(L"PS ") && text.ends_with(L"> "); }

CommandLine parseCommandLine(const std::vector<std::wstring>& args) {
    CommandLine cmd;
    auto addFolder = [&](const std::wstring& text) {
        std::wstring folder = resolveArgument(text);
        // "" is This PC, which "This PC" names (5.10); blanks or quotes alone name no folder.
        bool named = !folder.empty() || !trimmed(text, L" \t\"").empty();
        bool known = std::any_of(cmd.folders.begin(), cmd.folders.end(), [&](auto& f) { return samePath(f, folder); });
        if (named && !known) cmd.folders.push_back(folder);   // each folder once
    };
    for (const std::wstring& arg : args) {
        if (arg.empty() || arg[0] != L'-') addFolder(arg);   // a plain folder
        else if (arg == L"--selftest") cmd.selfTest = true;
        else if (arg == L"-h" || arg == L"-?" || arg == L"--help") cmd.help = true;
        // All after "=" is the folder, even a name that starts with "-". "-t=" is short for "--tab=", but Windows
        // PowerShell takes "-t=" for a switch of its own: unquoted, it splits "-t=my.folder" at the dot and keeps
        // "-t=$HOME" as typed, so there the folder after "-t=" needs quotes (5.10).
        else if (arg.starts_with(L"--tab=") || arg.starts_with(L"-t=")) addFolder(arg.substr(arg.find(L'=') + 1));
        else cmd.error = L"Unknown option: " + arg;
        if (!cmd.error.empty()) break;
    }
    return cmd;
}

namespace {
// A text with no quote in it as one argument, in quotes. Backslashes before a quote escape it (as CommandLineToArgvW
// reads them), so the ones the text ends in are doubled: "D:\\" comes back as D:\, where "D:\" would end in a quote.
std::wstring quoted(const std::wstring& text) {
    std::wstring arg = L'"' + text;
    for (size_t i = text.size(); i > 0 && text[i - 1] == L'\\'; --i) arg += L'\\';
    return arg + L'"';
}
}  // namespace

std::wstring tabArgument(const std::wstring& folder) { return L"--tab=" + quoted(folder); }

std::vector<std::wstring> commandLineWords(const std::wstring& line) {
    std::vector<std::wstring> words;
    int count = 0;
    if (LPWSTR* list = CommandLineToArgvW(line.c_str(), &count)) {
        words.assign(list, list + count);
        LocalFree(list);
    }
    return words;
}

// ---------------------------------------------------------------- a command's codes

bool fitsCodePage(wchar_t c, UINT codePage) {
    char to[8];
    BOOL none = FALSE;   // no such character there at all: it arrives as "?", which is nothing's start or end
    return c < 128 || WideCharToMultiByte(codePage, 0, &c, 1, to, sizeof to, nullptr, &none) != 1 || none ||
           (to[0] & 0x80) || isalnum(static_cast<unsigned char>(to[0]));
}

bool hasUnseen(const std::wstring& text) {
    std::vector<WORD> types(text.size());
    GetStringTypeW(CT_CTYPE1, text.c_str(), int(text.size()), types.data());
    for (size_t i = 0; i < text.size(); ++i) {
        wchar_t c = text[i];   // Windows' table has the older ones that turn the writing round, not U+061C and U+2066 on
        if (((types[i] & C1_CNTRL) && c != L'\t') || c == 0x061C || (c >= 0x2066 && c <= 0x2069)) return true;
        // Nor fillers and joiners that show as nothing, variation selectors, and the tag letters and variation
        // selectors past U+FFFF (U+E0000 to U+E01EF: a pair from U+DB40).
        if (c == 0x034F || c == 0x115F || c == 0x1160 || c == 0x180E || c == 0x3164 || c == 0xFFA0 ||
            (c >= 0xFE00 && c <= 0xFE0F) ||
            (c == 0xDB40 && i + 1 < text.size() && text[i + 1] >= 0xDC00 && text[i + 1] <= 0xDDEF))
            return true;
    }
    return false;
}

std::wstring inRows(std::wstring_view text, size_t width) {
    std::wstring rows;
    for (size_t at = 0, n; at < text.size(); at += n) {
        n = std::min(width, text.size() - at);
        if (n > 1 && at + n < text.size() && IS_HIGH_SURROGATE(text[at + n - 1])) --n;   // a character's halves together
        (rows += at ? L"\n" : L"") += text.substr(at, n);
    }
    return rows;
}

std::vector<std::wstring> splitNotes(std::wstring_view text) {
    std::vector<std::wstring> notes;
    for (size_t from = 0, to; from <= text.size(); from = to + 1) {
        to = std::min(text.find(L'\f', from), text.size());
        notes.emplace_back(text.substr(from, to - from));
    }
    return notes;
}

std::wstring joinNotes(const std::vector<std::wstring>& notes) {
    std::wstring text;
    for (size_t i = 0; i < notes.size(); ++i) {
        std::wstring note = notes[i];
        std::replace(note.begin(), note.end(), L'\f', L' ');
        (text += i ? L"\f" : L"") += note;
    }
    return text;
}

constexpr std::wstring_view kTitleLine = L"title: ";

std::wstring takeTitle(std::wstring& note) {
    if (!note.starts_with(kTitleLine)) return {};
    size_t end = std::min(note.find(L"\r\n"), note.size());
    std::wstring title = note.substr(kTitleLine.size(), end - kTitleLine.size());
    note.erase(0, end + 2);   // erase clips a count past the end
    return title;
}

std::wstring titled(std::wstring title, const std::wstring& text) {
    if (title.empty() && !text.starts_with(kTitleLine)) return text;
    std::replace_if(title.begin(), title.end(), [](wchar_t c) { return c == L'\r' || c == L'\n'; }, L' ');
    return std::wstring(kTitleLine) + title + L"\r\n" + text;
}

// The lines [from, to) touches, whole, but for one that it only reaches the start of; all of them when it is empty.
static NoteEdit touchedLines(std::wstring_view text, size_t from, size_t to) {
    to = std::min(to, text.size());
    if (from >= to) return {0, text.size(), {}};
    return {from ? text.rfind(L'\r', from - 1) + 1 : 0,   // npos + 1: the first line
            text[to - 1] == L'\r' ? to - 1 : std::min(text.find(L'\r', to), text.size()), {}};
}

namespace {
constexpr wchar_t kUnseen[] = L" \t\r\u3000\u00A0";   // they can't be seen at a line's end, nor alone in a cell

struct NoteLine {   // to be sorted
    std::wstring_view text;
    std::wstring key;               // by this; it ends in a zero, as StrCmpLogicalW takes it
    std::optional<double> number;   // its value, where it is a table's cell and a number
    size_t cell = 0;                // where that cell starts in `text`
};

// The lines in their new order, those before `first` as they were. Lines that sort alike keep theirs.
std::vector<const NoteLine*> sortedByKey(const std::vector<NoteLine>& lines, size_t first, bool descending) {
    std::vector<const NoteLine*> sorted;
    for (const NoteLine& line : lines) sorted.push_back(&line);
    std::stable_sort(sorted.begin() + first, sorted.end(), [descending](const NoteLine* a, const NoteLine* b) {
        bool blankA = trimmed(a->key, kUnseen).empty(), blankB = trimmed(b->key, kUnseen).empty();
        if (blankA || blankB) return !blankA && blankB;
        int order = b->number.has_value() - a->number.has_value();
        if (a->number && b->number) order = (*a->number > *b->number) - (*a->number < *b->number);
        else if (!order) order = StrCmpLogicalW(a->key.c_str(), b->key.c_str());
        return descending ? order > 0 : order < 0;
    });
    return sorted;
}
}  // namespace

NoteEdit sortLines(std::wstring_view text, size_t from, size_t to, bool descending) {
    NoteEdit s = touchedLines(text, from, to);
    std::vector<NoteLine> lines;
    for (size_t at = s.from, end; at <= s.to; at = end + 1) {
        end = std::min(text.find(L'\r', at), s.to);
        const std::wstring_view line = text.substr(at, end - at);
        lines.push_back({line, std::wstring(line), {}});
    }
    for (const NoteLine* line : sortedByKey(lines, 0, descending)) (s.text += line->text) += L'\r';
    s.text.pop_back();
    return s;
}

NoteEdit changeCase(std::wstring_view text, size_t from, size_t to, bool upper) {
    to = std::min(to, text.size());   // all selected, the box counts one more
    from = std::min(from, to);
    std::wstring s(text);   // all of it, so that a place in it is the same in `text`
    (upper ? CharUpperBuffW : CharLowerBuffW)(s.data() + from, DWORD(to - from));
    for (size_t at = 0; (at = text.find(L"%{lock:", at)) < to; ++at) {
        size_t end = text.find_first_of(L"}\r\n", at);
        if (end != text.npos && text[end] == L'}') std::copy(&text[at], &text[end], &s[at]);
    }
    return {from, to, s.substr(from, to - from)};
}

// Where the cell of a table that starts at `at` ends: at the next `mark` or line end. One in quotes may hold line ends,
// and commas between commas, and has two quotes for each of its own; but no tab, which can't be typed in Excel's cells:
// a quote with one behind it is one that stands for "the same", or one in the text over a table. Two of those, last in
// a line and first in the next, are no cell of a line end.
static size_t cellEnd(std::wstring_view text, size_t at, wchar_t mark) {
    const wchar_t ends[] = {mark, L'\r', 0};
    if (at < text.size() && text[at] == L'"' && text.substr(at, 4) != L"\"\r\"\t")
        for (size_t i = at + 1; (i = text.find_first_of(L"\"\t", i)) != text.npos && text[i] == L'"'; i += 2) {
            if (i + 1 == text.size() || wcschr(ends, text[i + 1])) return i + 1;
            if (text[i + 1] != L'"') break;
        }
    return std::min(text.find_first_of(ends, at), text.size());
}

namespace {
// A table in a note: the lines around the caret, or around what is selected in one line, up to an empty one; or the
// lines that a longer selection touches, whole with the line ends that their cells in quotes hold.
struct NoteTable {
    size_t from = 0, to = 0;      // its place
    size_t line = 0;              // where the line with the caret starts
    size_t caret = 0;             // where what is selected starts
    size_t first = 0, last = 0;   // the columns meant, if any: not with several lines selected, or all of one's cells
    bool columns = false;
    wchar_t mark = 0;             // what parts its cells: tabs, or commas where it has none; 0: it has neither
};
}  // namespace

static NoteTable tableAt(std::wstring_view text, size_t from, size_t to) {
    to = std::min(to, text.size());
    from = std::min(from, to);
    const size_t last = touchedLines(text, from, to).to;
    if (from < to && wcschr(L"\t,\r", text[to - 1])) --to;   // selected with a cell, what parts it from the next
    const bool several = text.substr(from, to - from).find(L'\r') != text.npos;
    NoteTable t;
    if (several) t.from = t.line = tableAt(text, from, from).line;
    size_t end = 0;
    wchar_t mark = 0;
    auto more = [&] { return end < text.size() && text[end] == mark; };   // another cell in its line
    // The table ends here: at an empty line, or the note's end or last line end, as Excel's tables have one.
    auto over = [&] {
        return several ? end >= last && !more() : text.substr(end, 2).find_first_not_of(L'\r') == text.npos;
    };
    auto partedBy = [&](wchar_t with) {
        mark = with;
        for (end = cellEnd(text, t.from, mark); !more() && !over();) end = cellEnd(text, end + 1, mark);
        return more();
    };
    bool parted = false;
    for (size_t at = t.from;; at = end + 1) {   // from the note's start, as a cell can hold an empty line too
        if (at == t.from) parted = partedBy(L'\t') || partedBy(L',');
        end = cellEnd(text, at, mark);
        if (at < from && from == end && from < to) ++from;   // only what is behind this cell is selected
        if (end >= from) break;
        t.first = more() ? t.first + 1 : 0;
        if (!t.first) t.line = end + 1;
        if (over()) t.from = end + 1;
    }
    t.last = t.first;
    for (; !several && end < to; end = cellEnd(text, end + 1, mark)) ++t.last;
    t.columns = !several && (t.first || more());
    while (!over()) end = cellEnd(text, end + 1, mark);
    t.to = end;
    t.caret = from;
    if (!several && text.substr(t.from, 1) == L"\r") {   // the empty line above: no part of it, and in none itself
        if (from == t.from) parted = false;
        ++t.from;
    }
    if (parted) t.mark = mark;
    return t;
}

static NoteEdit cutColumns(std::wstring_view text, size_t from, size_t to, LineCut cut) {
    const NoteTable t = tableAt(text, from, to);
    if (!t.columns) return {t.caret, t.caret, {}};
    const bool others = cut != LineCut::column;
    const size_t front = others ? t.first : t.first ? 0 : t.last + 1;   // the first column left
    NoteEdit s{t.from, t.to, {}};
    for (size_t at = t.from, column = 0, end;; at = end + 1) {
        end = cellEnd(text, at, t.mark);
        const bool more = end < t.to && text[end] == t.mark;
        if (at <= t.caret) s.at = t.from + s.text.size();
        if (!column) ++s.lines;
        const bool title = !column && !more && cut != LineCut::allButColumn;   // a line of one cell stays
        if (title || (column >= t.first && column <= t.last) == others) {
            if (column > front) s.text += t.mark;
            s.text += text.substr(at, end - at);
        }
        if (end == t.to) return s;
        column = more ? column + 1 : 0;
        if (!column) s.text += L'\r';
    }
}

// What a cell holds: without the quotes around it, and with one for each two in it.
static std::wstring cellText(std::wstring_view cell) {
    std::wstring s;
    for (size_t i = 1; i < cell.size() && cell[0] == L'"'; ++i) {
        if (cell[i] == L'"') {
            if (i + 1 == cell.size()) return s;
            if (cell[++i] != L'"') break;   // one alone: they are not around it
        }
        s += cell[i];
    }
    return std::wstring(cell);
}

// The value of a cell that is a number as Excel shows one: 1,068, -9.50 or (9.50), 50%, with a currency's sign before
// it, as in NT$-5 or $(5.00), or behind it, and "-" or "$-" for 0.
static std::optional<double> numberIn(std::wstring_view s) {
    double value = 0, unit = 1;
    // A currency's: the dollar's, the pound's, the yen's, or one of Unicode's own block for them, such as the euro's.
    auto sign = [](wchar_t c) { return wcschr(L"$\u00A3\u00A5\uFFE5", c) || (c >= 0x20A0 && c <= 0x20CF); };
    for (; !s.empty() && (wcschr(L" \u00A0\u3000)%", s.back()) || sign(s.back())); s.remove_suffix(1))
        if (s.back() == L'%') unit = 100;
    int minus = 0;   // its minus signs, an opening bracket for two
    while (!s.empty()) {
        const size_t dollar = s.substr(0, 3).find(L'$');
        const bool letters = dollar && dollar < 3 && std::min(s[0], s[dollar - 1]) >= L'A' &&   // S$, NT$
                             std::max(s[0], s[dollar - 1]) <= L'Z';
        if (!letters && !sign(s[0]) && !wcschr(L" \u00A0\u3000+-(", s[0])) break;
        minus += s[0] == L'(' ? 2 : s[0] == L'-';
        s.remove_prefix(letters ? dollar + 1 : 1);
    }
    if (s == L"." || (s.empty() && minus != 1)) return std::nullopt;   // "-" is 0, but not "--" or "()"
    const size_t whole = std::min(s.find(L'.'), s.size());   // its digits before the point end there
    for (size_t i = 0; i < s.size(); ++i) {
        if (i == whole || (i && i < whole && s[i] == L',' && (whole - i) % 4 == 0)) continue;   // 1,068,000
        if (s[i] < L'0' || s[i] > L'9') return std::nullopt;
        value = value * 10 + (s[i] - L'0');
        if (i > whole) unit *= 10;
    }
    value /= minus ? -unit : unit;
    if (!(value < 1e15)) return std::nullopt;   // a double can lack its last digits: as text it goes by them all
    return value;
}

NoteEdit sortColumn(std::wstring_view text, size_t from, size_t to, bool descending, bool header) {
    const NoteTable t = tableAt(text, from, to);
    if (!t.columns) return {t.caret, t.caret, {}};
    NoteEdit s{t.from, t.to, {}};
    std::vector<NoteLine> lines;
    size_t caret = 0;   // the line it is in
    for (size_t at = t.from; at <= t.to;) {
        const size_t start = at;
        NoteLine line;
        size_t column = 0, end;
        for (;; ++column, at = end + 1) {
            end = cellEnd(text, at, t.mark);
            if (column <= t.first) line.cell = at - start;
            if (column == t.first) line.key = cellText(text.substr(at, end - at));
            if (end >= t.to || text[end] != t.mark) break;
        }
        at = end + 1;
        if (!column && lines.empty()) {   // a title over the table stays
            s.from = at;
            continue;
        }
        if (start <= t.caret) caret = lines.size();
        line.text = text.substr(start, end - start);
        line.number = numberIn(line.key);
        lines.push_back(std::move(line));
    }
    for (const NoteLine* line : sortedByKey(lines, header, descending)) {
        if (!caret--) s.at = s.from + s.text.size() + line->cell;   // where it was: in that line and column
        (s.text += line->text) += L'\r';
    }
    s.text.pop_back();
    return s;
}

NoteEdit moveColumns(std::wstring_view text, size_t from, size_t to, bool toEnd) {
    const NoteTable t = tableAt(text, from, to);
    if (!t.columns) return {t.caret, t.caret, {}};
    size_t width = 0, end;   // the most cells a line of it has
    for (size_t at = t.from, cells = 1; at <= t.to; at = end + 1) {
        end = cellEnd(text, at, t.mark);
        width = std::max(width, cells);
        cells = end < t.to && text[end] == t.mark ? cells + 1 : 1;
    }
    NoteEdit s{t.from, t.to, {}};
    std::wstring moved, others;   // a line's cells, the mark before each
    for (size_t at = t.from, start = at, cells = 0; at <= t.to; at = end + 1) {
        end = cellEnd(text, at, t.mark);
        ((cells < t.first || cells > t.last ? others : moved) += t.mark) += text.substr(at, end - at);
        ++cells;
        if (end < t.to && text[end] == t.mark) continue;
        std::wstring &front = toEnd ? others : moved, &back = toEnd ? moved : others;
        if (cells > 1 && !back.empty())   // the cells it lacks before those behind are put in empty
            front.append(toEnd ? width - std::max(cells, t.last + 1)
                               : t.last + 1 - std::clamp(cells, t.first, t.last + 1), t.mark);
        if (start <= t.caret) s.at = t.from + s.text.size() + (toEnd ? front.size() : 0);
        s.text.append(front + back, 1) += L'\r';
        moved.clear();
        others.clear();
        cells = 0;
        start = end + 1;
    }
    s.text.pop_back();
    return s;
}

wchar_t tableMark(std::wstring_view text, size_t from, size_t to) { return tableAt(text, from, to).mark; }

NoteEdit swapMarks(std::wstring_view text, size_t from, size_t to) {
    const NoteTable t = tableAt(text, from, to);
    if (!t.mark) return {t.caret, t.caret, {}};
    const wchar_t mark = t.mark == L',' ? L'\t' : L',';
    NoteEdit s{t.from, t.to, {}};
    for (size_t at = t.from, end;; at = end + 1) {
        end = cellEnd(text, at, t.mark);
        const std::wstring cell = cellText(text.substr(at, end - at));
        // Any quote in it needs quotes around it in CSV. Between tabs only one that comes first does: pasted, Excel
        // would take that for the first of those, and all up to the next quote for the cell.
        const size_t quote = cell.find(L'"');
        const bool quotes = cell.find(mark) != cell.npos || cell.find(L'\r') != cell.npos ||
                            (mark == L',' ? quote != cell.npos : !quote);
        if (quotes) s.text += L'"';
        for (wchar_t c : cell) s.text.append(quotes && c == L'"' ? 2 : 1, c);
        if (quotes) s.text += L'"';
        if (end >= t.to) return s;
        s.text += text[end] == t.mark ? mark : L'\r';
    }
}

NoteEdit dropRepeats(std::wstring_view text, size_t from, size_t to) {
    NoteEdit s = touchedLines(text, from, to);
    if (s.from) s.from = tableAt(text, from, from).line;
    // A table's line, whole, with the line ends that its cells in quotes hold: to the farther of its two ends, as one
    // with tabs or one with commas, for a note can have both.
    auto lineEnd = [&](size_t at, wchar_t mark) {
        size_t end = cellEnd(text, at, mark);
        while (end < text.size() && text[end] == mark) end = cellEnd(text, end + 1, mark);
        return end;
    };
    std::set<std::wstring> seen;
    for (size_t at = s.from, end;; at = end + 1) {
        end = std::max(lineEnd(at, L'\t'), lineEnd(at, L','));
        const std::wstring_view line = text.substr(at, end - at);
        const size_t shown = line.find_last_not_of(kUnseen) + 1;
        if (!shown || seen.emplace(line.substr(0, shown)).second) (s.text += at > s.from ? L"\r" : L"") += line;
        else ++s.lines;
        if (end >= s.to) {
            s.to = end;
            return s;
        }
    }
}

// Whether `s` starts with what goes with the character before it: unseen, as behind many an emoji, a keycap's frame
// (U+20E3) or an emoji's skin colour (U+1F3FB on).
static bool hangs(const std::wstring& s) {
    return s[0] == 0x20E3 || (s[0] == 0xD83C && s[1] >= 0xDFFB) ||
           hasUnseen(s.substr(0, IS_SURROGATE_PAIR(s[0], s[1]) ? 2 : 1));
}

NoteEdit cutLines(std::wstring_view text, size_t from, size_t to, LineCut cut) {
    if (cut >= LineCut::column) return cutColumns(text, from, to, cut);
    const wchar_t* blanks = L" \t\u3000";
    NoteEdit s = touchedLines(text, from, to);
    for (size_t at = s.from; at <= s.to;) {
        std::wstring line(text.substr(at, std::min(text.find(L'\r', at), text.size()) - at));
        if (at > s.from) s.text += L'\r';
        if (from >= to && at <= from) s.at = s.text.size();   // nothing selected: the caret stays in its line
        at += line.size() + 1;
        size_t first = line.find_first_not_of(blanks), last = line.find_last_not_of(blanks);
        if (first == line.npos) {
            // Nothing but blanks, if that: it stays.
        } else if (cut == LineCut::firstWord) {   // with the blanks behind it
            line.erase(first, line.find_first_not_of(blanks, line.find_first_of(blanks, first)) - first);
        } else if (cut == LineCut::lastWord) {   // with those before it
            const size_t blank = line.find_last_of(blanks, last);
            line.erase(blank == line.npos ? 0 : line.find_last_not_of(blanks, blank) + 1);
        } else if (cut == LineCut::firstChar) {   // a blank too; none of a locked text, which would never open again
            // And what hangs on it: first in a line, the box would join that to the text before, and lose some of it.
            size_t size = 0;
            do size += IS_SURROGATE_PAIR(line[size], line[size + 1]) ? 2 : 1;
            while (hangs(line.substr(size, 2)));
            if (!lockedAt(line, 0, 1).second) line.erase(0, size);
        } else {   // with the blanks behind it, which can't be seen, a no-break space too, and what hangs on it
            for (;; --last) {
                if (last && IS_SURROGATE_PAIR(line[last - 1], line[last])) --last;
                if (!last || !(wcschr(L" \t\u3000\u00A0", line[last]) || hangs(line.substr(last, 2)))) break;
            }
            if (!lockedAt(line, last, last + 1).second) line.erase(last);
        }
        s.text += line;
    }
    return s;
}

bool windowsFileSystem(const std::wstring& name) {
    for (const wchar_t* own : {L"NTFS", L"ReFS", L"FAT", L"FAT32", L"exFAT", L"UDF", L"CDFS"})
        if (equalNoCase(name.c_str(), -1, own, -1)) return true;
    return false;
}

namespace {
// A program's name in lower case, without the folder and the .exe or .com: what it is known by ("pwsh").
std::wstring programName(const std::wstring& program) {
    std::wstring name = toLower(program.substr(program.find_last_of(L"\\/") + 1)), ext = extensionOf(name);
    if (ext == L".exe" || ext == L".com") name.resize(name.size() - 4);
    return name;
}

// A WSL distribution's own launcher ("ubuntu run ..."), which hands its arguments to bash, in a folder of its own.
bool distribution(const std::wstring& name) {
    // A file of another kind (ubuntu-sync.bat, ubuntu-notes.txt) is none; a version after a period may be one's.
    std::wstring ext = extensionOf(name);
    if (ext.find_first_not_of(L".0123456789") != ext.npos) return false;
    for (const wchar_t* own : {L"debian", L"kali", L"alpine", L"fedoraremix", L"pengwin", L"wlinux", L"wslg"})
        if (name == own) return true;
    for (const wchar_t* family : {L"ubuntu", L"opensuse", L"sles", L"oraclelinux"})
        if (name.starts_with(family)) return true;
    return false;
}

// One of cmd's own commands, which it never looks for as a program.
bool cmdCommand(const std::wstring& word) {
    std::wstring w = toLower(word);
    for (const wchar_t* own : {L"assoc", L"break", L"call", L"cd", L"chdir", L"cls", L"color", L"copy", L"date",
                               L"del", L"dir", L"echo", L"endlocal", L"erase", L"exit", L"for", L"ftype", L"goto",
                               L"if", L"md", L"mkdir", L"mklink", L"move", L"path", L"pause", L"popd", L"prompt",
                               L"pushd", L"rd", L"rem", L"ren", L"rename", L"rmdir", L"set", L"setlocal", L"shift",
                               L"start", L"time", L"title", L"type", L"ver", L"verify", L"vol"})
        if (w == own) return true;
    return false;
}

bool powerShell(const std::wstring& name) {
    return name == L"powershell" || name == L"pwsh" || name == L"pwsh-preview";
}

// The words of a line as cmd may start them: split at blanks, quotes and cmd's operators and separators
// (cd&&powershell, @bash, (start, for /f's ('certutil ...'), x=y), each up to a "/", where cmd ends a command's name
// (findstr/n, powershell/c). A false hit only makes a line stricter.
std::vector<std::wstring> lineWords(std::wstring_view line) {
    const wchar_t* apart = L" \t\"&|()<>;@^',=`";
    std::vector<std::wstring> words;
    for (size_t at = 0, from; (from = line.find_first_not_of(apart, at)) != line.npos;) {
        at = std::min(line.find_first_of(apart, from), line.size());
        std::wstring_view word = line.substr(from, at - from);
        words.emplace_back(word.substr(0, word.find(L'/')));
    }
    return words;
}
}  // namespace

bool leavesNetworkFolder(const std::wstring& program) {
    // A program's name only: not a web address or a document's, as typed (https://.../ubuntu, ubuntu.txt).
    if (program.find(L"://") != program.npos) return false;
    size_t slash = program.find_last_of(L"\\/");
    std::wstring name = toLower(program.substr(slash + 1)), ext = extensionOf(name);
    if (ext == L".bat" || ext == L".cmd") return true;
    if (ext == L".exe") name.resize(name.size() - 4);
    else if (ext.find_first_not_of(L".0123456789") != ext.npos) return false;   // a version may follow a period
    if (name == L"cmd" || name == L"gsudo" || name == L"wsl" || distribution(name)) return true;   // gsudo: cmd /c
    if (name != L"bash") return false;
    wchar_t sys[MAX_PATH] = {};   // WSL's bash is System32's; Git's takes a network folder as it is
    return slash != std::wstring::npos &&
           samePath(program, joinPath(std::wstring(sys, GetSystemDirectoryW(sys, MAX_PATH)), L"bash.exe"));
}

bool keepsWindowOpen(const std::wstring& line) {
    std::vector<std::wstring> words = commandLineWords(line);
    if (words.empty()) return false;
    std::wstring program = programName(words[0]);
    bool cmd = program == L"cmd", ps = powerShell(program);
    // cmd's first /c, /k or /r decides. PowerShell's -NoExit counts in any form it takes (-noe at least, after "-",
    // "--" or "/"), anywhere in the line: one in its command's own words (echo -noexit) too, which is rare.
    for (size_t i = 1; i < words.size() && (cmd || ps); ++i) {
        std::wstring w = toLower(words[i]);
        if (cmd) {
            if (w == L"/k") return true;
            if (w == L"/c" || w == L"/r" || !w.starts_with(L'/')) return false;
            continue;
        }
        size_t dashes = w.starts_with(L"--") ? 2 : w.starts_with(L'-') || w.starts_with(L'/') ? 1 : 0;
        if (dashes && w.size() >= dashes + 3 && std::wstring_view(L"noexit").starts_with(w.substr(dashes))) return true;
    }
    return false;
}

std::wstring cmdArguments(const std::wstring& args) {
    for (size_t at = 0; at < args.size() && args[at] == L'/';) {
        size_t end = std::min(args.find(L' ', at), args.size());
        std::wstring word = toLower(args.substr(at, end - at));
        at = end + 1;
        if (word != L"/c" && word != L"/k" && word != L"/r") continue;
        return at < args.size() && args[at] == L'"' ? args.substr(0, at) + L'"' + args.substr(at) + L'"' : args;
    }
    return args;
}

bool userStopped(const std::wstring& program, DWORD code, const std::wstring& line) {
    if (code == 0xC000013A) return true;   // STATUS_CONTROL_C_EXIT
    if (code != 255) return false;
    // 7-Zip's or ffmpeg's, also through a cmd or a batch file that started it and hands its code on (cmd /c 7zr ...);
    // through no other program (ssh host ffmpeg ...).
    std::wstring ext = extensionOf(program);
    std::vector<std::wstring> words;
    if (programName(program) == L"cmd" || ext == L".bat" || ext == L".cmd") words = lineWords(line);
    words.push_back(program);
    return std::any_of(words.begin(), words.end(), [](const std::wstring& word) {
        std::wstring name = programName(word);
        return name == L"7z" || name == L"7za" || name == L"7zr" || name == L"7zz" || name == L"ffmpeg" ||
               name == L"ffprobe" || name == L"ffplay";
    });
}

int shellOf(const std::wstring& program) {
    std::wstring name = programName(program), ext = extensionOf(name);
    // Those that hand their arguments, joined into one line, to a Unix shell: ssh's on the server, a WSL distribution's
    // ("ubuntu run"), the terminals' and launchers' that start bash (mintty, Git's, MSYS2's), conhost's to whichever it
    // runs.
    for (const wchar_t* unix : {L"bash", L"sh", L"zsh", L"fish", L"dash", L"ksh", L"csh", L"tcsh", L"nu", L"xonsh",
                                L"elvish", L"wsl", L"ssh", L"plink", L"conhost", L"mintty", L"git-bash", L"msys2",
                                L"ucrt64", L"mingw64", L"mingw32", L"clang64", L"clangarm64"})
        if (name == unix) return 3;
    if (name.starts_with(L"busybox") || distribution(name)) return 3;
    // Windows Terminal hands its line on as it is, and so may the launchers that start a program elevated (gsudo
    // through cmd /c): a cmd there would take a quoted name's quotes off.
    for (const wchar_t* launcher : {L"powershell", L"pwsh", L"pwsh-preview", L"wt", L"sudo", L"gsudo", L"runas",
                                    L"psexec", L"psexec64"})
        if (name == launcher) return 2;
    if (ext == L".ps1") return 2;
    return ext == L".bat" || ext == L".cmd" || name == L"cmd" ? 1 : 0;
}

namespace {

// How plain a value is to a shell (shellOf): 3 letters, digits and . _ - : alone, 2 with "\" among them too, 1 with
// blanks as well (a word with a blank gets quotes), 0 with more.
int plainness(const std::wstring& value) {
    int plain = 3;
    for (wchar_t c : value)
        plain = std::min(plain, IsCharAlphaNumericW(c) || wcschr(L"._-:", c) ? 3 : c == L'\\' ? 2 : c == L' ' ? 1 : 0);
    return plain;
}

// The drive, share or home folder that a command's word names all of ("E:\", "E:", "E:/*", "E:\x\..", "//srv/share"),
// or "".
std::wstring wholeOf(const std::wstring& word, const std::wstring& dir, const std::wstring& home) {
    // As Windows reads it: "/" is "\", and ".." and the periods at its end are gone. "E:." and "E:*.*" are of E:\ too.
    // A name alone (%n) is in the folder shown, where the line runs: the home folder selected, or "x\.." in E:\.
    std::wstring path = normalizePath(word);
    if (!isAbsolutePath(path)) path = normalizePath(joinPath(dir, word));
    if (leafName(path).find_first_of(L"*?") != std::wstring::npos) path = parentPath(path);   // "E:\*.txt": of E:\ itself
    // A drive is a letter: "3:" is none. A server alone ("\\srv") is no share.
    bool letter = path.size() < 2 || path[1] != L':' || (towupper(path[0]) >= L'A' && towupper(path[0]) <= L'Z');
    bool server = isUnc(path) && path.find(L'\\', 2) == std::wstring::npos;
    return letter && !server && isAbsolutePath(path) && (parentPath(path).empty() || samePath(path, home)) ? path : L"";
}

// The word as a program that reads its command line in the code page gets it, where a character becomes one of ASCII's
// there (a full-width E becomes E). The others stay as they are, so a value starts where it did.
std::wstring inCodePage(std::wstring word, UINT codePage) {
    for (wchar_t& c : word) {
        char to[8];
        BOOL none = FALSE;
        if (WideCharToMultiByte(codePage, 0, &c, 1, to, sizeof to, nullptr, &none) == 1 && !none && !(to[0] & 0x80))
            c = wchar_t(to[0]);
    }
    return word;
}

// The code at `at`, its letter: a percent sign and one of f F n N b e d p %, which no letter or digit follows, so that
// a %NAME% of Windows' that it doesn't have ("%NVM_HOME%") stays as it is; or "{" for a date's pattern, up to its "}".
// The letters mean what Linux file managers' do: freedesktop's and Thunar's %f %F %n %N %d, Midnight Commander's %b,
// Nemo's %e and %p. 0 for none.
wchar_t codeAt(std::wstring_view text, size_t at) {
    if (text[at] != L'%' || at + 1 >= text.size() || !text[at + 1] || !wcschr(L"fFnNbedp%{", text[at + 1])) return 0;
    wchar_t next = at + 2 < text.size() ? text[at + 2] : 0;
    return text[at + 1] == L'%' || text[at + 1] == L'{' || next >= 128 || !isalnum(next) ? text[at + 1] : 0;
}

// How far the code at `at` goes past its percent sign: to its letter, or to the "}" of a date's pattern (to the end of
// the text if it has none). "%%{...}" goes to its "}" too, if that comes before a blank or a quote, as it does in a
// pattern: all of it stays as typed, a percent sign and the braces, whose conversions ("%d") are no codes then. Ended
// by a blank, it would be one thing to the whole line and another to the word it starts.
size_t codeSize(std::wstring_view text, size_t at) {
    if (text[at + 1] == L'{') {
        size_t end = text.find(L'}', at);
        return (end == text.npos ? text.size() - 1 : end) - at;
    }
    size_t end = text.find_first_of(L"} \t\"", at + 2);
    bool kept = text[at + 1] == L'%' && at + 2 < text.size() && text[at + 2] == L'{' && end != text.npos &&
                text[end] == L'}';
    return kept ? end - at : 1;
}

// A date's pattern filled in with the moment `t`, in date's and strftime's own conversions ("%Y-%m-%d", as in date
// +%Y-%m-%d): %Y the year, %y its last two digits, %m the month, %d the day, %H the hour (00 to 23), %M the minute,
// %S the second, %F all of %Y-%m-%d; and - _ . between them as written, which keep it a plain name. %T, with its colons,
// can't be in a file name. Empty for an empty pattern or one with anything else.
std::wstring dateOf(std::wstring_view pattern, const SYSTEMTIME& t) {
    auto two = [](int n) { return std::wstring(n % 100 < 10 ? L"0" : L"") + digits(n % 100); };   // 2005: %y is 05
    std::wstring date;
    for (size_t at = 0; at < pattern.size(); ++at) {
        wchar_t c = pattern[at];
        wchar_t conv = c == L'%' && at + 1 < pattern.size() ? pattern[++at] : 0;
        if (std::wstring_view(L"-_.").find(c) != std::wstring_view::npos) date += c;
        else if (conv == L'Y') date += digits(t.wYear);
        else if (conv == L'F') date += digits(t.wYear) + L"-" + two(t.wMonth) + L"-" + two(t.wDay);
        else if (conv == L'y') date += two(t.wYear);
        else if (conv == L'm') date += two(t.wMonth);
        else if (conv == L'd') date += two(t.wDay);
        else if (conv == L'H') date += two(t.wHour);
        else if (conv == L'M') date += two(t.wMinute);
        else if (conv == L'S') date += two(t.wSecond);
        else return L"";
    }
    return date;
}

}  // namespace

Filled fillCodes(const std::wstring& typed, const std::wstring& dir, const std::vector<std::wstring>& names,
                 const std::wstring& home, UINT codePage, const SYSTEMTIME* now, const std::vector<bool>& folders,
                 const std::vector<std::wstring>* opened) {
    Filled f{{typed}};
    std::wstring_view line = trimmed(typed);
    SYSTEMTIME moment{};   // one for all the runs of the line
    if (now) moment = *now;
    else GetLocalTime(&moment);
    wchar_t first = 0, selected = 0;   // the first code that needs the folder shown, and the first that takes the selection
    bool any = false, each = false;    // any code; %f, %n or %b: a run for each selected item
    bool named = false;                // %p: the folder shown's name
    wchar_t all = 0;                   // %F or %N, which puts every selected item in one run
    for (size_t at = 0; at < line.size(); ++at)
        if (wchar_t code = codeAt(line, at)) {
            any = true;
            size_t size = codeSize(line, at);
            if (code == L'{' && f.error.empty()) {   // a date or a locked text: neither the folder nor the selection
                std::wstring_view pattern = line.substr(at + 2, size - 2);
                // A locked text is one word. With a blank in it, the words after it are read on their own below, a
                // code among them as a code, though all of it up to the "}" was passed over here.
                bool lock = pattern.starts_with(L"lock:");
                if (line[at + size] != L'}' || (lock && pattern.find_first_of(kBlanks) != pattern.npos))
                    f.error = L"%{ has no } to end it";
                else if (lock) f.locks.emplace_back(pattern);
                else if (dateOf(pattern, moment).empty())
                    f.error = L"%{" + std::wstring(pattern.substr(0, 60)) +
                              L"} is not a date: it takes %Y %y %m %d %H %M %S %F and - _ .";
            } else if (code != L'%' && code != L'{') {
                if (!first) first = code;
                if (code != L'd' && code != L'p' && !selected) selected = code;
                named = named || code == L'p';
                if ((code == L'F' || code == L'N') && !all) all = code;
            }
            each = each || code == L'f' || code == L'n' || code == L'b';
            at += size;   // "%%f" is "%f", a percent sign and a letter
        }
    // Each locked text is opened with a key that takes a while to make, on the window's thread (4.1).
    if (f.error.empty() && f.locks.size() > 4) f.error = L"A line takes at most 4 locked texts";
    if (!any || !f.error.empty()) return f;   // as typed, or a date's error
    // The folder shown's name, for %p: a drive's letter for its top folder; none for a volume shown as \\?\Volume{...}\,
    // which a tab holds without its last backslash.
    std::wstring folderName = isDriveRoot(dir)                                    ? dir.substr(0, 1)
                              : isVerbatim(dir) && verbatimRoot(dir) == dir.npos ? L""
                                                                                  : leafName(dir);
    if (first && dir.empty()) f.error = std::wstring(L"%") + first + L" needs a folder shown: open one first";
    else if (selected && names.empty())
        f.error = std::wstring(L"%") + selected + L" needs a selected item: select one in the list first";
    else if (named && folderName.empty()) f.error = L"%p: " + dir + L" has no name of its own; %d gives its path";
    if (!f.error.empty()) return f;
    // The folder shown as a code gives its path, or its name (photos.7z inside photos: 7zr a %p.7z %N; a share's own
    // name for \\server\share; a drive's letter for its top folder, whose name as shown, "USB (E:)", has a ":" that no
    // file name can). A selected item gives its path, its name relative to the folder shown (where the line runs), or
    // that name without its extension; %e the first one's in the list, whichever run it is, so that one archive can be
    // named after it, as Send to names a zip after one of them (7zr a %e.7z %N). A folder has no extension: "v1.2" stays
    // whole. A name is never taken for an option or a command: one that starts its word with anything but a letter, a
    // digit, "." or "_" gets ".\" in front ("-x", "+!cmd" to nvim, "@file" to gcc), and stays as it is inside a word
    // (bak_-x); for PowerShell one that starts its word as a number does (0x10 is 16, 1kb 1024, .5 a half), as
    // PowerShell would read it so.
    bool toPowerShell = false;   // the line starts PowerShell (set below, from its words)
    auto number = [&](const std::wstring& v) {
        bool digit = !v.empty() && v[0] >= L'0' && v[0] <= L'9';
        return toPowerShell && (digit || (v.size() > 1 && v[0] == L'.' && v[1] >= L'0' && v[1] <= L'9'));
    };
    auto value = [&](wchar_t code, size_t i, bool atStart) {
        if (code == L'd') return dir;
        if (code == L'e') i = 0;
        const std::wstring& item = code != L'p' ? names[i] : folderName;
        if (code == L'f' || code == L'F') return joinPath(dir, item);
        size_t stem = code == L'p' || (i < folders.size() && folders[i]) ? 0 : item.size() - wcslen(extPtr(item));
        std::wstring given = (code == L'b' || code == L'e') && stem ? item.substr(0, stem) : item;   // ".gitignore" whole
        bool plain = given.empty() || IsCharAlphaNumericW(given[0]) || given[0] == L'.' || given[0] == L'_';
        return plain || !atStart ? given : L".\\" + given;
    };
    // A value's checks: how plain it is to a shell, and whether an older program would get a character of it as another
    // (a full-width quote as a plain one: the word would end there). A quote itself, which only a server could put in a
    // name, would end it for every program. What a locked text holds is held to the same, and never shown.
    auto check = [&](const std::wstring& v, bool locked = false) {
        f.plain = std::min(f.plain, plainness(v));
        std::wstring shown = locked ? L"the locked text" : v.substr(0, 60), then = locked ? L"" : L": rename it first";
        if (f.error.empty() && v.find(L'"') != v.npos)
            f.error = L"A quote in " + shown + L" would end the word it is in" + then;
        if (f.error.empty() && !std::all_of(v.begin(), v.end(), [&](wchar_t c) { return fitsCodePage(c, codePage); }))
            f.error = L"An older program would get a character of " + shown + L" as another" + then;
    };
    // A shell or a launcher as the line's program may start what the line names after it (cmd /c powershell, sudo
    // cmd): another shell there would split a value at a blank again (runFilled). A wt, psexec or runas, there or as
    // the line's program, begins in a folder of its own (Windows Terminal in its profile's, psexec and runas in
    // System32), where a name is another file: nothing runs. What cmd or a launcher starts by a bare name it takes from
    // the folder shown first: runFilled looks there for each such word (not an option, a path, a value or one of cmd's
    // own commands, type and del), of any kind, as cmd tries python3.12.exe for python3.12 (takenFromFolder). Only a
    // shell starts them: to another program such a word is a word (findstr /i bash).
    bool inQuotes = line.starts_with(L'"');   // the program, as runFilled takes it
    size_t end = std::min(inQuotes ? line.find(L'"', 1) : line.find_first_of(kBlanks), line.size());
    std::wstring own = programName(std::wstring(line.substr(inQuotes, end - inQuotes)));
    auto launches = [](const std::wstring& program) {   // wt, psexec and runas too, but a line naming one runs nothing
        return program == L"cmd" || program == L"sudo" || program == L"gsudo" || program == L"conhost";
    };
    auto away = [](const std::wstring& program) {
        return program == L"wt" || program == L"psexec" || program == L"psexec64" || program == L"runas";
    };
    bool starting = shellOf(own) > 0, viaCmd = launches(own), cmd = own == L"cmd";
    toPowerShell = powerShell(own);
    std::wstring elsewhere = away(own) ? own : L"";
    std::vector<std::wstring> later = lineWords(line.substr(std::min(end + inQuotes, line.size())));
    for (const std::wstring& word : later) {
        if (!starting || word.find(L'%') != word.npos) continue;   // a value is never a program
        std::wstring called = programName(word);
        // The one that takes least, first of those alike: wsl in cmd /c powershell -c wsl, which takes no "\" either.
        if ((shellOf(called) >= 2 || called == L"cmd") &&
            (f.innerWord.empty() || shellOf(called) > std::max(2, shellOf(f.innerWord))))
            f.innerWord = called;
        viaCmd = viaCmd || launches(called);
        cmd = cmd || called == L"cmd";
        toPowerShell = toPowerShell || powerShell(called);
        if (away(called) && elsewhere.empty()) elsewhere = called;
    }
    if (!elsewhere.empty())
        f.error = elsewhere + L" starts in a folder of its own, where the names would be other files: use it without "
                              L"codes";
    for (const std::wstring& word : later) {
        bool bare = viaCmd && !word.empty() && !word.starts_with(L'-') && word.find_first_of(L"%\\:") == word.npos &&
                    word.find_first_not_of(L'.') != word.npos && !cmdCommand(word);
        if (bare) f.lookups.push_back(word);
    }
    // cmd reads its own options joined (/d/c), with the command right after (/cdir) and in quotes ("/c") too, where its
    // /c is found by nothing here: it would take a value's quotes off (cmd /d/c "a b.txt" runs a). Up to the /c, /k or
    // /r each is a word of its own, for a cmd started later in the line too, or nothing runs.
    bool options = false;   // within a cmd's own options
    for (size_t at = 0, from; cmd && f.error.empty() && (from = line.find_first_not_of(kBlanks, at)) != line.npos;) {
        at = std::min(line.find_first_of(kBlanks, from), line.size());
        std::wstring w = toLower(std::wstring(line.substr(from, at - from)));
        std::vector<std::wstring> parts = lineWords(w);
        options = options && w != L"/c" && w != L"/k" && w != L"/r" && (w.starts_with(L'/') || w.starts_with(L"\"/"));
        if (options && (w[0] == L'"' || w.find(L'/', 1) != w.npos || (w.size() > 2 && wcschr(L"ckr", w[1]))))
            f.error = L"In a line with codes, cmd's /c and /k stand alone: write cmd /d /c dir, not /d/c or /cdir";
        options = options || (!parts.empty() && programName(parts.back()) == L"cmd");
    }
    // Quotes typed right after cmd's /c or /k are cmd's to take off, as it does in a terminal: its values take no blank
    // then (runFilled), as more quotes would make it take others off. A quoted command there with a code and a blank in
    // it ("cmd /k \"certutil -hashfile %n SHA256\"") runs nothing: cmd runs a file of that whole name in its place
    // when there is one. Without the quotes it is the same command.
    for (size_t at = 0; cmd && f.error.empty() && (at = line.find(L'/', at)) != line.npos; ++at) {
        wchar_t c = at + 1 < line.size() ? wchar_t(towlower(line[at + 1])) : 0;
        size_t open = line.find_first_not_of(kBlanks, at + 2);
        if ((at && line[at - 1] != L' ' && line[at - 1] != L'\t') || (c != L'c' && c != L'k' && c != L'r') ||
            open == line.npos || line[open] != L'"')
            continue;
        std::wstring_view inside = line.substr(open + 1, line.find(L'"', open + 1) - open - 1);
        f.quoted = true;
        bool code = false;
        for (size_t k = 0; k < inside.size(); ++k)
            if (wchar_t found = codeAt(inside, k)) {
                code = code || found != L'%';
                k += codeSize(inside, k);
            }
        if (code && inside.find_first_of(kBlanks) != inside.npos)
            f.error = L"cmd could take a command in quotes for a file's name: take the quotes off";
    }
    f.runs.assign(each ? names.size() : 1, L"");
    for (size_t i = 0; i < f.runs.size() && f.error.empty(); ++i) {
        std::wstring& out = f.runs[i];
        size_t lock = 0;   // which of the line's locked texts comes next
        // The words as Windows takes them: up to a blank, or all that one pair of quotes holds. Quotes anywhere else
        // are refused: where a word then ends is not the same to every program, and a value could end up outside the
        // quotes it was put in. A backslash before a closing quote is the word's ("D:\"), doubled as it goes out.
        for (size_t at = 0; f.error.empty() && (at = line.find_first_not_of(kBlanks, at)) != line.npos;) {
            bool wrapped = line[at] == L'"';
            size_t from = at + wrapped;
            size_t to = wrapped ? line.find(L'"', from) : std::min(line.find_first_of(kBlanks, at), line.size());
            std::wstring_view inside = line.substr(from, to == line.npos ? 0 : to - from);
            at = to == line.npos ? to : to + wrapped;
            bool split = wrapped ? at < line.size() && !wcschr(kBlanks, line[at]) : inside.find(L'"') != inside.npos;
            if (to == line.npos || split) {
                f.error = L"In a line with codes, quotes go round a whole word";
                break;
            }
            std::wstring word;
            std::vector<size_t> starts{0};   // where a value starts in it: a word may name all of a drive from there
            bool quote = wrapped;            // what is typed stays as it is: only a value puts the word in quotes
            bool secret = false;             // a locked text is in it: it names what it names, never asked about
            if (out.empty()) {
                // The program, as typed: never a code's to name.
                for (size_t k = 0; k < inside.size(); ++k)
                    if (wchar_t code = codeAt(inside, k)) {
                        if (code != L'%') f.error = L"The program can't come from a code: write its name";
                        k += codeSize(inside, k);
                    }
                word = inside;
            } else if (!wrapped && (inside == L"%F" || inside == L"%N")) {
                // All the selected items, each a word of its own.
                for (size_t k = 0; k < names.size(); ++k) {
                    std::wstring v = value(inside[1], k, true);
                    if (number(v)) v = L".\\" + v;
                    check(v);
                    for (const std::wstring& w : {inCodePage(v, codePage), v})   // as an older program gets it too
                        if (f.whole.empty()) f.whole = wholeOf(w, dir, home);
                    (out += L" ") += v.find_first_of(kQuoteFor) != v.npos ? quoted(v) : v;
                }
                continue;
            } else {
                bool root = false;   // a folder that ends in "\" just went in: "%d\x" in E:\ is E:\x, one backslash
                for (size_t k = 0; k < inside.size(); ++k) {
                    wchar_t code = codeAt(inside, k);
                    if (!code) {
                        if (!root || inside[k] != L'\\') word += inside[k];
                        root = false;
                        continue;
                    }
                    size_t size = codeSize(inside, k);
                    // A date's pattern; or what "%%{...}" keeps as typed after its percent sign, the braces and all.
                    std::wstring_view pattern = code == L'{' ? inside.substr(k + 2, size - 2)
                                                : size > 1   ? inside.substr(k + 2, size - 1)
                                                             : L"";
                    k += size;
                    root = false;
                    if (code == L'%') {
                        (word += L'%') += pattern;
                    } else if (code == L'F' || code == L'N') {
                        f.error = std::wstring(L"%") + code + L" stands alone, as a word of its own";
                    } else {
                        // At a word's start, inside quotes too ("Get-FileHash %n"), or a parameter's (-Path:%n).
                        size_t token = word.find_last_of(L" \t(,;={") + 1;   // 0 if none
                        bool atStart = word.empty() || token == word.size() ||
                                       (word.back() == L':' && word[token] == L'-');
                        // What a locked text holds goes in as it was locked, with nothing in front: so PowerShell,
                        // which reads a word as a number or an option where it can, gets only one that starts with a
                        // letter. Not yet opened, *** stands for it; opened, it is read where its holder wipes it, as a
                        // copy of it here would stay behind.
                        bool locked = code == L'{' && pattern.starts_with(L"lock:");
                        bool held = locked && opened && lock < opened->size();
                        std::wstring made = locked         ? L"***"
                                            : code == L'{' ? dateOf(pattern, moment)
                                                           : value(code, i, atStart);
                        if (code != L'{' && atStart && number(made)) made = L".\\" + made;
                        const std::wstring& v = held ? (*opened)[lock] : made;
                        lock += locked;
                        secret = secret || locked;
                        check(v, locked);
                        if (held && toPowerShell && f.error.empty() && (v.empty() || !IsCharAlphaW(v[0])))
                            f.error = L"PowerShell gets a locked text only if it starts with a letter: start the "
                                      L"program directly, not through PowerShell";
                        starts.push_back(word.size());
                        // An opened text can hold what no name can: its word is in quotes unless it is plain, as a * or
                        // a ? in it, a ~ or an @ at its start would be read by a Cygwin program as kQuoteFor's are.
                        quote = quote || (held ? plainness(v) < 2 : v.find_first_of(kQuoteFor) != v.npos);
                        word += v;
                        root = !locked && v.ends_with(L'\\');   // after a locked text, what is typed stays whole
                    }
                }
                std::wstring older = inCodePage(word, codePage);   // as an older program gets it, and that first
                for (const std::wstring* w : {&older, &word})
                    for (size_t start : starts)
                        if (f.whole.empty() && starts.size() > 1 && !secret)
                            f.whole = wholeOf(w->substr(start), dir, home);
            }
            (out += out.empty() ? L"" : L" ") += quote ? quoted(word) : word;
        }
        if (out.size() > 32000)   // Windows' limit is 32,767: the code that made it so, if one did, and the way round it
            f.error = all ? L"Too long for Windows: %" + std::wstring(1, all) +
                                L" has too many items; select their folder instead"
                          : L"Too long for Windows: select fewer items";
    }
    if (!f.error.empty()) f.runs = {typed};
    f.used = f.error.empty();
    f.items = f.used && selected;
    return f;
}

// ---------------------------------------------------------------- reading a folder

std::vector<std::wstring> driveRoots() {
    std::vector<std::wstring> roots;
    DWORD mask = GetLogicalDrives();
    for (int i = 0; i < 26; ++i)
        if (mask & (1u << i)) roots.push_back(std::wstring(1, wchar_t(L'A' + i)) + L":\\");
    return roots;
}

namespace {
struct FindCloser {
    void operator()(HANDLE h) const { FindClose(h); }
};

void listDrives(Listing& r) {
    for (std::wstring& root : driveRoots()) {
        Item it;
        it.name = std::move(root);
        it.attrs = FILE_ATTRIBUTE_DIRECTORY;
        std::wstring type;
        if (auto sfi = fileInfo(it.name, 0, SHGFI_DISPLAYNAME | SHGFI_TYPENAME | SHGFI_SYSICONINDEX | SHGFI_SMALLICON)) {
            if (sfi->szDisplayName[0]) it.label = std::make_shared<const std::wstring>(sfi->szDisplayName);
            type = sfi->szTypeName;
            it.icon = sfi->iIcon;
        }
        ULARGE_INTEGER freeBytes{}, total{};
        // Free bytes available to the caller (respecting a quota), as Explorer shows.
        if (GetDiskFreeSpaceExW(it.name.c_str(), &freeBytes, &total, nullptr))
            type += L"  \u00b7  " + byteSize(freeBytes.QuadPart) + L" free of " + byteSize(total.QuadPart);
        if (!type.empty()) it.type = std::make_shared<const std::wstring>(std::move(type));
        r.items.push_back(std::move(it));
    }
}
}  // namespace

Listing listFolder(const std::wstring& path, bool showHidden, const std::function<bool()>& stop, size_t most) {
    Listing r;
    r.path = path;
    if (path.empty()) {
        listDrives(r);
        return r;
    }
    r.written = folderWritten(path);   // before the read: a change during it then shows as a newer time
    const std::wstring named = asNamed(path);
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileExW(joinPath(named, L"*").c_str(), FindExInfoBasic, &fd,
                                FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (h == INVALID_HANDLE_VALUE) {
        r.error = GetLastError();
        // An empty drive root has no "." entry, so "not found" just means empty.
        if (r.error == ERROR_FILE_NOT_FOUND && isDirectory(named)) r.error = 0;
        DWORD attrs = r.error ? GetFileAttributesW(named.c_str()) : INVALID_FILE_ATTRIBUTES;
        r.isFile = attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY);
        return r;
    }
    std::unique_ptr<std::remove_pointer_t<HANDLE>, FindCloser> owned(h);   // closed on every return below
    size_t seen = 0;
    do {
        if (stop && ++seen % 256 == 0 && stop()) return Listing{path, {}, ERROR_OPERATION_ABORTED};
        const wchar_t* n = fd.cFileName;
        if (n[0] == L'.' && (n[1] == 0 || (n[1] == L'.' && n[2] == 0))) continue;
        if (!showHidden && (fd.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN)) continue;
        Item it;
        it.name = n;
        it.attrs = fd.dwFileAttributes;
        it.modified = fd.ftLastWriteTime;
        it.size = (uint64_t(fd.nFileSizeHigh) << 32) | fd.nFileSizeLow;
        r.items.push_back(std::move(it));
        if (r.items.size() > most) return Listing{path, {}, ERROR_NOT_ENOUGH_MEMORY};
    } while (FindNextFileW(h, &fd));
    DWORD end = GetLastError();   // ERROR_NO_MORE_FILES, or why the read broke off (e.g. the network went)
    if (end != ERROR_NO_MORE_FILES) return Listing{path, {}, end};   // never half a folder as all of it
    // Grown by doubling, the vector has room for up to twice its items, kept while the folder is shown: 0.7 MB for
    // 10,000. Moving them to a block their size takes well under a millisecond.
    r.items.shrink_to_fit();
    return r;
}

Listing listTabFolder(const std::wstring& path, bool showHidden, const std::function<bool()>& stop) {
    Listing read = listFolder(path, showHidden, stop);
    if (!read.isFile || parentPath(path).empty()) return read;
    Listing folder = listFolder(parentPath(path), showHidden, stop);
    folder.file = leafName(path);
    return folder;
}

FILETIME folderWritten(const std::wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA data{};
    GetFileAttributesExW(asNamed(path).c_str(), GetFileExInfoStandard, &data);   // leaves the zeros if it fails
    return data.ftLastWriteTime;
}

// ---------------------------------------------------------------- the list after a delete

int rowAfterDeleting(const std::vector<int>& rows, int count) {
    if (rows.empty()) return -1;
    int next = rows.front();
    for (int row : rows) {   // past the block of selected rows that starts at the first one
        if (row != next) break;
        ++next;
    }
    return next < count ? next : rows.front() - 1;   // nothing after them: the one before, or -1
}

// ---------------------------------------------------------------- text

std::optional<SHFILEINFOW> fileInfo(const std::wstring& path, DWORD attrs, UINT flags) {
    SHFILEINFOW sfi{};
    if (!SHGetFileInfoW(path.c_str(), attrs, &sfi, sizeof sfi, flags)) return std::nullopt;
    return sfi;
}

std::string toUtf8(const std::wstring& text) {
    int n = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), int(text.size()), nullptr, 0, nullptr, nullptr);
    std::string utf8(size_t(std::max(n, 0)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), int(text.size()), utf8.data(), n, nullptr, nullptr);
    return utf8;
}

std::wstring pairedOnly(std::wstring text) {
    for (size_t i = 0; i < text.size(); ++i)
        if (IS_HIGH_SURROGATE(text[i]) && i + 1 < text.size() && IS_LOW_SURROGATE(text[i + 1])) ++i;   // a pair stays
        else if (text[i] >= 0xD800 && text[i] <= 0xDFFF) text[i] = L'?';
    return text;
}

std::wstring toLower(std::wstring s) {
    if (!s.empty()) CharLowerBuffW(s.data(), DWORD(s.size()));
    return s;
}

std::wstring extensionOf(const std::wstring& name) {
    return toLower(extPtr(name));
}

bool isShortcut(const std::wstring& name) {
    std::wstring ext = extensionOf(name);
    return ext == L".lnk" || ext == L".url";
}

std::wstring formatSize(uint64_t bytes) {
    wchar_t buf[64];
    return StrFormatKBSizeW(static_cast<LONGLONG>(bytes), buf, 64) ? buf : L"";
}

std::wstring byteSize(uint64_t bytes) {
    wchar_t buf[64];
    return StrFormatByteSizeW(static_cast<LONGLONG>(bytes), buf, 64) ? buf : L"";
}

std::wstring formatTime(const FILETIME& ft) {
    if (ft.dwLowDateTime == 0 && ft.dwHighDateTime == 0) return L"";
    SYSTEMTIME utc, local;
    if (!FileTimeToSystemTime(&ft, &utc) || !SystemTimeToTzSpecificLocalTime(nullptr, &utc, &local))
        return L"";
    wchar_t d[64] = {}, t[64] = {};
    GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, DATE_SHORTDATE, &local, nullptr, d, 64, nullptr);
    GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, &local, nullptr, t, 64);
    return std::wstring(d) + L"  " + t;
}

std::wstring errorText(DWORD error) {
    wchar_t buf[512] = {};
    FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, error, 0, buf, 512, nullptr);
    std::wstring s = buf;
    while (!s.empty() && (s.back() == L'\n' || s.back() == L'\r' || s.back() == L' ')) s.pop_back();
    return s.empty() ? L"Error " + digits(error) : s;
}

std::map<std::wstring, std::wstring> parseIniSection(std::wstring_view text) {
    std::map<std::wstring, std::wstring> values;
    for (size_t at = 0; at < text.size();) {
        size_t end = std::min(text.find(L'\0', at), text.size());
        std::wstring_view line = text.substr(at, end - at);
        at = end + 1;
        size_t eq = line.find(L'=');
        if (eq == line.npos) continue;
        std::wstring_view value = trimmed(line.substr(eq + 1));
        if (value.size() >= 2 && (value[0] == L'"' || value[0] == L'\'') && value.back() == value[0])
            value = value.substr(1, value.size() - 2);
        values.emplace(toLower(std::wstring(trimmed(line.substr(0, eq)))), value);
    }
    return values;
}

std::wstring iniText(std::string_view bytes) {
    UINT page = bytes.starts_with("\xEF\xBB\xBF") ? CP_UTF8 : CP_ACP;
    if (page == CP_UTF8) bytes.remove_prefix(3);
    int count = MultiByteToWideChar(page, 0, bytes.data(), int(bytes.size()), nullptr, 0);
    std::wstring text(size_t(std::max(count, 0)), L'\0');
    MultiByteToWideChar(page, 0, bytes.data(), int(bytes.size()), text.data(), count);
    return text;
}

bool readAll(HANDLE file, std::string& bytes) {
    LARGE_INTEGER size{};
    DWORD n = 0;
    bool fits = GetFileSizeEx(file, &size) && size.QuadPart < MAXLONG;
    bytes.assign(fits ? size_t(size.QuadPart) : 0, '\0');
    bool read = fits && SetFilePointer(file, 0, nullptr, FILE_BEGIN) == 0 &&
                ReadFile(file, bytes.data(), DWORD(bytes.size()), &n, nullptr) && n == bytes.size();
    bytes.resize(n);
    return read;
}

// ---------------------------------------------------------------- drops

DWORD dropKeys(DWORD keys, DWORD allowed) {
    DWORD deliberate = MK_RBUTTON | MK_SHIFT | MK_CONTROL | MK_ALT;   // a key or button that says what to do
    bool plain = (keys & MK_LBUTTON) && !(keys & deliberate);
    return plain && (allowed & DROPEFFECT_MOVE) ? (keys & ~DWORD(MK_LBUTTON)) | MK_RBUTTON : keys;
}

std::optional<DropBack> dropBack(const std::wstring& dir, const std::vector<std::wstring>& dragged) {
    for (const std::wstring& path : dragged) {
        if (path.empty()) continue;   // This PC carries nothing a folder holds
        if (samePath(dir, parentPath(path))) return DropBack::source;
        if (samePath(dir, path) || !childToward(path, dir).empty()) return DropBack::itself;
    }
    return std::nullopt;
}
