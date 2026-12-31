// Tests for the path and folder rules. Run: build\unit_tests.exe (ctest --test-dir build runs the self-test too).
#include "crashlog.h"
#include "folder.h"
#include "lock.h"
#include "monocypher.h"

#include <algorithm>
#include <climits>
#include <cstdio>
#include <cstring>
#include <map>
#include <random>
#include <vector>

static int failures = 0;

#define CHECK_EQ(actual, expected)                                                               \
    do {                                                                                         \
        auto a_ = (actual);                                                                      \
        auto e_ = (expected);                                                                    \
        if (!(a_ == e_)) {                                                                       \
            ++failures;                                                                          \
            fwprintf(stderr, L"FAIL line %d: %hs\n  got      [%ls]\n  expected [%ls]\n", __LINE__, \
                     #actual, std::wstring(a_).c_str(), std::wstring(e_).c_str());               \
        }                                                                                        \
    } while (0)

#define CHECK(cond)                                                     \
    do {                                                                \
        if (!(cond)) {                                                  \
            ++failures;                                                 \
            fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #cond);     \
        }                                                               \
    } while (0)

static Item file(const wchar_t* name, uint64_t size = 0, bool dir = false) {
    Item it;
    it.name = name;
    it.size = size;
    it.attrs = dir ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
    return it;
}

static Item dated(const wchar_t* name, uint64_t time) {   // a file with a last-write time
    Item it = file(name);
    it.modified = {DWORD(time), DWORD(time >> 32)};
    return it;
}

static std::wstring names(const std::vector<Item>& items) {
    std::wstring s;
    for (const auto& it : items) s += (s.empty() ? L"" : L",") + it.name;
    return s;
}

// Runs this program again with one argument and TEMP moved to `temp` (the child inherits it); its exit code, or -1.
static int runSelf(const wchar_t* arg, const std::wstring& temp) {
    std::wstring cmd = L"\"" + exePath() + L"\" " + arg;
    SetEnvironmentVariableW(L"TEMP", temp.c_str());
    SetEnvironmentVariableW(L"TMP", temp.c_str());
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) return -1;
    if (WaitForSingleObject(pi.hProcess, 10000) == WAIT_TIMEOUT) TerminateProcess(pi.hProcess, 1);   // hung: not left
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return int(code);
}

// A buffer on the stack written past its end, over the guard beside it and the return address (the --smash test).
[[gnu::noinline]] static int smash(size_t bytes) {
    char buffer[8];
    memset(buffer, 'x', bytes);
    return buffer[0];
}

static std::string readFile(const std::wstring& path) {
    std::string text;
    if (FILE* f = _wfopen(path.c_str(), L"rb")) {
        char buf[4096];
        for (size_t n; (n = fread(buf, 1, sizeof buf, f)) > 0;) text.append(buf, n);
        fclose(f);
    }
    return text;
}

// The lock (5.12), as another program would use its plain C files.
static void testLock() {
    auto bytes = [](const char* text) { return reinterpret_cast<const uint8_t*>(text); };
    {   // Monocypher as this compiler builds it: Argon2id's check value from RFC 9106, section 5.3.
        uint8_t pass[32], salt[16], secret[8], more[12], tag[32];
        const uint8_t want[32] = {0x0d, 0x64, 0x0d, 0xf5, 0x8d, 0x78, 0x76, 0x6c, 0x08, 0xc0, 0x37,
                                  0xa3, 0x4a, 0x8b, 0x53, 0xc9, 0xd0, 0x1e, 0xf0, 0x45, 0x2d, 0x75,
                                  0xb6, 0x5e, 0xb5, 0x25, 0x20, 0xe9, 0x6b, 0x01, 0xe6, 0x59};
        memset(pass, 1, sizeof pass);
        memset(salt, 2, sizeof salt);
        memset(secret, 3, sizeof secret);
        memset(more, 4, sizeof more);
        std::vector<uint64_t> work(32 * 1024 / 8);
        crypto_argon2(tag, sizeof tag, work.data(), {CRYPTO_ARGON2_ID, 32, 3, 4}, {pass, salt, sizeof pass, sizeof salt},
                      {secret, more, sizeof secret, sizeof more});
        CHECK(!memcmp(tag, want, sizeof tag));
    }
    // The form's worked example (5.12), letter for letter.
    const std::string pass = "correct horse battery staple", text = "Sunflower88";
    const std::string example =
        "lock:AgABAgMEBQYHCAkKCwwNDg_JWBM8hm8niDyKONEF_dHvHp3qvPdlnrUf8UjrZ3qS0ztfbf5n-9ARl3Qa6WOLXPzptsc";
    std::vector<uint64_t> work(LOCK_WORK / 8);
    uint8_t salt[LOCK_SALT], key[LOCK_KEY], other[LOCK_KEY], start[LOCK_SALT], back[LOCK_TEXT];
    for (size_t i = 0; i < sizeof salt; ++i) salt[i] = uint8_t(i);
    lock_key(key, work.data(), bytes(pass.c_str()), pass.size(), salt);
    auto seal = [&](const std::string& what) {
        char code[LOCK_CODE];
        return std::string(code, lock_seal(code, key, salt, bytes(what.c_str()), what.size()));
    };
    // What the letters open to with a key, in brackets; "refused".
    auto open = [&](const std::string& code, const uint8_t* with) {
        size_t size = 0;
        return lock_open(back, &size, with, code.data(), code.size())
                   ? "[" + std::string(reinterpret_cast<const char*>(back), size) + "]"
                   : std::string("refused");
    };
    auto shaped = [&](const std::string& code) { return lock_salt(start, code.data(), code.size()) != 0; };
    std::string code = seal(text);
    CHECK(code == example);
    CHECK(shaped(code) && !memcmp(start, salt, sizeof salt));
    CHECK(open(code, key) == "[Sunflower88]");
    // Texts of 9 and 10 bytes end in other spare bits (none and 4; 11 bytes leave 2): the letters that
    // tests\lock-example.py gives for them, with Python's base64.
    const std::string nine = seal("Sunflower"), ten = seal("Sunflower8");
    CHECK(nine == "lock:AgABAgMEBQYHCAkKCwwNDg-qPRjee9xb0Np4CGlMIIZMEg070jjysGd64ODB4xZBxt_dg4IU4euJ8xcoQAKP9Qz5");
    CHECK(ten == "lock:AgABAgMEBQYHCAkKCwwNDg_aUtZy33vCWI4ou-TfrVOmZsjJEAqDJ93f21bDrGA_8CRT9U5jOv3tyV_VKvJqrlVLPA");
    // The same text and key give the same letters; another text has another number of its own (24 bytes after the
    // form's number and the start value: 22 letters are those two's alone, the 31 from the 24th the number's).
    CHECK(seal(text) == code);
    std::string next = seal("Sunflower89");
    CHECK(next.size() == code.size() && next.compare(0, 27, code, 0, 27) == 0 && next.compare(28, 31, code, 28, 31) != 0);
    // Another master password's key opens nothing.
    lock_key(other, work.data(), bytes("correct horse battery stapl3"), pass.size(), salt);
    CHECK(open(code, other) == "refused");
    // Neither does the right one, once any single bit of the letters changed.
    const std::string letters = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    size_t opened = 0, tried = 0;
    for (size_t at = 5; at < code.size(); ++at)
        for (size_t bit = 1; bit < 64; bit *= 2, ++tried) {
            std::string changed = code;
            changed[at] = letters[letters.find(code[at]) ^ bit];
            opened += open(changed, key) != "refused";
        }
    CHECK(tried == 546 && opened == 0);
    // A capital is another letter than its small one.
    std::string capital = code;
    capital[10] = 'G';
    CHECK(code[10] == 'g' && shaped(capital) && open(capital, key) == "refused");
    // No locked text, told before any key is made. A letter less, of a text of 10 bytes: its letters stand for no
    // whole bytes, whichever they are.
    CHECK(!shaped(ten.substr(0, ten.size() - 1)) && !shaped("lock:") && !shaped(""));
    // Spare bits that are not 0, of the 2 and of the 4: the same bytes would have a second spelling. In the bits
    // that are a byte's, the last letter is checked like any other.
    CHECK(code.back() == 'c' && !shaped(std::string(code).replace(code.size() - 1, 1, "d")));
    CHECK(ten.back() == 'A' && !shaped(std::string(ten).replace(ten.size() - 1, 1, "I")));
    CHECK(shaped(std::string(code).replace(code.size() - 1, 1, "Y")) &&
          open(std::string(code).replace(code.size() - 1, 1, "Y"), key) == "refused");
    // A character that is none, also the two and the filler of base64's other alphabet; another mark; another
    // form's number, also the 1 that builds before the first release with a lock wrote.
    for (const char* none : {"+", "/", "=", " ", ".", "\x80"}) CHECK(!shaped(std::string(code).replace(20, 1, none)));
    CHECK(!shaped(code + "=") && !shaped(code + "=="));
    CHECK(!shaped(std::string(code).replace(0, 1, "L")) && !shaped(std::string(code).replace(5, 1, "B")) &&
          code[6] == 'g' && !shaped(std::string(code).replace(6, 1, "Q")));
    // Too short for a text of one byte, too long for one of 384: the letters of 57 and of 442 bytes, where those of
    // 58 and 441 have the shape. 442 bytes take two letters more than 441: one more is 6 bits of no byte, refused
    // for that whatever the most is.
    const std::string zeros = "lock:Ag" + std::string(LOCK_CODE, 'A');
    CHECK(!shaped(zeros.substr(0, 5 + 76)) && shaped(zeros.substr(0, 5 + 78)));
    // One letter more is 6 bits of no byte: no second spelling, even where they are 0.
    CHECK(!shaped(zeros.substr(0, 5 + 81)) && shaped(zeros.substr(0, 5 + 82)));
    CHECK(shaped(zeros.substr(0, LOCK_CODE)) && !shaped(zeros.substr(0, LOCK_CODE + 2)));
    // Two letters less, of a text of 10 bytes, has the shape of a shorter text's: its check value refuses it.
    CHECK(shaped(ten.substr(0, ten.size() - 2)) && open(ten.substr(0, ten.size() - 2), key) == "refused");
    // Every length of text, 1 to 384 bytes, in its number of letters and back; none of no bytes or of one too many.
    size_t back384 = 0;
    for (size_t n = 1; n <= LOCK_TEXT; ++n) {
        std::string what(n, char('a' + n % 26)), sealed = seal(what);
        back384 += sealed.size() == 5 + (4 * (57 + n) + 2) / 3 && open(sealed, key) == "[" + what + "]";
    }
    CHECK(back384 == LOCK_TEXT && seal(std::string(LOCK_TEXT, 'x')).size() == LOCK_CODE);
    CHECK(seal("x").size() == 5 + 78 && open(seal("x"), key) == "[x]");
    CHECK(seal("").empty() && seal(std::string(LOCK_TEXT + 1, 'x')).empty());
    // A start value differs with what it is made from, and a secret wiped is gone.
    uint8_t one[LOCK_SALT], two[LOCK_SALT];
    lock_mix(one, "a", 1);
    lock_mix(two, "b", 1);
    CHECK(memcmp(one, two, sizeof one));
    lock_wipe(key, sizeof key);
    CHECK(std::all_of(key, key + sizeof key, [](uint8_t b) { return b == 0; }));

    // A text to lock, or a master password, without the blanks at its ends: a space, a tab, U+3000; one inside stays.
    CHECK_EQ(unblanked(L" \t\u3000Sun flower\u300088\u3000\t "), L"Sun flower\u300088");
    CHECK_EQ(unblanked(L"Sunflower88"), L"Sunflower88");
    CHECK_EQ(unblanked(L" \t\u3000"), L"");
    // Where a text has a locked text, "%{lock:" to its "}", and which one a place or a selection is inside: where it
    // starts and how long it is, or 0 for none.
    auto locked = [](std::wstring_view in, size_t from, size_t to) {
        auto [at, size] = lockedAt(in, from, to);
        return size ? std::wstring(in.substr(at, size)) : std::wstring(L"none");
    };
    const std::wstring line = L"NAS: kim %{lock:01ab} and %{lock:02cd}!\r%{lock:03ef}";
    CHECK_EQ(locked(line, 9, 9), L"%{lock:01ab}");     // the caret before its percent sign
    CHECK_EQ(locked(line, 14, 14), L"%{lock:01ab}");   // inside
    CHECK_EQ(locked(line, 21, 21), L"%{lock:01ab}");   // after its brace
    CHECK_EQ(locked(line, 11, 20), L"%{lock:01ab}");   // a selection inside
    CHECK_EQ(locked(line, 9, 21), L"%{lock:01ab}");    // all of it selected
    CHECK_EQ(locked(line, 8, 12), L"none");            // from before it
    CHECK_EQ(locked(line, 12, 22), L"none");           // to past it
    CHECK_EQ(locked(line, 22, 22), L"none");           // between two
    CHECK_EQ(locked(line, 30, 30), L"%{lock:02cd}");
    CHECK_EQ(locked(line, 40, 40), L"%{lock:03ef}");   // the next line's
    CHECK_EQ(locked(line, 52, 52), L"%{lock:03ef}");   // at the text's end
    CHECK_EQ(locked(L"%{lock:01ab", 5, 5), L"none");   // no brace
    CHECK_EQ(locked(L"%{lock:01\rab}", 5, 5), L"none");   // none on its line
    CHECK_EQ(locked(L"%{lock:01ab}%{lock:02cd}", 12, 12), L"%{lock:02cd}");   // between two that touch: the second
    CHECK_EQ(locked(L"%{%Y}lock:01}", 7, 7), L"none");
    CHECK_EQ(locked(L"", 0, 0), L"none");
    // Its line selected with the line's end, as three clicks select it: the end is no part of the selection. A caret
    // after that end is in the next line.
    const std::wstring alone = L"wifi\r%{lock:01ab}\rnext";
    CHECK_EQ(locked(alone, 5, 18), L"%{lock:01ab}");
    CHECK_EQ(locked(alone, 17, 18), L"%{lock:01ab}");   // the end alone, after its brace
    CHECK_EQ(locked(alone, 18, 18), L"none");
    CHECK_EQ(locked(alone, 0, 18), L"none");            // two lines
}

// A file as base64 (5.14), in the lock's plain C files as another program would use them.
static void testBase64() {
    // The lines bytes make, given in pieces of `piece` bytes (a multiple of 57, which makes whole lines).
    auto lines = [](const std::string& in, size_t piece = 57 * 1024) {
        std::string out;
        for (size_t from = 0; from < in.size(); from += piece) {
            size_t size = std::min(piece, in.size() - from);
            std::string part((size / LOCK_B64_BYTES + 1) * LOCK_B64_LINE, '\0');
            part.resize(lock_b64(part.data(), reinterpret_cast<const uint8_t*>(in.data()) + from, size));
            out += part;
        }
        return out;
    };
    // What a text reads back as, given in pieces of `piece` characters: its bytes in brackets; "line 3" for what is
    // no base64 in its third line; "cut short" for an end inside four letters.
    auto back = [](const std::string& text, size_t piece = 64 * 1024) {
        lock_b64_at at{};
        std::string out;
        for (size_t from = 0; from < text.size(); from += piece) {
            size_t size = std::min(piece, text.size() - from), n = 0;
            std::vector<uint8_t> bytes(size / 4 * 3 + 3);
            if (!lock_unb64(&at, bytes.data(), &n, text.data() + from, size))
                return "line " + std::to_string(at.line + 1);
            out.append(bytes.begin(), bytes.begin() + ptrdiff_t(n));
        }
        return lock_b64_whole(&at) ? "[" + out + "]" : std::string("cut short");
    };
    // RFC 4648, section 10, each with the line end a file's last line has; no bytes make an empty file.
    const char* const rfc[][2] = {{"", ""},
                                  {"f", "Zg==\n"},
                                  {"fo", "Zm8=\n"},
                                  {"foo", "Zm9v\n"},
                                  {"foob", "Zm9vYg==\n"},
                                  {"fooba", "Zm9vYmE=\n"},
                                  {"foobar", "Zm9vYmFy\n"}};
    for (const auto& pair : rfc) {
        CHECK(lines(pair[0]) == pair[1]);
        CHECK(back(pair[1]) == "[" + std::string(pair[0]) + "]");
    }
    // Every byte value, in the letters Python's base64.encodebytes gives for them: lines of 76 and an LF, also after
    // the last one, with + and / (not the - and _ of a locked text).
    std::string all(256, '\0');
    for (size_t i = 0; i < all.size(); ++i) all[i] = char(i);
    const std::string sample =
        "AAECAwQFBgcICQoLDA0ODxAREhMUFRYXGBkaGxwdHh8gISIjJCUmJygpKissLS4vMDEyMzQ1Njc4\n"
        "OTo7PD0+P0BBQkNERUZHSElKS0xNTk9QUVJTVFVWV1hZWltcXV5fYGFiY2RlZmdoaWprbG1ub3Bx\n"
        "cnN0dXZ3eHl6e3x9fn+AgYKDhIWGh4iJiouMjY6PkJGSk5SVlpeYmZqbnJ2en6ChoqOkpaanqKmq\n"
        "q6ytrq+wsbKztLW2t7i5uru8vb6/wMHCw8TFxsfIycrLzM3Oz9DR0tPU1dbX2Nna29zd3t/g4eLj\n"
        "5OXm5+jp6uvs7e7v8PHy8/T19vf4+fr7/P3+/w==\n";
    CHECK(lines(all) == sample);
    CHECK(back(sample) == "[" + all + "]");
    CHECK(lines("\xfb\xef\xbe\xff\xff\xff") == "++++////\n");
    // A full line is 57 bytes: no line end is added after it, and one byte more starts the next line.
    std::string full;
    for (int i = 0; i < 19; ++i) full += "eHh4";
    CHECK(lines(std::string(57, 'x')) == full + "\n" && lines(std::string(58, 'x')) == full + "\neA==\n");
    // A file in pieces is the same as in one, and reads back whatever its length, however the text is cut: every
    // length to 200 bytes, the text given whole, by 1 character, by 7 and by 76.
    size_t same = 0, round = 0;
    std::mt19937 random(5);
    for (size_t n = 0; n <= 200; ++n) {
        std::string bytes(n, '\0');
        for (char& b : bytes) b = char(random());
        std::string text = lines(bytes), want = "[" + bytes + "]";
        same += lines(bytes, 57) == text && text.size() == (n + 2) / 3 * 4 + (n + 56) / 57;
        round += back(text) == want && back(text, 1) == want && back(text, 7) == want && back(text, 76) == want;
    }
    CHECK(same == 201 && round == 201);
    // Read as other programs write it: lines ended by CR LF, one line of any length, no line end at the end, and a
    // UTF-8 byte order mark at the start.
    CHECK(back("Zm9v\r\nYmFy\r\n") == "[foobar]" && back("Zm9vYmFy") == "[foobar]" && back("Zm9vYg==") == "[foob]");
    CHECK(back("Zm\n9v\nYg\n==\n\n") == "[foob]" && back(sample.substr(0, 76) + sample.substr(77, 76)).size() == 116);
    CHECK(back("\xef\xbb\xbfZm9v\n") == "[foo]" && back("\xef\xbb\xbfZm9v\n", 1) == "[foo]" && back("\xef\xbb\xbf") == "[]");
    // What is no base64, with the line it is in: a blank, a tab, the two letters of the other alphabet, a 0 and a
    // byte over 127; a byte order mark that is not at the start, or only begun.
    for (const char* none : {" ", "\t", "-", "_", ".", "\x80", "\xef"})
        CHECK(back("Zm9v\nYmFy\nZm" + std::string(none) + "9v\n") == "line 3");
    CHECK(back(std::string("Zm9v\nZm\0v\n", 10)) == "line 2" && back("Zm9v\r\nYm*y\r\n") == "line 2");
    CHECK(back("Zm9v\xef\xbb\xbf\n") == "line 1" && back("\xef\xbbZm9v\n") == "line 1" && back("\xefZm9v") == "line 1");
    CHECK(back("\xef\xbb") == "cut short");
    // A CR ends a line only with the LF after it. One alone is no base64, wherever it is, also when the text is cut
    // between the two; one at the very end leaves the text cut short.
    CHECK(back("Zm\r9v\n") == "line 1" && back("Zm9v\r\rZm9v\n") == "line 1" && back("Zm9v\n\rZm9v") == "line 2");
    CHECK(back("Zm9v\r") == "cut short" && back("Zm9v\r\n\r") == "cut short" && back("Zm9v\r", 1) == "cut short");
    CHECK(back("Zm9v\r\nYmFy\r\n", 1) == "[foobar]" && back("Zm\r9v\n", 1) == "line 1");
    // A "=" out of place: before two letters of the four, or with a letter after it; and anything but line ends after
    // the filled-up four, also more base64.
    CHECK(back("=Zm9v") == "line 1" && back("Z===") == "line 1" && back("Zm9v\n=\n") == "line 2");
    CHECK(back("Zg=v") == "line 1" && back("Zg==Zm9v") == "line 1" && back("Zg==\nZg==\n") == "line 2");
    CHECK(back("Zg===") == "line 1" && back("Zm8==") == "line 1" && back("Zg==\n\r\n\n") == "[f]");
    // A last letter whose spare bits are not 0 would be a second spelling of the same bytes: of the 4 bits and of
    // the 2.
    CHECK(back("Zh==") == "line 1" && back("Zm9=") == "line 1" && back("Zm8=") == "[fo]");
    // An end inside four letters, their "=" missing or one short.
    CHECK(back("Z") == "cut short" && back("Zg") == "cut short" && back("Zm8") == "cut short");
    CHECK(back("Zg=") == "cut short" && back("Zm9vYmF") == "cut short" && back("Zm9v\nYg=\n") == "cut short");
}

// A locked file (5.14), in the lock's plain C files as another program would use them: made and opened piece by
// piece, as words.cpp does it with a file.
static void testLockFile() {
    auto bytes = [](const std::string& text) { return reinterpret_cast<const uint8_t*>(text.data()); };
    auto hex = [](const std::string& text) {
        std::string out;
        for (unsigned char c : text) {
            out += "0123456789abcdef"[c >> 4];
            out += "0123456789abcdef"[c & 15];
        }
        return out;
    };
    auto digest = [&](const std::string& text) {   // BLAKE2b, 32 bytes: what tests\klock-example.py holds of a file
        std::string hash(32, '\0');
        crypto_blake2b(reinterpret_cast<uint8_t*>(hash.data()), hash.size(), bytes(text), text.size());
        return hex(hash);
    };
    // The file of these bytes under a key and a start value; "refused" where a piece is.
    auto make = [&](const std::string& content, const uint8_t* key, const uint8_t* salt) {
        lock_sum sum;
        uint8_t head[LOCK_HEAD];
        lock_sum_start(&sum, key);
        lock_sum_add(&sum, bytes(content), content.size());
        lock_head(head, salt, &sum);
        std::string file(reinterpret_cast<const char*>(head), sizeof head);
        lock_sum_start(&sum, key);
        std::vector<uint8_t> locked(LOCK_PIECE + LOCK_CHECK), again(LOCK_PIECE);
        for (size_t at = 0, count = 0;; ++count) {
            size_t size = std::min<size_t>(content.size() - at, LOCK_PIECE);
            bool last = at + size == content.size();
            if (!lock_piece(locked.data(), again.data(), key, head, count, last, bytes(content) + at, size))
                return std::string("refused");
            lock_sum_add(&sum, bytes(content) + at, size);
            file.append(locked.begin(), locked.begin() + ptrdiff_t(size + LOCK_CHECK));
            at += size;
            if (last) break;
        }
        CHECK(lock_head_same(head, &sum));
        return file;
    };
    // What a file opens to with a key, in brackets, or why it does not, as the words tell it: "none" (not a locked
    // file), "newer" (a later form), "shut" (the first piece: another password's), "changed" (a later piece, a cut, or
    // a number of its own that is not its bytes').
    auto open = [&](const std::string& file, const uint8_t* key) {
        int form = lock_head_form(bytes(file), std::min<size_t>(file.size(), LOCK_HEAD));
        if (form != 1) return std::string(form ? "newer" : "none");
        if (file.size() < LOCK_HEAD) return std::string("changed");
        std::string content;
        std::vector<uint8_t> piece(LOCK_PIECE);
        lock_sum sum;
        lock_sum_start(&sum, key);
        for (size_t at = LOCK_HEAD, count = 0;; ++count) {
            size_t size = std::min<size_t>(file.size() - at, LOCK_PIECE + LOCK_CHECK);
            bool last = at + size == file.size();
            if (!lock_piece_open(piece.data(), key, bytes(file), count, last, bytes(file) + at, size))
                return std::string(count ? "changed" : "shut");
            content.append(piece.begin(), piece.begin() + ptrdiff_t(size - LOCK_CHECK));
            lock_sum_add(&sum, piece.data(), size - LOCK_CHECK);
            at += size;
            if (last) break;
        }
        if (!lock_head_same(bytes(file), &sum)) return std::string("changed");
        return "[" + content + "]";
    };
    auto pattern = [](size_t size) {
        std::string content(size, '\0');
        for (size_t i = 0; i < size; ++i) content[i] = char(i * 7 + i / 251);
        return content;
    };
    // The form's worked example (5.14), byte for byte, and an empty file's: what tests\klock-example.py makes without
    // this code (7.5). They stay as they are for good: a later Kokodir must open what this one made.
    const std::string pass = "correct horse battery staple";
    const std::string example = "6b6c6f636b01000102030405060708090a0b0c0d0e0f3cefacd90595a211bb6d577c727b6052"
                                "da5fb82e1e8286af9b82793f893ea9291b651d0e2546f7c887d1a5";
    const std::string exampleEmpty = "6b6c6f636b01000102030405060708090a0b0c0d0e0f087800d6fed66f838defb0979ebd55eb"
                                     "ce4781833582cf9d18c7709647b5b8c5";
    std::vector<uint64_t> work(LOCK_WORK / 8);
    uint8_t salt[LOCK_SALT], salt2[LOCK_SALT], key[LOCK_KEY], other[LOCK_KEY], key2[LOCK_KEY];
    for (size_t i = 0; i < sizeof salt; ++i) salt[i] = uint8_t(i);
    for (size_t i = 0; i < sizeof salt; ++i) salt2[i] = uint8_t(i + 1);
    lock_key(key, work.data(), bytes(pass), pass.size(), salt);
    lock_key(other, work.data(), bytes(pass), pass.size() - 1, salt);   // another password's
    lock_key(key2, work.data(), bytes(pass), pass.size(), salt2);       // the same password's under another start value
    const std::string sun = make("Sunflower88", key, salt), none = make("", key, salt);
    CHECK(hex(sun) == example);
    CHECK(hex(none) == exampleEmpty);
    CHECK(open(sun, key) == "[Sunflower88]");
    CHECK(open(none, key) == "[]");
    // One whole piece, a piece and a byte, two whole pieces, three and a part: the sizes, and the bytes that script
    // makes, by their BLAKE2b. Only the last piece is short, and it is empty only for an empty file.
    const struct {
        size_t size, locked;
        const char* digest;
    } sizes[] = {{65536, 65590, "c5b064929cddadf54bb3c05b1cc6ce735fc623757b10455cb305534feed53551"},
                 {65537, 65607, "d567b29d483154f241f1eb03ead5b900df5ab2a5bada7f6e70a1e7522972fc8d"},
                 {131072, 131142, "4c9d85a701fa4f5a480cfe6b094dbf4829190316f572651081b999cd610f614d"},
                 {200000, 200102, "b1c59052ea87bcdbac48e7927a2dac2aca0741df42a16b2f7e33600176b02779"}};
    for (const auto& s : sizes) {
        const std::string content = pattern(s.size), file = make(content, key, salt);
        CHECK(file.size() == s.locked);
        CHECK(digest(file) == s.digest);
        CHECK(open(file, key) == "[" + content + "]");
    }
    // The file's own number is BLAKE2b of all its bytes under the key's second half, 16 bytes, however the bytes come.
    {
        const std::string content = pattern(1000);
        uint8_t number[16], head[LOCK_HEAD], head2[LOCK_HEAD];
        crypto_blake2b_keyed(number, sizeof number, key + 32, 32, bytes(content), content.size());
        lock_sum sum;
        lock_sum_start(&sum, key);
        lock_sum_add(&sum, bytes(content), content.size());
        lock_head(head, salt, &sum);
        lock_sum_start(&sum, key);
        for (size_t at = 0; at < content.size(); at += 7) lock_sum_add(&sum, bytes(content) + at, std::min<size_t>(7, content.size() - at));
        lock_head(head2, salt, &sum);
        CHECK(!memcmp(head, "klock\1", 6) && !memcmp(head + LOCK_HEAD_SALT, salt, sizeof salt));
        CHECK(!memcmp(head + 22, number, sizeof number));
        CHECK(!memcmp(head, head2, sizeof head));
        // Read a second time it must be the same: one byte other, one more or one less is another file.
        auto same = [&](const std::string& again) {
            lock_sum_start(&sum, key);
            lock_sum_add(&sum, bytes(again), again.size());
            return lock_head_same(head, &sum) != 0;
        };
        std::string changed = content;
        changed[999] ^= 1;
        CHECK(same(content));
        CHECK(!same(changed) && !same(content + "x") && !same(content.substr(0, 999)) && !same(""));
    }
    // Two files under one key and one start value: each has a number of its own, so no piece of one is locked as a
    // piece of the other is; the same bytes give the same file.
    const std::string sun2 = make("Sunflower89", key, salt);
    CHECK(sun2.size() == sun.size() && sun2.substr(0, 22) == sun.substr(0, 22));
    CHECK(sun2.substr(22, 16) != sun.substr(22, 16) && sun2.substr(38) != sun.substr(38));
    CHECK(make("Sunflower88", key, salt) == sun);
    // ...and under another start value another key, and so another number.
    const std::string sun3 = make("Sunflower88", key2, salt2);
    CHECK(sun3.substr(22) != sun.substr(22) && open(sun3, key2) == "[Sunflower88]");
    // Another password's key opens nothing; nor does the right key for another start value.
    CHECK(open(sun, other) == "shut" && open(none, other) == "shut" && open(sun, key2) == "shut");
    // Every single bit changed is refused: in the mark as no locked file, in the form's number as none or a newer
    // one, anywhere else by a check value.
    for (size_t bit = 0; bit < sun.size() * 8; ++bit) {
        std::string changed = sun;
        changed[bit / 8] = char(changed[bit / 8] ^ (1 << (bit % 8)));
        const std::string got = open(changed, key);
        const char* want = bit / 8 < 5 ? "none" : bit / 8 > 5 ? "shut" : bit % 8 == 0 ? "none" : "newer";
        if (got != want) {
            CHECK(!"a changed bit not refused as it should be");
            printf("  bit %zu: %s, not %s\n", bit, got.c_str(), want);
            break;
        }
    }
    // Cut short anywhere, it is refused: every length of the small file, and the long one at each piece's end.
    for (size_t size = 0; size < sun.size(); ++size) {
        const std::string got = open(sun.substr(0, size), key);
        const char* want = size < 6 ? "none" : size < LOCK_HEAD ? "changed" : "shut";
        if (got != want) {
            CHECK(!"a file cut short not refused as it should be");
            printf("  %zu bytes: %s, not %s\n", size, got.c_str(), want);
            break;
        }
    }
    const std::string content = pattern(200000), four = make(content, key, salt);   // three whole pieces and a part
    const size_t whole = LOCK_PIECE + LOCK_CHECK;
    auto pieceOf = [&](size_t n) { return four.substr(LOCK_HEAD + n * whole, whole); };
    CHECK(open(four.substr(0, LOCK_HEAD + whole), key) == "shut");   // the first piece is not the last
    CHECK(open(four.substr(0, LOCK_HEAD + 2 * whole), key) == "changed");
    CHECK(open(four.substr(0, LOCK_HEAD + 3 * whole), key) == "changed");
    CHECK(open(four.substr(0, four.size() - 1), key) == "changed");
    CHECK(open(four.substr(0, LOCK_HEAD + 3 * whole + LOCK_CHECK), key) == "changed");
    // Bytes added: one, a whole piece again, a piece after a last one that is whole.
    CHECK(open(four + "x", key) == "changed");
    CHECK(open(four + pieceOf(3), key) == "changed");
    const std::string two = make(pattern(131072), key, salt);
    CHECK(open(two + "x", key) == "changed" && open(two + two.substr(LOCK_HEAD + whole), key) == "changed");
    CHECK(open(sun + "x", key) == "shut" && open(none + "x", key) == "shut");
    // Pieces moved, doubled or left out.
    const std::string head = four.substr(0, LOCK_HEAD);
    CHECK(open(head + pieceOf(0) + pieceOf(2) + pieceOf(1) + pieceOf(3), key) == "changed");
    CHECK(open(head + pieceOf(1) + pieceOf(0) + pieceOf(2) + pieceOf(3), key) == "shut");
    CHECK(open(head + pieceOf(0) + pieceOf(1) + pieceOf(1) + pieceOf(2) + pieceOf(3), key) == "changed");
    CHECK(open(head + pieceOf(0) + pieceOf(1) + pieceOf(3), key) == "changed");
    CHECK(open(head + pieceOf(0) + pieceOf(1) + pieceOf(2) + pieceOf(3), key) == "[" + content + "]");
    // A piece of another file under the same key is none of this one's, nor is this file's under another head.
    const std::string four2 = make(pattern(200001), key, salt);
    CHECK(open(head + pieceOf(0) + four2.substr(LOCK_HEAD + whole, whole) + pieceOf(2) + pieceOf(3), key) == "changed");
    CHECK(open(four2.substr(0, LOCK_HEAD) + four.substr(LOCK_HEAD), key) == "shut");
    // A file whose pieces all open, under a head with the number of other bytes: no file of this form. One made to
    // open under several keys would be such a file under all of them but one. From the same script.
    {
        const std::string hexOdd = "6b6c6f636b01000102030405060708090a0b0c0d0e0f31904d74491ae351aa01f0d9f51f0bbc"
                                   "adfeb58bd2ceb13db5bd7b50126fb7f2fe1e44eee076fd2496e29f";
        std::string odd;
        for (size_t i = 0; i < hexOdd.size(); i += 2) odd += char(std::stoi(hexOdd.substr(i, 2), nullptr, 16));
        uint8_t plain[11];
        CHECK(lock_piece_open(plain, key, bytes(odd), 0, 1, bytes(odd) + LOCK_HEAD, 11 + LOCK_CHECK));
        CHECK(!memcmp(plain, "Sunflower88", 11) && open(odd, key) == "changed");
    }
    // What the form has no piece for is neither made nor opened: one that is not full and not the last, an empty one
    // after others, one longer than a piece, a count that does not fit its 7 bytes.
    {
        std::vector<uint8_t> locked(LOCK_PIECE + LOCK_CHECK + 1), again(LOCK_PIECE + 1), plain(LOCK_PIECE + 1);
        const uint8_t* h = bytes(head);
        CHECK(lock_piece(locked.data(), again.data(), key, h, 0, 1, plain.data(), 0));
        CHECK(lock_piece_open(plain.data(), key, h, 0, 1, locked.data(), LOCK_CHECK));
        CHECK(!lock_piece_open(plain.data(), key, h, 1, 1, locked.data(), LOCK_CHECK));
        CHECK(!lock_piece_open(plain.data(), key, h, 0, 0, locked.data(), LOCK_CHECK));
        CHECK(!lock_piece_open(plain.data(), key, h, 0, 1, locked.data(), LOCK_CHECK - 1));
        CHECK(!lock_piece(locked.data(), again.data(), key, h, 1, 1, plain.data(), 0));
        CHECK(!lock_piece(locked.data(), again.data(), key, h, 0, 0, plain.data(), 100));
        CHECK(lock_piece(locked.data(), again.data(), key, h, 0, 1, plain.data(), 100));
        CHECK(lock_piece(locked.data(), again.data(), key, h, 5, 0, plain.data(), LOCK_PIECE));
        CHECK(lock_piece(locked.data(), again.data(), key, h, (1ull << 56) - 1, 1, plain.data(), LOCK_PIECE));
        CHECK(!lock_piece(locked.data(), again.data(), key, h, 1ull << 56, 1, plain.data(), LOCK_PIECE));
        CHECK(!lock_piece(locked.data(), again.data(), key, h, 0, 1, plain.data(), LOCK_PIECE + 1));
    }
    // What a file's first bytes are: a head of this form only with the mark, in small letters, and the number 1.
    CHECK(lock_head_form(bytes("klock\1"), 6) == 1 && lock_head_form(bytes("klock\2"), 6) == 2);
    CHECK(lock_head_form(bytes("klock\xFF"), 6) == 2 && lock_head_form(bytes(std::string("klock\0", 6)), 6) == 0);
    CHECK(lock_head_form(bytes("Klock\1"), 6) == 0 && lock_head_form(bytes("klock\1"), 5) == 0);
    CHECK(lock_head_form(bytes("lock:A"), 6) == 0 && lock_head_form(bytes(""), 0) == 0);
}

int main(int argc, char** argv) {
    // The crash-log test below: a library error that would throw, which ends the program as an exception nothing
    // catches did (it is built without exceptions): std::map::at with a key that isn't there.
    if (argc > 1 && strcmp(argv[1], "--throw") == 0) {
        installCrashLog();
        return std::map<int, int>{}.at(1);
    }
    if (argc > 1 && strcmp(argv[1], "--throw-in-thread") == 0) {   // the same on a thread of its own
        installCrashLog();
        HANDLE t = CreateThread(nullptr, 0, [](void*) { return DWORD(std::map<int, int>{}.at(1)); }, nullptr, 0, nullptr);
        WaitForSingleObject(t, INFINITE);
        return 0;
    }
    if (argc > 1 && strcmp(argv[1], "--overflow") == 0) {   // the same for a signed int that overflows
        installCrashLog();
        volatile int big = INT_MAX;
        return big + argc;
    }
    if (argc > 1 && strcmp(argv[1], "--bad-index") == 0) {   // and for a vector read past its end
        installCrashLog();
        std::vector<int> v(1);
        volatile size_t at = 1;
        return v[at];
    }
    if (argc > 1 && strcmp(argv[1], "--smash") == 0) {   // and for a buffer on the stack written past its end
        installCrashLog();
        // WER_FAULT_REPORTING_NO_UI: Windows' own stop for it shows no window. Looked up, as MinGW's werapi.h doesn't
        // compile on its own.
        using SetFlags = HRESULT(WINAPI*)(DWORD);
        FARPROC found = GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "WerSetFlags");
        if (auto set = reinterpret_cast<SetFlags>(reinterpret_cast<void (*)()>(found))) set(0x20);
        volatile size_t past = 64;
        return smash(past);
    }
    if (argc > 1 && strcmp(argv[1], "--parent") == 0) {   // the parent-process test below: started by this program
        return parentProcessName() == toLower(leafName(exePath())) ? 0 : 5;
    }
    // A DLL's frame in a hang line names the DLL by the end of its path, in UTF-8 whatever its letters.
    {
        char frame[300];
        CHECK(std::string(moduleFrameText(L"\\Device\\HarddiskVolume2\\Windows\\System32\\shell32.dll", 0x1234, frame,
                                          sizeof frame)) == "shell32.dll+0x1234");
        CHECK(std::string(moduleFrameText(L"\\Device\\HarddiskVolume2\\x\\\u5831\u544A.dll", 0xabc, frame, sizeof frame)) ==
              "\xE5\xA0\xB1\xE5\x91\x8A.dll+0xabc");
        CHECK(std::string(moduleFrameText(L"plain.dll", 0, frame, sizeof frame)) == "plain.dll+0x0");
    }

    // digits: what std::to_wstring writes, for every kind of whole number the program gives it.
    CHECK_EQ(digits(0), std::to_wstring(0));
    CHECK_EQ(digits(-7), std::to_wstring(-7));
    CHECK_EQ(digits(INT_MIN), std::to_wstring(INT_MIN));
    CHECK_EQ(digits(INT_MAX), std::to_wstring(INT_MAX));
    CHECK_EQ(digits(size_t(0)), std::to_wstring(size_t(0)));
    CHECK_EQ(digits(SIZE_MAX), std::to_wstring(SIZE_MAX));
    CHECK_EQ(digits(DWORD(4294967295u)), std::to_wstring(DWORD(4294967295u)));
    CHECK_EQ(digits(LLONG_MIN), std::to_wstring(LLONG_MIN));

    // parentPath
    CHECK_EQ(parentPath(L"C:\\Users\\me"), L"C:\\Users");
    CHECK_EQ(parentPath(L"C:\\Users"), L"C:\\");
    CHECK_EQ(parentPath(L"C:\\"), L"");
    CHECK_EQ(parentPath(L""), L"");
    CHECK_EQ(parentPath(L"\\\\server\\share\\dir"), L"\\\\server\\share");
    CHECK_EQ(parentPath(L"\\\\server\\share"), L"");
    CHECK_EQ(parentPath(L"\\\\server"), L"");
    // A share is the top behind "\\?\UNC\" too, which stays in front of a name the plain way would change (5.3).
    CHECK_EQ(parentPath(L"\\\\?\\UNC\\srv\\share"), L"");
    CHECK_EQ(parentPath(L"\\\\?\\UNC\\srv"), L"");
    // Up from one goes the plain way where there is one, the way the shell's commands take.
    CHECK_EQ(parentPath(L"\\\\?\\C:\\data."), L"C:\\");
    CHECK_EQ(parentPath(L"\\\\?\\C:\\a\\data."), L"C:\\a");
    CHECK_EQ(parentPath(L"\\\\?\\UNC\\srv\\share\\data."), L"\\\\srv\\share");
    CHECK_EQ(parentPath(L"\\\\?\\C:\\data.\\x"), L"\\\\?\\C:\\data.");   // no plain way there

    // joinPath / leafName / displayName
    CHECK_EQ(joinPath(L"C:\\", L"a"), L"C:\\a");
    CHECK_EQ(joinPath(L"C:\\a", L"b"), L"C:\\a\\b");
    CHECK_EQ(joinPath(L"", L"D:\\"), L"D:\\");
    // A name from the root, as typed ("\Windows"): on the folder's own drive or share, as Explorer takes it (5.3).
    CHECK_EQ(joinPath(L"C:\\x\\y", L"\\Windows"), L"C:\\Windows");
    CHECK_EQ(joinPath(L"C:\\", L"\\Windows"), L"C:\\Windows");
    CHECK_EQ(joinPath(L"C:\\x", L"\\"), L"C:\\");
    CHECK_EQ(joinPath(L"\\\\server\\share\\dir", L"\\x"), L"\\\\server\\share\\x");
    CHECK_EQ(joinPath(L"\\\\server\\share", L"\\x"), L"\\\\server\\share\\x");
    CHECK_EQ(joinPath(L"\\\\server", L"\\x"), L"\\\\server\\x");   // a server alone too
    CHECK_EQ(joinPath(L"\\\\?\\UNC\\srv\\share\\data.", L"\\x"), L"\\\\?\\UNC\\srv\\share\\x");   // "\\?\UNC\" too
    // A path with no plain way to write it ("\\?\Volume{...}"): "." and ".." in what is joined to it count by name,
    // as in a plain path, where GetFullPathName takes them away.
    CHECK_EQ(joinPath(L"\\\\?\\Volume{0}\\a", L"..\\b"), L"\\\\?\\Volume{0}\\b");
    CHECK_EQ(joinPath(L"\\\\?\\Volume{0}\\a", L".\\b\\."), L"\\\\?\\Volume{0}\\a\\b");
    CHECK_EQ(joinPath(L"\\\\?\\Volume{0}\\a", L"..\\..\\.."), L"\\\\?\\Volume{0}\\");
    CHECK_EQ(joinPath(L"\\\\?\\UNC\\srv\\share\\a", L"..\\.."), L"\\\\?\\UNC\\srv\\share\\");
    CHECK_EQ(leafName(L"C:\\a\\b"), L"b");
    CHECK_EQ(leafName(L"C:\\"), L"C:\\");
    CHECK_EQ(leafName(L"\\\\server\\share"), L"share");
    CHECK_EQ(leafName(L"\\\\?\\Volume{0}"), L"Volume{0}");
    CHECK_EQ(displayName(L""), L"This PC");

    // normalizePath
    CHECK_EQ(normalizePath(L"  \"c:/Windows/\"  "), L"C:\\Windows");
    CHECK_EQ(normalizePath(L"d:"), L"D:\\");
    // So is what follows a drive's colon with no backslash: from the drive's root, never from a folder Windows keeps
    // for that drive (5.3).
    CHECK_EQ(normalizePath(L"d:work"), L"D:\\work");
    CHECK_EQ(normalizePath(L"C:sub/x"), L"C:\\sub\\x");
    CHECK_EQ(normalizePath(L"C:.."), L"C:\\");
    CHECK_EQ(normalizePath(L"C:\\a\\..\\b"), L"C:\\b");
    CHECK_EQ(normalizePath(L"This PC"), L"");
    CHECK_EQ(normalizePath(L"   "), L"");
    std::wstring cwd(GetCurrentDirectoryW(0, nullptr), L'\0');   // as long as it is, past MAX_PATH too
    cwd.resize(GetCurrentDirectoryW(DWORD(cwd.size()), cwd.data()));
    CHECK_EQ(resolveArgument(L"."), normalizePath(cwd));   // "kokodir ." from a terminal
    CHECK_EQ(resolveArgument(L"C:\\Windows\\"), L"C:\\Windows");
    CHECK_EQ(resolveArgument(L"C:"), L"C:\\");   // a drive alone is its root, as in Explorer
    CHECK_EQ(resolveArgument(L"C:Windows"), L"C:\\Windows");   // and so is it before a name
    CHECK_EQ(normalizePath(L"\\\\server\\share\\"), L"\\\\server\\share");
    // "\\?\" and "\\.\" are other ways to write a path, and the rest of the program takes the plain way apart.
    CHECK_EQ(normalizePath(L"\\\\?\\c:\\Windows\\"), L"C:\\Windows");
    CHECK_EQ(normalizePath(L"\\\\?\\C:"), L"C:\\");
    CHECK_EQ(normalizePath(L"\\\\.\\C:\\a\\..\\b"), L"C:\\b");
    CHECK_EQ(normalizePath(L"\\\\?\\UNC\\server\\share\\dir"), L"\\\\server\\share\\dir");
    CHECK_EQ(normalizePath(L"//?/unc/server/share/"), L"\\\\server\\share");
    CHECK_EQ(normalizePath(L"\\\\?\\Volume{0}\\dir"), L"\\\\?\\Volume{0}\\dir");   // no plain way to write it
    // Nor for a name that ends in a period or a blank: written the plain way, Windows would drop that end and name
    // another item ("data").
    CHECK_EQ(normalizePath(L"\\\\?\\C:\\data."), L"\\\\?\\C:\\data.");
    CHECK_EQ(normalizePath(L"\\\\?\\C:\\a \\b"), L"\\\\?\\C:\\a \\b");
    CHECK_EQ(verbatim(L"C:\\a:b"), L"\\\\?\\C:\\a:b");
    CHECK_EQ(verbatim(L"\\\\server\\share\\a"), L"\\\\?\\UNC\\server\\share\\a");
    CHECK_EQ(verbatim(L"\\\\?\\C:\\a "), L"\\\\?\\C:\\a ");
    CHECK_EQ(normalizePath(L" \"\\\\?\\C:\\a \" "), L"\\\\?\\C:\\a ");   // as Copy as path gives it
    // A program with arguments is no path: cut at the quote it would start without them.
    CHECK_EQ(normalizePath(L"\"\\\\?\\C:\\a b.exe\" x"), L"C:\\a b.exe\" x");
    CHECK_EQ(normalizePath(L"\\\\?\\C:\\a "), L"\\\\?\\C:\\a ");   // the blank is the name's own there
    CHECK_EQ(normalizePath(L"\\\\?\\C:\\data.\\.."), L"C:\\");   // that name gone, the plain way again
    // Behind "\\.\" too, "." and ".." go by name, typed alone or in a tab there.
    CHECK_EQ(normalizePath(L"\\\\.\\Volume{0}\\a\\.."), L"\\\\.\\Volume{0}");
    CHECK_EQ(normalizePath(joinPath(L"\\\\.\\Volume{0}\\a", L"..\\b")), L"\\\\.\\Volume{0}\\b");
    // A closing period stays only behind "\\?\": behind "\\.\" Windows drops it too, so the plain way is the same.
    CHECK_EQ(normalizePath(L"\\\\.\\C:\\x\\data."), L"C:\\x\\data");
    // Such a name anywhere in a path, whose end the plain way would lose (5.4); "." and ".." are no such names.
    CHECK(losesNameEnd(L"C:\\x\\data.") && losesNameEnd(L"C:\\data.\\x") && losesNameEnd(L"C:\\x\\data "));
    CHECK(losesNameEnd(L"report.") && !losesNameEnd(L"report.txt") && !losesNameEnd(L"C:\\x\\..\\.\\y"));
    CHECK(!losesNameEnd(L"C:\\") && !losesNameEnd(L"\\\\server\\share\\") && !losesNameEnd(L""));
    // A path with such a name goes as named, with "\\?\" in front; one without stays as it is.
    CHECK_EQ(asNamed(L"C:\\x\\data."), L"\\\\?\\C:\\x\\data.");
    CHECK_EQ(asNamed(L"\\\\srv\\share\\data."), L"\\\\?\\UNC\\srv\\share\\data.");
    CHECK_EQ(asNamed(L"C:\\x\\data"), L"C:\\x\\data");
    CHECK_EQ(asNamed(L"\\\\?\\C:\\x\\data."), L"\\\\?\\C:\\x\\data.");
    // So a name typed in such a folder, or "." there, keeps its period, which GetFullPathName would drop (5.3, 5.4).
    CHECK_EQ(normalizePath(asNamed(joinPath(L"C:\\x\\data.", L"logs"))), L"\\\\?\\C:\\x\\data.\\logs");
    CHECK_EQ(normalizePath(asNamed(joinPath(L"C:\\x\\data.", L"."))), L"\\\\?\\C:\\x\\data.");
    CHECK_EQ(normalizePath(asNamed(joinPath(L"C:\\x\\data.", L"..\\y"))), L"C:\\x\\y");
    CHECK_EQ(normalizePath(asNamed(joinPath(L"C:\\x", L"data."))), L"\\\\?\\C:\\x\\data.");
    CHECK_EQ(normalizePath(asNamed(joinPath(L"C:\\x", L"sub\\.."))), L"C:\\x");
    // Names that some Windows take for a device's, anywhere in a path, with an extension too (which of them this
    // Windows takes is its shell's to say: the self-test checks that); a share's server and share are no file names.
    using Names = std::vector<std::wstring>;
    CHECK(deviceLikeNames(L"C:\\x\\CON") == Names{L"CON"});
    CHECK(deviceLikeNames(L"C:\\com1\\y\\COM0") == (Names{L"com1", L"COM0"}));
    CHECK(deviceLikeNames(L"C:\\x\\LPT\u00B3.txt") == Names{L"LPT\u00B3.txt"});   // a raised 3: a digit to Windows
    CHECK(deviceLikeNames(L"nul") == Names{L"nul"});
    CHECK(deviceLikeNames(L"C:\\x\\aux.log") == Names{L"aux.log"});
    CHECK(deviceLikeNames(L"\\\\srv\\share\\x\\LPT1") == Names{L"LPT1"});
    CHECK(deviceLikeNames(L"\\\\con\\nul").empty());
    CHECK(deviceLikeNames(L"C:\\x\\CONx").empty() && deviceLikeNames(L"C:\\x\\COM10").empty());
    CHECK(deviceLikeNames(L"C:\\x\\data.").empty() && deviceLikeNames(L"C:\\x\\console.txt").empty());
    CHECK(deviceLikeNames(L"\\\\?\\C:\\x\\CON").empty() && deviceLikeNames(L"\\\\.\\C:\\x").empty());
    CHECK(deviceLikeNames(L"https://example.com/nul").empty() && deviceLikeNames(L"").empty());
    {   // A long path too: with its front it could be listed, but no command of the shell's would work on it.
        std::wstring deep = L"C:\\" + std::wstring(300, L'a');
        CHECK_EQ(normalizePath(L"\\\\?\\" + deep), deep);
    }
    {
        wchar_t windir[MAX_PATH];
        GetEnvironmentVariableW(L"SystemRoot", windir, MAX_PATH);
        CHECK(samePath(normalizePath(expandVars(L"%SystemRoot%")), windir));
    }
    // A folder may really be named "%TEMP%": only typed text has its variables expanded (5.3).
    CHECK_EQ(normalizePath(L"C:\\a\\%TEMP%\\.\\sub"), L"C:\\a\\%TEMP%\\sub");
    CHECK_EQ(resolveArgument(L"C:\\a\\%TEMP%"), L"C:\\a\\%TEMP%");   // "kokodir ." in such a folder
    // and a relative name ("kokodir x\%TEMP%"), which goes through the current folder
    CHECK_EQ(resolveArgument(L"x\\%TEMP%"), joinPath(cwd, L"x\\%TEMP%"));

    // childToward: selects the folder you came from after going up
    CHECK_EQ(childToward(L"C:\\Users", L"C:\\Users\\me\\Documents"), L"me");
    CHECK_EQ(childToward(L"C:\\", L"C:\\Users"), L"Users");
    CHECK_EQ(childToward(L"c:\\users", L"C:\\Users\\me"), L"me");
    CHECK_EQ(childToward(L"", L"D:\\Photos"), L"D:\\");
    CHECK_EQ(childToward(L"", L"\\\\server\\share\\x"), L"");   // from This PC only a drive leads on
    // A time Windows can't make a date of (past the year 30827) shows as none, as no time does.
    CHECK_EQ(formatTime(FILETIME{0, 0x80000000}), L"");
    CHECK_EQ(formatTime(FILETIME{}), L"");
    CHECK_EQ(childToward(L"C:\\Users", L"C:\\Users"), L"");
    CHECK_EQ(childToward(L"C:\\Use", L"C:\\Users\\me"), L"");
    CHECK_EQ(childToward(L"C:\\a", L"D:\\a\\b"), L"");
    CHECK_EQ(childToward(L"\\\\server\\share", L"\\\\server\\share\\x\\y"), L"x");
    // The same with "\\?\" in front of one: up from "\\?\C:\data." selects data. in C:\, then C:\ in This PC.
    CHECK_EQ(childToward(L"C:\\", L"\\\\?\\C:\\data."), L"data.");
    CHECK_EQ(childToward(L"\\\\server\\share", L"\\\\?\\UNC\\server\\share\\data."), L"data.");
    CHECK_EQ(childToward(L"", L"C:\\"), L"C:\\");
    CHECK_EQ(childToward(L"", L"\\\\?\\C:\\data."), L"C:\\");
    CHECK_EQ(childToward(L"", L"\\\\?\\C:"), L"C:\\");
    for (const std::wstring root : {L"\\\\?\\Volume{0}", L"\\\\?\\C:", L"\\\\?\\UNC\\srv\\share"})
        CHECK_EQ(childToward(root, root + L"\\x"), L"x");   // in front of both

    // isAbsolutePath: paths go to the folder loader, everything else is run as a command
    CHECK(isAbsolutePath(L"C:\\Windows"));
    CHECK(isAbsolutePath(L"D:\\"));
    CHECK(isAbsolutePath(L"\\\\server\\share"));
    CHECK(!isAbsolutePath(L"cmd"));
    CHECK(!isAbsolutePath(L"https://example.com"));
    CHECK(!isAbsolutePath(L"C:"));

    // isRelativePath: typed text that means a place in the current folder (after normalizePath), not a command
    CHECK(isRelativePath(L"."));
    CHECK(isRelativePath(L".\\sub"));
    CHECK(isRelativePath(L"..\\"));
    CHECK(isRelativePath(L"..\\other"));
    CHECK(isRelativePath(L"sub\\deeper"));
    CHECK(isRelativePath(L"a\\b.txt"));                    // a relative file: the loader opens it with Windows
    CHECK(isRelativePath(normalizePath(L"./sub")));
    // A web address without its scheme and with more than a name: with a / after its first word's www. name.
    CHECK(isWebPage(L"www.example.com/page") && isWebPage(L"www.example.com/") &&
          isWebPage(L" \"WWW.example.com:8080/a b\"") && isWebPage(L"www.example.com/?path=a\\b"));
    CHECK(!isWebPage(L"www.example.com") && !isWebPage(L"www.example.com\\page/sub") &&
          !isWebPage(L"www.example.com a/b") && !isWebPage(L"example.com/page") && !isWebPage(L"wwwroot/page") &&
          !isWebPage(L"sub/www.example.com/page") && !isWebPage(L"/www.example.com") && !isWebPage(L"") &&
          !isWebPage(L" "));
    CHECK(!isRelativePath(L"sub"));                      // a bare name: the list decides (hasFolder)
    CHECK(!isRelativePath(L"cmd"));
    CHECK(!isRelativePath(normalizePath(L"cmd /c dir")));
    CHECK(!isRelativePath(L"notepad a\\b.txt"));
    CHECK(!isRelativePath(normalizePath(L"https://example.com")) &&
          isAbsolutePath(normalizePath(L"\"C:\\Tools\\app.exe\" file.txt")));
    CHECK(!isRelativePath(L"shell:Downloads"));
    CHECK(!isRelativePath(L"C:\\Windows"));
    CHECK(!isRelativePath(L"\\\\server\\share"));
    CHECK(!isRelativePath(L""));
    // A server without a share is a (bad) network path, not a place here.
    CHECK(isAbsolutePath(L"\\\\server") && !isRelativePath(L"\\\\server") && isAbsolutePath(L"C:\\"));
    CHECK(!isAbsolutePath(L"C:a") && !isAbsolutePath(L"\\a") && !isAbsolutePath(L""));

    // parseCommandLine: switches, plus plain folders
    {
        CommandLine c = parseCommandLine({L".", L"--tab=C:\\A", L"--tab=c:\\a", L"-t=C:\\My Files\\"});
        CHECK(c.error.empty() && !c.help && !c.selfTest);   // c:\a is C:\A again: kept once
        CHECK(c.folders.size() == 3);
        CHECK_EQ(c.folders.size() == 3 ? c.folders[0] : L"", normalizePath(cwd));
        CHECK_EQ(c.folders.size() == 3 ? c.folders[1] : L"", L"C:\\A");
        CHECK_EQ(c.folders.size() == 3 ? c.folders[2] : L"", L"C:\\My Files");
        CHECK(parseCommandLine({}).folders.empty());
        CHECK(parseCommandLine({L"-h"}).help && parseCommandLine({L"-?"}).help);
        CHECK(parseCommandLine({L"--selftest"}).selfTest);
        CHECK_EQ(parseCommandLine({L"-x"}).error, L"Unknown option: -x");
        // A network folder comes out as itself, and a name that starts with "-" is a folder too. No folder fails the
        // check, not the run.
        auto first = [](const CommandLine& line) { return line.folders.empty() ? std::wstring() : line.folders[0]; };
        CHECK_EQ(first(parseCommandLine({L"--tab=\\\\nas\\share\\"})), L"\\\\nas\\share");
        // cmd turns `kokodir "C:\"` into the argument C:" (trailing quote): cleaned to the drive root, not C:'s cwd.
        CHECK_EQ(first(parseCommandLine({L"C:\""})), L"C:\\");
        CommandLine dash = parseCommandLine({L"--tab=-h"});
        CHECK(dash.error.empty() && !dash.help && dash.folders.size() == 1 && dash.folders[0].ends_with(L"\\-h"));
        // A trailing backslash is the same folder (one tab), and -t= takes a name starting with "-" as a folder too.
        CHECK(parseCommandLine({L"C:\\A", L"-t=C:\\A\\"}).folders.size() == 1);
        CommandLine td = parseCommandLine({L"-t=-h"});
        CHECK(td.error.empty() && td.folders.size() == 1 && td.folders[0].ends_with(L"\\-h"));
        CHECK(!parseCommandLine({L"--tab=C:\\A", L"-q"}).error.empty());
        CHECK(!parseCommandLine({L"-n"}).error.empty());               // -n no longer exists
        CHECK(!parseCommandLine({L"-tC:\\A"}).error.empty());          // nor -t without "="
        // "This PC" is This PC, "", as in the address bar, once; blanks or quotes alone name no folder (5.10).
        CHECK(parseCommandLine({L"This PC", L"--tab=\"this pc\""}).folders == std::vector<std::wstring>{L""});
        CHECK(parseCommandLine({L" ", L"\"\"", L"--tab="}).folders.empty());
    }

    // tabArgument: the folder a new window gets (5.8) comes back whole through Windows' command-line rules, a root's
    // closing backslash and a name that looks like an option or a variable included.
    for (const wchar_t* folder : {L"C:\\My Files", L"D:\\", L"\\\\nas\\share", L"C:\\-h", L"C:\\x\\%TEMP%",
                                  L"C:\\\u5831\u544A\\new folder"}) {
        std::vector<std::wstring> words = commandLineWords(L"kokodir.exe " + tabArgument(folder));
        CHECK(words.size() == 2);
        CommandLine c = parseCommandLine(std::vector<std::wstring>(words.begin() + 1, words.end()));
        CHECK(c.error.empty() && c.folders.size() == 1);
        CHECK_EQ(c.folders.empty() ? L"" : c.folders[0], folder);
    }
    // The parser would mend "D:\" (a stray closing quote goes, and D: means D:\), but the quoting is right by itself.
    CHECK_EQ(tabArgument(L"D:\\"), L"--tab=\"D:\\\\\"");

    // PowerShell's own prompt, where an Enter starts a fresh line (5.10), and not a script's question or a line typed
    // after the prompt, which the Enter would answer or run.
    CHECK(isPowerShellPrompt(L"PS C:\\> ") && isPowerShellPrompt(L"PS C:\\Users\\me\\My Files> "));
    for (const wchar_t* text : {L"Opening the logs... ",
                                L"[Y] Yes  [A] Yes to All  [N] No  [L] No to All  [S] Suspend  [?] Help "
                                L"(default is \"Y\"): ",
                                L"type something: ", L">> ", L"PS C:\\> abc", L""})
        CHECK(!isPowerShellPrompt(text));

    // cascade: a title bar down and right, the same size; back at the work area's top left where it would leave it.
    {
        auto same = [](const RECT& a, const RECT& b) { return EqualRect(&a, &b) != 0; };
        RECT work{0, 0, 1920, 1040};
        CHECK(same(cascade({100, 100, 900, 700}, work, 30), {130, 130, 930, 730}));
        CHECK(same(cascade({100, 400, 900, 1010}, work, 30), {130, 430, 930, 1040}));   // just fits
        CHECK(same(cascade({100, 420, 900, 1020}, work, 30), {0, 0, 800, 600}));        // past the bottom
        CHECK(same(cascade({1500, 100, 1900, 700}, work, 30), {0, 0, 400, 600}));       // past the right edge
        CHECK(same(cascade({0, 0, 1920, 1040}, work, 30), {0, 0, 1920, 1040}));         // as big as the work area
        // A monitor left of the main one, with its taskbar at the top: its work area doesn't start at 0.
        RECT left{-1920, 40, 0, 1080};
        CHECK(same(cascade({-1800, 100, -1000, 700}, left, 30), {-1770, 130, -970, 730}));
        CHECK(same(cascade({-1800, 20, -1000, 620}, left, 10), {-1920, 40, -1120, 640}));   // above the work area
    }

    // samePath / extensionOf
    CHECK(samePath(L"C:\\Users", L"c:\\USERS"));
    CHECK(!samePath(L"C:\\Users", L"C:\\User"));
    CHECK_EQ(extensionOf(L"Photo.JPG"), L".jpg");
    CHECK_EQ(extensionOf(L"README"), L"");
    // As Windows finds one (PathFindExtensionW): none with a blank or a backslash after the period (5.3).
    CHECK_EQ(extensionOf(L"Mr. Smith"), L"");
    CHECK_EQ(extensionOf(L"v1.2\\notes"), L"");
    CHECK_EQ(extensionOf(L"v1.2 notes.txt"), L".txt");
    CHECK(isShortcut(L"C:\\Bookmarks\\Work.LNK") && isShortcut(L"site.url") && !isShortcut(L"notes.txt"));

    // sortItems: folders first, natural number order, ties by name
    {
        std::vector<Item> v = {file(L"file10.txt", 5), file(L"b", 0, true), file(L"file2.txt", 50),
                               file(L"a", 0, true), file(L"notes.md", 1)};
        sortItems(v, SortKey::Name, true);
        CHECK_EQ(names(v), L"a,b,file2.txt,file10.txt,notes.md");
        sortItems(v, SortKey::Name, false);
        CHECK_EQ(names(v), L"b,a,notes.md,file10.txt,file2.txt");
        sortItems(v, SortKey::Size, false);
        CHECK_EQ(names(v), L"b,a,file2.txt,file10.txt,notes.md");
        sortItems(v, SortKey::Size, true);   // 7.1: each column in both directions, folders first either way
        CHECK_EQ(names(v), L"a,b,notes.md,file10.txt,file2.txt");
    }

    // sortItems by date, both directions; equal dates fall back to the name
    {
        std::vector<Item> v = {dated(L"x.txt", 3), dated(L"y.txt", 1), dated(L"p.txt", 2), dated(L"q.txt", 2),
                               file(L"a", 0, true)};
        sortItems(v, SortKey::Modified, true);
        CHECK_EQ(names(v), L"a,y.txt,p.txt,q.txt,x.txt");
        sortItems(v, SortKey::Modified, false);
        CHECK_EQ(names(v), L"a,x.txt,q.txt,p.txt,y.txt");
    }

    // Names outside ASCII (Chinese, an emoji as a surrogate pair) and a path far beyond MAX_PATH
    CHECK_EQ(leafName(L"C:\\\u5831\u544A\\\U0001F600.JPG"), L"\U0001F600.JPG");
    CHECK_EQ(parentPath(L"C:\\\u5831\u544A\\\U0001F600.JPG"), L"C:\\\u5831\u544A");
    CHECK_EQ(joinPath(L"C:\\\u5831\u544A", L"\U0001F600.JPG"), L"C:\\\u5831\u544A\\\U0001F600.JPG");
    CHECK_EQ(extensionOf(L"\U0001F600.JPG"), L".jpg");
    CHECK_EQ(normalizePath(L"c:/\u5831\u544A/"), L"C:\\\u5831\u544A");
    {
        std::wstring deep = L"C:\\" + std::wstring(300, L'a') + L"\\b";   // 305 characters
        CHECK_EQ(normalizePath(deep + L"\\"), deep);
        CHECK_EQ(parentPath(deep), deep.substr(0, 303));
        CHECK_EQ(leafName(deep), L"b");
    }

    // sortItems by Type uses the type name shown in the list (when known), like Explorer
    auto type = [](const wchar_t* name) { return std::make_shared<const std::wstring>(name); };
    {
        std::vector<Item> v = {file(L"b.txt"), file(L"a.zip"), file(L"c.docx"), file(L"a.txt"), file(L"c.txt")};
        v[0].type = type(L"Text Document");
        v[1].type = type(L"Compressed (zipped) Folder");
        v[2].type = type(L"Microsoft Word Document");
        v[3].type = type(L"Text Document");   // the same type: by name
        v[4].type = type(L"text document");   // the same but for letter case: by name too
        sortItems(v, SortKey::Type, true);
        CHECK_EQ(names(v), L"a.zip,c.docx,a.txt,b.txt,c.txt");
        sortItems(v, SortKey::Type, false);
        CHECK_EQ(names(v), L"c.txt,b.txt,a.txt,c.docx,a.zip");
    }

    // A type the shell names as blank is known too: it sorts first, not by its extension among the others
    {
        std::vector<Item> v = {file(L"z.cfg"), file(L"y.bat"), file(L"x.zip")};
        v[0].type = type(L"");
        v[1].type = type(L"Windows Batch File");
        v[2].type = type(L"Compressed (zipped) Folder");
        sortItems(v, SortKey::Type, true);
        CHECK_EQ(names(v), L"z.cfg,x.zip,y.bat");
    }

    // kokodir.ini's [Window] section, read in one go: keys in lower case, the first of one there twice, no spaces,
    // tabs, carriage returns or quotes round them, and a line that is no key left out
    {
        const wchar_t text[] = L"X=10\0 Width = 300 \0x=99\0Quoted=\"5\"\0junk\0\tTab\r=\t7\r\0";
        std::map<std::wstring, std::wstring> v = parseIniSection(std::wstring_view(text, std::size(text) - 1));
        CHECK(v.size() == 4 && !v.count(L"junk"));
        CHECK_EQ(v[L"x"], L"10");
        CHECK_EQ(v[L"width"], L"300");
        CHECK_EQ(v[L"quoted"], L"5");
        CHECK_EQ(v[L"tab"], L"7");
    }

    // iniText: kokodir.ini saved by hand as UTF-8 with its mark is read as UTF-8, the mark dropped, so the first
    // section keeps its name when the file is turned into UTF-16 for Home (5.11); a plain ASCII one stays as it is.
    CHECK_EQ(iniText("\xEF\xBB\xBF[Window]\r\nHome=C:\\caf\xC3\xA9\r\n"), L"[Window]\r\nHome=C:\\café\r\n");
    CHECK_EQ(iniText("[Window]\r\nX=1\r\n"), L"[Window]\r\nX=1\r\n");
    CHECK_EQ(iniText(""), L"");

    // sortItems orders names exactly as Windows' StrCmpLogicalW (Explorer) does, tricky names included
    {
        std::vector<std::wstring> want = {L"file10", L"file2", L"File1", L"file01", L"file 1", L"file_1", L"file-1",
            L"file1a", L"a", L"_a", L"(a)", L"!a", L"a b", L"New folder (10)", L"New folder", L"New folder (2)", L"v1.10",
            L"v1.2.9", L"報告10.pdf", L"報告2.pdf", L"１２", L"äbc", L"abc", L"straße",
            L"strasse", L"\U0001F600.jpg", L"12345678901234567891", L"12345678901234567890", L"IMG_0100.JPG", L"img_0099.jpg"};
        std::vector<Item> v;
        for (const std::wstring& n : want) v.push_back(file(n.c_str()));
        sortItems(v, SortKey::Name, true);
        std::stable_sort(want.begin(), want.end(),
                         [](const std::wstring& a, const std::wstring& b) { return StrCmpLogicalW(a.c_str(), b.c_str()) < 0; });
        std::wstring expected;
        for (const std::wstring& n : want) expected += (expected.empty() ? L"" : L",") + n;
        CHECK_EQ(names(v), expected);
    }

    // rowAfterDeleting: the item that takes the first deleted one's place, else the one before it
    CHECK(rowAfterDeleting({3, 4, 5}, 10) == 6);
    CHECK(rowAfterDeleting({9}, 10) == 8);
    CHECK(rowAfterDeleting({0, 9}, 10) == 1);   // not contiguous: row 1 moves into row 0's place
    CHECK(rowAfterDeleting({2, 7}, 10) == 3);
    CHECK(rowAfterDeleting({0, 1, 2, 3, 4, 5, 6, 7, 8, 9}, 10) == -1);
    CHECK(rowAfterDeleting({}, 5) == -1);

    // ItemFilter
    auto matchesFilter = [](const Item& it, const wchar_t* filter) { return ItemFilter(filter).matches(it); };
    CHECK(matchesFilter(file(L"Holiday Photo.jpg"), L"photo"));
    CHECK(matchesFilter(file(L"Holiday Photo.jpg"), L""));
    CHECK(!matchesFilter(file(L"Holiday Photo.jpg"), L"video"));
    CHECK(matchesFilter(file(L"report.PDF"), L"*.pdf"));
    CHECK(!matchesFilter(file(L"report.pdf.txt"), L"*.pdf"));
    // Letters beyond English, and their case: Windows' own matcher missed these under a Chinese code page.
    CHECK(matchesFilter(file(L"資料.txt"), L"資*"));
    CHECK(matchesFilter(file(L"ÄBC.txt"), L"äbc*"));
    CHECK(matchesFilter(file(L"a.png"), L"*.jpg; *.png") && !matchesFilter(file(L"a.gif"), L"*.jpg;*.png"));
    // Spaces round a pattern are no part of it.
    CHECK(matchesFilter(file(L"a.jpg"), L"*.jpg ; *.png") && matchesFilter(file(L"a.pdf"), L"*.pdf "));
    CHECK(matchesFilter(file(L"abc"), L"a?c") && !matchesFilter(file(L"ac"), L"a?c"));
    // '?' is one character, and one like an emoji is two UTF-16 units. Half of one, in a broken name, is one.
    CHECK(matchesFilter(file(L"\U0001F600.txt"), L"?.txt") && !matchesFilter(file(L"\U0001F600.txt"), L"??.txt"));
    CHECK(matchesFilter(file(L"a\U0001F600z"), L"a?z") && matchesFilter(file(L"\U0001F600\U0001F601"), L"??"));
    CHECK(matchesFilter(file(L"a\U0001F600z"), L"*?z") && !matchesFilter(file(L"\U0001F600"), L"*??"));
    CHECK(matchesFilter(file(L"a\xD83Dz"), L"a?z"));
    {
        // One filter, made once, for many items: what one item left behind doesn't count for the next.
        ItemFilter wild(L"*.PDF; b*");
        CHECK(wild.matches(file(L"long enough to need room.pdf")) && !wild.matches(file(L"a.txt")));
        CHECK(wild.matches(file(L"B")) && !wild.matches(file(L"a")));
        ItemFilter plain(L"OTO");
        CHECK(plain.matches(file(L"Holiday Photo.jpg")) && !plain.matches(file(L"video.mp4")));
    }
    {
        // Windows' matcher took 8.8 s here, 4 to 9 times longer with each star; the filter runs it on every file.
        ULONGLONG best = ~0ULL;
        for (int round = 0; round < 3; ++round) {   // the best of three: a busy PC can hold one of them up
            ULONGLONG start = GetTickCount64();
            CHECK(!matchesFilter(file(std::wstring(40, L'a').c_str()), L"*a*a*a*a*a*a*a*b"));
            best = std::min(best, GetTickCount64() - start);
        }
        CHECK(best < 100);
    }

    // listFolder
    {
        Listing l = listFolder(L"C:\\Windows", false);
        CHECK(l.error == 0);
        CHECK(!l.items.empty());
        bool dots = false;
        for (const auto& it : l.items) dots |= it.name == L"." || it.name == L"..";
        CHECK(!dots);
        CHECK(listFolder(L"C:\\definitely\\not\\here", false).error != 0);
        CHECK(!listFolder(L"", false).items.empty());   // at least one drive
        // A path that is a file is reported as such (the app then opens the file instead).
        Listing asFile = listFolder(exePath(), false);
        CHECK(asFile.error != 0 && asFile.isFile);
        CHECK(!listFolder(L"C:\\definitely\\not\\here", false).isFile);
        // A tab's own folder that turns out to be a file reads the folder it is in, and names the file.
        Listing tabOnFile = listTabFolder(exePath(), false);
        CHECK(tabOnFile.error == 0 && samePath(tabOnFile.path, parentPath(exePath())) &&
              samePath(tabOnFile.file, leafName(exePath())) && !tabOnFile.items.empty());
        Listing tabOnFolder = listTabFolder(L"C:\\Windows", false);
        CHECK(tabOnFolder.error == 0 && samePath(tabOnFolder.path, L"C:\\Windows") && tabOnFolder.file.empty());
        CHECK(listTabFolder(L"C:\\definitely\\not\\here", false).error != 0);
        // A read that a newer load replaced stops early, keeping nothing (System32 has hundreds of entries).
        wchar_t sys[MAX_PATH];
        GetSystemDirectoryW(sys, MAX_PATH);
        Listing stopped = listFolder(sys, false, [] { return true; });
        CHECK(stopped.error == ERROR_OPERATION_ABORTED && stopped.items.empty());
        CHECK(listFolder(sys, false, [] { return false; }).items.size() > 256);
    }

    // dropKeys: a plain drag that could move files goes on as a right-button drag, so Windows asks (5.8); a key held, a
    // drag that can only copy, a right-drag and the drop itself (no button down) go on as they are.
    {
        DWORD any = DROPEFFECT_COPY | DROPEFFECT_MOVE | DROPEFFECT_LINK;
        CHECK(dropKeys(MK_LBUTTON, any) == MK_RBUTTON);
        CHECK(dropKeys(MK_LBUTTON, DROPEFFECT_MOVE) == MK_RBUTTON);
        CHECK(dropKeys(MK_LBUTTON | MK_CONTROL, any) == (MK_LBUTTON | MK_CONTROL));
        CHECK(dropKeys(MK_LBUTTON | MK_SHIFT, any) == (MK_LBUTTON | MK_SHIFT));
        CHECK(dropKeys(MK_LBUTTON | MK_ALT, any) == (MK_LBUTTON | MK_ALT));
        CHECK(dropKeys(MK_LBUTTON, DROPEFFECT_COPY | DROPEFFECT_LINK) == MK_LBUTTON);
        CHECK(dropKeys(MK_RBUTTON, any) == MK_RBUTTON);
        CHECK(dropKeys(0, any) == 0);
    }

    // dropBack: a drop into the folder the files are in, into a folder they carry or into a folder inside that one
    // leaves them where they are (4.8); a folder whose name only starts the same is another folder.
    {
        std::vector<std::wstring> file{L"C:\\w\\a.txt"}, both{L"C:\\w\\a.txt", L"C:\\w\\sub"};
        CHECK(dropBack(L"C:\\w", file) == DropBack::source);
        CHECK(dropBack(L"c:\\W", file) == DropBack::source);
        CHECK(dropBack(L"C:\\w\\sub", both) == DropBack::itself);
        CHECK(dropBack(L"C:\\w\\SUB\\in", both) == DropBack::itself);
        CHECK(!dropBack(L"C:\\w\\sub2", both));
        CHECK(!dropBack(L"C:\\other", both));
        CHECK(!dropBack(L"C:\\w", {}));
        CHECK(dropBack(L"C:\\", {L"C:\\a.txt"}) == DropBack::source);
        CHECK(dropBack(L"\\\\srv\\share", {L"\\\\srv\\share\\a.txt"}) == DropBack::source);
        CHECK(dropBack(L"\\\\srv\\share\\d\\e", {L"\\\\srv\\share\\d"}) == DropBack::itself);
    }

    // A command's codes (5.12): filled in with the selection in the folder shown.
    {
        const std::wstring home = L"C:\\Users\\me", dir = L"D:\\my work";
        const std::vector<std::wstring> three{L"a b.txt", L"c.mp4", L"-x"};
        // The runs a line makes, | between them, or what is wrong.
        auto runs = [&](const std::wstring& line, const std::wstring& in = L"D:\\my work",
                        const std::vector<std::wstring>& names = {L"a b.txt", L"c.mp4", L"-x"},
                        const SYSTEMTIME* now = nullptr) {
            Filled f = fillCodes(line, in, names, home, CP_ACP, now);
            std::wstring all;
            for (const std::wstring& run : f.runs) all += (all.empty() ? L"" : L"|") + run;
            return f.error.empty() ? all : L"error: " + f.error;
        };
        // A line with no code is as typed, blanks and all.
        CHECK_EQ(runs(L" git  log "), L" git  log ");
        CHECK(!fillCodes(L"git log", dir, three, home).used && fillCodes(L"tool %d", dir, {}, home).used);
        // %f, %n and %b: a run for each selected item, in the list's order. A name is relative to the folder shown,
        // never an option, and a word with a blank gets quotes.
        CHECK_EQ(runs(L"ffmpeg -i %f %d\\out.mp4"),
                 L"ffmpeg -i \"D:\\my work\\a b.txt\" \"D:\\my work\\out.mp4\"|"
                 L"ffmpeg -i \"D:\\my work\\c.mp4\" \"D:\\my work\\out.mp4\"|"
                 L"ffmpeg -i \"D:\\my work\\-x\" \"D:\\my work\\out.mp4\"");
        CHECK_EQ(runs(L"ffmpeg -i %n %b.mkv"),
                 L"ffmpeg -i \"a b.txt\" \"a b.mkv\"|ffmpeg -i c.mp4 c.mkv|ffmpeg -i .\\-x .\\-x.mkv");
        // Nor a name another sign starts: nvim runs "+!cmd" as a command, gcc reads "@file" as its arguments. A letter
        // in any script, a digit, "." and "_" start names that stay as they are.
        CHECK_EQ(runs(L"tool %N", dir, {L"+!calc", L"@x", L"~y", L"資料.txt", L"_a", L".gitignore", L"7z"}),
                 L"tool .\\+!calc .\\@x .\\~y 資料.txt _a .gitignore 7z");
        // A value with ' [ or { gets quotes too: a program built with Cygwin or MSYS2 (Git's ls, rsync) takes ' for a
        // quote and [ or { for a pattern of names, in a word without quotes. What is typed stays as it is.
        CHECK_EQ(runs(L"tool %N", dir, {L"it's.txt", L"a[1].txt", L"{a,b}.txt", L"a]b}.txt"}),
                 L"tool \"it's.txt\" \"a[1].txt\" \".\\{a,b}.txt\" a]b}.txt");
        CHECK_EQ(runs(L"tool --in=%n x'y [z]", dir, {L"it's"}), L"tool \"--in=it's\" x'y [z]");
        CHECK_EQ(runs(L"tool '%n'", dir, {L"a.txt"}), L"tool 'a.txt'");
        // %F and %N: one run, each item a word of its own.
        CHECK_EQ(runs(L"7z a backup.7z %F"),
                 L"7z a backup.7z \"D:\\my work\\a b.txt\" \"D:\\my work\\c.mp4\" \"D:\\my work\\-x\"");
        CHECK_EQ(runs(L"tool %N --all"), L"tool \"a b.txt\" c.mp4 .\\-x --all");
        Filled all = fillCodes(L"tool %F", dir, three, home);
        const std::vector<std::wstring> allWords{L"tool", L"D:\\my work\\a b.txt", L"D:\\my work\\c.mp4", L"D:\\my work\\-x"};
        CHECK(!all.runs.empty() && commandLineWords(all.runs[0]) == allWords);
        // %d needs no selection; %% is a percent sign; a code that a letter or digit follows is none, so that a
        // Windows variable that is not set stays as it is.
        CHECK_EQ(runs(L"tool %d", dir, {}), L"tool \"D:\\my work\"");
        CHECK_EQ(runs(L"tool 50%% %%f"), L"tool 50% %f");
        CHECK_EQ(runs(L"tool %NVM_HOME%\\x %fx %b2 100%"), L"tool %NVM_HOME%\\x %fx %b2 100%");
        CHECK_EQ(runs(L"tool %b_small.mp4 %n."), L"tool \"a b_small.mp4\" \"a b.txt.\"|tool c_small.mp4 c.mp4.|"
                                                 L"tool .\\-x_small.mp4 .\\-x.");
        // Inside a word a name can't be taken for an option, and goes in as it is: "bak_.\-x" would be a folder's.
        CHECK_EQ(runs(L"tool bak_%n x%e --in=%n", dir, {L"-x.txt"}), L"tool bak_-x.txt x-x --in=.\\-x.txt");
        // %b keeps a name that is all extension, and takes only the last one.
        CHECK_EQ(runs(L"tool %b", dir, {L".gitignore", L"a.tar.gz", L"folder"}), L"tool .gitignore|tool a.tar|tool folder");
        // %e (Nemo's): the first selected item's name without its extension, in one run, as Send to names a zip after one of
        // them; in a line that runs once for each, the first's in each. Never an option either.
        CHECK_EQ(runs(L"7zr a %e.7z %N", dir, {L"a-1.txt", L"a-2.txt", L"a-3.txt"}), L"7zr a a-1.7z a-1.txt a-2.txt a-3.txt");
        CHECK_EQ(runs(L"tool %e.7z %n", dir, {L"a b.txt", L"c.mp4"}), L"tool \"a b.7z\" \"a b.txt\"|tool \"a b.7z\" c.mp4");
        CHECK_EQ(runs(L"tool %e.7z", dir, {L"-x.txt"}), L"tool .\\-x.7z");
        CHECK_EQ(runs(L"tool %e.7z", dir, {}), L"error: %e needs a selected item: select one in the list first");
        CHECK_EQ(runs(L"tool %ex %e2"), L"tool %ex %e2");
        // A folder has no extension: its name stays whole in %b and %e ("v1.2"), as Send to keeps it in the zip's.
        Filled folder = fillCodes(L"tool %e %b", dir, {L"v1.2", L"a.txt"}, home, CP_ACP, nullptr, {true, false});
        const std::vector<std::wstring> folderRuns{L"tool v1.2 v1.2", L"tool v1.2 a"};
        CHECK(folder.runs == folderRuns);
        // %p (Nemo's): the folder shown's name, whole (photos.7z inside photos), needing no selection; a share's own name; a
        // drive's letter for its top folder, whose name as shown ("USB (E:)") has a ":" that no file name can.
        CHECK_EQ(runs(L"7zr a %p.7z %N", L"D:\\work\\photos", {L"a.jpg", L"b.jpg"}), L"7zr a photos.7z a.jpg b.jpg");
        CHECK_EQ(runs(L"tool %p.7z", L"D:\\my work\\v1.2 -x", {}), L"tool \"v1.2 -x.7z\"");
        CHECK_EQ(runs(L"tool %p", L"D:\\w\\-x", {}), L"tool .\\-x");
        CHECK_EQ(runs(L"tool %p", L"\\\\srv\\photos", {}), L"tool photos");
        CHECK_EQ(runs(L"tool %p.7z", L"E:\\", {}), L"tool E.7z");
        CHECK_EQ(runs(L"tool %p", L"", {}), L"error: %p needs a folder shown: open one first");
        CHECK_EQ(runs(L"tool %p.7z", L"\\\\?\\Volume{1}\\", {}),
                 L"error: %p: \\\\?\\Volume{1}\\ has no name of its own; %d gives its path");
        CHECK_EQ(runs(L"tool %%p %d", L"\\\\?\\Volume{1}\\", {}), L"tool %p \"\\\\?\\Volume{1}\\\\\"");
        CHECK_EQ(runs(L"tool %p.7z", L"\\\\?\\Volume{1}", {}),   // as a tab holds it, without the last backslash
                 L"error: %p: \\\\?\\Volume{1} has no name of its own; %d gives its path");
        // A letter outside ASCII ends a code, so a name can go on in Chinese: "%b\x5099\x4EFD" is "a" and the rest.
        CHECK_EQ(runs(L"tool %b\x5099\x4EFD.7z", dir, {L"a.txt"}), L"tool a\x5099\x4EFD.7z");
        CHECK_EQ(runs(L"7zr a %d.7z %N", L"D:\\work\\photos", {L"a.jpg"}), L"7zr a D:\\work\\photos.7z a.jpg");
        // Quotes typed round a word stay one pair round it, the backslashes it ends in doubled; a value that ends in
        // a backslash takes the one typed after it.
        CHECK_EQ(runs(L"tool \"%d\" %d %d\\x \"\"", L"E:\\", {}), L"tool \"E:\\\\\" E:\\ E:\\x \"\"");
        // What can't be filled in: nothing selected, no folder, %F or %N inside a word, a code in the program's word,
        // quotes not round a whole word. The line is then as typed.
        CHECK_EQ(runs(L"tool %d %f", dir, {}), L"error: %f needs a selected item: select one in the list first");
        CHECK_EQ(runs(L"tool %N", dir, {}), L"error: %N needs a selected item: select one in the list first");
        CHECK_EQ(runs(L"tool %d", L""), L"error: %d needs a folder shown: open one first");
        CHECK_EQ(runs(L"tool 50%%", L"", {}), L"tool 50%");
        CHECK_EQ(runs(L"tool x%F"), L"error: %F stands alone, as a word of its own");
        CHECK_EQ(runs(L"tool \"%N\""), L"error: %N stands alone, as a word of its own");
        CHECK_EQ(runs(L"%f"), L"error: The program can't come from a code: write its name");
        CHECK_EQ(runs(L"%d\\tool.exe x"), L"error: The program can't come from a code: write its name");
        CHECK_EQ(runs(L"tool /D:\"%d\""), L"error: In a line with codes, quotes go round a whole word");
        CHECK_EQ(runs(L"tool \"a\\\" %d\""), L"error: In a line with codes, quotes go round a whole word");
        CHECK_EQ(runs(L"tool %d \"open"), L"error: In a line with codes, quotes go round a whole word");
        // No name Windows makes has a quote, but a server could send one: the word it is in would end there.
        CHECK_EQ(runs(L"tool %n", dir, {L"a\" --x \"b"}),
                 L"error: A quote in a\" --x \"b would end the word it is in: rename it first");
        Filled wrong = fillCodes(L"tool x%F", dir, three, home);
        CHECK(!wrong.used && wrong.runs == std::vector<std::wstring>{L"tool x%F"});
        // How plain the values are that went in: the least of them counts.
        CHECK(leavesNetworkFolder(L"C:\\x\\ubuntu2204.exe") && leavesNetworkFolder(L"debian.exe") &&
              !leavesNetworkFolder(L"C:\\x\\7zr.exe"));
        CHECK(fillCodes(L"tool %b", L"D:\\w", {L"ab_1.txt"}, home).plain == 3 &&
              fillCodes(L"tool %f", L"D:\\w", {L"ab_1.txt"}, home).plain == 2 &&
              fillCodes(L"tool %n", L"D:\\w", {L"a b"}, home).plain == 1 &&
              fillCodes(L"tool %n %b", L"D:\\w", {L"a&b.txt"}, home).plain == 0 &&
              fillCodes(L"tool %n", L"D:\\w", {L"100%.txt"}, home).plain == 0 &&
              fillCodes(L"tool 50%% x", L"D:\\w", {}, home).plain == 3);
        // PowerShell reads a -Command's words again as code: a blank in a value would split it there (".. -Recurse"
        // to Remove-Item); a script after -File gets none either. A backslash it takes as it is; cmd takes a blank in
        // quotes (5.12).
        CHECK(fillCodes(L"powershell -c Get-FileHash %n", L"D:\\w", {L"my file.txt"}, home).plain <
                  shellOf(L"C:\\Windows\\System32\\WindowsPowerShell\\v1.0\\powershell.exe") &&
              fillCodes(L"pwsh -c Remove-Item %n", L"D:\\w", {L".. -Recurse"}, home).plain < shellOf(L"pwsh.exe") &&
              fillCodes(L"x.ps1 %n", L"D:\\w", {L"a b"}, home).plain < shellOf(L"D:\\w\\x.ps1") &&
              fillCodes(L"pwsh -File \"my script.ps1\" %n", L"D:\\w", {L"a b.txt"}, home).plain < shellOf(L"pwsh") &&
              fillCodes(L"powershell -c Get-FileHash %f", L"D:\\w", {L"ab_1.txt"}, home).plain >=
                  shellOf(L"powershell.exe") &&
              fillCodes(L"cmd /c type %n", L"D:\\w", {L"a b.txt"}, home).plain >= shellOf(L"cmd.exe"));
        // ssh, the other Unix shells and WSL's distributions join their arguments into one line for a shell, as bash
        // -c does: no backslash or blank either. conhost runs any of them.
        for (const wchar_t* shell : {L"ssh.exe", L"zsh", L"fish.exe", L"dash", L"busybox.exe", L"ubuntu2204.exe",
                                     L"debian.exe", L"kali.exe", L"plink.exe", L"conhost.exe"})
            CHECK(shellOf(shell) == shellOf(L"bash.exe"));
        CHECK(shellOf(L"bash.exe") > shellOf(L"pwsh.exe") && shellOf(L"pwsh.exe") > shellOf(L"cmd.exe") &&
              shellOf(L"cmd.exe") > shellOf(L"7zr.exe"));
        // So do mintty, Git's git-bash, BusyBox in any build and MSYS2's launchers.
        for (const wchar_t* shell : {L"mintty.exe", L"git-bash.exe", L"busybox64u.exe", L"ucrt64.exe", L"mingw64.exe",
                                     L"msys2.exe", L"clang64.exe"})
            CHECK(shellOf(shell) == shellOf(L"bash.exe"));
        // A shell that starts another (cmd /c powershell, sudo cmd) hands it the values, which a blank would split
        // there again: any other word of a shell's line that names a shell or a launcher counts, split at cmd's
        // operators too and up to a "/", the first such word kept for the message; a value never does. A false hit only
        // makes the line stricter (findstr /i bash, a folder D:\ISO\Ubuntu).
        Filled through = fillCodes(L"cmd /c powershell -c Copy-Item %n backup", L"D:\\w", {L"old notes.txt"}, home);
        CHECK(through.innerWord == L"powershell" && through.plain < 2);
        Filled glued = fillCodes(L"cmd /c cd&&powershell -c Remove-Item %n", L"D:\\w", {L".. -Recurse"}, home);
        CHECK(glued.innerWord == L"powershell" && glued.plain < 2);
        for (const wchar_t* line :
             {L"cmd /c start powershell -NoExit -c Remove-Item %n", L"cmd /c type %n | bash -c x",
              L"cmd /c \"C:\\Program Files\\Git\\bin\\bash\" -c \"rm %n\"", L"cmd /k findstr /i bash %n",
              L"cmd /c powershell/c Remove-Item %n", L"cmd /c cmd/c type %n", L"sudo cmd /c %n",
              L"cmd /c copy %n D:\\ISO\\Ubuntu", L"cmd /k docker run --rm -v %d:/data alpine ls"})
            CHECK(!fillCodes(line, L"D:\\w", {L"a.txt"}, home).innerWord.empty());
        // The one that takes least is kept: a Unix shell or WSL started so takes no "\" either (cmd /c wsl cat %f).
        CHECK(fillCodes(L"cmd /c powershell -c wsl cat %n", L"D:\\w", {L"a.txt"}, home).innerWord == L"wsl" &&
              fillCodes(L"sudo cmd /c powershell -c rem %n", L"D:\\w", {L"a.txt"}, home).innerWord == L"cmd");
        CHECK(fillCodes(L"cmd /c type %n", L"D:\\w", {L"bash"}, home).innerWord.empty() &&
              fillCodes(L"cmd /k build.bat %n", L"D:\\w", {L"a.txt"}, home).innerWord.empty() &&
              fillCodes(L"findstr /i bash %n", L"D:\\w", {L"a.txt"}, home).innerWord.empty() &&
              fillCodes(L"7zr a ubuntu-backup.7z %N", L"D:\\w", {L"a b.txt"}, home).innerWord.empty() &&
              fillCodes(L"\"C:\\Program Files\\Git\\bin\\bash.exe\" -c \"ls %n\"", L"D:\\w", {L"a.txt"}, home)
                  .innerWord.empty() &&
              fillCodes(L"\"D:\\Program Files\\cmd tools\\x.exe\" %n", L"D:\\w", {L"a b.txt"}, home).innerWord.empty());
        // Launchers that may hand the line to cmd take no blank either (sudo, gsudo; runas, psexec and wt run no line
        // with codes at all).
        CHECK(shellOf(L"gsudo.exe") == 2 && shellOf(L"sudo") == 2 && shellOf(L"runas.exe") == 2 &&
              shellOf(L"PsExec64.exe") == 2);
        // A name from a code goes as it is, cmd's own command too: the user chose that file (cmd /k %n on build.bat).
        CHECK_EQ(runs(L"cmd /k %n", L"D:\\w", {L"build.bat"}), L"cmd /k build.bat");
        // Quotes typed right after cmd's /c or /k are cmd's to take off: its values take no blank then. A quoted
        // command there with a code and a blank runs nothing, as cmd would run a file of that whole name in its place
        // ("certutil -hashfile a.txt SHA256.bat"), the line starting cmd later too; one with no code, or no blank, is
        // the user's.
        const std::wstring takeOff = L"error: cmd could take a command in quotes for a file's name: "
                                     L"take the quotes off";
        CHECK_EQ(runs(L"cmd /k \"certutil -hashfile %n SHA256\"", L"D:\\w", {L"a.txt"}), takeOff);
        CHECK_EQ(runs(L"  \"cmd\" /K  \"certutil -hashfile %n SHA256\"", L"D:\\w", {L"a.txt"}), takeOff);
        CHECK_EQ(runs(L"sudo cmd /c \"D:\\tools\\prep & certutil -hashfile %n SHA256\"", L"D:\\w", {L"a.txt"}),
                 takeOff);
        CHECK_EQ(runs(L"cmd /c \"%d\\my tool.bat\" %n", L"D:\\w", {L"a.txt"}), takeOff);
        CHECK_EQ(runs(L"cmd /k \"md %{%Y} x\"", L"D:\\w", {}), takeOff);
        Filled quotedTool = fillCodes(L"cmd /c \"D:\\my tools\\x.bat\" %n", L"D:\\w", {L"a.txt"}, home);
        CHECK(quotedTool.error.empty() && quotedTool.quoted &&
              fillCodes(L"cmd /c \"dir /b\" > %p.txt", L"D:\\w\\photos", {}, home).quoted &&
              fillCodes(L"cmd /k \"%f\"", L"D:\\w", {L"a b.txt"}, home).error.empty() &&
              fillCodes(L"cmd /k \"echo %%x y\"", L"D:\\w", {}, home).error.empty() &&
              !fillCodes(L"cmd /k type %n \"x y\"", L"D:\\w", {L"a.txt"}, home).quoted &&
              fillCodes(L"tool /c \"a %n\"", L"D:\\w", {L"a.txt"}, home).error.empty());
        // cmd reads its own options joined, with the command right after and in quotes too, where its /c would not be
        // found: cmd /d/c "a b.txt" would run a, and cmd /d/c "del %n" delete a and b.txt. Up to the /c each is a word
        // of its own, for a cmd started later in the line too; what follows the /c is the command's (xcopy /e/k/r).
        const std::wstring apart = L"error: In a line with codes, cmd's /c and /k stand alone: write cmd /d /c dir, "
                                   L"not /d/c or /cdir";
        for (const wchar_t* line :
             {L"cmd /d/c %n", L"cmd /Q/D/K type %n", L"cmd /v:on/c echo %n", L"cmd /cdel %n", L"cmd /d /Kdir %n",
              L"cmd \"/c\" type %n", L"cmd \"/cecho %n\"", L"cmd /c\"dir /b\" %n", L"sudo cmd /d/c \"del %n\"",
              L"\"C:\\Windows\\System32\\cmd.exe\" /d/c \"del %n\"", L"cmd /c cd&&cmd /s/c type %n"})
            CHECK_EQ(runs(line, L"D:\\w", {L"a b.txt"}), apart);
        CHECK_EQ(runs(L"cmd /d /c type %n", L"D:\\w", {L"a b.txt"}), L"cmd /d /c type \"a b.txt\"");
        CHECK_EQ(runs(L"cmd /v:on /e:on /K %n", L"D:\\w", {L"a b.txt"}), L"cmd /v:on /e:on /K \"a b.txt\"");
        CHECK_EQ(runs(L"cmd /c xcopy /e/k/r/y %n D:\\b", L"D:\\w", {L"a b.txt"}),
                 L"cmd /c xcopy /e/k/r/y \"a b.txt\" D:\\b");
        CHECK_EQ(runs(L"cmd /c robocopy %d D:\\b /e /r:1", L"D:\\w", {}), L"cmd /c robocopy D:\\w D:\\b /e /r:1");
        CHECK_EQ(runs(L"findstr /i cmd /c:x %n", L"D:\\w", {L"a.txt"}), L"findstr /i cmd /c:x a.txt");
        // A line that goes through cmd or a launcher: every bare word of it, split at cmd's operators too, for the
        // folder shown to be looked at for a program of that name (runFilled); not cmd's own commands, options, paths
        // or values. Not a line PowerShell alone runs, which never looks there.
        const std::vector<std::wstring> hash{L"certutil", L"SHA256"}, piped{L"certutil", L"SHA256", L"findstr"},
            sudoGit{L"cmd", L"git", L"log"};
        CHECK(fillCodes(L"cmd /k certutil -hashfile %n SHA256", L"D:\\w", {L"a.txt"}, home).lookups == hash &&
              fillCodes(L"cmd /k certutil -hashfile %n SHA256|findstr /v :", L"D:\\w", {L"a.txt"}, home).lookups ==
                  piped &&
              fillCodes(L"gsudo -s certutil -hashfile %n SHA256", L"D:\\w", {L"a.txt"}, home).lookups == hash &&
              fillCodes(L"sudo cmd /k git log -- %n", L"D:\\w", {L"a.txt"}, home).lookups == sudoGit &&
              fillCodes(L"pwsh -c certutil -hashfile %n SHA256", L"D:\\w", {L"a.txt"}, home).lookups.empty() &&
              fillCodes(L"cmd /k %n", L"D:\\w", {L"a.bat"}, home).lookups.empty() &&
              fillCodes(L"cmd /c type %n & del x.tmp", L"D:\\w", {L"a.txt"}, home).lookups ==
                  std::vector<std::wstring>{L"x.tmp"} &&
              fillCodes(L"cmd /k .\\build.bat %n", L"D:\\w", {L"a.txt"}, home).lookups.empty() &&
              fillCodes(L"findstr /i cmd %N", L"D:\\w", {L"a.txt"}, home).lookups.empty());
        // A Unix shell or WSL that names cmd starts it: its words are looked for in the folder shown. A command name
        // ends at "/" (findstr/n), and at cmd's other separators: for /f's ('...'), "," and "="; one with any extension
        // may be a program cmd starts (python3.12).
        auto looks = [&](const wchar_t* line, const wchar_t* word) {
            std::vector<std::wstring> found = fillCodes(line, L"D:\\w", {L"a.txt"}, home).lookups;
            return std::find(found.begin(), found.end(), word) != found.end();
        };
        CHECK(looks(L"wsl cmd.exe /c certutil -hashfile %n SHA256", L"certutil") &&
              looks(L"bash -c \"cmd //c certutil -hashfile %n SHA256\"", L"certutil") &&
              looks(L"cmd /k findstr/n TODO %n", L"findstr") &&
              looks(L"cmd /c for /f %i in ('certutil -hashfile %n SHA256') do @echo %i", L"certutil") &&
              looks(L"cmd /k python3.12 x.py %n", L"python3.12"));
        // wt, psexec and runas start in a folder of their own (Windows Terminal in its profile's, psexec and runas in
        // System32), where a name is another file: a line with codes runs none of them, as its program, whatever its
        // options, or named after its shell or launcher. To another program such a word is a word, and a line without
        // codes is the user's.
        const std::wstring ownFolder = L" starts in a folder of its own, where the names would be other files: use it "
                                       L"without codes";
        CHECK_EQ(runs(L"wt -d . cmd /k del %n", L"D:\\w", {L"a.txt"}), L"error: wt" + ownFolder);
        CHECK_EQ(runs(L"\"C:\\x\\PsExec64.exe\" -w %d cmd /c del %n", L"D:\\w", {L"a.txt"}),
                 L"error: psexec64" + ownFolder);
        CHECK_EQ(runs(L"runas /env /user:x \"cmd /c type %n\"", L"D:\\w", {L"a.txt"}), L"error: runas" + ownFolder);
        CHECK_EQ(runs(L"sudo wt -d . cmd /k del %n", L"D:\\w", {L"a.txt"}), L"error: wt" + ownFolder);
        CHECK_EQ(runs(L"cmd /c start psexec -s cmd /c del %n", L"D:\\w", {L"a.txt"}), L"error: psexec" + ownFolder);
        CHECK(fillCodes(L"cmd /c copy %n D:\\wt-old", L"D:\\w", {L"a.txt"}, home).error.empty() &&
              fillCodes(L"findstr /i runas %n", L"D:\\w", {L"a.txt"}, home).error.empty() &&
              fillCodes(L"wt -d . cmd", L"D:\\w", {L"a.txt"}, home).error.empty());
        // A batch file of the user's named like a WSL launcher is a batch file (ubuntu-sync.bat); a document named so
        // is none.
        CHECK(shellOf(L"ubuntu-sync.bat") == 1 && shellOf(L"ubuntu2204") == 3 && shellOf(L"ubuntu-notes.txt") == 0 &&
              !leavesNetworkFolder(L"ubuntu-notes.txt") && shellOf(L"ubuntu") == 3);
        // Only a program's name can't stay in a network folder: not a web address or a document's name, as typed.
        CHECK(!leavesNetworkFolder(L"https://en.wikipedia.org/wiki/Ubuntu") &&
              !leavesNetworkFolder(L"https://github.com/gerardog/gsudo") && !leavesNetworkFolder(L"http://localhost/gsudo") &&
              !leavesNetworkFolder(L"ubuntu.txt") && leavesNetworkFolder(L"C:\\x\\gsudo.exe") && leavesNetworkFolder(L"cmd") &&
              leavesNetworkFolder(L"C:\\x\\npm.cmd"));
        // Shells of other kinds: nushell, the C shells, xonsh, elvish; PowerShell's preview; more WSL launchers:
        // Pengwin's, WLinux's, WSLg's.
        CHECK(shellOf(L"nu") == 3 && shellOf(L"tcsh") == 3 && shellOf(L"csh") == 3 && shellOf(L"xonsh") == 3 &&
              shellOf(L"elvish") == 3 && shellOf(L"pwsh-preview") == 2 && shellOf(L"pengwin.exe") == 3 &&
              shellOf(L"wlinux") == 3 && shellOf(L"wslg.exe") == 3 && leavesNetworkFolder(L"C:\\x\\pengwin.exe"));
        // PowerShell reads a name that starts as a number as one (0x10 is 16, 1kb 1024): it gets .\ in front, as at the
        // start of a word in quotes or after a parameter's colon; not inside a word, nor for another program.
        CHECK_EQ(runs(L"powershell -c Remove-Item %n", L"D:\\w", {L"0x10"}), L"powershell -c Remove-Item .\\0x10");
        CHECK_EQ(runs(L"tool %n", L"D:\\w", {L"0x10"}), L"tool 0x10");
        CHECK_EQ(runs(L"pwsh -File tidy.ps1 %n", L"D:\\w", {L"2024.txt"}), L"pwsh -File tidy.ps1 .\\2024.txt");
        CHECK_EQ(runs(L"powershell -c \"Get-FileHash %n\"", L"D:\\w", {L"0x10"}), L"powershell -c \"Get-FileHash .\\0x10\"");
        CHECK_EQ(runs(L"powershell -c Remove-Item -LiteralPath:%n", L"D:\\w", {L"0x10"}),
                 L"powershell -c Remove-Item -LiteralPath:.\\0x10");
        CHECK_EQ(runs(L"pwsh-preview -c Get-Item %n", L"D:\\w", {L"0x10"}), L"pwsh-preview -c Get-Item .\\0x10");
        CHECK_EQ(runs(L"cmd /c powershell -c Get-Item %n", L"D:\\w", {L"1kb"}),
                 L"cmd /c powershell -c Get-Item .\\1kb");
        CHECK_EQ(runs(L"robocopy %d D:\\bak\\pwsh %n", L"D:\\w", {L"2024.txt"}), L"robocopy D:\\w D:\\bak\\pwsh 2024.txt");
        CHECK_EQ(runs(L"powershell -c Copy-Item %n bak_%n", L"D:\\w", {L"2024.txt"}),
                 L"powershell -c Copy-Item .\\2024.txt bak_2024.txt");
        // cmd takes the quotes off a first word after /c or /k that isn't a program's name ("a b.txt": it would run
        // "a", from the folder shown first): that word goes in one more pair, which cmd takes off instead.
        CHECK_EQ(cmdArguments(L"/k \"a b.txt\""), L"/k \"\"a b.txt\"\"");
        CHECK_EQ(cmdArguments(L"/q /C \"D:\\my files\\x.bat\" \"a b\""), L"/q /C \"\"D:\\my files\\x.bat\" \"a b\"\"");
        CHECK_EQ(cmdArguments(L"/S /K \"x y\""), L"/S /K \"\"x y\"\"");
        CHECK_EQ(cmdArguments(L"/c type \"a b.txt\""), L"/c type \"a b.txt\"");
        CHECK_EQ(cmdArguments(L"/c"), L"/c");
        CHECK_EQ(cmdArguments(L""), L"");
        // %{...}: the moment the line runs, as its pattern says, the same in every run of it. It needs no selection and
        // no folder shown, and ends at its "}", whatever follows.
        const SYSTEMTIME at{2026, 3, 6, 7, 9, 5, 4, 0};   // Saturday 7 March 2026, 09:05:04
        auto dated = [&](const std::wstring& line, const std::wstring& in = L"D:\\w",
                         const std::vector<std::wstring>& names = {}) { return runs(line, in, names, &at); };
        CHECK_EQ(dated(L"ffmpeg -i %n %b_%{%Y-%m-%d}.mp4", dir, {L"clip.mov"}), L"ffmpeg -i clip.mov clip_2026-03-07.mp4");
        CHECK_EQ(dated(L"cmd /c ren %n %{%Y-%m-%d}_%n", dir, {L"-x.txt"}), L"cmd /c ren .\\-x.txt 2026-03-07_-x.txt");
        CHECK_EQ(dated(L"7z a backup_%{%Y%m%d-%H%M}.7z x"), L"7z a backup_20260307-0905.7z x");
        CHECK_EQ(dated(L"md %{%d.%m.%y_%H-%M-%S}", L""), L"md 07.03.26_09-05-04");
        CHECK_EQ(dated(L"tool %n_%{%S}", dir, {L"a", L"b"}), L"tool a_04|tool b_04");
        CHECK_EQ(dated(L"tool \"%{%Y} x\" %{%m}x %%{%Y} %{%F}"), L"tool \"2026 x\" 03x %{%Y} 2026-03-07");
        CHECK(fillCodes(L"cmd /c md %{%F}", L"D:\\w", {}, home, CP_ACP, &at).plain == 3);
        CHECK_EQ(dated(L"powershell -c md %{%Y}"), L"powershell -c md 2026");   // a date is no name to put ".\" before
        // "%%{...}" stays as typed up to its "}": the conversions in it ("%d", "%F") are no codes then.
        CHECK_EQ(dated(L"tool %%{%Y-%m-%d} %%{%F} %%{x"), L"tool %{%Y-%m-%d} %{%F} %{x");
        // Windows' variables of one letter don't reach into a date's pattern ("%Y%" in "%{%Y%m}").
        // Only in a typed command, and only where a pattern could be (no blank before its "}"): a shortcut's fields
        // expand as Windows expands them.
        SetEnvironmentVariableW(L"Y", L"boom");
        CHECK_EQ(expandVars(L"%{%Y%m%d} %Y%", true), L"%{%Y%m%d} boom");
        CHECK_EQ(expandVars(L"%{ %Y% }", true), L"%{ boom }");
        CHECK_EQ(expandVars(L"%{%Y%}"), L"%{boom}");
        SetEnvironmentVariableW(L"Y", nullptr);
        // An exit code as people know it: Windows' own in hex, exit(-1) as -1.
        CHECK_EQ(exitCodeText(2), L"2");
        CHECK_EQ(exitCodeText(0xC000013A), L"0xC000013A");
        CHECK_EQ(exitCodeText(0xFFFFFFFF), L"-1");
        // A window kept open to be read (cmd /k, powershell -NoExit), whose closing is no stop of the runs after it.
        CHECK(keepsWindowOpen(L"cmd /k certutil -hashfile a.txt SHA256") &&
              keepsWindowOpen(L"C:\\Windows\\System32\\CMD.EXE /q /K dir") &&
              keepsWindowOpen(L"powershell -NoExit -Command Get-FileHash a.txt") && keepsWindowOpen(L"pwsh -noexit"));
        CHECK(!keepsWindowOpen(L"cmd /c dir") && !keepsWindowOpen(L"7zr a x.7z /k") &&
              !keepsWindowOpen(L"powershell -Command x") && !keepsWindowOpen(L""));
        // cmd's own /k, before its command; PowerShell's -NoExit in the forms it takes (-noe at least, after "-", "--"
        // or "/"), anywhere: in its command's words too, which is rare. Not a program's that is neither.
        CHECK(!keepsWindowOpen(L"cmd /c tool /k") && keepsWindowOpen(L"powershell -noe -c x") &&
              keepsWindowOpen(L"pwsh /NoExit") && keepsWindowOpen(L"pwsh --noexi") &&
              keepsWindowOpen(L"powershell -ExecutionPolicy Bypass -NoExit -File a.ps1") &&
              keepsWindowOpen(L"powershell -c Write-Output -NoExit"));
        CHECK(!keepsWindowOpen(L"powershell -no -c x") && !keepsWindowOpen(L"pwsh noexit") &&
              !keepsWindowOpen(L"powershell -NoProfile -c x") && !keepsWindowOpen(L"7zr a x.7z -noexit"));
        // A stop: Windows' code for Ctrl+C from any program; 255 only from those that end so on Ctrl+C, 7-Zip and
        // ffmpeg. ssh ends with 255 when it can't connect, as programs built with Cygwin do on exit(-1).
        CHECK(userStopped(L"C:\\x\\7zr.exe", 255) && userStopped(L"ffmpeg.exe", 255) &&
              userStopped(L"ssh.exe", 0xC000013A) && !userStopped(L"C:\\Windows\\System32\\OpenSSH\\ssh.exe", 255) &&
              !userStopped(L"7zr.exe", 2) && !userStopped(L"7zr.exe", 0));
        // ...also through a cmd or a batch file that started them, which hands their code on.
        CHECK(userStopped(L"C:\\Windows\\System32\\cmd.exe", 255, L"cmd /c 7zr a x.7z a.txt") &&
              !userStopped(L"C:\\Windows\\System32\\cmd.exe", 255, L"cmd /c ssh host") &&
              !userStopped(L"C:\\Windows\\System32\\cmd.exe", 255, L"cmd /c type %n"));
        CHECK(userStopped(L"C:\\Windows\\System32\\cmd.exe", 255, L"cmd /c \"7zr a %e.7z %n\"") &&
              !userStopped(L"C:\\x\\ssh.exe", 255, L"ssh host ffmpeg -i x.mov y.mp4"));
        const SYSTEMTIME early{2005, 1, 6, 1, 0, 0, 0, 0};   // %y keeps its leading zero, as date's does
        CHECK_EQ(fillCodes(L"tool %{%y%m%d_%H%M%S}", L"D:\\w", {}, home, CP_ACP, &early).runs.at(0), L"tool 050101_000000");
        const std::wstring takes = L"} is not a date: it takes %Y %y %m %d %H %M %S %F and - _ .";
        CHECK_EQ(dated(L"tool %{%Y/%m}"), L"error: %{%Y/%m" + takes);
        CHECK_EQ(dated(L"tool %{%T}"), L"error: %{%T" + takes);
        CHECK_EQ(dated(L"tool %{%Y %m}"), L"error: %{%Y %m" + takes);
        CHECK_EQ(dated(L"tool %{}"), L"error: %{" + takes);
        CHECK_EQ(dated(L"tool %{%Y"), L"error: %{ has no } to end it");
        CHECK_EQ(dated(L"tool %{"), L"error: %{ has no } to end it");
        CHECK_EQ(dated(L"%{%Y}.exe x"), L"error: The program can't come from a code: write its name");
        // A locked text (5.12) is a code too. The line gives its locked texts out in its order, and what they hold
        // goes in as values once opened; until then *** stands for each, as the question before the line runs shows.
        const std::wstring lockA = L"%{lock:01ab}", lockB = L"%{lock:02cd}", nas = L"net use S: \\\\nas\\docs /user:kim ";
        auto locked = [&](const std::wstring& line, const std::vector<std::wstring>& opened,
                          const std::vector<std::wstring>& names = {}, UINT cp = CP_ACP) {
            Filled f = fillCodes(line, names.empty() ? L"" : L"D:\\w", names, home, cp, &at, {}, &opened);
            std::wstring joined;
            for (const std::wstring& run : f.runs) joined += (joined.empty() ? L"" : L"|") + run;
            return f.error.empty() ? joined : L"error: " + f.error;
        };
        // It needs no folder shown and no selection.
        Filled shown = fillCodes(nas + lockA + L" --x=" + lockB, L"", {}, home);
        const std::vector<std::wstring> both{L"lock:01ab", L"lock:02cd"};
        CHECK(shown.error.empty() && shown.used && !shown.items && shown.locks == both);
        CHECK_EQ(shown.runs.at(0), nas + L"*** --x=***");
        CHECK_EQ(locked(nas + lockA + L" --x=" + lockB, {L"Sunflower88", L"Tulip2024"}), nas + L"Sunflower88 --x=Tulip2024");
        // In quotes for a blank, as a name's value is; as it was locked, with no ".\" in front; in each run of the line.
        CHECK_EQ(locked(L"tool " + lockA + L" -p" + lockB, {L"two words", L"-x y"}), L"tool \"two words\" \"-p-x y\"");
        CHECK_EQ(locked(L"tool " + lockA + L" " + lockB, {L"-x", L"0123"}), L"tool -x 0123");
        CHECK_EQ(locked(L"7zr a -p" + lockA + L" %b.7z %n", {L"-s3cret"}, {L"a.txt", L"-b.txt"}),
                 L"7zr a -p-s3cret a.7z a.txt|7zr a -p-s3cret .\\-b.7z .\\-b.txt");
        // What is typed after it stays as typed, a "\" too after one that ends in "\": only %d gives up a typed "\"
        // for its own (%d\x in E:\).
        CHECK_EQ(locked(L"tool " + lockA + L"\\x \"" + lockB + L"\\\\y z\"", {L"dom\\", L"a b\\"}),
                 L"tool dom\\\\x \"a b\\\\\\y z\"");
        // Its word is in quotes unless it holds letters, digits, . _ - : and "\" alone. A * or a ?, which no name can
        // hold, is a pattern of names to a program built with Cygwin or MSYS2 (Git's) in a word without quotes, a ~
        // at its start the home folder, an @ there a file of arguments.
        CHECK_EQ(locked(L"tool " + lockA + L" -p" + lockB + L" " + lockA + L" " + lockB, {L"Re*", L"a?b", L"~x", L"@x"}),
                 L"tool \"Re*\" \"-pa?b\" \"~x\" \"@x\"");
        // A shell gets only a plain one, as of names (shellOf); PowerShell, which would hand 0123 on as the number
        // 123 and -x as an option, only one that starts with a letter.
        auto plain = [&](const std::wstring& text) {
            const std::vector<std::wstring> opened{text};
            return fillCodes(L"cmd /c tool " + lockA, L"", {}, home, CP_ACP, nullptr, {}, &opened).plain;
        };
        CHECK(plain(L"Sunflower88") == 3 && plain(L"a_b-c.d:e") == 3 && plain(L"two words") == 1 && plain(L"a&b") == 0 &&
              plain(L"100%") == 0);
        const std::wstring letter = L"error: PowerShell gets a locked text only if it starts with a letter: start the "
                                    L"program directly, not through PowerShell";
        CHECK_EQ(locked(L"powershell -c Connect-It -Pin " + lockA, {L"0123"}), letter);
        CHECK_EQ(locked(L"cmd /c pwsh -c tool " + lockA, {L"-Force"}), letter);
        CHECK_EQ(locked(L"pwsh -c tool -p=" + lockA, {L".5"}), letter);
        CHECK_EQ(locked(L"powershell -c tool " + lockA, {L"Sunflower88"}), L"powershell -c tool Sunflower88");
        // A quote in it would end its word, and an older program would get some characters as others: refused without
        // showing it.
        CHECK_EQ(locked(L"tool " + lockA, {L"say \"hi\""}),
                 L"error: A quote in the locked text would end the word it is in");
        CHECK_EQ(locked(L"tool " + lockA, {L"a\uFF02b"}, {}, 1252),
                 L"error: An older program would get a character of the locked text as another");
        CHECK_EQ(locked(L"tool " + lockA, {L"a\uFF02b"}, {}, CP_UTF8), L"tool \"a\uFF02b\"");
        // Four in a line at most, each opened with a key that takes a while to make.
        const std::wstring four = L"tool " + lockA + lockB + L" " + lockA + L" \"x " + lockB + L"\"";
        CHECK(fillCodes(four, L"", {}, home).locks.size() == 4 && fillCodes(four, L"", {}, home).error.empty());
        CHECK_EQ(fillCodes(four + L" " + lockA, L"", {}, home).error, L"A line takes at most 4 locked texts");
        // It names no program, and its word no whole drive, whatever it holds.
        CHECK_EQ(locked(lockA + L" x", {L"tool"}), L"error: The program can't come from a code: write its name");
        const std::vector<std::wstring> up{L".."};
        CHECK(fillCodes(L"del %d\\..\\" + lockA, L"E:\\x", {}, home).whole.empty() &&
              fillCodes(L"del %d\\x\\" + lockA, L"E:\\", {}, home, CP_ACP, nullptr, {}, &up).whole.empty() &&
              fillCodes(L"del %d " + lockA, L"E:\\", {}, home).whole == L"E:\\");
        // What is no locked text stays a date's pattern that is none, as it is to an older Kokodir, or as typed.
        CHECK_EQ(dated(L"tool %{lock}"), L"error: %{lock" + takes);
        CHECK_EQ(dated(L"tool %{lock:01ab"), L"error: %{ has no } to end it");
        // A locked text ends in its own word: a "}" after a blank is another word's, and what stands between the two
        // is read word by word, a code as a code. Here with nothing selected.
        CHECK_EQ(dated(L"tool %{lock:01ab %f}"), L"error: %{ has no } to end it");
        CHECK_EQ(dated(L"tool %{lock:01ab\t-T %n ftp://nas/%{%F}/"), L"error: %{ has no } to end it");
        CHECK_EQ(dated(L"tool \"%{lock:01ab\" %e \"x}\""), L"error: %{ has no } to end it");
        CHECK(fillCodes(L"tool %%{lock:01ab}", L"", {}, home).runs.at(0) == L"tool %{lock:01ab}" &&
              fillCodes(L"tool %%{lock:01ab}", L"", {}, home).locks.empty());
        // A word that names a whole drive, share or home folder, from where a value in it starts.
        auto whole = [&](const wchar_t* line, const wchar_t* in, std::vector<std::wstring> names = {}, UINT cp = CP_ACP) {
            return fillCodes(line, in, names, home, cp).whole;
        };
        CHECK_EQ(whole(L"del %d\\*", L"E:\\"), L"E:\\");
        CHECK_EQ(whole(L"robocopy D:\\x %d /MIR", L"E:\\"), L"E:\\");
        CHECK_EQ(whole(L"tool --out=%d", L"E:\\"), L"E:\\");
        CHECK_EQ(whole(L"tool %d\\..", L"E:\\x"), L"E:\\");
        CHECK_EQ(whole(L"tool %d", L"\\\\srv\\share"), L"\\\\srv\\share");
        CHECK_EQ(whole(L"tool %f", L"C:\\Users", {L"me"}), home);
        CHECK_EQ(whole(L"tool %F", L"C:\\Users", {L"you", L"me"}), home);
        CHECK(whole(L"tool %d\\backup", L"E:\\").empty() && whole(L"tool %d", L"D:\\my work").empty() &&
              whole(L"tool E:\\ %d", L"D:\\w").empty() && whole(L"tool %N", L"C:\\", {L"Users"}).empty());
        // ...and a name alone (%n, %N, %b, %e), which is in the folder shown, where the line runs.
        CHECK_EQ(whole(L"robocopy %n D:\\bak /MOVE", L"C:\\Users", {L"me"}), home);
        CHECK_EQ(whole(L"tool %N", L"C:\\Users", {L"you", L"me"}), home);
        CHECK_EQ(whole(L"tool %b", L"C:\\Users", {L"me"}), home);
        CHECK_EQ(whole(L"tool %e/", L"C:\\Users", {L"me", L"you"}), home);
        CHECK_EQ(whole(L"rmdir /s %n\\..", L"E:\\", {L"x"}), L"E:\\");
        CHECK_EQ(whole(L"tool --out=%n\\..", L"C:\\Users\\me", {L"x"}), home);
        CHECK_EQ(fillCodes(L"tool %n", L"C:\\Users", {L"-me"}, L"C:\\Users\\-me").whole, L"C:\\Users\\-me");   // as .\-me
        CHECK(whole(L"tool %n", L"E:\\", {L"x"}).empty() && whole(L"tool %n\\..", L"E:\\w", {L"x"}).empty() &&
              whole(L"7zr a %b.7z", L"C:\\Users", {L"me"}).empty() && whole(L"tool %n", L"C:\\Users", {L"you"}).empty());
        // ...also as an older program gets the word: under the western code page a full-width E is E there.
        CHECK_EQ(whole(L"format %n:", L"D:\\w", {L"\uFF25"}, 1252), L"E:\\");
        // ...and as written, %F's items too: a home folder named with a letter the code page has no own for (Ł, which
        // an older program gets as L) is all of it either way.
        for (const wchar_t* line : {L"tool %f", L"tool %F"})
            CHECK_EQ(fillCodes(line, L"C:\\Users", {L"\u0141"}, L"C:\\Users\\\u0141", 1252).whole,
                     L"C:\\Users\\\u0141");
        // A name with a character that an older program would get as a plain sign is not given to one.
        CHECK_EQ(fillCodes(L"tool %n", L"D:\\w", {L"a\uFF02b"}, home, 1252).error,
                 L"An older program would get a character of a\uFF02b as another: rename it first");
        CHECK(fillCodes(L"tool %n", L"D:\\w", {L"a\uFF02b", L"\u5831"}, home, 950).error.empty());
        // A run for each of many items; and %F of more than Windows takes.
        CHECK(fillCodes(L"tool %f", dir, std::vector<std::wstring>(20, L"x"), home).runs.size() == 20);
        CHECK_EQ(fillCodes(L"tool %F", dir, std::vector<std::wstring>(2000, std::wstring(20, L'x')), home).error,
                 L"Too long for Windows: %F has too many items; select their folder instead");
        // ...which the message names, not a code before it that adds little (%d).
        CHECK_EQ(fillCodes(L"7zr a %d.7z %N", dir, std::vector<std::wstring>(2000, std::wstring(20, L'x')), home).error,
                 L"Too long for Windows: %N has too many items; select their folder instead");
        // "%%{...}" with a blank in it ends its kept text at the blank, as a date's pattern can have none: what follows
        // is read for codes, in the whole line and in its word alike.
        CHECK_EQ(runs(L"tool %%{%d x}", L"D:\\w", {}), L"tool %{D:\\w x}");
        CHECK_EQ(runs(L"tool %%{%d x}", L"", {}), L"error: %d needs a folder shown: open one first");

        // Which programs read their arguments as commands, and how much of a value they take.
        CHECK(shellOf(L"C:\\Windows\\System32\\cmd.exe") == 1 && shellOf(L"CMD") == 1 &&
              shellOf(L"D:\\tools\\backup.BAT") == 1 && shellOf(L"run.cmd") == 1);
        // Windows Terminal hands its command line on as it is: a cmd in it would take a quoted name's quotes off.
        CHECK(shellOf(L"pwsh.EXE") == 2 && shellOf(L"powershell") == 2 && shellOf(L"a.ps1") == 2 &&
              shellOf(L"C:\\x\\wt.exe") == 2);
        CHECK(shellOf(L"C:\\Windows\\System32\\bash.exe") == 3 && shellOf(L"sh") == 3 && shellOf(L"wsl.exe") == 3);
        CHECK(shellOf(L"robocopy.exe") == 0 && shellOf(L"C:\\cmd\\notepad.exe") == 0 && shellOf(L"cmdx") == 0 &&
              shellOf(L"my cmd.exe") == 0 && shellOf(L"notes.txt") == 0 && shellOf(L"") == 0);
        // A lone half of a surrogate pair, which UTF-8 can't hold, becomes "?"; a whole pair stays.
        const wchar_t hi = 0xD83D, lo = 0xDE00;
        CHECK_EQ(pairedOnly(std::wstring{L'a', hi, L'b', lo, hi, lo, hi}),
                 (std::wstring{L'a', L'?', L'b', L'?', hi, lo, L'?'}));
        // A drive's file system of Windows' own, in any case; one a program serves is none, and this PC's own drive is.
        wchar_t fs[MAX_PATH + 1] = {}, windows[MAX_PATH] = {};
        GetWindowsDirectoryW(windows, MAX_PATH);
        GetVolumeInformationW(std::wstring(windows, 3).c_str(), nullptr, 0, nullptr, nullptr, nullptr, fs, MAX_PATH + 1);
        CHECK(windowsFileSystem(L"NTFS") && windowsFileSystem(L"ntfs") && windowsFileSystem(L"exFAT") &&
              windowsFileSystem(L"FAT32") && windowsFileSystem(L"ReFS") && windowsFileSystem(fs));
        CHECK(!windowsFileSystem(L"FUSE-rclone") && !windowsFileSystem(L"WinFsp") && !windowsFileSystem(L"NTFS2") &&
              !windowsFileSystem(L""));
        // Which can't stay in a network folder: cmd and what it runs, wsl, and WSL's bash, which is System32's.
        wchar_t sys[MAX_PATH] = {};
        std::wstring wslBash = joinPath(std::wstring(sys, GetSystemDirectoryW(sys, MAX_PATH)), L"bash.exe");
        CHECK(leavesNetworkFolder(L"cmd") && leavesNetworkFolder(L"C:\\Windows\\System32\\CMD.EXE") &&
              leavesNetworkFolder(L"D:\\x\\build.bat") && leavesNetworkFolder(L"C:\\nodejs\\npm.CMD") &&
              leavesNetworkFolder(L"wsl") && leavesNetworkFolder(L"WSL.exe") && leavesNetworkFolder(wslBash));
        CHECK(!leavesNetworkFolder(L"powershell") && !leavesNetworkFolder(L"wt") && !leavesNetworkFolder(L"cmdx.exe") &&
              !leavesNetworkFolder(L"C:\\cmd\\notepad.exe") && !leavesNetworkFolder(L"sh") &&
              !leavesNetworkFolder(L"C:\\Program Files\\Git\\usr\\bin\\bash.exe") && !leavesNetworkFolder(L""));

        // Characters an older program would get as another: under the western code page a full-width quote, a double
        // prime and a full-width backslash, in Japan the yen sign. A letter with no place there arrives as "?".
        CHECK(!fitsCodePage(0xFF02, 1252) && !fitsCodePage(0x02BA, 1252) && !fitsCodePage(0xFF3C, 1252) &&
              !fitsCodePage(0x00A5, 932));
        CHECK(fitsCodePage(L'"', 1252) && fitsCodePage(0x00E9, 1252) && fitsCodePage(0x5831, 1252) &&
              fitsCodePage(0x201C, 1252) && fitsCodePage(0x00E9, 950) && fitsCodePage(0x5831, 950) &&
              fitsCodePage(0xFF02, 950) && fitsCodePage(0xFF02, CP_UTF8));

        // Characters that would not show in the question about a line.
        for (int unseen : {0x202E, 0x2066, 0x200B, 0x001B, 0xFEFF, 0x061C, 0x180E, 0x115F, 0x1160, 0x3164, 0xFFA0,
                           0xFE00, 0xFE0F, 0x034F})
            CHECK(hasUnseen(std::wstring(L"a") + wchar_t(unseen) + L"b"));
        CHECK(hasUnseen(L"a\U000E0041b") && hasUnseen(L"a\U000E0100b"));   // a tag letter, a variation selector
        CHECK(!hasUnseen(L"") && !hasUnseen(L"notepad\t\"C:\\a b\\\u5831\u544A (1).txt\" \u00e9 \U0001F600"));
    }

    // The rows the run question shows a long line in (5.12): never between an emoji's two halves.
    CHECK_EQ(inRows(L"abcdef", 3), L"abc\ndef");
    CHECK_EQ(inRows(L"ab\U0001F600c", 3), L"ab\n\U0001F600c");
    CHECK_EQ(inRows(L"", 3), L"");
    // Several notes in one file, a page break between each and the next (5.12): no page break is one note, and one
    // at the end is an empty note after the rest. Joined, they come back as they were; a page break inside a note
    // becomes a blank, as it would start another note.
    CHECK(splitNotes(L"") == std::vector<std::wstring>{L""});
    CHECK(splitNotes(L"milk\r\ntea") == std::vector<std::wstring>{L"milk\r\ntea"});
    CHECK((splitNotes(L"a\fb c\f") == std::vector<std::wstring>{L"a", L"b c", L""}));
    CHECK_EQ(joinNotes({L"a", L"b c", L""}), L"a\fb c\f");
    CHECK_EQ(joinNotes({L"x\fy", L"z"}), L"x y\fz");
    CHECK(splitNotes(joinNotes({L"one\r\n", L"", L"three"})) == (std::vector<std::wstring>{L"one\r\n", L"", L"three"}));
    // A note's title is a first line "title: " and it (5.12), put only on a note with one, and as an empty one on a
    // note whose own first line starts so, which stays its text; taken off as it was put on. A line end in a title is
    // a blank, and only that exact start is one.
    CHECK_EQ(titled(L"Shopping", L"milk\r\neggs"), L"title: Shopping\r\nmilk\r\neggs");
    CHECK_EQ(titled(L"", L"tea"), L"tea");
    CHECK_EQ(titled(L"", L"title: mine"), L"title: \r\ntitle: mine");
    CHECK_EQ(titled(L"a\r\nb", L""), L"title: a  b\r\n");
    for (const wchar_t* text : {L"milk\r\n", L"title: mine\r\nmore", L"", L"title: x"})
        for (const wchar_t* title : {L"", L"Work"}) {
            std::wstring note = titled(title, text);
            CHECK_EQ(takeTitle(note), title);
            CHECK_EQ(note, text);
        }
    for (std::wstring note : {L"Title: no", L" title: no", L"title:no"}) {
        std::wstring was = note;
        CHECK_EQ(takeTitle(note), L"");
        CHECK_EQ(note, was);
    }
    std::wstring last = L"title: Work";   // the file's end, with no line end
    CHECK_EQ(takeTitle(last), L"Work");
    CHECK_EQ(last, L"");
    // A note's lines sorted as file names sort (5.12): as Explorer orders names, numbers in them by value and case
    // aside, blank lines last; Z to A the other way round, blank lines still last. Lines that sort alike keep their
    // order. Selected, only the lines the selection touches, whole.
    auto lineSort = [](std::wstring_view text, size_t from, size_t to, bool descending) {
        NoteEdit s = sortLines(text, from, to, descending);
        return std::to_wstring(s.from) + L"-" + std::to_wstring(s.to) + L" " + s.text;
    };
    CHECK_EQ(lineSort(L"b\r10\ra\r\r9\rB", 0, 0, false), L"0-11 9\r10\ra\rb\rB\r");
    CHECK_EQ(lineSort(L"b\r10\ra\r\r9\rB", 0, 0, true), L"0-11 b\rB\ra\r10\r9\r");
    CHECK_EQ(lineSort(L"item2\ritem10", 0, 0, false), L"0-12 item2\ritem10");
    CHECK_EQ(lineSort(L"file 10\rfile 9\rfile 100", 0, 0, false), L"0-23 file 9\rfile 10\rfile 100");
    CHECK_EQ(lineSort(L"-3\r2.5\ra\r.5\r+1\r1.2.3\r 7 \r \t\r1e3", 0, 0, false), L"0-31  7 \r.5\r+1\r1.2.3\r1e3\r2.5\r-3\ra\r \t");
    CHECK_EQ(lineSort(L"b\ra\r", 0, 0, false), L"0-4 a\rb\r");
    CHECK_EQ(lineSort(L"\u3000\rb\r\u00A0\ra", 0, 0, false), L"0-7 a\rb\r\u3000\r\u00A0");   // blank to the eye
    CHECK_EQ(lineSort(L"c\rb\ra\rz", 3, 5, false), L"2-5 a\rb");   // from b's line end into a's line
    CHECK_EQ(lineSort(L"c\rb\ra\rz", 2, 6, false), L"2-5 a\rb");   // up to z's start: z stays
    CHECK_EQ(lineSort(L"b\ra", 0, 99, false), L"0-3 a\rb");
    CHECK_EQ(lineSort(L"", 0, 0, true), L"0-0 ");
    // Capital and small letters (5.12), of the selection alone and as long as it was; letters without the two stay.
    auto inCase = [](std::wstring_view text, size_t from, size_t to, bool upper) {
        NoteEdit s = changeCase(text, from, to, upper);
        return std::to_wstring(s.from) + L"-" + std::to_wstring(s.to) + L" " + s.text;
    };
    CHECK_EQ(inCase(L"one two\rthree", 4, 10, true), L"4-10 TWO\rTH");
    CHECK_EQ(inCase(L"One TWO", 0, 7, false), L"0-7 one two");
    CHECK_EQ(inCase(L"\u00E9\u03B4\u0436 \u5831\u544A \U0001F600 \u00DF1", 0, 99, true),
             L"0-12 \u00C9\u0394\u0416 \u5831\u544A \U0001F600 \u00DF1");
    CHECK_EQ(inCase(L"a", 1, 1, true), L"1-1 ");
    CHECK_EQ(inCase(L"", 0, 1, true), L"0-0 ");
    // A locked text keeps its letters, whole or partly selected; one with no end on its line is none.
    CHECK_EQ(inCase(L"pw %{lock:AbC_d} x %{lock:Ef}", 0, 99, true), L"0-29 PW %{lock:AbC_d} X %{lock:Ef}");
    CHECK_EQ(inCase(L"pw %{lock:AbC_d} x", 11, 18, false), L"11-18 bC_d} x");
    CHECK_EQ(inCase(L"pw %{lock:AbC_d} X", 0, 12, true), L"0-12 PW %{lock:Ab");
    CHECK_EQ(inCase(L"%{lock:ab\rc}", 0, 99, true), L"0-12 %{LOCK:AB\rC}");
    // Something deleted from each line (5.12): the note then, "|" where the caret goes or "[" and "]" round what is
    // selected. Nothing selected, all lines change and the caret stays in its own.
    auto cut = [](std::wstring text, size_t from, size_t to, LineCut what) {
        NoteEdit s = cutLines(text, from, to, what);
        const bool caret = s.at != std::wstring::npos;
        text.replace(s.from, s.to - s.from, caret ? s.text : L"[" + s.text + L"]");
        return caret ? text.insert(s.at, 1, L'|') : text;
    };
    using enum LineCut;
    // The first word goes with the blanks behind it, the last with those round it; a line of blanks stays.
    CHECK_EQ(cut(L"one two  three\rfour\r\r  - five\r \t ", 0, 0, firstWord), L"|two  three\r\r\r  five\r \t ");
    CHECK_EQ(cut(L"one two  three \rfour\r\r  - five", 16, 16, lastWord), L"one two\r|\r\r  -");
    CHECK_EQ(cut(L"1.\tone\r\u6570\u91CF\u3000two", 3, 3, firstWord), L"|one\rtwo");
    // The first character, a blank too; the last that can be seen, with the blanks behind it. One of two units is one.
    CHECK_EQ(cut(L"> a\r b\r\r ", 5, 5, firstChar), L" a\r|b\r\r ");
    CHECK_EQ(cut(L"a, \rb;\r\rc", 0, 0, lastChar), L"|a\rb\r\r");
    CHECK_EQ(cut(L"x\U0001F600\r\U0001F600y", 0, 0, firstChar), L"|\U0001F600\ry");
    CHECK_EQ(cut(L"x\U0001F600 \r\U0001F600y", 0, 0, lastChar), L"|x\r\U0001F600");
    // With what hangs on it: unseen, as U+FE0F behind many an emoji or a joiner, a keycap's frame, a skin colour; and a
    // no-break space at the end.
    CHECK_EQ(cut(L"\u2714\uFE0F a\r1\uFE0F\u20E3 b\r\U0001F468\u200D\U0001F469\rx\uFE0F", 0, 0, firstChar),
             L"| a\r b\r\U0001F469\r");
    CHECK_EQ(cut(L"\U0001F44D\U0001F3FD a\r\u845B\U000E0100b\r\U0001F3FD", 0, 0, firstChar), L"| a\rb\r");
    CHECK_EQ(cut(L"\U0001F34E\U0001F34F", 0, 0, firstChar), L"|\U0001F34F");   // but not another emoji
    CHECK_EQ(cut(L"a \u2714\uFE0F\rb 1\uFE0F\u20E3\rc\uFE0F \r\uFE0F", 0, 0, lastChar), L"|a \rb \r\r");
    CHECK_EQ(cut(L"a\U0001F44D\U0001F3FD \r\u845B\U000E0100\r\U0001F3FD", 0, 0, lastChar), L"|a\r\r");
    CHECK_EQ(cut(L"a,\u00A0\rb, \u00A0 \r\u00A0\r%{lock:AgAB}\u00A0", 0, 0, lastChar), L"|a\rb\r\r%{lock:AgAB}\u00A0");
    // A locked text loses no character, but goes as a word.
    CHECK_EQ(cut(L"%{lock:AgAB} a\r;b", 0, 0, firstChar), L"|%{lock:AgAB} a\rb");
    CHECK_EQ(cut(L"a %{lock:AgAB}\rb;", 0, 0, lastChar), L"|a %{lock:AgAB}\rb");
    CHECK_EQ(cut(L"a %{lock:AgAB}\rb c", 0, 0, lastWord), L"|a\rb");
    // Lines selected: those alone, as a sort takes them, and they stay selected.
    CHECK_EQ(cut(L"a 1\rb 2\rc 3\rd 4", 5, 9, firstWord), L"a 1\r[2\r3]\rd 4");
    CHECK_EQ(cut(L"a 1\rb 2\rc 3", 0, 8, lastChar), L"[a \rb ]\rc 3");   // up to c's start: c stays
    CHECK_EQ(cut(L"a,\rb,", 0, 99, lastChar), L"[a\rb]");
    CHECK_EQ(cut(L"", 0, 0, firstWord), L"|");
    // The caret's column of a table from Excel, or all others. An empty cell counts, a title over the table stays, and
    // so does a line too short to have the column.
    const std::wstring sales = L"Sales\rn\tq\tp\ra\t\t7\rb\t2\t8";
    CHECK_EQ(cut(sales, 8, 8, column), L"Sales\rn|\tp\ra\t7\rb\t8");
    CHECK_EQ(cut(sales, 14, 14, column), L"Sales\rn\tp\ra|\t7\rb\t8");
    CHECK_EQ(cut(sales, 6, 6, column), L"Sales\r|q\tp\r\t7\r2\t8");
    CHECK_EQ(cut(sales, 22, 22, column), L"Sales\rn\tq\ra\t\rb\t2|");
    CHECK_EQ(cut(sales, 8, 8, otherColumns), L"Sales\r|q\r\r2");
    CHECK_EQ(cut(L"n\tq\tp\ra\t1\rb\t2\t8", 4, 4, column), L"n\tq|\ra\t1\rb\t2");
    CHECK_EQ(cut(L"n\tq\tp\ra\t1\rb\t2\t8", 4, 4, otherColumns), L"|p\r\r8");
    // Cells selected in one line: their columns; a tab or a line end selected with them counts for nothing.
    const std::wstring four = L"a\tb\tc\td\r1\t2\t3\t4";
    CHECK_EQ(cut(four, 2, 5, column), L"a|\td\r1\t4");
    CHECK_EQ(cut(four, 2, 5, otherColumns), L"|b\tc\r2\t3");
    CHECK_EQ(cut(four, 2, 4, column), L"a|\tc\td\r1\t3\t4");
    CHECK_EQ(cut(four, 1, 3, column), L"a|\tc\td\r1\t3\t4");
    CHECK_EQ(cut(four, 6, 8, column), L"a\tb\tc|\r1\t2\t3");
    CHECK_EQ(cut(four, 0, 7, column), L"[]" + four);   // a whole line: every column would be meant
    CHECK_EQ(cut(four, 0, 8, otherColumns), L"[]" + four);
    // An empty cell selected is meant too: a double-click on it selects the tab or line end behind it alone.
    const std::wstring gaps = L"a\t\t\td\r1\t2\t3\t4\r5\t6\t7\t";
    CHECK_EQ(cut(gaps, 2, 3, column), L"a|\t\td\r1\t3\t4\r5\t7\t");
    CHECK_EQ(cut(gaps, 1, 4, column), L"a|\td\r1\t4\r5\t");
    CHECK_EQ(cut(gaps, 2, 5, otherColumns), L"|\t\td\r2\t3\t4\r6\t7\t");
    CHECK_EQ(cut(L"a\tb\t\r1\t2\t3", 4, 5, column), L"a\tb|\r1\t2");
    CHECK_EQ(cut(L"a\tb\t\r1\t2\t3", 2, 5, otherColumns), L"|b\t\r2\t3");
    // Columns to be copied: a line for each of the table's, as in Excel, an empty one where it has no such cell.
    auto copied = [](const std::wstring& text, size_t from, size_t to) {
        NoteEdit s = cutLines(text, from, to, allButColumn);
        return s.from == s.to ? L"none" : s.text;
    };
    CHECK_EQ(copied(sales, 8, 8), L"\rq\r\r2");
    CHECK_EQ(copied(sales, 6, 6), L"Sales\rn\ra\rb");   // the title is a cell of the first
    CHECK_EQ(copied(L"n\tq\tp\ra\t1\rb\t2\t8", 4, 4), L"p\r\r8");
    CHECK_EQ(copied(L"n\tq\tp\ra\t1\rb\t2\t8", 2, 5), L"q\tp\r1\r2\t8");
    CHECK_EQ(copied(L"d,c,a\r1,\"Chen, Ltd.\",5\r2,Lin,6", 14, 14), L"c\r\"Chen, Ltd.\"\rLin");
    CHECK_EQ(copied(L"a\tb\r1\t2\r\rc\td\r3\t4\r\re\tf", 9, 9), L"c\r3");   // without the empty line above it
    CHECK_EQ(copied(L"\r\r\ra\tb\rc\td", 5, 5), L"b\rd");
    CHECK_EQ(copied(L"\ra,b\rc,d", 1, 1), L"a\rc");
    CHECK_EQ(copied(L"a\tb\r1\t2\r", 0, 0), L"a\r1");   // nor that below: Excel ends the last row, too
    CHECK_EQ(copied(L"a\tb\r1\t\r", 2, 2), L"b\r");      // an empty cell in it is one
    CHECK_EQ(copied(four, 0, 7), L"none");
    CHECK_EQ(copied(sales, 2, 2), L"none");
    // None is meant with more than one line selected, or the caret in a line of one cell or an empty one.
    CHECK_EQ(cut(four, 0, 9, column), L"[]" + four);
    CHECK_EQ(cut(four, 0, 99, otherColumns), L"[]" + four);
    CHECK_EQ(cut(sales, 2, 2, column), L"Sa[]" + sales.substr(2));
    CHECK_EQ(cut(four, 7, 8, column), L"a\tb\tc|\r1\t2\t3");   // but its line end alone is the last cell's
    CHECK_EQ(cut(L"1\t2\r\t\r3\t4", 0, 6, column), L"[]1\t2\r\t\r3\t4");
    CHECK_EQ(cut(L"a\tb\r\rc\td", 4, 4, otherColumns), L"a\tb\r[]\rc\td");
    CHECK_EQ(cut(L"a\tb\r\rc\td", 4, 5, column), L"a\tb\r[]\rc\td");
    CHECK_EQ(cut(L"", 0, 0, column), L"[]");
    // A table's lines sorted by the caret's column (5.12): the note then, "|" where the caret goes. The first line
    // stays on top, and a title over it; numbers go by value and before text, and a line without such a cell last.
    auto edited = [](std::wstring text, const NoteEdit& s) {
        if (s.from == s.to) return std::wstring(L"none");
        return text.replace(s.from, s.to - s.from, s.text).insert(s.at, 1, L'|');
    };
    auto byColumn = [&](const std::wstring& text, size_t from, size_t to, bool descending, bool header) {
        return edited(text, sortColumn(text, from, to, descending, header));
    };
    const std::wstring stock =
        L"z\ty\r\rStock\rname\tprice\rtea\t10.25\rmilk\t9.50\rjam\rBread\t1,068\ragar\t9.50\r\rb\ta";
    CHECK_EQ(byColumn(stock, 18, 18, false, true),
             L"z\ty\r\rStock\rname\t|price\rmilk\t9.50\ragar\t9.50\rtea\t10.25\rBread\t1,068\rjam\r\rb\ta");
    CHECK_EQ(byColumn(stock, 18, 18, true, true),
             L"z\ty\r\rStock\rname\t|price\rBread\t1,068\rtea\t10.25\rmilk\t9.50\ragar\t9.50\rjam\r\rb\ta");
    CHECK_EQ(byColumn(stock, 33, 33, false, true),   // in milk's name: the caret stays in the second of the lines
             L"z\ty\r\rStock\rname\tprice\ragar\t9.50\r|Bread\t1,068\rjam\rmilk\t9.50\rtea\t10.25\r\rb\ta");
    CHECK_EQ(byColumn(stock, 33, 33, false, false),
             L"z\ty\r\rStock\ragar\t9.50\rBread\t1,068\r|jam\rmilk\t9.50\rname\tprice\rtea\t10.25\r\rb\ta");
    CHECK_EQ(byColumn(stock, 18, 18, true, false),
             L"z\ty\r\rStock\rname\t|price\rBread\t1,068\rtea\t10.25\rmilk\t9.50\ragar\t9.50\rjam\r\rb\ta");
    // Cells in quotes count without them, and go whole, with their line ends; the note's last line end stays there.
    CHECK_EQ(byColumn(L"n,p\r\"b, c\",\"1,200\"\r\"B\r1\",30\r\"\"\"a\"\"\",\"\"\r", 0, 0, false, true),
             L"|n,p\r\"\"\"a\"\"\",\"\"\r\"B\r1\",30\r\"b, c\",\"1,200\"\r");
    CHECK_EQ(byColumn(L"n,p\r\"b, c\",\"1,200\"\r\"B\r1\",30\r\"\"\"a\"\"\",\"\"\r", 2, 2, false, true),
             L"n,|p\r\"B\r1\",30\r\"b, c\",\"1,200\"\r\"\"\"a\"\"\",\"\"\r");
    // Several cells selected in one line: by the first of them. No column meant, as for This column: nothing.
    CHECK_EQ(byColumn(L"a\tb\tc\r1\t2\t1\r3\t1\t2", 2, 5, false, true), L"a\t|b\tc\r3\t1\t2\r1\t2\t1");
    CHECK_EQ(byColumn(stock, 7, 7, false, true), L"none");
    CHECK_EQ(byColumn(stock, 13, 23, false, true), L"none");
    CHECK_EQ(byColumn(stock, 18, 26, false, true), L"none");
    CHECK_EQ(byColumn(L"", 0, 0, false, true), L"none");
    // Numbers in the forms of 5.12, by value; what is no number behind them, as file names sort.
    const std::vector<std::wstring>
        numbers{L"-1,234,567,890,123,456", L" $(1,234.50)", L" (1,200.00)", L" NT$-1,100.00 ", L"-NT$1,000.00", L"-20",
                L"($2.00)", L"-1.5", L"-0.50 \u20AC", L"-1%", L" $-   ", L"9.5%", L".25", L"50%", L"+2", L"$7.5",
                L"NT$8", L"S$8.50", L"\u20AC 9", L" 9.50 ", L"10", L"12.25 \u20AC", L"\u20A9900", L"1000.5", L"1,068",
                L" US$1,068.50 ", L"\u20B9 1,070", L"1,068,000", L"999,999,999,999,999"},
        texts{L"--", L"$", L"()", L",123", L".", L"1,2,3", L"1,2345", L"1.2.3", L"1.234,5", L"5%5", L"10:30", L"12 pcs",
              L"2026-12-29", L"1234567890123456", L"4711234567890123456", L"4711234567890123457", L"A1$80", L"b",
              L"\u904B\u8CBB$80"};
    for (bool descending : {false, true}) {
        std::wstring mixed = L"x\ty", inOrder = L"x\t|y";
        auto add = [](std::wstring& s, const std::wstring& cell) { s += L"\r\t" + cell; };
        std::vector<std::wstring> cells = numbers;
        cells.insert(cells.end(), texts.begin(), texts.end());
        if (descending) std::ranges::reverse(cells);
        for (const std::wstring& cell : cells) add(inOrder, cell);
        for (size_t i = 0; i < cells.size(); ++i) add(mixed, cells[(i * 11 + 5) % cells.size()]);   // 48 cells
        CHECK_EQ(byColumn(mixed, 2, 2, descending, true), inOrder);
    }
    // A cell that can't be seen, a wide blank or a no-break one, is as good as none.
    CHECK_EQ(byColumn(L"\u3000\ta\r5\tb\r\u00A0\tc\rx\td", 0, 0, false, false), L"|5\tb\rx\td\r\u3000\ta\r\u00A0\tc");
    CHECK_EQ(byColumn(L"\u3000\ta\r5\tb\r\u00A0\tc\rx\td", 0, 0, true, false), L"|x\td\r5\tb\r\u3000\ta\r\u00A0\tc");
    // Of one value they keep their order both ways, however they are written.
    CHECK_EQ(byColumn(L"9.50\tb\r9.5\tc\r9.50\ta", 0, 0, false, false), L"|9.50\tb\r9.5\tc\r9.50\ta");
    CHECK_EQ(byColumn(L"9.50\tb\r9.5\tc\r9.50\ta", 0, 0, true, false), L"|9.50\tb\r9.5\tc\r9.50\ta");
    // Columns moved before a table's others, or behind them (5.12), the caret with them; lines of one cell stay.
    auto moved = [&](const std::wstring& text, size_t from, size_t to, bool toEnd) {
        return edited(text, moveColumns(text, from, to, toEnd));
    };
    const std::wstring goods = L"x\ty\r\rStock\rname\tleft\tprice\rtea\t3\t9.50\rjam\r\"Lin\rWu\"\t\t1\r\ra\tb\r";
    CHECK_EQ(moved(goods, 31, 31, false),   // in the 3 that is left
             L"x\ty\r\rStock\rleft\tname\tprice\r|3\ttea\t9.50\rjam\r\t\"Lin\rWu\"\t1\r\ra\tb\r");
    CHECK_EQ(moved(goods, 31, 31, true),
             L"x\ty\r\rStock\rname\tprice\tleft\rtea\t9.50\t|3\rjam\r\"Lin\rWu\"\t1\t\r\ra\tb\r");
    CHECK_EQ(moved(goods, 11, 11, true),
             L"x\ty\r\rStock\rleft\tprice\t|name\r3\t9.50\ttea\rjam\r\t1\t\"Lin\rWu\"\r\ra\tb\r");
    CHECK_EQ(moved(L"a\tb\tc\td\r5\t6\r1\t2\t3\t4", 2, 5, false), L"|b\tc\ta\td\r6\t\t5\r2\t3\t1\t4");   // two selected
    CHECK_EQ(moved(L"a\tb\tc\td\r5\t6\r1\t2\t3\t4", 2, 5, true), L"a\td\t|b\tc\r5\t\t6\r1\t4\t2\t3");
    // A short line gets the empty cells it lacks, or its others would get out of step, and none where none are needed.
    CHECK_EQ(moved(L"a,b,c,d\r1,2\r5,6,7", 2, 2, true), L"a,c,d,|b\r1,,,2\r5,7,,6");
    CHECK_EQ(moved(L"a,b,c,d\r1,2\r5,6,7", 6, 6, false), L"|d,a,b,c\r,1,2\r,5,6,7");
    CHECK_EQ(moved(L"a,b,c,d\r1,2\r5,6,7", 6, 6, true), L"a,b,c,|d\r1,2\r5,6,7");
    CHECK_EQ(moved(L"a\tb\r1\t2\t3", 2, 2, true), L"a\t\t|b\r1\t3\t2");   // the longest is another than the caret's
    CHECK_EQ(moved(L"a\tb\tc\td\r1\t2", 0, 5, false), L"|a\tb\tc\td\r1\t2");   // there already
    // No column meant, as for This column: nothing.
    CHECK_EQ(moved(goods, 7, 7, true), L"none");
    CHECK_EQ(moved(goods, 11, 30, true), L"none");
    CHECK_EQ(moved(goods, 11, 26, false), L"none");
    CHECK_EQ(moved(L"", 0, 0, true), L"none");
    // Cells parted by commas instead of tabs, or by tabs instead of commas (5.12), what is changed in "[" and "]": in
    // quotes where they need them there, and without them where they don't. Pasted, Excel reads the tabs' form so.
    auto swapped = [](std::wstring text, size_t from, size_t to) {
        NoteEdit s = swapMarks(text, from, to);
        return s.from == s.to ? L"none" : text.replace(s.from, s.to - s.from, L"[" + s.text + L"]");
    };
    CHECK_EQ(swapped(L"x, y\r\rname,left\r\"Chen, Ltd.\",3\r\"7\"\" pan\",\"a\r\rb\"\r\"\"\"q\"\" z\", 1\r\rz", 8, 8),
             L"x, y\r\r[name\tleft\rChen, Ltd.\t3\r7\" pan\t\"a\r\rb\"\r\"\"\"q\"\" z\"\t 1]\r\rz");
    CHECK_EQ(swapped(L"Stock, all\rname\tleft\rChen, Ltd.\t3\r7\" pan\t\"a\rb\"\r\"q\" or \"z\"\t\"\r\"\"\t\r", 0, 0),
             L"[\"Stock, all\"\rname,left\r\"Chen, Ltd.\",3\r\"7\"\" pan\",\"a\rb\"\r"
             L"\"\"\"q\"\" or \"\"z\"\"\",\"\"\"\"\r,]\r");
    // More than one line selected: those alone, up to one that is only reached, an empty one between them too.
    CHECK_EQ(swapped(L"a,b\rc,d\r\re,f\rg,h", 5, 13), L"a,b\r[c\td\r\re\tf]\rg,h");
    CHECK_EQ(swapped(L"a,b\r1\t2,3", 0, 99), L"[\"a,b\"\r1,\"2,3\"]");   // a tab in one: they part the cells of all
    CHECK_EQ(swapped(L"a,b\r\"c\rd\"\rf,g", 0, 6), L"[a\tb\r\"c\rd\"]\rf,g");   // to the end of a cell's line
    // Whole as the table's lines are, from or to anywhere inside a cell with line ends.
    CHECK_EQ(swapped(L"a,b\r\"c\rd\",e\rf,g", 0, 6), L"[a\tb\r\"c\rd\"\te]\rf,g");
    CHECK_EQ(swapped(L"a,b\r1,\"c\rd, x\",e\rf,g", 9, 99), L"a,b\r[1\t\"c\rd, x\"\te\rf\tg]");
    CHECK_EQ(swapped(L"a\tb\r\"c\rd\"\te\rf\tg", 7, 13), L"a\tb\r[\"c\rd\",e\rf,g]");
    CHECK_EQ(swapped(L"1,\"b\rc, x\rd\",e\rf,g", 5, 11), L"[1\t\"b\rc, x\rd\"\te]\rf,g");   // all of it in that cell
    CHECK(tableAt(L"1\t\"a\rb, x\rc\rd\"\te", 5, 11).mark == L'\t');   // two lines of a cell are no CSV of their own
    CHECK_EQ(swapped(L"a\tb\r\t", 0, 5), L"[a,b\r,]");   // a last line of empty cells
    CHECK_EQ(swapped(L"a b\rc", 0, 0), L"none");
    CHECK_EQ(swapped(L"a\tb\r\rc\td", 4, 4), L"none");   // in the empty line between two
    CHECK_EQ(swapped(L"\"a,b\"", 2, 2), L"none");       // one cell
    CHECK_EQ(swapped(L"", 0, 0), L"none");
    {   // a long cell with many quotes, such as a line of JSON beside a tab, takes no longer than any other text
        std::wstring json(600000, L'"');
        for (size_t i = 1; i < json.size(); i += 2) json[i] = L'x';
        ULONGLONG start = GetTickCount64();
        CHECK(swapMarks(L"a\t{" + json, 0, 0).text.size() == 900005 && GetTickCount64() - start < 1500);
    }
    {   // nor do many blocks parted by empty lines, each with a cell in quotes that starts and ends with a line end
        std::wstring blocks;
        while (blocks.size() < 150000) blocks += L"name,\"\r  some text\r\"\r\r";
        ULONGLONG start = GetTickCount64();
        CHECK(!tableAt(blocks, blocks.size(), blocks.size()).mark && GetTickCount64() - start < 1500);
    }
    CHECK(tableAt(L"a,b\r\rc\td", 0, 0).mark == L',' && tableAt(L"a,b\r\rc\td", 6, 6).mark == L'\t' &&
          !tableAt(L"a", 0, 0).mark);
    // Lines that look the same as one before go (5.12), blanks at their end aside, but not blank ones. Case counts.
    auto once = [](std::wstring text, size_t from, size_t to) {
        NoteEdit s = dropRepeats(text, from, to);
        return text.replace(s.from, s.to - s.from, L"[" + s.text + L"]");
    };
    CHECK_EQ(once(L"b\ra\rb\r\rA\r\ra \t\rb\r a\r", 0, 0), L"[b\ra\r\rA\r\r a\r]");
    CHECK_EQ(once(L"a\ra\rb\ra\ra", 3, 7), L"a\r[a\rb]\ra");   // from a's line into the next a's: only those
    CHECK_EQ(once(L"a \ra\ra\u00A0\ra\u3000", 0, 0), L"[a ]");
    CHECK_EQ(once(L"a\tb\ra\tb\ra\tc", 0, 0), L"[a\tb\ra\tc]");
    CHECK_EQ(once(L"", 0, 0), L"[]");
    // A table's line counts whole, with the line ends that its cells hold.
    CHECK_EQ(once(L"\"Lin\rTaipei\"\r\"Wu\rTaipei\"\r\"Lin\rTaipei\"", 0, 0), L"[\"Lin\rTaipei\"\r\"Wu\rTaipei\"]");
    CHECK_EQ(once(L"1\t\"x\ry\"\r2\t\"z\ry\"\r1\t\"x\ry\"", 0, 0), L"[1\t\"x\ry\"\r2\t\"z\ry\"]");
    CHECK_EQ(once(L"a\r\"x\ra\"\ra", 0, 3), L"[a\r\"x\ra\"]\ra");   // to the end of a cell's line
    CHECK_EQ(once(L"\"a\rb\rb\"\t1\rb\rx", 3, 11), L"[\"a\rb\rb\"\t1\rb]\rx");   // from its start: b is no line there
    CHECK_EQ(once(L"x\r1,\"a\rb\"\r1,\"a\rb\"", 7, 99), L"x\r[1,\"a\rb\"]");
    CHECK_EQ(once(L"1,\"x\ry\"\r1,\"x\ry\",2\r1", 0, 11), L"[1,\"x\ry\"\r1,\"x\ry\",2]\r1");   // or of its table's
    // Counted for the status bar as the table's lines, whatever line ends their cells hold.
    CHECK(dropRepeats(L"1\t\"x\ry\"\r\r1\t\"x\ry\"\r\ra\ra", 0, 0).lines == 2 && !dropRepeats(L"a\r\r\rb", 0, 0).lines);
    CHECK(cutLines(L"n\tq\r\"x\ry\"\t2\rz", 0, 0, allButColumn).lines == 3);
    // So do those of CSV in a note that has tabs as well, and the other way round.
    CHECK_EQ(once(L"x\ty\r\rLin,\"A\rTaipei\"\rWu,\"B\rTaipei\"\rx\ty", 0, 0),
             L"[x\ty\r\rLin,\"A\rTaipei\"\rWu,\"B\rTaipei\"]");
    CHECK_EQ(once(L"x,y\r\rLin\t\"A, B\rTaipei\"\rWu\t\"C, D\rTaipei\"", 0, 0),
             L"[x,y\r\rLin\t\"A, B\rTaipei\"\rWu\t\"C, D\rTaipei\"]");
    // The table ends at an empty line: one above or below it stays.
    CHECK_EQ(cut(L"a\tb\r1\t2\r\rc\td\r3\t4\r\re\tf", 9, 9, column), L"a\tb\r1\t2\r\r|d\r4\r\re\tf");
    CHECK_EQ(cut(L"a\tb\r\rc,d\re,f\r\rg\th", 5, 5, column), L"a\tb\r\r|d\rf\r\rg\th");
    // CSV: a comma in quotes is the cell's, and a quote inside a cell a letter. A table with tabs is none of CSV.
    CHECK_EQ(cut(L"d,c,a\r1,\"Chen, Ltd.\",5\r2,Lin,6", 14, 14, column), L"d,a\r1|,5\r2,6");
    CHECK_EQ(cut(L"d,c,a\r1,\"Chen, Ltd.\",5\r2,Lin,6", 14, 14, otherColumns), L"c\r|\"Chen, Ltd.\"\rLin");
    CHECK_EQ(cut(L"\"a \"\"b\"\", c\",d\re,f", 13, 13, column), L"\"a \"\"b\"\", c\"|\re");
    CHECK_EQ(cut(L"5\" pipe,12\r\"6,9", 0, 0, column), L"|12\r9");
    CHECK_EQ(cut(L"a\t1,068\tb\rc\t2,475\td", 0, 0, column), L"|1,068\tb\r2,475\td");
    // Excel's cell of two lines, in quotes, is one, also with an empty line in it, which ends no table; a quote alone,
    // for "the same", is no such cell's start.
    CHECK_EQ(cut(L"a\t\"x\ry\"\tb\rc\td\te", 5, 5, column), L"a|\tb\rc\te");
    CHECK_EQ(cut(L"a\t\"x\r\ry\"\tb\rc\td\te", 9, 9, column), L"a\t\"x\r\ry\"|\rc\td");
    CHECK_EQ(cut(L"a\t\"x\r\ry\"\tb\rc\td\te", 16, 16, otherColumns), L"b\r|e");
    CHECK_EQ(cut(L"Sales\r\"x\r\ry\"\tb\rc\td", 15, 15, column), L"Sales\rb\r|d");   // in the table's first cell
    CHECK_EQ(cut(L"Pen\t\"\t5\rInk\t\"\t7", 4, 4, column), L"Pen|\t5\rInk\t7");
    CHECK_EQ(cut(L"Pen\tred\t\"\r\"\tblue\t\"\r\"\tgray\t\"", 5, 5, column), L"Pen|\t\"\r\"\t\"\r\"\t\"");
    // Nor is one in the text above, behind a comma: it ends at the table's first tab.
    CHECK_EQ(cut(L"Ask \"now,\" he said.\r\rpart\tsize\rbolt\t5\"\rnut\t6\"", 28, 28, column),
             L"Ask \"now,\" he said.\r\rpart|\rbolt\rnut");

    // A library error that would throw stops the program with exit code 3, and the crash log names it, as an
    // exception nothing caught (4.10).
    {
        wchar_t temp[MAX_PATH] = {};
        GetTempPathW(MAX_PATH, temp);
        std::wstring dir = joinPath(temp, L"kokodir-unit-tests");
        CreateDirectoryW(dir.c_str(), nullptr);
        std::wstring log = joinPath(dir, L"kokodir-crash.log");
        DeleteFileW(log.c_str());
        CHECK(runSelf(L"--throw", dir) == 3);
        std::string line = readFile(log);
        CHECK(line.find("out_of_range") != std::string::npos && line.find("map::at") != std::string::npos);
        // The same on a thread that nothing of the startup code wraps.
        DeleteFileW(log.c_str());
        CHECK(runSelf(L"--throw-in-thread", dir) == 3);
        line = readFile(log);
        CHECK(line.find("out_of_range") != std::string::npos && line.find("map::at") != std::string::npos);
        // The build's own checks are in the code that runs, whatever the optimizer did across files: an int that
        // overflows traps (an illegal instruction), and a bad index fails _GLIBCXX_ASSERTIONS' check.
        DeleteFileW(log.c_str());
        CHECK(DWORD(runSelf(L"--overflow", dir)) == 0xC000001D);
        CHECK(readFile(log).find("Exception 0xC000001D") != std::string::npos);
        DeleteFileW(log.c_str());
        CHECK(runSelf(L"--bad-index", dir) == 3);
        line = readFile(log);
        CHECK(line.find("Assertion") != std::string::npos && line.find('\n') == line.size() - 1);   // one line, as all
        // A stack buffer written past its end stops it before its return address is used, as the runtime's guard
        // check stops it: with a trap (MinGW's, 0xC000001D), Windows' own stop (0xC0000409) or abort and the log (3);
        // never the fault of a return to what was written there (0xC0000005).
        DWORD smashed = DWORD(runSelf(L"--smash", dir));
        CHECK(smashed == 0xC000001D || smashed == 0xC0000409 || smashed == 3);
        // The program this one was started from is named (main.cpp sends PowerShell, and only PowerShell, an Enter).
        CHECK(runSelf(L"--parent", dir) == 0);
        DeleteFileW(log.c_str());
        // A file read whole from its start, wherever it was at; one of 4 GB and more, whose size Windows gives in two
        // halves, not at all (sparse here: it takes no room on the disk).
        HANDLE big = CreateFileW(joinPath(dir, L"big.bin").c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                                 CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, nullptr);
        DWORD n = 0;
        std::string bytes;
        CHECK(WriteFile(big, "abc", 3, &n, nullptr) && readAll(big, bytes) && bytes == "abc");
        LARGE_INTEGER past{};
        past.QuadPart = (1LL << 32) + 3;
        bool sparse = DeviceIoControl(big, FSCTL_SET_SPARSE, nullptr, 0, nullptr, 0, &n, nullptr) &&
                      SetFilePointerEx(big, past, nullptr, FILE_BEGIN) && SetEndOfFile(big);   // only when sparse
        CHECK(sparse && !readAll(big, bytes) && bytes.empty());
        CloseHandle(big);
        // A folder's read ends past the most items it takes, as one that lists without end would (a loop on a server).
        std::wstring three = joinPath(dir, L"three");
        CreateDirectoryW(three.c_str(), nullptr);
        for (const wchar_t* name : {L"a", L"b", L"c"})
            CloseHandle(CreateFileW(joinPath(three, name).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr));
        CHECK(listFolder(three, false, nullptr, 2).error == ERROR_NOT_ENOUGH_MEMORY &&
              listFolder(three, false, nullptr, 3).items.size() == 3);
        for (const wchar_t* name : {L"a", L"b", L"c"}) DeleteFileW(joinPath(three, name).c_str());
        RemoveDirectoryW(three.c_str());
        RemoveDirectoryW(dir.c_str());
    }

    // Random inputs from a fixed seed, against Windows' own functions: what the core makes of names, filters, paths,
    // command lines and letter case is what Windows makes of them. Each check shows the first input that differs.
    {
        std::mt19937 rng(20261203);
        auto any = [&](const std::vector<std::wstring>& parts, unsigned most) {   // 1 to `most` of them, end to end
            std::wstring s;
            for (unsigned n = 1 + rng() % most; n > 0; --n) s += parts[rng() % parts.size()];
            return s;
        };
        // Sorting: each name comes after the one before it in StrCmpLogicalW's (Explorer's) order.
        std::wstring sorted;
        for (int round = 0; round < 300 && sorted.empty(); ++round) {
            std::vector<Item> v;
            for (int i = 0; i < 12; ++i)
                v.push_back(file(any({L"0", L"1", L"2", L"9", L"10", L"007", L"a", L"B", L"z", L" ", L".", L"-", L"_",
                                      L"(", L"ä", L"ß", L"é", L"報", L"１", L"٣", L"\U0001F600", L"Ω"}, 4).c_str()));
            sortItems(v, SortKey::Name, true);
            for (size_t i = 1; i < v.size() && sorted.empty(); ++i)
                if (StrCmpLogicalW(v[i - 1].name.c_str(), v[i].name.c_str()) > 0) sorted = v[i - 1].name + L" | " + v[i].name;
        }
        CHECK_EQ(sorted, L"");
        // Columns deleted from a table, copied or moved (5.12), against the same table made without them, of them, or
        // with them in the other place: cells as Excel writes them between tabs and as CSV has them, here and there a
        // line of one, the caret anywhere in one of them or some selected in one line; alone in the note, ended with a
        // line end, or among other tables.
        std::wstring uncut;
        const std::vector<std::wstring>
            tabbed{L"", L"a b", L"1,068", L"5\" pipe", L"\"", L"\"q\" z", L"\"x\r\ry\"", L"\"\"\"x\"\"\ry\""},
            csv{L"", L"a b", L"5\" pipe", L"\"\"", L"\"Chen, Ltd.\"", L"\"\"\"q\"\", z\"", L"\"x\r\ry\""};
        for (int round = 0; round < 4000 && uncut.empty(); ++round) {
            const std::vector<std::wstring>& cells = round % 2 ? tabbed : csv;
            const wchar_t mark = round % 2 ? L'\t' : L',';
            const unsigned rows = 1 + rng() % 4, columns = 2 + rng() % 4, row = rng() % rows, low = rng() % columns,
                           high = rng() % 2 ? low : low + rng() % (columns - low);
            std::wstring table, kept[3];   // all its columns but those meant, those alone, and those copied
            std::wstring front, end;       // those before the others, and behind them
            size_t from = 0, to = 0;
            for (unsigned r = 0; r < rows; ++r) {
                for (std::wstring* s : {&table, &kept[0], &kept[1], &kept[2], &front, &end}) *s += r ? L"\r" : L"";
                if (r != row && rng() % 6 == 0) {   // it stays, and only the first column has its cell
                    for (std::wstring* s : {&table, &kept[0], &kept[1], &front, &end}) *s += L"Title";
                    if (!low) kept[2] += L"Title";
                    continue;
                }
                bool some[2] = {};   // a cell in this line so far
                const size_t others = kept[0].size(), those = kept[1].size();
                for (unsigned c = 0; c < columns; ++c) {
                    std::wstring cell = cells[rng() % cells.size()];
                    if (!c && cell == L"\"") cell = L"a b";   // first in its line it could end the cell before it
                    if (c) table += mark;
                    if (r == row && c == low) from = table.size();
                    table += cell;
                    if (r == row && c == high) to = table.size();
                    const bool meant = c >= low && c <= high;
                    if (std::exchange(some[meant], true)) cell = mark + cell;
                    kept[meant] += cell;
                    if (meant) kept[2] += cell;
                }
                (front += kept[1].substr(those) + mark) += kept[0].substr(others);
                (end += kept[0].substr(others) + mark) += kept[1].substr(those);
            }
            const std::wstring picked = table.substr(from, to - from);
            if (low == high && rng() % 2) from = to = from + rng() % (picked.size() + 1);
            else if (picked.find(L'\r') != picked.npos) continue;
            else if (to < table.size() && rng() % 2) ++to;   // with the tab, comma or line end behind them
            else if (picked.empty() || picked.back() == mark) continue;   // that is no way to select an empty cell
            const bool all = from < to && !low && high == columns - 1;   // a whole line: none has any to take
            const std::wstring above = rng() % 2 ? L"" : L"x\ty,z\r\r",
                               below = std::vector<std::wstring>{L"", L"\r", L"\r\rx\ty,z"}[rng() % 3];
            for (LineCut what : {column, otherColumns, allButColumn}) {
                std::wstring note = above + table + below;
                NoteEdit s = cutLines(note, above.size() + from, above.size() + to, what);
                if (what == allButColumn) note = above + s.text + below;   // that is copied, and the note stays
                else note.replace(s.from, s.to - s.from, s.text);
                const bool counted = what != allButColumn || s.lines == rows;
                if (all ? s.from != s.to : note != above + kept[int(what) - int(column)] + below || !counted)
                    uncut = table + L" | " + picked + L" | " + s.text;
            }
            for (bool toEnd : {false, true}) {
                std::wstring note = above + table + below;
                NoteEdit s = moveColumns(note, above.size() + from, above.size() + to, toEnd);
                note.replace(s.from, s.to - s.from, s.text);
                if (all ? s.from != s.to : note != above + (toEnd ? end : front) + below)
                    uncut = table + L" | " + picked + L" moved | " + s.text;
            }
        }
        CHECK_EQ(uncut, L"");
        // Wildcard filters, as PathMatchSpecW matches them, with patterns it reads the same way: no "." (it makes "*.*"
        // match every name), no run of stars (there "a**" takes no "a", where a run is one star), no "?" at the end
        // (there it may take no character, as in DOS, where "?" is one), and short ones (it tries every way of
        // splitting a name between the stars).
        std::wstring filtered;
        for (int round = 0; round < 3000 && filtered.empty(); ++round) {
            std::wstring name = any({L"a", L"b", L"A", L"B", L"1", L"-"}, 8), pattern = any({L"a", L"B", L"1", L"*", L"?"}, 5);
            if (pattern.find_first_of(L"*?") != std::wstring::npos && pattern.find(L"**") == std::wstring::npos &&
                pattern.back() != L'?' &&
                ItemFilter(pattern).matches(file(name.c_str())) != bool(PathMatchSpecW(name.c_str(), pattern.c_str())))
                filtered = name + L" ~ " + pattern;
        }
        CHECK_EQ(filtered, L"");
        // Paths: "." and ".." resolved as GetFullPathNameW resolves them, also where normalizePath does it itself: a
        // name that ends in a period ("d.") keeps a path in its "\\?\" form, which Windows takes as it is. A twin with
        // "dX" in that name's place goes through GetFullPathNameW instead. Normalizing again changes nothing.
        std::wstring resolved;
        for (int round = 0; round < 2000 && resolved.empty(); ++round) {
            bool share = rng() % 2;
            std::wstring tail = any({L"\\a", L"\\b c", L"\\報告", L"\\.", L"\\..", L"\\d."}, 6), twin = tail;
            for (size_t at; (at = twin.find(L"\\d.")) != std::wstring::npos;) twin[at + 2] = L'X';
            std::wstring want = normalizePath((share ? L"\\\\srv\\sh" : L"C:") + twin);
            for (size_t at; (at = want.find(L"\\dX")) != std::wstring::npos;) want[at + 2] = L'.';
            want = asNamed(want);
            std::wstring got = normalizePath((share ? L"\\\\?\\UNC\\srv\\sh" : L"\\\\?\\C:") + tail);
            if (got != want || normalizePath(got) != got) resolved = tail + L" -> " + got + L" / " + want;
        }
        CHECK_EQ(resolved, L"");
        // Command lines: a folder for --tab= (Open in new window, 5.8) and the values codes put in a line's words come
        // back whole from CommandLineToArgvW (commandLineWords), blanks and the backslashes they end in included.
        std::wstring split;
        for (int round = 0; round < 1000 && split.empty(); ++round) {
            std::wstring folder = L"C:\\" + any({L"a", L" ", L"\\", L"報", L"\t"}, 8);
            if (commandLineWords(L"kokodir.exe " + tabArgument(folder)) != std::vector<std::wstring>{L"kokodir.exe", L"--tab=" + folder})
                split = folder;
            std::wstring path = rng() % 4 ? L"C:" + any({L"\\a", L"\\b c", L"\\報", L"\\x1"}, 4) : L"C:\\";
            std::wstring name = L"n" + any({L"a", L"1", L"_", L"-", L"."}, 5);
            Filled f = fillCodes(L"prog.exe %f \"x %n y\" a%n_b --o=%d", path, {name}, L"C:\\Users\\me", CP_UTF8);
            std::wstring run = f.runs.empty() ? std::wstring() : f.runs[0];
            std::vector<std::wstring> want = {L"prog.exe", joinPath(path, name), L"x " + name + L" y", L"a" + name + L"_b",
                                              L"--o=" + path};
            if (split.empty() && (!f.error.empty() || commandLineWords(run) != want)) split = f.error.empty() ? run : f.error;
        }
        CHECK_EQ(split, L"");
        // Letter case: lower case makes two spellings one exactly when Windows' own comparison does (samePath, as the
        // file system compares names), since some lists here are keyed by lower case. Not so past U+FFFF (Deseret's
        // U+10400 and U+10428 are one letter in lower case, two to Windows), where lower case keys only a fallback
        // that an exact match goes before (FileList::select), the tree's shortcut icons and the save lock.
        std::wstring cased;
        for (int round = 0; round < 3000 && cased.empty(); ++round) {
            std::vector<std::wstring> letters = {L"a", L"A", L"i", L"I", L"ı", L"İ", L"σ", L"ς", L"Σ", L"ß", L"ẞ", L"k",
                                                 L"K", L"\u212A", L"ǅ", L"ǆ", L"Ǆ", L"\u03A9", L"\u2126", L"\u00B5", L"\u039C"};
            std::wstring a = any(letters, 2), b = any(letters, 2);
            if (samePath(a, b) != (toLower(a) == toLower(b))) cased = a + L" / " + b;
        }
        CHECK_EQ(cased, L"");
    }

    testLock();
    testBase64();
    testLockFile();

    if (failures) {
        fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    printf("all tests passed\n");
    return 0;
}
