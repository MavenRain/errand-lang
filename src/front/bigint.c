/* Arbitrary-precision signed integers (S4 U2, Q-S4-2 (a)).
   Pure C99 with u32 limbs and u64 intermediates (no __uint128_t, no UB). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "front/bigint.h"

#define BIGINT_DEC_BASE 1000000000u /* 10^9 < 2^32 */

BigInt bigint_zero(void) {
  BigInt z = {0, 0u, NULL};
  return z;
}

int bigint_is_zero(const BigInt *a) {
  return a->len == 0u;
}

static uint32_t trim_len(const uint32_t *limbs, uint32_t len) {
  while (len > 0u && limbs[len - 1u] == 0u) len--;
  return len;
}

static BigInt finish_limbs(int neg, uint32_t *limbs, uint32_t len) {
  BigInt r;
  len = trim_len(limbs, len);
  if (len == 0u) return bigint_zero();
  r.neg = neg ? 1 : 0;
  r.len = len;
  r.limbs = limbs;
  return r;
}

static int mag_cmp(const uint32_t *a, uint32_t alen, const uint32_t *b, uint32_t blen) {
  uint32_t i;
  if (alen != blen) return alen < blen ? -1 : 1;
  for (i = alen; i > 0u; i--) {
    if (a[i - 1u] != b[i - 1u]) return a[i - 1u] < b[i - 1u] ? -1 : 1;
  }
  return 0;
}

int bigint_eq(const BigInt *a, const BigInt *b) {
  if (a->neg != b->neg || a->len != b->len) return 0;
  return a->len == 0u || memcmp(a->limbs, b->limbs, (size_t)a->len * sizeof(uint32_t)) == 0;
}

int bigint_cmp(const BigInt *a, const BigInt *b) {
  int c;
  if (a->neg != b->neg) return a->neg ? -1 : 1;
  c = mag_cmp(a->limbs, a->len, b->limbs, b->len);
  return a->neg ? -c : c;
}

int bigint_from_u64(Arena *arena, uint64_t v, BigInt *out) {
  uint32_t *limbs;
  uint32_t len;
  if (v == 0u) {
    *out = bigint_zero();
    return 1;
  }
  len = (v >> 32) != 0u ? 2u : 1u;
  limbs = arena_alloc(arena, (size_t)len * sizeof(uint32_t));
  if (limbs == NULL) return 0;
  limbs[0] = (uint32_t)v;
  if (len == 2u) limbs[1] = (uint32_t)(v >> 32);
  *out = finish_limbs(0, limbs, len);
  return 1;
}

int bigint_from_limbs(Arena *arena, int neg, const uint32_t *limbs, uint32_t len, BigInt *out) {
  uint32_t *copy;
  uint32_t n;
  if (arena == NULL || out == NULL) return 0;
  if (len > 0u && limbs == NULL) return 0;
  n = trim_len(limbs, len);
  if (n == 0u) {
    *out = bigint_zero();
    return 1;
  }
  if ((size_t)n > SIZE_MAX / sizeof(uint32_t)) return 0;
  copy = arena_alloc(arena, (size_t)n * sizeof(uint32_t));
  if (copy == NULL) return 0;
  memcpy(copy, limbs, (size_t)n * sizeof(uint32_t));
  *out = finish_limbs(neg, copy, n);
  return 1;
}

int bigint_to_u64(const BigInt *a, uint64_t *out) {
  uint64_t lo;
  uint64_t hi;
  if (a->neg || a->len > 2u) return 0;
  lo = a->len >= 1u ? (uint64_t)a->limbs[0] : 0u;
  hi = a->len == 2u ? ((uint64_t)a->limbs[1] << 32) : 0u;
  *out = lo | hi;
  return 1;
}

BigInt bigint_neg(const BigInt *a) {
  BigInt r = *a;
  if (r.len != 0u) r.neg = !r.neg;
  return r;
}

static int mag_add(Arena *arena, const uint32_t *a, uint32_t alen, const uint32_t *b, uint32_t blen, int neg, BigInt *out) {
  uint32_t max = alen > blen ? alen : blen;
  uint32_t *res;
  uint64_t carry = 0u;
  uint32_t i;
  if (max == UINT32_MAX) return 0;
  res = arena_alloc(arena, ((size_t)max + 1u) * sizeof(uint32_t));
  if (res == NULL) return 0;
  for (i = 0u; i < max; i++) {
    uint64_t av = i < alen ? (uint64_t)a[i] : 0u;
    uint64_t bv = i < blen ? (uint64_t)b[i] : 0u;
    uint64_t sum = av + bv + carry;
    res[i] = (uint32_t)sum;
    carry = sum >> 32;
  }
  res[max] = (uint32_t)carry;
  *out = finish_limbs(neg, res, max + (carry != 0u ? 1u : 0u));
  return 1;
}

/* Assumes |a| >= |b|. */
static int mag_sub(Arena *arena, const uint32_t *a, uint32_t alen, const uint32_t *b, uint32_t blen, int neg, BigInt *out) {
  uint32_t *res;
  uint64_t borrow = 0u;
  uint32_t i;
  if (alen == 0u) {
    *out = bigint_zero();
    return 1;
  }
  res = arena_alloc(arena, (size_t)alen * sizeof(uint32_t));
  if (res == NULL) return 0;
  for (i = 0u; i < alen; i++) {
    uint64_t av = (uint64_t)a[i];
    uint64_t bv = (i < blen ? (uint64_t)b[i] : 0u) + borrow;
    if (av >= bv) {
      res[i] = (uint32_t)(av - bv);
      borrow = 0u;
    } else {
      res[i] = (uint32_t)(((uint64_t)1u << 32) + av - bv);
      borrow = 1u;
    }
  }
  *out = finish_limbs(neg, res, alen);
  return 1;
}

int bigint_add(Arena *arena, const BigInt *a, const BigInt *b, BigInt *out) {
  int cmp;
  if (a->len == 0u) {
    *out = *b;
    return 1;
  }
  if (b->len == 0u) {
    *out = *a;
    return 1;
  }
  if (a->neg == b->neg) return mag_add(arena, a->limbs, a->len, b->limbs, b->len, a->neg, out);
  cmp = mag_cmp(a->limbs, a->len, b->limbs, b->len);
  if (cmp == 0) {
    *out = bigint_zero();
    return 1;
  }
  if (cmp > 0) return mag_sub(arena, a->limbs, a->len, b->limbs, b->len, a->neg, out);
  return mag_sub(arena, b->limbs, b->len, a->limbs, a->len, b->neg, out);
}

int bigint_sub(Arena *arena, const BigInt *a, const BigInt *b, BigInt *out) {
  BigInt nb = bigint_neg(b);
  return bigint_add(arena, a, &nb, out);
}

int bigint_mul(Arena *arena, const BigInt *a, const BigInt *b, BigInt *out) {
  uint32_t *res;
  uint32_t i;
  uint32_t j;
  size_t total;
  if (a->len == 0u || b->len == 0u) {
    *out = bigint_zero();
    return 1;
  }
  total = (size_t)a->len + (size_t)b->len;
  if (total > (size_t)UINT32_MAX) return 0;
  res = arena_alloc(arena, total * sizeof(uint32_t));
  if (res == NULL) return 0;
  for (i = 0u; i < a->len; i++) {
    uint64_t carry = 0u;
    uint64_t ai = (uint64_t)a->limbs[i];
    for (j = 0u; j < b->len; j++) {
      uint64_t cur = (uint64_t)res[i + j] + ai * (uint64_t)b->limbs[j] + carry;
      res[i + j] = (uint32_t)cur;
      carry = cur >> 32;
    }
    res[i + b->len] = (uint32_t)carry;
  }
  *out = finish_limbs(a->neg ^ b->neg, res, (uint32_t)total);
  return 1;
}

static unsigned clz32(uint32_t x) {
  unsigned n = 0u;
  if (x == 0u) return 32u;
  if ((x & 0xFFFF0000u) == 0u) { n += 16u; x <<= 16; }
  if ((x & 0xFF000000u) == 0u) { n += 8u; x <<= 8; }
  if ((x & 0xF0000000u) == 0u) { n += 4u; x <<= 4; }
  if ((x & 0xC0000000u) == 0u) { n += 2u; x <<= 2; }
  if ((x & 0x80000000u) == 0u) { n += 1u; }
  return n;
}

/* Unsigned magnitude division: |a| = q * |b| + r, 0 <= r < |b|, b->len >= 1. */
static int mag_divmod(Arena *arena, const uint32_t *a, uint32_t alen, const uint32_t *b, uint32_t blen, BigInt *q_out, BigInt *r_out) {
  int cmp = mag_cmp(a, alen, b, blen);
  if (cmp < 0) {
    uint32_t *rcopy = alen == 0u ? NULL : arena_alloc(arena, (size_t)alen * sizeof(uint32_t));
    if (alen != 0u && rcopy == NULL) return 0;
    if (alen != 0u) memcpy(rcopy, a, (size_t)alen * sizeof(uint32_t));
    *q_out = bigint_zero();
    *r_out = finish_limbs(0, rcopy, alen);
    return 1;
  }
  if (blen == 1u) {
    uint32_t d = b[0];
    uint32_t *q = arena_alloc(arena, (size_t)alen * sizeof(uint32_t));
    uint64_t rem = 0u;
    uint32_t i;
    if (q == NULL) return 0;
    for (i = alen; i > 0u; i--) {
      uint64_t cur = (rem << 32) | (uint64_t)a[i - 1u];
      q[i - 1u] = (uint32_t)(cur / d);
      rem = cur % d;
    }
    *q_out = finish_limbs(0, q, alen);
    return bigint_from_u64(arena, rem, r_out);
  }
  /* Knuth Algorithm D (base 2^32, blen >= 2, alen >= blen). */
  {
    uint32_t n = blen;
    uint32_t m = alen - n;
    unsigned s = clz32(b[n - 1u]);
    uint32_t *un = malloc(((size_t)alen + 1u) * sizeof(uint32_t));
    uint32_t *vn = malloc((size_t)n * sizeof(uint32_t));
    uint32_t *q = arena_alloc(arena, ((size_t)m + 1u) * sizeof(uint32_t));
    uint32_t *r = arena_alloc(arena, (size_t)n * sizeof(uint32_t));
    uint32_t i;
    uint32_t j_step;
    if (un == NULL || vn == NULL || q == NULL || r == NULL) {
      free(un);
      free(vn);
      return 0;
    }
    if (s == 0u) {
      memcpy(vn, b, (size_t)n * sizeof(uint32_t));
      memcpy(un, a, (size_t)alen * sizeof(uint32_t));
      un[alen] = 0u;
    } else {
      for (i = n - 1u; i > 0u; i--) vn[i] = (b[i] << s) | (b[i - 1u] >> (32u - s));
      vn[0] = b[0] << s;
      un[alen] = a[alen - 1u] >> (32u - s);
      for (i = alen - 1u; i > 0u; i--) un[i] = (a[i] << s) | (a[i - 1u] >> (32u - s));
      un[0] = a[0] << s;
    }
    for (j_step = m + 1u; j_step > 0u; j_step--) {
      uint32_t j = j_step - 1u;
      uint64_t num = ((uint64_t)un[j + n] << 32) | (uint64_t)un[j + n - 1u];
      uint64_t qhat = num / (uint64_t)vn[n - 1u];
      uint64_t rhat = num % (uint64_t)vn[n - 1u];
      uint64_t mul_carry = 0u;
      uint64_t sub_borrow = 0u;
      uint64_t top_need;
      int neg_rem;
      if (qhat >= ((uint64_t)1u << 32)) {
        qhat = 0xFFFFFFFFu;
        rhat = num - qhat * (uint64_t)vn[n - 1u];
      }
      while (rhat < ((uint64_t)1u << 32) &&
             qhat * (uint64_t)vn[n - 2u] > ((rhat << 32) | (uint64_t)un[j + n - 2u])) {
        qhat--;
        rhat += (uint64_t)vn[n - 1u];
      }
      for (i = 0u; i < n; i++) {
        uint64_t p = qhat * (uint64_t)vn[i] + mul_carry;
        uint64_t plo = p & 0xFFFFFFFFu;
        uint64_t uval = (uint64_t)un[j + i];
        uint64_t need = plo + sub_borrow;
        mul_carry = p >> 32;
        if (uval >= need) {
          un[j + i] = (uint32_t)(uval - need);
          sub_borrow = 0u;
        } else {
          un[j + i] = (uint32_t)(((uint64_t)1u << 32) + uval - need);
          sub_borrow = 1u;
        }
      }
      top_need = mul_carry + sub_borrow;
      neg_rem = (uint64_t)un[j + n] < top_need;
      un[j + n] = (uint32_t)((uint64_t)un[j + n] - top_need);
      q[j] = (uint32_t)qhat;
      if (neg_rem) {
        uint64_t add_carry = 0u;
        q[j]--;
        for (i = 0u; i < n; i++) {
          uint64_t sum = (uint64_t)un[j + i] + (uint64_t)vn[i] + add_carry;
          un[j + i] = (uint32_t)sum;
          add_carry = sum >> 32;
        }
        un[j + n] = (uint32_t)((uint64_t)un[j + n] + add_carry);
      }
    }
    if (s == 0u) {
      memcpy(r, un, (size_t)n * sizeof(uint32_t));
    } else {
      for (i = 0u; i < n; i++) {
        uint32_t hi = i + 1u < n ? (un[i + 1u] << (32u - s)) : 0u;
        r[i] = (un[i] >> s) | hi;
      }
    }
    free(un);
    free(vn);
    *q_out = finish_limbs(0, q, m + 1u);
    *r_out = finish_limbs(0, r, n);
    return 1;
  }
}

int bigint_divmod(Arena *arena, const BigInt *a, const BigInt *d, BigInt *q_out, BigInt *r_out) {
  BigInt qu;
  BigInt ru;
  BigInt one;
  if (d->len == 0u) return 0;
  if (a->len == 0u) {
    *q_out = bigint_zero();
    *r_out = bigint_zero();
    return 1;
  }
  if (!mag_divmod(arena, a->limbs, a->len, d->limbs, d->len, &qu, &ru)) return 0;
  if (!a->neg) {
    *q_out = d->neg ? bigint_neg(&qu) : qu;
    *r_out = ru;
    return 1;
  }
  if (ru.len == 0u) {
    *q_out = d->neg ? qu : bigint_neg(&qu);
    *r_out = bigint_zero();
    return 1;
  }
  /* a < 0 and ru > 0: Euclidean remainder is |d| - ru, quotient magnitude is qu + 1. */
  if (!bigint_from_u64(arena, 1u, &one)) return 0;
  if (!mag_add(arena, qu.limbs, qu.len, one.limbs, one.len, !d->neg, q_out)) return 0;
  return mag_sub(arena, d->limbs, d->len, ru.limbs, ru.len, 0, r_out);
}

int bigint_parse_dec(Arena *arena, const char *s, size_t len, BigInt *out, int *oom) {
  int neg = 0;
  size_t pos = 0u;
  size_t i;
  size_t sig;
  uint32_t *limbs;
  uint32_t lcount = 0u;
  size_t cap;
  if (oom != NULL) *oom = 0;
  if (len == 0u) return 0;
  if (s[0] == '-') {
    neg = 1;
    pos = 1u;
  }
  if (pos >= len) return 0;
  for (i = pos; i < len; i++) {
    if (s[i] < '0' || s[i] > '9') return 0;
  }
  while (pos < len && s[pos] == '0') pos++;
  if (pos == len) {
    *out = bigint_zero();
    return 1;
  }
  sig = len - pos;
  cap = (sig / 9u) + 2u;
  if (cap > (size_t)UINT32_MAX) {
    if (oom != NULL) *oom = 1;
    return 0;
  }
  limbs = arena_alloc(arena, cap * sizeof(uint32_t));
  if (limbs == NULL) {
    if (oom != NULL) *oom = 1;
    return 0;
  }
  while (pos < len) {
    uint32_t chunk = 0u;
    uint32_t mul = 1u;
    size_t take = len - pos < 9u ? len - pos : 9u;
    uint64_t carry;
    uint32_t k;
    for (i = 0u; i < take; i++) {
      chunk = chunk * 10u + (uint32_t)(s[pos + i] - '0');
      mul *= 10u;
    }
    pos += take;
    carry = chunk;
    for (k = 0u; k < lcount; k++) {
      uint64_t cur = (uint64_t)limbs[k] * (uint64_t)mul + carry;
      limbs[k] = (uint32_t)cur;
      carry = cur >> 32;
    }
    if (carry != 0u) limbs[lcount++] = (uint32_t)carry;
  }
  *out = finish_limbs(neg, limbs, lcount);
  return 1;
}

int bigint_to_dec(Arena *arena, const BigInt *a, char **out, size_t *out_len) {
  uint32_t *work;
  uint32_t *chunks;
  uint32_t wlen;
  size_t chunk_cap;
  size_t ccount = 0u;
  size_t text_cap;
  char *buf;
  size_t pos = 0u;
  size_t k;
  if (a->len == 0u) {
    buf = arena_strndup(arena, "0", 1u);
    if (buf == NULL) return 0;
    *out = buf;
    if (out_len != NULL) *out_len = 1u;
    return 1;
  }
  wlen = a->len;
  chunk_cap = (size_t)a->len * 2u + 2u;
  work = malloc((size_t)wlen * sizeof(uint32_t));
  chunks = malloc(chunk_cap * sizeof(uint32_t));
  if (work == NULL || chunks == NULL) {
    free(work);
    free(chunks);
    return 0;
  }
  memcpy(work, a->limbs, (size_t)wlen * sizeof(uint32_t));
  while (wlen > 0u) {
    uint64_t rem = 0u;
    uint32_t i;
    for (i = wlen; i > 0u; i--) {
      uint64_t cur = (rem << 32) | (uint64_t)work[i - 1u];
      work[i - 1u] = (uint32_t)(cur / BIGINT_DEC_BASE);
      rem = cur % BIGINT_DEC_BASE;
    }
    chunks[ccount++] = (uint32_t)rem;
    wlen = trim_len(work, wlen);
  }
  free(work);
  text_cap = ccount * 9u + 3u;
  buf = arena_alloc(arena, text_cap);
  if (buf == NULL) {
    free(chunks);
    return 0;
  }
  if (a->neg) buf[pos++] = '-';
  pos += (size_t)snprintf(buf + pos, text_cap - pos, "%u", (unsigned)chunks[ccount - 1u]);
  for (k = ccount - 1u; k > 0u; k--) {
    pos += (size_t)snprintf(buf + pos, text_cap - pos, "%09u", (unsigned)chunks[k - 1u]);
  }
  buf[pos] = '\0';
  free(chunks);
  *out = buf;
  if (out_len != NULL) *out_len = pos;
  return 1;
}

int bigint_to_be_bytes(Arena *arena, const BigInt *a, unsigned char **out, size_t *out_len) {
  uint32_t top;
  size_t top_bytes;
  size_t total;
  unsigned char *buf;
  size_t pos = 0u;
  uint32_t i;
  if (a->len == 0u) {
    *out = NULL;
    *out_len = 0u;
    return 1;
  }
  top = a->limbs[a->len - 1u];
  top_bytes = (top >> 24) != 0u ? 4u : (top >> 16) != 0u ? 3u : (top >> 8) != 0u ? 2u : 1u;
  total = ((size_t)(a->len - 1u) * 4u) + top_bytes;
  buf = arena_alloc(arena, total);
  if (buf == NULL) return 0;
  for (i = (uint32_t)top_bytes; i > 0u; i--) {
    buf[pos++] = (unsigned char)((top >> ((i - 1u) * 8u)) & 0xFFu);
  }
  for (i = a->len - 1u; i > 0u; i--) {
    uint32_t w = a->limbs[i - 1u];
    buf[pos++] = (unsigned char)((w >> 24) & 0xFFu);
    buf[pos++] = (unsigned char)((w >> 16) & 0xFFu);
    buf[pos++] = (unsigned char)((w >> 8) & 0xFFu);
    buf[pos++] = (unsigned char)(w & 0xFFu);
  }
  *out = buf;
  *out_len = total;
  return 1;
}

int bigint_from_be_bytes(Arena *arena, int neg, const unsigned char *bytes, size_t len, BigInt *out, int *oom) {
  size_t lcount;
  uint32_t *limbs;
  size_t i;
  if (oom != NULL) *oom = 0;
  if (neg != 0 && neg != 1) return 0;
  if (len == 0u) {
    if (neg != 0) return 0;
    *out = bigint_zero();
    return 1;
  }
  if (bytes == NULL || bytes[0] == 0u) return 0;
  lcount = (len + 3u) / 4u;
  if (lcount > (size_t)UINT32_MAX) {
    if (oom != NULL) *oom = 1;
    return 0;
  }
  limbs = arena_alloc(arena, lcount * sizeof(uint32_t));
  if (limbs == NULL) {
    if (oom != NULL) *oom = 1;
    return 0;
  }
  for (i = 0u; i < len; i++) {
    size_t rev = len - 1u - i;
    limbs[rev / 4u] |= ((uint32_t)bytes[i]) << ((rev % 4u) * 8u);
  }
  *out = finish_limbs(neg, limbs, (uint32_t)lcount);
  return 1;
}
