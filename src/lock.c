// The lock of lock.h, on Monocypher: Argon2id, XChaCha20-Poly1305 and BLAKE2b are its, unchanged.
#include "lock.h"

#include "monocypher.h"

// How many letters n bytes take: 4 for 3, and the last ones as far as their bits go.
#define LETTERS(n) ((4 * (n) + 2) / 3)

enum { FORM = 2, HEAD = 1 + LOCK_SALT, NONCE = 24, MAC = 16, OVER = HEAD + NONCE + MAC };

static const char kMark[5] = {'l', 'o', 'c', 'k', ':'};
// Base64's letters, 6 bits each, the first of a byte's bits first: the 62 both alphabets have, then the - and _ of a
// locked text (RFC 4648, section 5), then the + and / of a file (section 4).
static const char kLetters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_+/";
enum { TEXTS = 62, FILES = 64 };   // where an alphabet's two last letters are

void lock_wipe(void *secret, size_t size) { crypto_wipe(secret, size); }

void lock_mix(uint8_t salt[LOCK_SALT], const void *seed, size_t seed_size) {
    crypto_blake2b(salt, LOCK_SALT, (const uint8_t *)seed, seed_size);
}

void lock_key(uint8_t key[LOCK_KEY], void *work, const uint8_t *pass, size_t pass_size,
              const uint8_t salt[LOCK_SALT]) {
    crypto_argon2_config config = {CRYPTO_ARGON2_ID, LOCK_WORK / 1024, 2, 1};
    crypto_argon2_inputs inputs = {pass, salt, (uint32_t)pass_size, LOCK_SALT};
    crypto_argon2(key, LOCK_KEY, work, config, inputs, crypto_argon2_no_extras);
}

// A letter's 6 bits in the alphabet whose two last letters are at `last`; -1 for any other character.
static int six(char c, int last) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    return c == kLetters[last] ? 62 : c == kLetters[last + 1] ? 63 : -1;
}

// The bytes the letters stand for, and how many; 0 if they are not a locked text of this form.
static size_t bytes_of(uint8_t bytes[OVER + LOCK_TEXT], const char *code, size_t code_size) {
    size_t letters = code_size - sizeof kMark, n = 0;
    unsigned bits = 0, held = 0;   // the letters' bits that are in no byte yet: the last `held` of `bits`
    // A count of letters one over a multiple of 4 leaves 6 bits, which are no byte's.
    if (code_size < sizeof kMark + LETTERS(OVER + 1) || code_size > LOCK_CODE || letters % 4 == 1) return 0;
    for (size_t i = 0; i < sizeof kMark; ++i)
        if (code[i] != kMark[i]) return 0;
    for (size_t i = 0; i < letters; ++i) {
        int v = six(code[sizeof kMark + i], TEXTS);
        if (v < 0) return 0;
        bits = bits << 6 | (unsigned)v;
        held += 6;
        if (held >= 8) bytes[n++] = (uint8_t)(bits >> (held -= 8));
    }
    // The last letter's spare bits are 0, or the same bytes would have two spellings.
    return (bits & ((1u << held) - 1)) == 0 && bytes[0] == FORM ? n : 0;
}

int lock_salt(uint8_t salt[LOCK_SALT], const char *code, size_t code_size) {
    uint8_t bytes[OVER + LOCK_TEXT];
    if (!bytes_of(bytes, code, code_size)) return 0;
    for (size_t i = 0; i < LOCK_SALT; ++i) salt[i] = bytes[1 + i];
    return 1;
}

int lock_open(uint8_t *text, size_t *size, const uint8_t key[LOCK_KEY], const char *code, size_t code_size) {
    uint8_t bytes[OVER + LOCK_TEXT];
    size_t n = bytes_of(bytes, code, code_size);
    if (!n) return 0;
    *size = n - OVER;
    // The text's own number is XChaCha20's nonce. The check value is the last 16 bytes, after the locked text, as
    // RFC 8439 and libsodium put it.
    if (crypto_aead_unlock(text, bytes + n - MAC, key, bytes + HEAD, bytes, HEAD, bytes + HEAD + NONCE, *size)) {
        crypto_wipe(text, *size);
        return 0;
    }
    return 1;
}

size_t lock_seal(char *code, const uint8_t key[LOCK_KEY], const uint8_t salt[LOCK_SALT], const uint8_t *text,
                 size_t size) {
    uint8_t bytes[OVER + LOCK_TEXT], again[LOCK_TEXT];
    size_t n = OVER + size, letters = sizeof kMark, opened = 0;
    unsigned bits = 0, held = 0;   // the bytes' bits that are in no letter yet: the last `held` of `bits`
    if (!size || size > LOCK_TEXT) return 0;
    bytes[0] = FORM;
    for (size_t i = 0; i < LOCK_SALT; ++i) bytes[1 + i] = salt[i];
    // The text's own number comes from the key and the text: under a key the same text gets the same number again,
    // another text another.
    crypto_blake2b_keyed(bytes + HEAD, NONCE, key + 32, 32, text, size);
    crypto_aead_lock(bytes + HEAD + NONCE, bytes + n - MAC, key, bytes + HEAD, bytes, HEAD, text, size);
    for (size_t i = 0; i < sizeof kMark; ++i) code[i] = kMark[i];
    for (size_t i = 0; i < n; ++i) {
        bits = bits << 8 | bytes[i];
        for (held += 8; held >= 6; held -= 6) code[letters++] = kLetters[bits >> (held - 6) & 63];
    }
    if (held) code[letters++] = kLetters[bits << (6 - held) & 63];
    // Opened again before anyone relies on it: a locked text that does not give its text back is none.
    int same = lock_open(again, &opened, key, code, letters) && opened == size;
    for (size_t i = 0; same && i < size; ++i) same = again[i] == text[i];
    crypto_wipe(again, sizeof again);
    return same ? letters : 0;
}

// A locked file (5.14). Its head: the mark, the form's number, the start value, the file's own number.
static const char kFileMark[5] = {'k', 'l', 'o', 'c', 'k'};
enum { FILE_FORM = 1, NUMBER_AT = LOCK_HEAD_SALT + LOCK_SALT, NUMBER = LOCK_HEAD - NUMBER_AT };

// lock.h shows no type of Monocypher's: the sum is BLAKE2b's own, in the room lock_sum has for it.
typedef char sum_fits[sizeof(lock_sum) >= sizeof(crypto_blake2b_ctx) ? 1 : -1];

void lock_sum_start(lock_sum *sum, const uint8_t key[LOCK_KEY]) {
    crypto_blake2b_keyed_init((crypto_blake2b_ctx *)sum, NUMBER, key + 32, 32);
}

void lock_sum_add(lock_sum *sum, const uint8_t *bytes, size_t size) {
    crypto_blake2b_update((crypto_blake2b_ctx *)sum, bytes, size);
}

void lock_head(uint8_t head[LOCK_HEAD], const uint8_t salt[LOCK_SALT], lock_sum *sum) {
    for (size_t i = 0; i < sizeof kFileMark; ++i) head[i] = (uint8_t)kFileMark[i];
    head[sizeof kFileMark] = FILE_FORM;
    for (size_t i = 0; i < LOCK_SALT; ++i) head[LOCK_HEAD_SALT + i] = salt[i];
    crypto_blake2b_final((crypto_blake2b_ctx *)sum, head + NUMBER_AT);
}

int lock_head_same(const uint8_t head[LOCK_HEAD], lock_sum *sum) {
    uint8_t number[NUMBER];
    int same = 1;
    crypto_blake2b_final((crypto_blake2b_ctx *)sum, number);
    for (size_t i = 0; i < NUMBER; ++i) same &= number[i] == head[NUMBER_AT + i];
    return same;
}

int lock_head_form(const uint8_t *head, size_t size) {
    if (size <= sizeof kFileMark) return 0;
    for (size_t i = 0; i < sizeof kFileMark; ++i)
        if (head[i] != (uint8_t)kFileMark[i]) return 0;
    return head[sizeof kFileMark] > FILE_FORM ? 2 : head[sizeof kFileMark];
}

// A piece's nonce: the file's own number, the piece's count with its high byte first, and 1 on the last piece. So a
// piece opens only at its own place in its own file, and a file that ends before its last piece does not.
static void nonce_of(uint8_t nonce[NONCE], const uint8_t head[LOCK_HEAD], uint64_t count, int last) {
    for (size_t i = 0; i < NUMBER; ++i) nonce[i] = head[NUMBER_AT + i];
    for (size_t i = 0; i < 7; ++i) nonce[NUMBER + i] = (uint8_t)(count >> (8 * (6 - i)));
    nonce[NONCE - 1] = last != 0;
}

int lock_piece_open(uint8_t *bytes, const uint8_t key[LOCK_KEY], const uint8_t head[LOCK_HEAD], uint64_t count,
                    int last, const uint8_t *locked, size_t size) {
    uint8_t nonce[NONCE];
    // What the form has no piece for: only the last piece is short, it is empty only as a file's one piece, and the
    // count has 7 bytes.
    if (size < MAC || size > LOCK_PIECE + MAC || (!last && size < LOCK_PIECE + MAC) || (size == MAC && count) ||
        count >> 56)
        return 0;
    nonce_of(nonce, head, count, last);
    size -= MAC;
    return !crypto_aead_unlock(bytes, locked + size, key, nonce, head, LOCK_HEAD, locked, size);
}

int lock_piece(uint8_t *locked, uint8_t *again, const uint8_t key[LOCK_KEY], const uint8_t head[LOCK_HEAD],
               uint64_t count, int last, const uint8_t *bytes, size_t size) {
    uint8_t nonce[NONCE];
    int same;
    if (size > LOCK_PIECE) return 0;
    nonce_of(nonce, head, count, last);
    crypto_aead_lock(locked, locked + size, key, nonce, head, LOCK_HEAD, bytes, size);
    // Opened again before it is written: a piece that does not give its bytes back is none.
    same = lock_piece_open(again, key, head, count, last, locked, size + MAC);
    for (size_t i = 0; same && i < size; ++i) same = again[i] == bytes[i];
    return same;
}

size_t lock_b64(char *text, const uint8_t *bytes, size_t size) {
    size_t n = 0;
    for (size_t i = 0; i < size; i += 3) {
        // Three bytes are four letters. One or two left at the end: the letters their bits reach, then "=".
        size_t have = size - i < 3 ? size - i : 3;
        uint32_t bits = (uint32_t)bytes[i] << 16;
        if (have > 1) bits |= (uint32_t)bytes[i + 1] << 8;
        if (have > 2) bits |= bytes[i + 2];
        for (size_t k = 0; k < 4; ++k) {
            unsigned v = bits >> (18 - 6 * k) & 63;
            text[n++] = k > have ? '=' : kLetters[v < TEXTS ? v : v + FILES - TEXTS];
        }
        if (n % LOCK_B64_LINE == LOCK_B64_LINE - 1) text[n++] = '\n';
    }
    if (n % LOCK_B64_LINE) text[n++] = '\n';   // the last line, when it is not a full one
    return n;
}

int lock_unb64(lock_b64_at *at, uint8_t *bytes, size_t *bytes_size, const char *text, size_t size) {
    static const uint8_t mark[3] = {0xEF, 0xBB, 0xBF};
    size_t n = 0;
    *bytes_size = 0;
    for (size_t i = 0; i < size; ++i) {
        char c = text[i];
        if (at->mark < 3) {   // at the start: a byte order mark, all of it or none
            if ((uint8_t)c == mark[at->mark]) {
                ++at->mark;
                continue;
            }
            if (at->mark) return 0;
            at->mark = 3;
        }
        if (at->cr && c != '\n') return 0;   // a CR ends a line only with the LF after it
        at->cr = c == '\r';
        if (c == '\n') ++at->line;
        if (c == '\n' || c == '\r') continue;
        if (c == '=') {
            // Only to fill up four that have two or three letters, the last one's spare bits 0: 4 of 12, or 2 of 18.
            if (at->have < 2 || (at->bits & (at->have == 2 ? 15u : 3u))) return 0;
            if (at->have + ++at->pad < 4) continue;
            bytes[n++] = (uint8_t)(at->bits >> (at->have == 2 ? 4 : 10));
            if (at->have == 3) bytes[n++] = (uint8_t)(at->bits >> 2);
            at->have = 0;   // whole; its "=" stay counted, so that nothing but line ends may follow
            continue;
        }
        int v = six(c, FILES);
        if (v < 0 || at->pad) return 0;
        at->bits = at->bits << 6 | (uint32_t)v;
        if (++at->have == 4) {
            bytes[n++] = (uint8_t)(at->bits >> 16);
            bytes[n++] = (uint8_t)(at->bits >> 8);
            bytes[n++] = (uint8_t)at->bits;
            at->have = 0;
            at->bits = 0;
        }
    }
    *bytes_size = n;
    return 1;
}

int lock_b64_whole(const lock_b64_at *at) { return !at->have && !at->cr && at->mark % 3 == 0; }
