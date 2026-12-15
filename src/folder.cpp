// Paths, folder reading, sorting and filtering (folder.h): the part with no UI, which the unit tests cover.
#include "folder.h"

#include <tlhelp32.h>

#include <algorithm>
#include <numeric>
#include <unordered_map>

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

// Pointer to the extension inside name (".txt"), or to the terminating zero. As Windows finds one: none with a blank or
// a backslash after its period ("Mr. Smith"), or a program's name typed so would pass for a document (5.3).
const wchar_t* extPtr(const std::wstring& name) {
    size_t dot = name.find_last_of(L'.');
    bool none = dot == std::wstring::npos || name.find_first_of(L" \\", dot) != std::wstring::npos;
    return name.c_str() + (none ? name.size() : dot);
}

}  // namespace

std::wstring_view trimmed(std::wstring_view s, const wchar_t* blanks) {
    size_t from = s.find_first_not_of(blanks);
    return from == s.npos ? std::wstring_view() : s.substr(from, s.find_last_not_of(blanks) - from + 1);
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
    p = std::wstring(trimmed(p, L" \t\""));   // blanks and quotes round it go
    if (p.empty() || equalNoCase(p.c_str(), -1, L"This PC", -1)) return L"";
    std::replace(p.begin(), p.end(), L'/', L'\\');
    p = plainPath(p);
    // "D:" is "D:\", and "D:work" is "D:\work": from the drive's root, as Explorer takes "D:". Windows would go from a
    // folder it keeps for each drive (on C:, Qoqdir's working folder, System32), and "D:work" would run as a command.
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

std::wstring asNamed(const std::wstring& path) {
    if (isVerbatim(path) || !losesNameEnd(path)) return path;
    return isUnc(path) ? L"\\\\?\\UNC\\" + path.substr(2) : L"\\\\?\\" + path;
}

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

SortedLines sortLines(std::wstring_view text, size_t from, size_t to, bool descending) {
    to = std::min(to, text.size());
    SortedLines s{0, text.size(), {}};
    if (from < to) {   // whole lines, from the first one touched; one that the selection only reaches the start of is left
        s.from = from ? text.rfind(L'\r', from - 1) + 1 : 0;   // npos + 1: the first line
        s.to = text[to - 1] == L'\r' ? to - 1 : std::min(text.find(L'\r', to), text.size());
    }
    std::vector<std::wstring> lines;   // each ends in a zero, as StrCmpLogicalW takes them
    for (size_t at = s.from, end; at <= s.to; at = end + 1) {
        end = std::min(text.find(L'\r', at), s.to);
        lines.emplace_back(text.substr(at, end - at));
    }
    std::stable_sort(lines.begin(), lines.end(), [descending](const std::wstring& a, const std::wstring& b) {
        bool blankA = trimmed(a).empty(), blankB = trimmed(b).empty();
        if (blankA || blankB) return !blankA && blankB;
        int order = StrCmpLogicalW(a.c_str(), b.c_str());
        return descending ? order > 0 : order < 0;
    });
    for (size_t i = 0; i < lines.size(); ++i) (s.text += i ? L"\r" : L"") += lines[i];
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

// Whether quoted text is a path alone, a program's or a file's name ("D:\my tools\x.bat", "%d\my tool.py"), not a
// command with more inside the quotes ("C:\tools\hash.bat %n"): it starts as a path and ends in a kind of file, or
// has no blank after its last backslash.
bool pathAlone(std::wstring_view inside) {
    bool path = (inside.size() > 2 && inside[1] == L':' && inside[2] == L'\\') || inside.starts_with(L"\\\\") ||
                inside.starts_with(L"%d") || inside.starts_with(L"%f");
    // A command has more after its program: a word starting as an option, a code or an operator (ffmpeg -i %n, prep &
    // certutil), or anything after a program's name (sync.bat D:\x). Not a name's own "&" or code (R&D, my files\%n).
    for (size_t blank = inside.find_first_of(L" \t"); path && blank != inside.npos;
         blank = inside.find_first_of(L" \t", blank + 1)) {
        size_t next = inside.find_first_not_of(L" \t", blank);
        if (next == inside.npos) break;
        size_t slash = inside.find_last_of(L'\\', blank), from = slash == inside.npos ? 0 : slash + 1;
        std::wstring kind = extensionOf(std::wstring(inside.substr(from, blank - from)));
        bool program = false;   // a program's or a script's name (convert.py settings.ini)
        for (const wchar_t* runs : {L".exe", L".com", L".bat", L".cmd", L".ps1", L".py", L".vbs", L".js", L".wsf", L".msc"})
            program = program || kind == runs;
        bool lone = next + 1 == inside.size() || inside[next + 1] == L' ' || inside[next + 1] == L'\t';
        if ((wcschr(L"-/%&|<>", inside[next]) && !(inside[next] == L'-' && lone)) || program) return false;
    }
    std::wstring_view last = inside.substr(std::min(inside.find_last_of(L'\\') + 1, inside.size()));
    return path && (!extensionOf(std::wstring(inside)).empty() || last.find_first_of(L" \t") == last.npos);
}

// A line's words: up to a blank, or all one pair of quotes holds if it is the program or a path alone
// ("C:\Program Files\Git\bin\bash.exe", "D:\cmd tools\list.txt"); other quoted text is taken apart ("cmd /c
// \"powershell ...\"", "C:\tools\prep.bat & certutil ..."): what programs it may name.
std::vector<std::wstring> lineWords(std::wstring_view line) {
    std::vector<std::wstring> words;
    for (size_t at = 0; (at = line.find_first_not_of(L" \t", at)) != line.npos;) {
        if (line[at] == L'"') {
            size_t end = std::min(line.find(L'"', at + 1), line.size());
            std::wstring_view inside = line.substr(at + 1, end - at - 1);
            if (pathAlone(inside) || words.empty()) words.emplace_back(inside);
            else
                for (std::wstring& word : lineWords(inside)) words.push_back(std::move(word));
            at = end + 1;
        } else {
            size_t end = std::min(line.find_first_of(L" \t\"", at), line.size());
            words.emplace_back(line.substr(at, end - at));
            at = end;
        }
    }
    return words;
}

// A PowerShell switch that takes the word after it ("-ExecutionPolicy Bypass"), in the forms it takes, lower case.
bool psValueSwitch(std::wstring_view name) {
    for (const wchar_t* full : {L"executionpolicy", L"windowstyle", L"version", L"inputformat", L"outputformat",
                                L"configurationname", L"configurationfile", L"workingdirectory", L"settingsfile",
                                L"custompipename", L"psconsolefile"})
        if (name.size() >= 2 && std::wstring_view(full).starts_with(name)) return true;
    return name == L"ep" || name == L"w" || name == L"v" || name == L"if" || name == L"of" || name == L"o" ||
           name == L"wd";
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

// What a program in a line may start: cmd its command, a launcher its program, PowerShell its command.
enum class Starter { none, cmd, launcher, powershell };
Starter starterOf(const std::wstring& word) {
    std::wstring name = programName(word);
    if (name == L"cmd") return Starter::cmd;
    if (name == L"powershell" || name == L"pwsh" || name == L"pwsh-preview") return Starter::powershell;
    for (const wchar_t* launcher : {L"wt", L"sudo", L"gsudo", L"runas", L"psexec", L"psexec64", L"conhost"})
        if (name == launcher) return Starter::launcher;
    return Starter::none;
}

// A line's words, split at cmd's operators and separators too (SHA256|findstr, &&powershell, @bash, (start, for /f's
// ('certutil ...'), x=y): any of them may be a program the line's shell or launcher starts, there or through start and
// call.
std::vector<std::wstring> allWords(std::wstring_view line) {
    std::vector<std::wstring> words;
    for (const std::wstring& word : lineWords(line))
        for (size_t at = 0, end; at <= word.size(); at = end + 1) {
            // The program and a quoted path are names, their parentheses their own (C:\Program Files (x86)\...).
            bool whole = words.empty() || word.find_first_of(L" \t") != word.npos;
            end = std::min(word.find_first_of(whole ? L"" : L"&|()<>;@^',=`", at), word.size());
            if (end > at) words.push_back(word.substr(at, end - at));
        }
    return words;
}

// Whether a word may name a program: no option, value or "." (wt -d .); a path only with a program's kind or as a
// shell's own name (C:\Program Files\Git\bin\bash; D:\ISO\Ubuntu is a folder).
bool programWord(const std::wstring& word) {
    if (word.empty() || word.starts_with(L'-') || word.starts_with(L'/') || word.find(L'%') != word.npos ||
        word.find_first_not_of(L'.') == word.npos)
        return false;
    std::wstring ext = extensionOf(word), name = programName(word);
    bool kind = ext == L".exe" || ext == L".com" || ext == L".bat" || ext == L".cmd" || ext == L".ps1";
    if (word.find_first_of(L"\\/:") == word.npos) return ext.empty() || kind;   // ubuntu-backup.7z is a file
    return kind || (ext.empty() && (name == L"bash" || name == L"sh" || name == L"wsl" || name == L"cmd" ||
                                    name == L"powershell" || name == L"pwsh"));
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
    bool cmd = program == L"cmd", ps = starterOf(program) == Starter::powershell;
    // Their own switches only, before the command: cmd's first /c, /k or /r decides; PowerShell's -NoExit counts in any
    // form it takes (-noe at least, after "-", "--" or "/") before its -Command, -File or -EncodedCommand, or a word that
    // is no switch's value: the command or script itself, which -Command or -File is taken for.
    bool value = false;   // the word before was a switch that takes this one ("-ExecutionPolicy Bypass")
    for (size_t i = 1; i < words.size() && (cmd || ps); ++i) {
        std::wstring w = toLower(words[i]);
        if (cmd) {
            if (w == L"/k") return true;
            if (w == L"/c" || w == L"/r" || !w.starts_with(L'/')) return false;
            continue;
        }
        size_t dashes = w.starts_with(L"--") ? 2 : w.starts_with(L'-') || w.starts_with(L'/') ? 1 : 0;
        std::wstring_view name = std::wstring_view(w).substr(dashes);
        if (!dashes || name.empty()) {
            if (!std::exchange(value, false)) return false;
            continue;
        }
        if (name.size() >= 3 && std::wstring_view(L"noexit").starts_with(name)) return true;
        if (std::wstring_view(L"command").starts_with(name) || std::wstring_view(L"file").starts_with(name) ||
            name == L"e" || name == L"ec" || (name.size() >= 2 && std::wstring_view(L"encodedcommand").starts_with(name)))
            return false;
        value = psValueSwitch(name);
    }
    return false;
}

// Only a shell or a launcher starts what its line names after it; to another program such a word is a word (findstr
// /i bash, robocopy %d D:\backup\wsl).
int plainNeeded(const std::wstring& program, int inner) {
    int shell = shellOf(program);
    return shell ? std::max(shell, inner) : 0;
}

bool lineLeaves(const std::wstring& program, const Filled& fill) {
    return leavesNetworkFolder(program) || (shellOf(program) && fill.leaves);
}

bool namesProgram(const std::wstring& line, const std::vector<std::wstring>& names) {
    // By letters and digits alone, as Store launchers are named after their distributions (ubuntu2204 for
    // Ubuntu-22.04), or as the start of one's name for a launcher's own name (kali for kali-linux).
    auto key = [](const std::wstring& text) {
        std::wstring k;
        for (wchar_t c : text)
            if (IsCharAlphaNumericW(c)) k += c;
        return toLower(k);
    };
    std::vector<std::wstring> words = allWords(line);
    return std::any_of(words.begin(), words.end(), [&](const std::wstring& word) {
        if (word.find(L'%') != word.npos || word.starts_with(L'-') || word.starts_with(L'/')) return false;
        // A path names a launcher only as its .exe: D:\VMs\Ubuntu is a folder.
        if (word.find_first_of(L"\\/:") != word.npos && extensionOf(word) != L".exe") return false;
        std::wstring name = programName(word), typed = key(name);
        return !typed.empty() && std::any_of(names.begin(), names.end(), [&](const std::wstring& registered) {
            std::wstring k = key(registered);
            return k == typed || (distribution(name) && k.starts_with(typed));
        });
    });
}

std::vector<std::wstring> quotedCommands(std::wstring_view line) {
    std::vector<std::wstring> texts;
    for (size_t at = 0; (at = line.find(L'/', at)) != line.npos; ++at) {
        bool start = at == 0 || line[at - 1] == L' ' || line[at - 1] == L'\t';
        wchar_t c = at + 1 < line.size() ? wchar_t(towlower(line[at + 1])) : 0;
        size_t open = line.find_first_not_of(L" \t", at + 2);
        if (!start || (c != L'c' && c != L'k' && c != L'r') || at + 2 >= line.size() || !wcschr(L" \t", line[at + 2]) ||
            open == line.npos || line[open] != L'"')
            continue;
        size_t close = line.find(L'"', open + 1);
        std::wstring_view text = line.substr(open + 1, (close == line.npos ? line.size() : close) - open - 1);
        if (text.find_first_of(L" \t") != text.npos && text.find_first_of(L"&<>()@^|") == text.npos)
            texts.emplace_back(text);
    }
    return texts;
}

std::wstring cmdArguments(const std::wstring& args, bool phrase) {
    // A quoted command ("cmd /k \"certutil ... a.txt\"") is the user's: its quotes are for cmd to take off.
    for (size_t at = 0; at < args.size() && args[at] == L'/' && !phrase;) {
        size_t end = std::min(args.find(L' ', at), args.size());
        std::wstring word = toLower(args.substr(at, end - at));
        at = end + 1;
        if (word != L"/c" && word != L"/k" && word != L"/r") continue;
        if (at >= args.size() || args[at] != L'"') return args;
        size_t close = std::min(args.find(L'"', at + 1), args.size());
        if (cmdCommand(args.substr(at + 1, close - at - 1))) return args;   // "dir": cmd's own, which it takes off itself
        return args.substr(0, at) + L'"' + args.substr(at) + L'"';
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
    if (programName(program) == L"cmd" || ext == L".bat" || ext == L".cmd") words = allWords(line);
    words.push_back(program);
    return std::any_of(words.begin(), words.end(), [](const std::wstring& word) {
        std::wstring name = programName(word);
        return name == L"7z" || name == L"7za" || name == L"7zr" || name == L"7zz" || name == L"ffmpeg" ||
               name == L"ffprobe" || name == L"ffplay";
    });
}

bool startsElsewhere(const std::wstring& program, const std::wstring& args, const std::wstring& dir) {
    std::wstring name = programName(program);
    bool psexec = name == L"psexec" || name == L"psexec64";
    if (!psexec && name != L"runas" && name != L"wt") return false;
    std::vector<std::wstring> all = commandLineWords(L"x " + args);
    if (all.empty()) return true;   // not to be read: no telling
    // The folder shown: by its path, as "%d" in a line not yet filled in, or "." where the program reads it so (wt).
    auto here = [&](const std::wstring& to, bool dot) {
        return to == L"%d" || (dot && to == L".") || (!dir.empty() && !to.empty() && samePath(to, dir));
    };
    // In System32, but psexec with -w and the folder shown, and runas with /env, which keeps the folder.
    if (name == L"runas")
        return std::none_of(all.begin() + 1, all.end(), [](const std::wstring& w) { return toLower(w) == L"/env"; });
    if (psexec) {   // its own options come before the program it starts: a -w after that is the program's
        for (size_t i = 1; i < all.size(); ++i) {
            std::wstring w = toLower(all[i]);
            if (w.starts_with(L"\\\\")) continue;   // the computer
            if (!w.starts_with(L'-')) break;
            if (w == L"-w") return i + 1 >= all.size() || !here(all[i + 1], false);
            bool session = w == L"-i" && i + 1 < all.size() && !all[i + 1].empty() &&
                           all[i + 1].find_first_not_of(L"0123456789") == all[i + 1].npos;
            if (w == L"-u" || w == L"-p" || w == L"-n" || w == L"-r" || w == L"-a" || session) ++i;
        }
        return true;
    }
    // wt's parts end at each ";" of its own, also one glued to a word ("Ubuntu";), but "\;", which is the command's.
    std::vector<std::wstring> words;
    for (size_t i = 1; i < all.size(); ++i) {
        size_t from = 0;
        for (size_t at = all[i].find(L';'); at != all[i].npos; at = all[i].find(L';', at + 1)) {
            if (at > 0 && all[i][at - 1] == L'\\') continue;
            if (at > from) words.push_back(all[i].substr(from, at - from));
            words.emplace_back(L";");
            from = at + 1;
        }
        if (from < all[i].size()) words.push_back(all[i].substr(from));
    }
    // wt's own options come before the command line it starts, in each of its ";" parts (a tab or pane each): a -d
    // after that is the command's ("rm -d"). Its subcommands, and the options that take a value, are passed over.
    bool given = false, command = false;
    for (size_t i = 0; i < words.size(); ++i) {
        std::wstring w = toLower(words[i]);
        if (w == L";") {
            if (!given) return true;
            given = command = false;
        } else if (command) {
            continue;
        } else if (words[i].starts_with(L"-d") || w == L"--startingdirectory" || w.starts_with(L"--startingdirectory=")) {
            // To the folder shown: any other is elsewhere. The value may be joined to it ("-d.").
            std::wstring to = w.starts_with(L"--startingdirectory=") ? words[i].substr(20)
                              : words[i].size() > 2 && words[i].starts_with(L"-d") ? words[i].substr(2)
                              : ++i < words.size()                                ? words[i]
                                                                                  : L"";
            given = here(to, true);
            if (!given) return true;
        } else if (w.starts_with(L'-')) {
            for (const wchar_t* valued : {L"-w", L"--window", L"-p", L"--profile", L"--title", L"--tabcolor",
                                          L"--colorscheme", L"--pos", L"--size", L"-s", L"-t", L"--target"})
                if (w == valued) ++i;
        } else if (w == L"focus-tab" || w == L"ft" || w == L"move-focus" || w == L"mf" || w == L"move-pane" ||
                   w == L"mp" || w == L"swap-pane" || w == L"focus-pane" || w == L"fp") {
            given = command = true;   // a part that opens no tab or pane starts nothing
        } else {
            command = !(w == L"new-tab" || w == L"nt" || w == L"split-pane" || w == L"sp");
        }
    }
    return !given;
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
std::wstring wholeOf(const std::wstring& word, const std::wstring& home) {
    // As Windows reads it: "/" is "\", and ".." and the periods at its end are gone. "E:." and "E:*.*" are of E:\ too.
    std::wstring path = normalizePath(word);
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
                 const std::wstring& home, UINT codePage, const SYSTEMTIME* now, const std::vector<bool>& folders) {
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
            if (code == L'{' && f.error.empty()) {   // a date needs neither the folder nor the selection
                std::wstring_view pattern = line.substr(at + 2, size - 2);
                if (at + size == line.size() || line[at + size] != L'}') f.error = L"%{ has no } to end it";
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
    if (!any) return f;   // as typed
    std::wstring name = std::wstring(L"%") + first;
    if (!f.error.empty()) return f;
    // The folder shown's name, for %p: a drive's letter for its top folder; none for a volume shown as \\?\Volume{...}\,
    // which a tab holds without its last backslash.
    std::wstring folderName = isDriveRoot(dir)                                    ? dir.substr(0, 1)
                              : isVerbatim(dir) && verbatimRoot(dir) == dir.npos ? L""
                                                                                  : leafName(dir);
    if (first && dir.empty()) f.error = name + L" needs a folder shown: open one first";
    else if (selected && names.empty())
        f.error = std::wstring(L"%") + selected + L" needs a selected item: select one in the list first";
    else if (named && folderName.empty()) f.error = L"%p: " + dir + L" has no name of its own; %d gives its path";
    if (!f.error.empty()) return f;
    // The folder shown as a code gives its path, or its name (photos.7z inside photos: 7zr a %p.7z %N; a share's own
    // name for \\server\share; a drive's letter for its top folder, whose name as shown, "USB (E:)", has a ":" that no
    // file name can). A selected item gives its path, its name relative to the folder shown (where the line runs), or
    // that name without its extension; %e the first one's in the list, whichever run it is, so that one archive can be
    // named after it, as Send to names a zip after one of them (7zr a %e.7z %N). A folder has no extension: "v1.2" stays
    // whole. A name is never taken for an option or a command: one that starts with anything but a letter, a digit, "."
    // or "_" gets ".\" in front ("-x", "+!cmd" to nvim, "@file" to gcc); for PowerShell one that starts its word as a
    // number does (0x10 is 16, 1kb 1024, .5 a half), as PowerShell would read it so.
    bool toPowerShell = false;   // the line starts PowerShell (set below, from its words)
    auto number = [&](const std::wstring& v) {
        bool digit = !v.empty() && v[0] >= L'0' && v[0] <= L'9';
        return toPowerShell && !f.script && (digit || (v.size() > 1 && v[0] == L'.' && v[1] >= L'0' && v[1] <= L'9'));
    };
    auto value = [&](wchar_t code, size_t i) {
        if (code == L'd') return dir;
        if (code == L'e') i = 0;
        const std::wstring& item = code != L'p' ? names[i] : folderName;
        if (code == L'f' || code == L'F') return joinPath(dir, item);
        size_t stem = code == L'p' || (i < folders.size() && folders[i]) ? 0 : item.size() - wcslen(extPtr(item));
        std::wstring given = (code == L'b' || code == L'e') && stem ? item.substr(0, stem) : item;   // ".gitignore" whole
        bool plain = given.empty() || IsCharAlphaNumericW(given[0]) || given[0] == L'.' || given[0] == L'_';
        return plain ? given : L".\\" + given;
    };
    // A value's checks: how plain it is to a shell, and whether an older program would get a character of it as another
    // (a full-width quote as a plain one: the word would end there). A quote itself, which only a server could put in a
    // name, would end it for every program.
    auto check = [&](const std::wstring& v) {
        f.plain = std::min(f.plain, plainness(v));
        if (f.error.empty() && v.find(L'"') != v.npos)
            f.error = L"A quote in " + v.substr(0, 60) + L" would end the word it is in: rename it first";
        if (f.error.empty() && !std::all_of(v.begin(), v.end(), [&](wchar_t c) { return fitsCodePage(c, codePage); }))
            f.error = L"An older program would get a character of " + v.substr(0, 60) + L" as another: rename it first";
    };
    // A program that starts another (cmd /c powershell, wt bash, sudo cmd) hands it the values: how much of a shell the
    // programs it starts are, those named with no code in them (a value never counts), goes with its own (plainNeeded);
    // and whether one can't stay in a network folder (runFilled). A cmd started so gets no pair of quotes of Qoqdir's
    // (cmdArguments), so its values take no blank; a bash may be WSL's. What cmd or a launcher starts by a bare name it
    // looks for in the folder shown first: runFilled looks there too.
    std::vector<std::wstring> others = lineWords(line);
    std::vector<std::wstring> args = commandLineWords(std::wstring(line));   // "my script.ps1" is one, as pwsh gets it
    if (!args.empty() && starterOf(args[0]) == Starter::powershell)
        for (size_t k = 1; k < args.size(); ++k) {
            std::wstring w = toLower(args[k]);
            size_t dashes = w.starts_with(L"--") ? 2 : w.starts_with(L'-') || w.starts_with(L'/') ? 1 : 0;
            std::wstring_view option = std::wstring_view(w).substr(dashes);
            if (!dashes) {   // pwsh takes a first word of its own as -File's
                f.script = programName(args[0]) != L"powershell" && w.ends_with(L".ps1");
                break;
            }
            if (!option.empty() && std::wstring_view(L"file").starts_with(option)) {
                f.script = true;
                break;
            }
            if (!option.empty() && (std::wstring_view(L"command").starts_with(option) || option == L"e" || option == L"ec"))
                break;
            if (psValueSwitch(option)) ++k;
        }
    std::vector<std::wstring> words = allWords(line);
    Starter own = words.empty() ? Starter::none : starterOf(words[0]);
    bool viaCmd = own == Starter::cmd || own == Starter::launcher;   // which take a bare name from the folder first
    bool starting = !words.empty() && shellOf(words[0]) > 0;         // the line's program starts what it names
    toPowerShell = own == Starter::powershell;
    for (size_t k = 1; k < words.size(); ++k) {
        // A shell's name ends at "/", as cmd ends a command's (powershell/c), but in a path.
        std::wstring word = words[k];
        std::wstring head = word.find_first_of(L"\\:") == word.npos ? word.substr(0, word.find(L'/')) : word;
        if (head != word && shellOf(head) > 0) word = head;
        if (!programWord(word) || (f.script && extensionOf(word) == L".ps1")) continue;   // -File's script is no shell
        Starter starter = starterOf(word);   // started by the line's shell or launcher, if it has one (findstr /i cmd)
        viaCmd = viaCmd || (starting && (starter == Starter::cmd || starter == Starter::launcher));
        toPowerShell = toPowerShell || (starting && starter == Starter::powershell);
        std::wstring called = programName(word);
        bool bare = word.find_first_of(L"\\/:") == word.npos;   // a bash named so may be WSL's; Git's goes by its path
        // A WSL launcher's name counts here only when registered on the PC (namesProgram, on the worker): docker's
        // images are named so too (alpine, ubuntu).
        bool launcher = distribution(called);
        int level = std::max(launcher ? 0 : shellOf(word), called == L"cmd" ? 2 : 0);
        if (level > f.inner) f.innerWord = called;
        f.inner = std::max(f.inner, level);
        if (!f.leaves && ((!launcher && leavesNetworkFolder(word)) || (called == L"bash" && bare))) {
            f.leaves = true;
            f.leavesWord = called;
        }
        f.called.push_back(word);
        // A wt or a psexec it starts begins in a folder of its own unless given this one, as the line's own would.
        if (starting && f.elsewhere.empty() &&
            (called == L"wt" || called == L"psexec" || called == L"psexec64" || called == L"runas")) {
            // What follows it in the line as typed, wt's ";" parts and all.
            auto apart = [&](size_t at) {   // a word of its own there, not part of a path (D:\wt-old)
                size_t end = at + word.size();
                return (at == 0 || wcschr(L" \t\"&|()<>;@^'`,=", line[at - 1])) &&
                       (end == line.size() || wcschr(L" \t\"&|()<>;", line[end]));
            };
            size_t at = line.find(word);
            while (at != line.npos && !apart(at)) at = line.find(word, at + 1);
            std::wstring rest = at == line.npos ? L"" : std::wstring(line.substr(at + word.size()));
            if (rest.starts_with(L'"')) rest.erase(0, 1);   // the end of its quoted path
            if (startsElsewhere(word, rest, dir)) f.elsewhere = called;
        }
    }
    // Every bare word of a line through cmd or a launcher, as a program to look for in the folder shown before each run
    // (runFilled): not options, paths, values, or cmd's own commands (type, del); of any kind, as cmd tries
    // python3.12.exe for python3.12 (takenFromFolder).
    for (size_t k = 1; viaCmd && k < words.size(); ++k) {
        std::wstring head = words[k].substr(0, words[k].find(L'/'));   // cmd ends a command's name there (findstr/n)
        bool bare = !head.empty() && !head.starts_with(L'-') && head.find_first_of(L"%\\:") == head.npos &&
                    head.find_first_not_of(L'.') != head.npos;
        if (bare && !cmdCommand(head) && std::find(f.lookups.begin(), f.lookups.end(), head) == f.lookups.end())
            f.lookups.push_back(head);
    }
    // A quoted command after cmd's /c or /k ("cmd /k \"certutil -hashfile %n SHA256\""): cmd takes its quotes off and
    // reads it again, where a value's blank would split it, so its values take none. A quoted program with more after
    // it ("cmd /c \"D:\\my tools\\x.bat\" %n") is a name, which gets its pair (cmdArguments).
    if (!others.empty() && programName(others[0]) == L"cmd") {
        size_t at = line.starts_with(L'"') ? line.find(L'"', 1) : 0;
        at = at == line.npos ? at : line.find_first_of(kBlanks, at);
        while (at != line.npos && (at = line.find_first_not_of(kBlanks, at)) != line.npos && line[at] == L'/') {
            size_t end = std::min(line.find_first_of(kBlanks, at), line.size());
            std::wstring word = toLower(std::wstring(line.substr(at, end - at)));
            at = end;
            if (word != L"/c" && word != L"/k" && word != L"/r") continue;
            size_t open = line.find_first_not_of(kBlanks, at);
            if (open != line.npos && line[open] == L'"') {
                size_t close = std::min(line.find(L'"', open + 1), line.size());
                std::wstring_view inside = line.substr(open + 1, close - open - 1);
                // A path alone is a program's name (D:\my tools\x.bat, %d\my tool.bat); one with more inside the
                // quotes is a command (C:\tools\hash.bat %n).
                f.phrase = inside.find_first_of(kBlanks) != inside.npos && !pathAlone(inside);
            }
            break;
        }
    }
    if (f.phrase && f.inner < 2) {
        f.inner = 2;
        f.innerWord = kQuotedCommand;
    }
    f.runs.assign(each ? names.size() : 1, L"");
    for (size_t i = 0; i < f.runs.size() && f.error.empty(); ++i) {
        std::wstring& out = f.runs[i];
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
                    std::wstring v = value(inside[1], k);
                    if (number(v)) v = L".\\" + v;
                    check(v);
                    if (f.whole.empty()) f.whole = wholeOf(inCodePage(v, codePage), home);
                    (out += L" ") += v.find_first_of(kBlanks) != v.npos ? quoted(v) : v;
                }
                continue;
            } else {
                bool root = false;   // a value that ends in "\" just went in: "%d\x" in E:\ is E:\x, one backslash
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
                        std::wstring v = code == L'{' ? dateOf(pattern, moment) : value(code, i);
                        // At a word's start, inside quotes too ("Get-FileHash %n"), or a parameter's (-Path:%n).
                        size_t token = word.find_last_of(L" \t(,;={") + 1;   // 0 if none
                        bool atStart = word.empty() || token == word.size() ||
                                       (word.back() == L':' && word[token] == L'-');
                        if (code != L'{' && atStart && number(v)) v = L".\\" + v;
                        check(v);
                        starts.push_back(word.size());
                        word += v;
                        root = v.ends_with(L'\\');
                    }
                }
                std::wstring older = inCodePage(word, codePage);   // as an older program gets it, and that first
                for (const std::wstring* w : {&older, &word})
                    for (size_t start : starts)
                        if (f.whole.empty() && starts.size() > 1) f.whole = wholeOf(w->substr(start), home);
            }
            (out += out.empty() ? L"" : L" ") += wrapped || word.find_first_of(kBlanks) != word.npos ? quoted(word) : word;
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

// ---------------------------------------------------------------- sorting and filtering

namespace {
// A string's sort key: comparing two keys byte by byte orders them exactly as StrCmpLogicalW (Explorer) does,
// checked on every pair of 1,500 tricky names, without asking Windows again for each of the ~130,000
// comparisons a 10,000-file sort makes.
std::string sortKey(const std::wstring& s) {
    constexpr DWORD flags = LCMAP_SORTKEY | NORM_IGNORECASE | SORT_DIGITSASNUMBERS;
    auto map = [&](void* to, int bytes) {   // with LCMAP_SORTKEY the sizes count bytes
        return LCMapStringEx(LOCALE_NAME_USER_DEFAULT, flags, s.c_str(), int(s.size()), static_cast<LPWSTR>(to), bytes,
                             nullptr, nullptr, 0);
    };
    // First into a buffer on the stack, which holds most names' keys: asking Windows for the size first costs as much
    // as the key itself.
    wchar_t small[256];
    if (int n = map(small, int(sizeof small)); n > 0)
        return std::string(reinterpret_cast<const char*>(small), size_t(n));
    int n = std::max(map(nullptr, 0), 0);
    std::string key(size_t(n), '\0');
    if (n > 0) map(key.data(), n);
    return key;
}
}  // namespace

void sortItems(std::vector<Item>& items, SortKey key, bool ascending) {
    // Sorts the items' numbers, then moves each item once. Sort keys are made on first use and kept: a date or
    // size sort needs the names only for ties.
    std::vector<std::string> names(items.size());
    auto keyOf = [](std::vector<std::string>& keys, size_t i, const std::wstring& text) -> const std::string& {
        if (keys[i].empty()) keys[i] = sortKey(text);
        return keys[i];
    };
    // The type names' keys, one per type (a folder holds few), and the one each item has.
    std::vector<std::string> typeKeys;
    std::vector<size_t> typeOf;
    // With some types not known yet, all go by extension: some by type name and others by extension would be no order.
    bool byExtension =
        key == SortKey::Type && std::any_of(items.begin(), items.end(), [](const Item& it) { return !it.type; });
    if (key == SortKey::Type && !byExtension) {
        std::unordered_map<std::wstring, size_t> seen;
        for (const Item& it : items) {
            auto [at, fresh] = seen.try_emplace(it.typeText(), typeKeys.size());
            if (fresh) typeKeys.push_back(sortKey(it.typeText()));
            typeOf.push_back(at->second);
        }
    }
    std::vector<size_t> order(items.size());
    std::iota(order.begin(), order.end(), size_t(0));
    std::stable_sort(order.begin(), order.end(), [&](size_t i, size_t j) {
        const Item &a = items[i], &b = items[j];
        if (a.isDir() != b.isDir()) return a.isDir();
        int c = 0;
        switch (key) {
        case SortKey::Modified: c = CompareFileTime(&a.modified, &b.modified); break;
        case SortKey::Size: c = a.size < b.size ? -1 : (a.size > b.size ? 1 : 0); break;
        case SortKey::Type:   // by the type name shown in the list when known, else by extension
            if (byExtension)
                c = CompareStringOrdinal(extPtr(a.name), -1, extPtr(b.name), -1, TRUE) - CSTR_EQUAL;
            else if (typeOf[i] != typeOf[j])   // the same type needs no comparing
                c = typeKeys[typeOf[i]].compare(typeKeys[typeOf[j]]);
            break;
        case SortKey::Name: break;
        }
        if (c == 0) c = keyOf(names, i, a.name).compare(keyOf(names, j, b.name));
        return ascending ? c < 0 : c > 0;
    });
    std::vector<Item> sorted;
    sorted.reserve(items.size());
    for (size_t i : order) sorted.push_back(std::move(items[i]));
    items = std::move(sorted);
}

namespace {
// '*' is any run of characters and '?' any one, both strings in lower case. On a mismatch only the last star takes
// one more character, so a name takes at most (name x pattern) steps. Windows' PathMatchSpecW tries every way of
// splitting the name between the stars (8.8 s for "*a*a*a*a*a*a*a*b" on a 40-letter name), and under a double-byte
// code page it misreads Chinese letters.
bool wildcardMatch(std::wstring_view name, std::wstring_view pattern) {
    size_t n = 0, p = 0, star = pattern.npos, mark = 0;
    while (n < name.size()) {
        if (p < pattern.size() && (pattern[p] == L'?' || pattern[p] == name[n])) {
            // '?' takes a whole character, which an emoji's two UTF-16 units are.
            bool pair = pattern[p] == L'?' && n + 1 < name.size() && IS_SURROGATE_PAIR(name[n], name[n + 1]);
            n += pair ? 2 : 1;
            ++p;
        }
        else if (p < pattern.size() && pattern[p] == L'*') { star = p++; mark = n; }
        else if (star != pattern.npos) { p = star + 1; n = ++mark; }
        else return false;
    }
    while (p < pattern.size() && pattern[p] == L'*') ++p;
    return p == pattern.size();
}
}  // namespace

ItemFilter::ItemFilter(const std::wstring& text) : text_(text) {
    if (text.find_first_of(L"*?") == std::wstring::npos) return;
    std::wstring lower = toLower(text) + L';';
    for (size_t at = 0, end; (end = lower.find(L';', at)) != std::wstring::npos; at = end + 1) {
        // Spaces round a pattern ("*.jpg ; *.png") are no part of it: no name ends in one.
        patterns_.emplace_back(trimmed(std::wstring_view(lower).substr(at, end - at), L" "));
    }
}

bool ItemFilter::matches(const Item& item) {
    if (text_.empty()) return true;
    if (patterns_.empty()) return StrStrIW(item.shown().c_str(), text_.c_str()) != nullptr;
    name_ = item.shown();
    name_ = toLower(std::move(name_));
    auto matches = [&](const std::wstring& pattern) { return wildcardMatch(name_, pattern); };
    return std::any_of(patterns_.begin(), patterns_.end(), matches);
}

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
