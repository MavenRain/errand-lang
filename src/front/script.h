/* Slice S5 pure operations on Script carriers (B6 path, glob and FsStat ops,
   B7 CmdSpec codec, B8 exit code, B9 UTC time and ISO 8601 formatting and
   parsing, B11 HttpReq and HttpResp codecs). Pure C99 with no OS call. */
#ifndef LANG_FRONT_SCRIPT_H
#define LANG_FRONT_SCRIPT_H

#include <stddef.h>
#include <stdint.h>

#include <bearssl_x509.h>

#define FS_PATH_MAX_BYTES 1023u
#define FS_STAT_BYTES 32u
#define CMD_SPEC_MAX_BYTES 65536u
#define HTTP_REQ_MAX_BYTES 16384u
#define HTTP_URL_MAX_BYTES 2048u
#define HTTP_METHOD_MAX_BYTES 16u
#define HTTP_HOST_MAX_BYTES 253u
#define TRUST_MAX_ANCHORS 256u
#define TRUST_SCRATCH_BYTES 262144ULL
#define TRUST_TABLE_BYTES 16384ULL
/* Result codes of script_trust_parse_pem. Codes 2 and 3 are the TrustErr codes
   of design section 6.7 (trustEmpty, trustTooMany). */
#define TRUST_OK 0
#define TRUST_ERR_EMPTY 2
#define TRUST_ERR_TOO_MANY 3
#define TRUST_ERR_SPACE (-1)
#define TRUST_ERR_READ (-2)
#define UTC_TIME_MAX_MICROS 315537897599999999ULL
#define UNIX_EPOCH_OFFSET_SECS 62135596800ULL
#define ISO8601_FMT_MAX 32u

#define ISO8601_OK 0u
#define ISO8601_BAD_SYNTAX 1u
#define ISO8601_BAD_FIELD 2u
#define ISO8601_OUT_OF_RANGE 3u

/* Returns 1 when BYTES[0, LEN) obeys the FsPath rule (1 to 1023 bytes, no NUL). */
int script_fs_path_valid(const unsigned char *bytes, size_t len);

/* Joins A[0, ALEN) and B[0, BLEN) into OUT (capacity FS_PATH_MAX_BYTES).
   If B starts with '/', copies B. Otherwise copies A, one '/' when A does not
   end with '/', and B. Returns 1 and writes *OUT_LEN, or 0 when the result
   would exceed FS_PATH_MAX_BYTES. */
int script_fs_path_join(const unsigned char *a, size_t alen,
                        const unsigned char *b, size_t blen,
                        unsigned char out[FS_PATH_MAX_BYTES], size_t *out_len);

/* Lexical parent (dirname rule) of P[0, LEN) into OUT (capacity FS_PATH_MAX_BYTES).
   Returns the byte length written (1 to FS_PATH_MAX_BYTES). */
size_t script_fs_path_parent(const unsigned char *p, size_t len,
                             unsigned char out[FS_PATH_MAX_BYTES]);

/* Lexical name (basename rule, empty for "/") of P[0, LEN). Writes the start
   offset and byte length of the slice inside P. */
void script_fs_path_name(const unsigned char *p, size_t len,
                         size_t *out_off, size_t *out_len);

/* Extension with leading dot (pathlib suffix rule) of P[0, LEN). Writes the
   start offset and byte length of the slice inside P (0 when none). */
void script_fs_path_ext(const unsigned char *p, size_t len,
                        size_t *out_off, size_t *out_len);

/* Matches glob pattern PAT[0, PLEN) against entry name NAME[0, NLEN).
   Supports '*', '?', and '[...]' with ranges and '!'. A name starting with '.'
   matches only a pattern starting with '.'. */
int script_fs_glob_match(const unsigned char *pat, size_t plen,
                         const unsigned char *name, size_t nlen);

/* Encodes FsStat fields (kind, size, modified microseconds, 12-bit mode) as
   four little-endian u64 values into OUT[FS_STAT_BYTES]. */
void script_fs_stat_encode(unsigned char out[FS_STAT_BYTES],
                           uint64_t kind, uint64_t size,
                           uint64_t modified, uint64_t mode);

/* Reads field IDX (0=kind, 1=size, 2=modified, 3=mode) from BYTES[FS_STAT_BYTES]. */
uint64_t script_fs_stat_field(const unsigned char bytes[FS_STAT_BYTES], unsigned idx);

/* Formats MICROS (microseconds from 0001-01-01T00:00:00Z, proleptic Gregorian)
   into OUT as YYYY-MM-DDTHH:MM:SSZ or YYYY-MM-DDTHH:MM:SS.ffffffZ. Returns the
   byte length written. */
size_t script_format_iso8601(uint64_t micros, char out[ISO8601_FMT_MAX]);

/* Parses BYTES[0, LEN) under the strict ISO 8601 grammar of section 2.5.
   Returns ISO8601_OK and writes *OUT_MICROS, or returns ISO8601_BAD_SYNTAX (1),
   ISO8601_BAD_FIELD (2), or ISO8601_OUT_OF_RANGE (3). */
uint32_t script_parse_iso8601(const unsigned char *bytes, size_t len, uint64_t *out_micros);

/* A byte slice inside a CmdSpec buffer or argv input (not NUL-terminated). */
typedef struct {
  const unsigned char *ptr;
  size_t len;
} ScriptBytes;

/* Decoded header and section offsets of a validated CmdSpec buffer. */
typedef struct {
  uint64_t timeout_nanos;
  uint64_t stdout_cap;
  uint64_t stderr_cap;
  uint8_t cwd_flag;
  ScriptBytes cwd;
  uint8_t env_mode;
  uint32_t env_count;
  size_t env_off;
  uint32_t argc;
  size_t argv_off;
} ScriptCmdSpecView;

/* Parses and validates canonical CmdSpec bytes (design section 1.2).
   Returns 1 and fills *OUT (when OUT is not NULL), or 0 when invalid. */
int script_cmd_spec_parse(const unsigned char *bytes, size_t len,
                          ScriptCmdSpecView *out);

/* Returns 1 when BYTES[0, LEN) obeys the canonical CmdSpec rule. */
int script_cmd_spec_valid(const unsigned char *bytes, size_t len);

/* Reads one (name, value) env pair at *POS (starting at view->env_off)
   and advances *POS. Returns 1 on success, 0 on bounds failure. */
int script_cmd_spec_next_env(const unsigned char *bytes, size_t len, size_t *pos,
                             ScriptBytes *name, ScriptBytes *val);

/* Reads one argv element at *POS (starting at view->argv_off) and advances
   *POS. Returns 1 on success, 0 on bounds failure. */
int script_cmd_spec_next_arg(const unsigned char *bytes, size_t len, size_t *pos,
                             ScriptBytes *arg);

/* Encodes a new CmdSpec (no cwd, inherited env) from ARGV[0, ARGC),
   TIMEOUT_NANOS, STDOUT_CAP and STDERR_CAP. When OUT is NULL, validates and
   writes *OUT_LEN only. Returns 1 on success, 0 on any validation or size failure. */
int script_cmd_spec_make(const ScriptBytes *argv, size_t argc,
                         uint64_t timeout_nanos, uint64_t stdout_cap, uint64_t stderr_cap,
                         unsigned char *out, size_t out_cap, size_t *out_len);

/* Sets or replaces cwd on a canonical CmdSpec. When OUT is NULL, validates and
   writes *OUT_LEN only. Returns 1 on success, 0 on invalid input or size limit. */
int script_cmd_spec_with_cwd(const unsigned char *spec, size_t spec_len,
                             const unsigned char *cwd, size_t cwd_len,
                             unsigned char *out, size_t out_cap, size_t *out_len);

/* Inserts or replaces one env pair (NAME, VAL) in ascending name order on a
   canonical CmdSpec. When OUT is NULL, validates and writes *OUT_LEN only.
   Returns 1 on success, 0 on invalid input or size limit. */
int script_cmd_spec_with_env(const unsigned char *spec, size_t spec_len,
                             const unsigned char *name, size_t name_len,
                             const unsigned char *val, size_t val_len,
                             unsigned char *out, size_t out_cap, size_t *out_len);

/* Sets env_mode to 1 (start empty, keeping cmdWithEnv pairs) on a canonical
   CmdSpec. When OUT is NULL, validates and writes *OUT_LEN only.
   Returns 1 on success, 0 on invalid input or small OUT_CAP. */
int script_cmd_spec_clear_env(const unsigned char *spec, size_t spec_len,
                              unsigned char *out, size_t out_cap, size_t *out_len);

/* Decoded fields and header section offset of a validated HttpReq buffer. */
typedef struct {
  uint64_t timeout_nanos;
  uint64_t response_cap;
  uint8_t scheme; /* 0 = http, 1 = https */
  uint16_t port;
  ScriptBytes host;
  ScriptBytes target;
  ScriptBytes method;
  uint32_t header_count;
  size_t headers_off;
} ScriptHttpReqView;

/* Parses and validates canonical HttpReq bytes (design section 1.2, R-U8-1..3).
   Returns 1 and fills *OUT (when OUT is not NULL), or 0 when invalid. */
int script_http_req_parse(const unsigned char *bytes, size_t len,
                          ScriptHttpReqView *out);

/* Returns 1 when BYTES[0, LEN) obeys the canonical HttpReq rule. */
int script_http_req_valid(const unsigned char *bytes, size_t len);

/* Reads one (name, value) header pair at *POS (starting at view->headers_off)
   and advances *POS. Returns 1 on success, 0 on bounds failure. */
int script_http_req_next_header(const unsigned char *bytes, size_t len, size_t *pos,
                                ScriptBytes *name, ScriptBytes *val);

/* Encodes a new HttpReq (0 headers) from METHOD, URL, TIMEOUT_NANOS and
   RESPONSE_CAP. Lowers A-Z in the host. When OUT is NULL, validates and writes
   *OUT_LEN only. Returns 1 on success, 0 on any validation or size failure. */
int script_http_req_make(const unsigned char *method, size_t method_len,
                         const unsigned char *url, size_t url_len,
                         uint64_t timeout_nanos, uint64_t response_cap,
                         unsigned char *out, size_t out_cap, size_t *out_len);

/* Appends one (NAME, VAL) header to a canonical HttpReq in insertion order.
   Lowers A-Z in NAME before checking the token rule and the 4 runner-owned
   names. When OUT is NULL, validates and writes *OUT_LEN only. Returns 1 on
   success, 0 on invalid input or size limit. */
int script_http_req_with_header(const unsigned char *req, size_t req_len,
                                const unsigned char *name, size_t name_len,
                                const unsigned char *val, size_t val_len,
                                unsigned char *out, size_t out_cap, size_t *out_len);

/* Decoded status and head offsets of a validated HTTP/1.x response head. */
typedef struct {
  uint16_t status;    /* 100 to 599 */
  size_t headers_off; /* byte offset of first header line */
  size_t headers_end; /* byte offset of terminating CRLF line */
  size_t head_len;    /* byte length through CRLF CRLF (body starts here) */
} ScriptHttpRespView;

/* Parses and validates an HTTP/1.x response head (status 100 to 599, header
   lines, terminating CRLF CRLF) at the start of BYTES[0, LEN). Body bytes may
   follow head_len. Returns 1 and fills *OUT (when OUT is not NULL), or 0. */
int script_http_resp_parse(const unsigned char *bytes, size_t len,
                           ScriptHttpRespView *out);

/* Reads the next header line from a validated HttpResp head starting at *POS
   (initialized to view->headers_off). VAL is trimmed of leading and trailing
   SP and HTAB. Returns 1 when a header was read, 0 at view->headers_end. */
int script_http_resp_next_header(const unsigned char *bytes,
                                 const ScriptHttpRespView *view,
                                 size_t *pos,
                                 ScriptBytes *name, ScriptBytes *val);

/* Finds the first header matching NAME (ASCII letter case ignored) in an
   HttpResp and writes its trimmed value slice into *OUT. Returns 1 when found,
   0 when absent or invalid. */
int script_http_resp_header(const unsigned char *bytes, size_t len,
                            const unsigned char *name, size_t name_len,
                            ScriptBytes *out);

/* Canonical TrustAnchors bytes (design section 1.2): u32le count (at most
   TRUST_MAX_ANCHORS), then count DER certificates, each as u32le length and
   bytes. Each certificate decodes with br_x509_decoder, has an RSA or EC key,
   and the decoded names and keys of all certificates fit TRUST_SCRATCH_BYTES.
   No byte follows the last certificate. A count of 0 is legal. */

/* Checks the canonical TrustAnchors rule on BYTES[0, LEN). When ANCHORS is not
   NULL, it has room for TRUST_MAX_ANCHORS entries and SCRATCH has room for
   TRUST_SCRATCH_BYTES: the function fills ANCHORS[0, count) and keeps the
   names and keys in SCRATCH. When COUNT is not NULL, writes the count.
   Returns 1 on success, 0 when the bytes are not canonical. */
int script_trust_decode_anchors(const unsigned char *bytes, size_t len,
                                br_x509_trust_anchor *anchors,
                                unsigned char *scratch, size_t *count);

/* Returns 1 when BYTES[0, LEN) obeys the canonical TrustAnchors rule. */
int script_trust_valid(const unsigned char *bytes, size_t len);

/* Reads the anchor count of TrustAnchors bytes that are known to be canonical.
   Returns 1 and writes *OUT, or 0 when the count field is absent or too large. */
int script_trust_count(const unsigned char *bytes, size_t len, uint32_t *out);

/* Builds canonical TrustAnchors bytes from PEM text. Keeps each CERTIFICATE
   object that is a usable anchor. Ignores each other PEM object, each
   certificate that does not decode and each certificate with a key type that
   BearSSL does not support (design section 1.3). Returns TRUST_ERR_EMPTY when
   no anchor stays, TRUST_ERR_TOO_MANY when more than TRUST_MAX_ANCHORS stay or
   their names and keys do not fit TRUST_SCRATCH_BYTES, else TRUST_OK with
   *OUT_LEN set. When OUT is NULL, computes *OUT_LEN only. Returns
   TRUST_ERR_SPACE when OUT_CAP is too small. */
int script_trust_parse_pem(const unsigned char *pem, size_t pem_len,
                           unsigned char *out, size_t out_cap, size_t *out_len);

/* The source of PEM text for script_trust_parse_pem_stream. Each call gives
   the next chunk: it sets *BUF and *LEN and returns 1. It returns 0 at the
   end of the text and -1 on a read fault (the caller keeps the cause in CTX). */
typedef int (*ScriptTrustNext)(void *ctx, const unsigned char **buf, size_t *len);

/* script_trust_parse_pem on PEM text that comes in chunks from NEXT, so the
   caller does not keep the text (design section 5.3, systemTrust). The result
   is the same as for the joined text. Returns TRUST_ERR_READ when NEXT gives
   a read fault. */
int script_trust_parse_pem_stream(ScriptTrustNext next, void *ctx,
                                  unsigned char *out, size_t out_cap, size_t *out_len);

#endif
