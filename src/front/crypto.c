/* Group B10 (slice S4): SHA-256 (FIPS 180-4), hex and base64 (RFC 4648).
   See crypto.h. All arithmetic is on 32-bit words built from bytes, so the
   result does not depend on the byte order of the host. */
#include "crypto.h"

#include <stdint.h>
#include <string.h>

static const uint32_t SHA256_K[64] = {
  0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
  0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
  0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
  0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
  0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
  0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
  0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
  0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
};

static uint32_t sha256_rotr(uint32_t x, unsigned n) {
  return (x >> n) | (x << (32u - n));
}

/* One 512-bit block P into the state H. */
static void sha256_block(uint32_t h[8], const unsigned char *p) {
  uint32_t w[64];
  uint32_t s[8];
  int i;
  for (i = 0; i < 16; i++)
    w[i] = ((uint32_t)p[4 * i] << 24) | ((uint32_t)p[4 * i + 1] << 16) |
           ((uint32_t)p[4 * i + 2] << 8) | (uint32_t)p[4 * i + 3];
  for (i = 16; i < 64; i++) {
    uint32_t s0 = sha256_rotr(w[i - 15], 7) ^ sha256_rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
    uint32_t s1 = sha256_rotr(w[i - 2], 17) ^ sha256_rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
    w[i] = w[i - 16] + s0 + w[i - 7] + s1;
  }
  for (i = 0; i < 8; i++)
    s[i] = h[i];
  for (i = 0; i < 64; i++) {
    uint32_t big1 = sha256_rotr(s[4], 6) ^ sha256_rotr(s[4], 11) ^ sha256_rotr(s[4], 25);
    uint32_t ch = (s[4] & s[5]) ^ (~s[4] & s[6]);
    uint32_t t1 = s[7] + big1 + ch + SHA256_K[i] + w[i];
    uint32_t big0 = sha256_rotr(s[0], 2) ^ sha256_rotr(s[0], 13) ^ sha256_rotr(s[0], 22);
    uint32_t maj = (s[0] & s[1]) ^ (s[0] & s[2]) ^ (s[1] & s[2]);
    uint32_t t2 = big0 + maj;
    s[7] = s[6];
    s[6] = s[5];
    s[5] = s[4];
    s[4] = s[3] + t1;
    s[3] = s[2];
    s[2] = s[1];
    s[1] = s[0];
    s[0] = t1 + t2;
  }
  for (i = 0; i < 8; i++)
    h[i] += s[i];
}

void sha256_bytes(const unsigned char *data, size_t len, unsigned char out[SHA256_LEN]) {
  uint32_t h[8] = {0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
                   0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u};
  unsigned char tail[128];
  uint64_t bits = (uint64_t)len * 8u;
  size_t full = len / 64;
  size_t rem = len % 64;
  /* The padding is 1 block when the 0x80 byte and the 8 length bytes fit
     after the REM bytes, else 2 blocks. */
  size_t tail_len = rem < 56 ? 64 : 128;
  size_t i;
  for (i = 0; i < full; i++)
    sha256_block(h, data + 64 * i);
  memset(tail, 0, sizeof tail);
  if (rem > 0)
    memcpy(tail, data + 64 * full, rem);
  tail[rem] = 0x80;
  for (i = 0; i < 8; i++)
    tail[tail_len - 1 - i] = (unsigned char)(bits >> (8 * i));
  sha256_block(h, tail);
  if (tail_len == 128)
    sha256_block(h, tail + 64);
  for (i = 0; i < 8; i++) {
    out[4 * i] = (unsigned char)(h[i] >> 24);
    out[4 * i + 1] = (unsigned char)(h[i] >> 16);
    out[4 * i + 2] = (unsigned char)(h[i] >> 8);
    out[4 * i + 3] = (unsigned char)h[i];
  }
}

void hex_encode(const unsigned char *data, size_t len, char *out) {
  static const char digits[] = "0123456789abcdef";
  size_t i;
  for (i = 0; i < len; i++) {
    out[2 * i] = digits[data[i] >> 4];
    out[2 * i + 1] = digits[data[i] & 15];
  }
}

/* The value of the hex digit C, or -1. */
static int hex_val(unsigned char c) {
  if (c >= '0' && c <= '9')
    return c - '0';
  if (c >= 'a' && c <= 'f')
    return c - 'a' + 10;
  if (c >= 'A' && c <= 'F')
    return c - 'A' + 10;
  return -1;
}

int hex_decode(const char *text, size_t len, unsigned char *out) {
  size_t i;
  if (len % 2 != 0)
    return 0;
  for (i = 0; i < len / 2; i++) {
    int hi = hex_val((unsigned char)text[2 * i]);
    int lo = hex_val((unsigned char)text[2 * i + 1]);
    if (hi < 0 || lo < 0)
      return 0;
    out[i] = (unsigned char)(hi * 16 + lo);
  }
  return 1;
}

static const char B64_DIGITS[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

size_t base64_encoded_len(size_t len) {
  return 4 * ((len + 2) / 3);
}

void base64_encode(const unsigned char *data, size_t len, char *out) {
  size_t full = len / 3;
  size_t rem = len % 3;
  size_t i;
  for (i = 0; i < full; i++) {
    uint32_t v = ((uint32_t)data[3 * i] << 16) | ((uint32_t)data[3 * i + 1] << 8) | data[3 * i + 2];
    out[4 * i] = B64_DIGITS[v >> 18];
    out[4 * i + 1] = B64_DIGITS[(v >> 12) & 63];
    out[4 * i + 2] = B64_DIGITS[(v >> 6) & 63];
    out[4 * i + 3] = B64_DIGITS[v & 63];
  }
  if (rem == 1) {
    uint32_t v = (uint32_t)data[3 * full] << 16;
    out[4 * full] = B64_DIGITS[v >> 18];
    out[4 * full + 1] = B64_DIGITS[(v >> 12) & 63];
    out[4 * full + 2] = '=';
    out[4 * full + 3] = '=';
  }
  if (rem == 2) {
    uint32_t v = ((uint32_t)data[3 * full] << 16) | ((uint32_t)data[3 * full + 1] << 8);
    out[4 * full] = B64_DIGITS[v >> 18];
    out[4 * full + 1] = B64_DIGITS[(v >> 12) & 63];
    out[4 * full + 2] = B64_DIGITS[(v >> 6) & 63];
    out[4 * full + 3] = '=';
  }
}

/* The 6-bit value of the base64 symbol C, or -1. */
static int b64_val(unsigned char c) {
  if (c >= 'A' && c <= 'Z')
    return c - 'A';
  if (c >= 'a' && c <= 'z')
    return c - 'a' + 26;
  if (c >= '0' && c <= '9')
    return c - '0' + 52;
  if (c == '+')
    return 62;
  if (c == '/')
    return 63;
  return -1;
}

int base64_decode(const char *text, size_t len, unsigned char *out, size_t *out_len) {
  size_t quads = len / 4;
  size_t n = 0;
  size_t i;
  if (len % 4 != 0)
    return 0;
  for (i = 0; i < quads; i++) {
    const unsigned char *q = (const unsigned char *)text + 4 * i;
    int last = i + 1 == quads;
    int v0 = b64_val(q[0]);
    int v1 = b64_val(q[1]);
    int v2 = b64_val(q[2]);
    int v3 = b64_val(q[3]);
    if (v0 < 0 || v1 < 0)
      return 0;
    /* `xx==`: 1 byte, the low 4 bits of the second symbol are 0. */
    if (last && q[2] == '=' && q[3] == '=') {
      if ((v1 & 15) != 0)
        return 0;
      out[n++] = (unsigned char)((v0 << 2) | (v1 >> 4));
      continue;
    }
    if (v2 < 0)
      return 0;
    /* `xxx=`: 2 bytes, the low 2 bits of the third symbol are 0. */
    if (last && q[3] == '=') {
      if ((v2 & 3) != 0)
        return 0;
      out[n++] = (unsigned char)((v0 << 2) | (v1 >> 4));
      out[n++] = (unsigned char)(((v1 & 15) << 4) | (v2 >> 2));
      continue;
    }
    if (v3 < 0)
      return 0;
    out[n++] = (unsigned char)((v0 << 2) | (v1 >> 4));
    out[n++] = (unsigned char)(((v1 & 15) << 4) | (v2 >> 2));
    out[n++] = (unsigned char)(((v2 & 3) << 6) | v3);
  }
  *out_len = n;
  return 1;
}
