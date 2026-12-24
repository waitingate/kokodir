// Monocypher and the lock compiled as one piece (-fwhole-program), so that the compiler leaves out what the lock does
// not use: two thirds of Monocypher, 25 KB of the exe. The linker can't: every function's unwind data holds it. Only
// the lock's own functions are seen from outside.
#include "lock.h"

#if defined(__GNUC__) && !defined(__clang__)
#define SEEN __attribute__((externally_visible))
SEEN void lock_key(uint8_t key[LOCK_KEY], void *work, const uint8_t *pass, size_t pass_size,
                   const uint8_t salt[LOCK_SALT]);
SEEN size_t lock_seal(char *code, const uint8_t key[LOCK_KEY], const uint8_t salt[LOCK_SALT], const uint8_t *text,
                      size_t size);
SEEN int lock_salt(uint8_t salt[LOCK_SALT], const char *code, size_t code_size);
SEEN int lock_open(uint8_t *text, size_t *size, const uint8_t key[LOCK_KEY], const char *code, size_t code_size);
SEEN void lock_mix(uint8_t salt[LOCK_SALT], const void *seed, size_t seed_size);
SEEN void lock_wipe(void *secret, size_t size);
SEEN void lock_sum_start(lock_sum *sum, const uint8_t key[LOCK_KEY]);
SEEN void lock_sum_add(lock_sum *sum, const uint8_t *bytes, size_t size);
SEEN void lock_head(uint8_t head[LOCK_HEAD], const uint8_t salt[LOCK_SALT], lock_sum *sum);
SEEN int lock_head_same(const uint8_t head[LOCK_HEAD], lock_sum *sum);
SEEN int lock_head_form(const uint8_t *head, size_t size);
SEEN int lock_piece(uint8_t *locked, uint8_t *again, const uint8_t key[LOCK_KEY], const uint8_t head[LOCK_HEAD],
                    uint64_t count, int last, const uint8_t *bytes, size_t size);
SEEN int lock_piece_open(uint8_t *bytes, const uint8_t key[LOCK_KEY], const uint8_t head[LOCK_HEAD], uint64_t count,
                         int last, const uint8_t *locked, size_t size);
SEEN size_t lock_b64(char *text, const uint8_t *bytes, size_t size);
SEEN int lock_unb64(lock_b64_at *at, uint8_t *bytes, size_t *bytes_size, const char *text, size_t size);
SEEN int lock_b64_whole(const lock_b64_at *at);
#endif

#include "monocypher.c"
#include "lock.c"
