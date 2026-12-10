/* Arbitrary-precision signed integers (S4 U2, Q-S4-2 (a)).
   Normal form: sign neg in {0, 1}, little-endian u32 limbs with no leading
   zero limb (limbs[len - 1] != 0), and zero has neg == 0, len == 0, limbs == NULL. */
#ifndef LANG_FRONT_BIGINT_H
#define LANG_FRONT_BIGINT_H

#include "front/base.h"

typedef struct {
  int neg;
  uint32_t len;
  const uint32_t *limbs;
} BigInt;

BigInt bigint_zero(void);
int bigint_is_zero(const BigInt *a);
int bigint_eq(const BigInt *a, const BigInt *b);
int bigint_cmp(const BigInt *a, const BigInt *b);

/* Returns 1 on success, 0 on OOM. */
int bigint_from_u64(Arena *arena, uint64_t v, BigInt *out);
/* Copies LEN little-endian u32 LIMBS into ARENA and normalizes sign and
   leading zero limbs. Returns 1 on success, 0 on OOM or NULL input. */
int bigint_from_limbs(Arena *arena, int neg, const uint32_t *limbs, uint32_t len, BigInt *out);
/* Returns 1 when 0 <= a <= 2^64 - 1, else 0. */
int bigint_to_u64(const BigInt *a, uint64_t *out);

/* Parses optional '-' followed by one or more decimal digits.
   Returns 1 on success, 0 on bad syntax or OOM (*oom set to 1 on OOM). */
int bigint_parse_dec(Arena *arena, const char *s, size_t len, BigInt *out, int *oom);
/* Formats A in canonical signed decimal in ARENA (NUL-terminated).
   Returns 1 on success, 0 on OOM. */
int bigint_to_dec(Arena *arena, const BigInt *a, char **out, size_t *out_len);

/* Minimal big-endian magnitude bytes (empty for 0, first byte nonzero else).
   Returns 1 on success, 0 on OOM. */
int bigint_to_be_bytes(Arena *arena, const BigInt *a, unsigned char **out, size_t *out_len);
/* Builds a normalized BigInt from canonical (neg, minimal big-endian bytes).
   Returns 1 on success, 0 on bad canonical encoding or OOM (*oom set on OOM). */
int bigint_from_be_bytes(Arena *arena, int neg, const unsigned char *bytes, size_t len, BigInt *out, int *oom);

BigInt bigint_neg(const BigInt *a);
int bigint_add(Arena *arena, const BigInt *a, const BigInt *b, BigInt *out);
int bigint_sub(Arena *arena, const BigInt *a, const BigInt *b, BigInt *out);
int bigint_mul(Arena *arena, const BigInt *a, const BigInt *b, BigInt *out);
/* Euclidean division: a = q * d + r with 0 <= r < |d|. Requires !bigint_is_zero(d).
   Returns 1 on success, 0 on zero divisor or OOM. */
int bigint_divmod(Arena *arena, const BigInt *a, const BigInt *d, BigInt *q_out, BigInt *r_out);

#endif
