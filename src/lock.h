// A text locked with a master password and written as letters: "lock:" and base64 (docs/SPEC.md 5.12). Plain C
// with no system call, no library call and no memory of its own, so it is the same on Windows and on Linux: another
// program takes lock.h, lock.c and Monocypher's two files as they are. After it, a file as base64 (5.14), which needs
// none of Monocypher.
//
// The letters stand for these bytes: the form's number (2), the start value (16), the text's own number (24), the
// locked text, and its check value (16). The key comes from the master password and the start value by Argon2id
// (19 MiB, 2 passes, 1 lane, 64 bytes): its first half locks the text (XChaCha20-Poly1305, its nonce the text's own
// number, with the form's number and the start value checked along), its second half makes the text's own number
// from the text (BLAKE2b, 24 bytes).
#ifndef LOCK_H
#define LOCK_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    LOCK_SALT = 16,              // bytes of a start value
    LOCK_KEY = 64,               // bytes of a key
    LOCK_TEXT = 384,             // the most bytes of a text
    LOCK_WORK = 19456 * 1024,    // bytes of memory lock_key works in
    LOCK_CODE = 5 + (4 * (1 + 16 + 24 + LOCK_TEXT + 16) + 2) / 3   // the most letters of a locked text
};

// The key of a master password and a start value: slow on purpose. `work`: LOCK_WORK bytes, placed as 64-bit numbers
// are, and wiped as it returns.
void lock_key(uint8_t key[LOCK_KEY], void *work, const uint8_t *pass, size_t pass_size,
              const uint8_t salt[LOCK_SALT]);
// `text` locked with the key that lock_key made from `salt`, as letters: how many (at most LOCK_CODE, no 0 after
// them); 0 for a text of no bytes or of more than LOCK_TEXT, or if opening them again did not give the text.
size_t lock_seal(char *code, const uint8_t key[LOCK_KEY], const uint8_t salt[LOCK_SALT], const uint8_t *text,
                 size_t size);
// The start value in a locked text's letters, and 1; 0 if they are not a locked text of this form.
int lock_salt(uint8_t salt[LOCK_SALT], const char *code, size_t code_size);
// The text in the letters, opened with `key` (at most LOCK_TEXT bytes), and 1; 0 if the key is another's or anything
// in them changed: `text` is wiped then.
int lock_open(uint8_t *text, size_t *size, const uint8_t key[LOCK_KEY], const char *code, size_t code_size);
// A start value from whatever differs each time (the clock, a count): it only has to differ, it is no secret.
void lock_mix(uint8_t salt[LOCK_SALT], const void *seed, size_t seed_size);
void lock_wipe(void *secret, size_t size);

// A file as base64 (docs/SPEC.md 5.14; RFC 4648, section 4, with + and /): lines of 76 letters, each ended by an LF.
enum {
    LOCK_B64_BYTES = 57,   // the bytes a full line stands for
    LOCK_B64_LINE = 77     // a full line's letters, with its LF
};
// The lines of `size` bytes, and how many characters they are: at most (size / 57 + 1) * 77. A file goes in pieces of
// a multiple of 57 bytes, which make whole lines; only its last piece can be another size, and ends the last line
// there, filled up with "=". No bytes make no characters.
size_t lock_b64(char *text, const uint8_t *bytes, size_t size);
// Where a reader is in such a file, which it takes piece by piece, cut anywhere: all 0 before the first piece.
typedef struct {
    uint32_t bits;   // the letters of the four at hand, 6 bits each
    uint32_t line;   // the lines read whole so far
    uint8_t have;    // how many letters of the four are read
    uint8_t pad;     // ...and how many "=" after them; kept once they are filled up, when only line ends may follow
    uint8_t cr;      // a CR was the last character: an LF must follow
    uint8_t mark;    // how far a UTF-8 byte order mark at the start is read; 3 once the start is past
} lock_b64_at;
// The bytes of the next `size` characters, and how many (at most size / 4 * 3 + 3). Lines may end in CR LF and be of
// any length. 0 at what base64 does not have: a character that is none of its own, a CR without its LF, a letter
// after "=", a "=" out of place, a last letter whose spare bits are not 0. `at->line` lines are before it then.
int lock_unb64(lock_b64_at *at, uint8_t *bytes, size_t *bytes_size, const char *text, size_t size);
// Whether the file may end here: not inside four letters, their "=" missing, nor after a CR.
int lock_b64_whole(const lock_b64_at *at);

#ifdef __cplusplus
}
#endif

#endif
