/* The Poseidon2 over BN254 Fr hash probe of slice S1 (Q-S1-4 (c)).
   Since S3 U2 (ruling Q-S3-1) the probe links the one library implementation
   in src/db/fr.c and src/db/poseidon2.c (lineage: notary-lang commit e852583):
   width 3, R_F 8, R_P 56, S-box x^5, Grain LFSR round constants, rate-2 sponge.
   Verifies the HorizenLabs reference KAT permute(0, 1, 2) and one negative
   control. Exit 0: PROBE OK. Exit 1: a step failed. Exit 2: usage. */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "db/fr.h"
#include "db/poseidon2.h"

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
