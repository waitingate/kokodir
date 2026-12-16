// A folder's sorting and filtering: the loops that take the time when a large folder is shown, so built -O2 while
// the rest of the core is -Os (CMakeLists.txt). Declared in folder.h.
#include "folder.h"

#include <shlwapi.h>

#include <algorithm>
#include <numeric>
#include <unordered_map>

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
