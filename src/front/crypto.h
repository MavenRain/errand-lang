/* Group B10 (slice S4): SHA-256 (FIPS 180-4), hex and base64 (RFC 4648).
   Pure C99 on byte buffers. No host library call other than memcpy and
   memset. Script hashing only: the database hashes definitions with
   Poseidon2 (Q-S1-4 (c)). */
#ifndef LANG_FRONT_CRYPTO_H
#define LANG_FRONT_CRYPTO_H

#include <stddef.h>

#define SHA256_LEN 32

/* The SHA-256 digest of DATA[0, LEN). */
void sha256_bytes(const unsigned char *data, size_t len, unsigned char out[SHA256_LEN]);

/* Lower case hex. OUT has room for 2 * LEN bytes. */
void hex_encode(const unsigned char *data, size_t len, char *out);
/* 1 when TEXT is an even count of hex digits (the 2 cases); then OUT gets
   LEN / 2 bytes. 0 on an odd length or a character that is not a hex digit. */
int hex_decode(const char *text, size_t len, unsigned char *out);

/* 4 * ceil(LEN / 3). */
size_t base64_encoded_len(size_t len);
/* Standard alphabet with `=` padding. OUT has room for base64_encoded_len. */
void base64_encode(const unsigned char *data, size_t len, char *out);
/* The exact inverse of base64_encode: 1 only when TEXT is the encoding of
   some byte string (standard alphabet, padding present, no white space, the
   unused bits of the last symbol are 0). OUT has room for 3 * (LEN / 4)
   bytes; *OUT_LEN gets the decoded length. */
int base64_decode(const char *text, size_t len, unsigned char *out, size_t *out_len);

#endif
