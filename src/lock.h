// A text locked with a master password and written as letters: "lock:" and base64 (docs/SPEC.md 5.12). Plain C
// with no system call, no library call and no memory of its own, so it is the same on Windows and on Linux: another
// program takes lock.h, lock.c and Monocypher's two files as they are. After it, a file locked piece by piece and a
// file as base64 (5.14); base64 needs none of Monocypher.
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

// A locked file (docs/SPEC.md 5.14): a head, then the file's bytes in pieces, each locked with its check value after
// it. The key is lock_key's, from the password and the head's start value. Its second half makes the file's own
// number from all the file's bytes (BLAKE2b, 16 bytes); its first half locks each piece (XChaCha20-Poly1305) under
// that number, the piece's count and a mark on the last piece, with the whole head checked along.
enum {
    LOCK_HEAD = 38,        // bytes of a head: "klock", the form's number (1), the start value, the file's own number
    LOCK_HEAD_SALT = 6,    // ...where its start value is
    LOCK_PIECE = 65536,    // the most bytes of a piece, and what every piece but a file's last has
    LOCK_CHECK = 16        // bytes of a check value
};
// The file's own number in the making: the bytes go in as they are read, in parts of any size.
typedef struct {
    uint64_t at[28];
} lock_sum;
void lock_sum_start(lock_sum *sum, const uint8_t key[LOCK_KEY]);
void lock_sum_add(lock_sum *sum, const uint8_t *bytes, size_t size);
// The head of a file whose bytes all went into `sum`, which is used up.
void lock_head(uint8_t head[LOCK_HEAD], const uint8_t salt[LOCK_SALT], lock_sum *sum);
// Whether the bytes that went into `sum`, used up too, are those the head's number was made from: a file is read
// twice, for its number and for its pieces, and must be the same both times.
int lock_head_same(const uint8_t head[LOCK_HEAD], lock_sum *sum);
// What a file's first `size` bytes are, 6 or more of them read: 1 a head of this form, 0 not a locked file's, 2 one
// of a newer form, which this code does not read.
int lock_head_form(const uint8_t *head, size_t size);
// Piece number `count`, from 0, of a file with this head, locked: its `size` bytes and LOCK_CHECK more. `last`: it is
// the file's last piece. Opened again into `again` (room for `size` bytes) and compared, before anyone relies on it.
// 0 if that did not give the piece, or the form has no such piece (lock_piece_open).
int lock_piece(uint8_t *locked, uint8_t *again, const uint8_t key[LOCK_KEY], const uint8_t head[LOCK_HEAD],
               uint64_t count, int last, const uint8_t *bytes, size_t size);
// The bytes of a locked piece of `size` bytes, its check value among them: `size` - LOCK_CHECK. 0 if the key is
// another's, anything in the piece or the head changed, it is another piece of the file or not its last one as
// said, or the form has no such piece: one that is not full and not the last, an empty one after others.
int lock_piece_open(uint8_t *bytes, const uint8_t key[LOCK_KEY], const uint8_t head[LOCK_HEAD], uint64_t count,
                    int last, const uint8_t *locked, size_t size);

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
