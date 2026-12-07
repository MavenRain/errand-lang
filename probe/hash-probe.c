/* The Poseidon2 over BN254 Fr hash probe of slice S1 (Q-S1-4 (c)).
   Ported from notary-lang src/db/fr.c and src/db/poseidon2.c (commit e852583):
   width 3, R_F 8, R_P 56, S-box x^5, Grain LFSR round constants, rate-2 sponge.
   Verifies the HorizenLabs reference KAT permute(0, 1, 2) and one negative
   control. Exit 0: PROBE OK. Exit 1: a step failed. Exit 2: usage. */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define FR_LIMBS 8u
#define P2_WIDTH 3u
#define P2_RF 8u
#define P2_RP 56u
#define P2_ROUNDS (P2_RF + P2_RP)
#define P2_CONSTANTS (P2_ROUNDS * P2_WIDTH)
#define P2_GRAIN_BITS 80u
#define P2_FIELD_BITS 254u
#define P2_CHUNK 31u

typedef struct {
  uint32_t w[FR_LIMBS];
} Fe;

typedef struct {
  Fe rc[P2_CONSTANTS];
} P2Params;

typedef struct {
  unsigned char s[P2_GRAIN_BITS];
  uint32_t head;
} P2Grain;

/* BN254 scalar field modulus r, least significant limb first. */
static const uint32_t FR_R[FR_LIMBS] = {
  0xf0000001u, 0x43e1f593u, 0x79b97091u, 0x2833e848u,
  0x8181585du, 0xb85045b6u, 0xe131a029u, 0x30644e72u,
};

/* HorizenLabs reference vector for permute(0, 1, 2) over BN254 Fr. */
static const char *const KAT_HEX[P2_WIDTH] = {
  "0bb61d24daca55eebcb1929a82650f328134334da98ea4f847f760054f4a3033",
  "303b6f7c86d043bfcbcc80214f26a30277a15d3f74ca654992defe7ff8d03570",
  "1ed25194542b12eef8617361c3ba7c52e660b145994427cc86296242cf766ec8",
};

static int fr_cmp(const uint32_t *a, const uint32_t *b) {
  unsigned i;
  for (i = FR_LIMBS; i > 0; i--) {
    if (a[i - 1u] != b[i - 1u])
      return a[i - 1u] < b[i - 1u] ? -1 : 1;
  }
  return 0;
}

static uint32_t fr_sub_limbs(uint32_t *a, const uint32_t *b) {
  uint64_t borrow = 0;
  unsigned i;
  for (i = 0; i < FR_LIMBS; i++) {
    uint64_t d = (uint64_t)a[i] - b[i] - borrow;
    a[i] = (uint32_t)d;
    borrow = d >> 63;
  }
  return (uint32_t)borrow;
}

static uint32_t fr_add_limbs(uint32_t *a, const uint32_t *b) {
  uint64_t carry = 0;
  unsigned i;
  for (i = 0; i < FR_LIMBS; i++) {
    uint64_t s = (uint64_t)a[i] + b[i] + carry;
    a[i] = (uint32_t)s;
    carry = s >> 32;
  }
  return (uint32_t)carry;
}

static int fr_from_be32(Fe *out, const unsigned char in[32]) {
  Fe t;
  unsigned i;
  for (i = 0; i < FR_LIMBS; i++)
    t.w[i] = (uint32_t)in[31u - 4u * i] | ((uint32_t)in[30u - 4u * i] << 8) |
             ((uint32_t)in[29u - 4u * i] << 16) | ((uint32_t)in[28u - 4u * i] << 24);
  if (fr_cmp(t.w, FR_R) >= 0) return 0;
  *out = t;
  return 1;
}

static void fr_to_be32(unsigned char out[32], const Fe *x) {
  unsigned i;
  for (i = 0; i < FR_LIMBS; i++) {
    out[31u - 4u * i] = (unsigned char)x->w[i];
    out[30u - 4u * i] = (unsigned char)(x->w[i] >> 8);
    out[29u - 4u * i] = (unsigned char)(x->w[i] >> 16);
    out[28u - 4u * i] = (unsigned char)(x->w[i] >> 24);
  }
}

static void fr_from_u64(Fe *out, uint64_t n) {
  memset(out, 0, sizeof *out);
  out->w[0] = (uint32_t)n;
  out->w[1] = (uint32_t)(n >> 32);
}

static void fr_add(Fe *out, const Fe *a, const Fe *b) {
  Fe t = *a;
  uint32_t carry = fr_add_limbs(t.w, b->w);
  if (carry != 0 || fr_cmp(t.w, FR_R) >= 0) (void)fr_sub_limbs(t.w, FR_R);
  *out = t;
}

static unsigned fr_top_zeros(uint32_t x) {
  unsigned n;
  for (n = 0; n < 32u && (x & 0x80000000u) == 0; n++) x <<= 1;
  return n;
}

static void fr_rem(Fe *out, const uint32_t *u) {
  uint32_t vn[FR_LIMBS];
  uint32_t un[2u * FR_LIMBS + 1u];
  unsigned n = FR_LIMBS;
  unsigned s = fr_top_zeros(FR_R[FR_LIMBS - 1u]);
  unsigned i;
  unsigned j;
  for (i = n - 1u; i > 0; i--)
    vn[i] = (uint32_t)(((uint64_t)FR_R[i] << s) | ((uint64_t)FR_R[i - 1u] >> (32u - s)));
  vn[0] = FR_R[0] << s;
  un[2u * FR_LIMBS] = (uint32_t)((uint64_t)u[2u * FR_LIMBS - 1u] >> (32u - s));
  for (i = 2u * FR_LIMBS - 1u; i > 0; i--)
    un[i] = (uint32_t)(((uint64_t)u[i] << s) | ((uint64_t)u[i - 1u] >> (32u - s)));
  un[0] = u[0] << s;
  for (j = 2u * FR_LIMBS - n + 1u; j > 0; j--) {
    unsigned k = j - 1u;
    uint64_t num = ((uint64_t)un[k + n] << 32) | un[k + n - 1u];
    uint64_t qhat = num / vn[n - 1u];
    uint64_t rhat = num % vn[n - 1u];
    uint64_t borrow = 0;
    while (qhat > 0xffffffffu || qhat * vn[n - 2u] > ((rhat << 32) | un[k + n - 2u])) {
      qhat--;
      rhat += vn[n - 1u];
      if (rhat > 0xffffffffu) break;
    }
    for (i = 0; i < n; i++) {
      uint64_t p = qhat * vn[i] + borrow;
      uint32_t lo = (uint32_t)p;
      borrow = (p >> 32) + (un[i + k] < lo ? 1u : 0u);
      un[i + k] -= lo;
    }
    if ((uint64_t)un[k + n] < borrow) {
      uint64_t carry = 0;
      un[k + n] = (uint32_t)((uint64_t)un[k + n] - borrow);
      for (i = 0; i < n; i++) {
        uint64_t t = (uint64_t)un[i + k] + vn[i] + carry;
        un[i + k] = (uint32_t)t;
        carry = t >> 32;
      }
      un[k + n] += (uint32_t)carry;
    } else {
      un[k + n] -= (uint32_t)borrow;
    }
  }
  for (i = 0; i < n; i++)
    out->w[i] = (uint32_t)(((uint64_t)un[i] >> s) | ((uint64_t)un[i + 1u] << (32u - s)));
}

static void fr_mul(Fe *out, const Fe *a, const Fe *b) {
  uint32_t p[2u * FR_LIMBS];
  unsigned i;
  unsigned j;
  memset(p, 0, sizeof p);
  for (i = 0; i < FR_LIMBS; i++) {
    uint64_t carry = 0;
    for (j = 0; j < FR_LIMBS; j++) {
      uint64_t t = (uint64_t)a->w[i] * b->w[j] + p[i + j] + carry;
      p[i + j] = (uint32_t)t;
      carry = t >> 32;
    }
    p[i + FR_LIMBS] = (uint32_t)carry;
  }
  fr_rem(out, p);
}

static unsigned char p2_grain_step(P2Grain *g) {
  unsigned char b = (unsigned char)(
      g->s[(g->head + 62u) % P2_GRAIN_BITS] ^ g->s[(g->head + 51u) % P2_GRAIN_BITS] ^
      g->s[(g->head + 38u) % P2_GRAIN_BITS] ^ g->s[(g->head + 23u) % P2_GRAIN_BITS] ^
      g->s[(g->head + 13u) % P2_GRAIN_BITS] ^ g->s[g->head]);
  g->s[g->head] = b;
  g->head = (g->head + 1u) % P2_GRAIN_BITS;
  return b;
}

static uint32_t p2_put_bits(P2Grain *g, uint32_t at, uint32_t value, uint32_t width) {
  uint32_t i;
  for (i = 0; i < width; i++)
    g->s[at + i] = (unsigned char)((value >> (width - 1u - i)) & 1u);
  return at + width;
}

static void p2_grain_init(P2Grain *g) {
  uint32_t at = 0;
  uint32_t i;
  g->head = 0;
  at = p2_put_bits(g, at, 1u, 2u);
  at = p2_put_bits(g, at, 0u, 4u);
  at = p2_put_bits(g, at, P2_FIELD_BITS, 12u);
  at = p2_put_bits(g, at, P2_WIDTH, 12u);
  at = p2_put_bits(g, at, P2_RF, 10u);
  at = p2_put_bits(g, at, P2_RP, 10u);
  for (i = at; i < P2_GRAIN_BITS; i++) g->s[i] = 1u;
  for (i = 0; i < 160u; i++) (void)p2_grain_step(g);
}

static unsigned char p2_grain_bit(P2Grain *g) {
  unsigned char b = p2_grain_step(g);
  while (b == 0u) {
    (void)p2_grain_step(g);
    b = p2_grain_step(g);
  }
  return p2_grain_step(g);
}

static void p2_grain_be32(unsigned char out[32], P2Grain *g) {
  uint32_t i;
  memset(out, 0, 32);
  for (i = 0; i < P2_FIELD_BITS; i++) {
    uint32_t at = P2_FIELD_BITS - 1u - i;
    out[31u - at / 8u] = (unsigned char)(out[31u - at / 8u] | (p2_grain_bit(g) << (at % 8u)));
  }
}

static void p2_draw(Fe *out, P2Grain *g) {
  unsigned char v[32];
  p2_grain_be32(v, g);
  while (!fr_from_be32(out, v)) p2_grain_be32(v, g);
}

static uint32_t p2_lanes(uint32_t r) {
  return r >= P2_RF / 2u && r < P2_RF / 2u + P2_RP ? 1u : P2_WIDTH;
}

static void p2_params(P2Params *out) {
  P2Grain g;
  uint32_t r;
  uint32_t i;
  memset(out, 0, sizeof *out);
  p2_grain_init(&g);
  for (r = 0; r < P2_ROUNDS; r++)
    for (i = 0; i < p2_lanes(r); i++)
      p2_draw(&out->rc[r * P2_WIDTH + i], &g);
}

static void p2_sbox(Fe *x) {
  Fe sq;
  Fe quad;
  fr_mul(&sq, x, x);
  fr_mul(&quad, &sq, &sq);
  fr_mul(x, &quad, x);
}

static void p2_external(Fe s[P2_WIDTH]) {
  Fe sum;
  fr_add(&sum, &s[0], &s[1]);
  fr_add(&sum, &sum, &s[2]);
  fr_add(&s[0], &s[0], &sum);
  fr_add(&s[1], &s[1], &sum);
  fr_add(&s[2], &s[2], &sum);
}

static void p2_internal(Fe s[P2_WIDTH]) {
  Fe sum;
  fr_add(&sum, &s[0], &s[1]);
  fr_add(&sum, &sum, &s[2]);
  fr_add(&s[0], &s[0], &sum);
  fr_add(&s[1], &s[1], &sum);
  fr_add(&s[2], &s[2], &s[2]);
  fr_add(&s[2], &s[2], &sum);
}

static void p2_full(Fe s[P2_WIDTH], const Fe *rc) {
  uint32_t i;
  for (i = 0; i < P2_WIDTH; i++) {
    fr_add(&s[i], &s[i], &rc[i]);
    p2_sbox(&s[i]);
  }
  p2_external(s);
}

static void p2_perm(Fe s[P2_WIDTH], const P2Params *p) {
  uint32_t r;
  p2_external(s);
  for (r = 0; r < P2_RF / 2u; r++) p2_full(s, &p->rc[r * P2_WIDTH]);
  for (r = P2_RF / 2u; r < P2_RF / 2u + P2_RP; r++) {
    fr_add(&s[0], &s[0], &p->rc[r * P2_WIDTH]);
    p2_sbox(&s[0]);
    p2_internal(s);
  }
  for (r = P2_RF / 2u + P2_RP; r < P2_ROUNDS; r++) p2_full(s, &p->rc[r * P2_WIDTH]);
}

static void p2_element(Fe *out, size_t k, const unsigned char *bytes, size_t len) {
  unsigned char buf[32];
  size_t at;
  if (k == 0) {
    fr_from_u64(out, 1u);
    return;
  }
  if (k == 1u) {
    fr_from_u64(out, (uint64_t)len);
    return;
  }
  at = P2_CHUNK * (k - 2u);
  memset(buf, 0, sizeof buf);
  if (at < len)
    memcpy(buf + 1, bytes + at, len - at < P2_CHUNK ? len - at : P2_CHUNK);
  (void)fr_from_be32(out, buf);
}

static void p2_hash(unsigned char out[32], const P2Params *p, const unsigned char *bytes, size_t len) {
  Fe s[P2_WIDTH];
  Fe e;
  size_t count = 2u + (len + P2_CHUNK - 1u) / P2_CHUNK;
  size_t k;
  memset(s, 0, sizeof s);
  for (k = 0; k < count; k += 2u) {
    p2_element(&e, k, bytes, len);
    fr_add(&s[0], &s[0], &e);
    p2_element(&e, k + 1u, bytes, len);
    fr_add(&s[1], &s[1], &e);
    p2_perm(s, p);
  }
  fr_to_be32(out, &s[0]);
}

static void to_hex(char out[65], const unsigned char b[32]) {
  static const char HEX[] = "0123456789abcdef";
  unsigned i;
  for (i = 0; i < 32u; i++) {
    out[2u * i] = HEX[(b[i] >> 4) & 0xfu];
    out[2u * i + 1u] = HEX[b[i] & 0xfu];
  }
  out[64] = '\0';
}

int main(int argc, char **argv) {
  P2Params p;
  Fe s[P2_WIDTH];
  unsigned char b[32];
  unsigned char d1[32];
  unsigned char d2[32];
  unsigned char mod_be[32];
  Fe mod_fe;
  char hex[65];
  unsigned i;
  (void)argv;
  if (argc != 1) {
    fputs("usage: hash-probe\n", stderr);
    return 2;
  }
  p2_params(&p);
  for (i = 0; i < P2_WIDTH; i++) fr_from_u64(&s[i], i);
  p2_perm(s, &p);
  for (i = 0; i < P2_WIDTH; i++) {
    fr_to_be32(b, &s[i]);
    to_hex(hex, b);
    if (strcmp(hex, KAT_HEX[i]) != 0) {
      printf("PROBE FAIL kat-lane-%u got %s\n", i, hex);
      return 1;
    }
  }
  /* Control 1: permute(0, 1, 3) must differ from KAT lane 0. */
  fr_from_u64(&s[0], 0u);
  fr_from_u64(&s[1], 1u);
  fr_from_u64(&s[2], 3u);
  p2_perm(s, &p);
  fr_to_be32(b, &s[0]);
  to_hex(hex, b);
  if (strcmp(hex, KAT_HEX[0]) == 0) {
    printf("PROBE FAIL control-perm collision\n");
    return 1;
  }
  /* Control 2: fr_from_be32 refuses r itself. */
  for (i = 0; i < FR_LIMBS; i++) {
    mod_be[31u - 4u * i] = (unsigned char)FR_R[i];
    mod_be[30u - 4u * i] = (unsigned char)(FR_R[i] >> 8);
    mod_be[29u - 4u * i] = (unsigned char)(FR_R[i] >> 16);
    mod_be[28u - 4u * i] = (unsigned char)(FR_R[i] >> 24);
  }
  if (fr_from_be32(&mod_fe, mod_be) != 0) {
    printf("PROBE FAIL control-mod accepted-r\n");
    return 1;
  }
  /* Sponge check: deterministic and sensitive to input bytes. */
  p2_hash(d1, &p, (const unsigned char *)"errand", 6u);
  p2_hash(d2, &p, (const unsigned char *)"errand", 6u);
  if (memcmp(d1, d2, 32u) != 0) {
    printf("PROBE FAIL sponge-det mismatch\n");
    return 1;
  }
  p2_hash(d2, &p, (const unsigned char *)"Errand", 6u);
  if (memcmp(d1, d2, 32u) == 0) {
    printf("PROBE FAIL sponge-diff collision\n");
    return 1;
  }
  to_hex(hex, d1);
  printf("PROBE OK poseidon2-bn254 kat3 %s sponge %.16s\n", KAT_HEX[0], hex);
  return 0;
}
