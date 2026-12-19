/* Structured JSON output and deterministic repair hints for `langc check --json`
   (S8 U5, Q-S8-4 to Q-S8-8 (a), docs/CHECK-JSON.md). Pure C99, TinyCC clean. */
#ifndef LANG_CHECK_JSON_H
#define LANG_CHECK_JSON_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "front/base.h"
#include "front/check.h"

typedef struct {
  uint64_t parsed;
  uint64_t typed;
  uint64_t laws;
  uint64_t domain_defs;
  uint64_t domain_laws;
} CheckCounts;

/* Writes LEN bytes of TEXT as a quoted valid UTF-8 JSON string to OUT via
   json_quote. Invalid UTF-8 bytes become U+FFFD; returns 1 on success, 0 on
   write error. */
int check_json_put_string_n(FILE *out, const char *text, size_t len);

/* Writes NUL-terminated TEXT as a quoted valid UTF-8 JSON string to OUT. */
int check_json_put_string(FILE *out, const char *text);

/* Returns the deterministic repair hint for CODE, or the fallback hint when
   CODE is NULL or unknown. Never NULL and never empty. */
const char *check_json_hint(const char *code);

/* Writes one errand-check-v1 JSON line plus LF to OUT. When OK is non-zero,
   entries are read from MACHINE (if non-NULL) and diagnostics is []. When OK
   is 0, entries is [] and diagnostics holds DIAG (if non-NULL and set).
   Returns 1 on success, 0 on write error. */
int check_json_write(FILE *out, int ok, const CheckCounts *counts, const Machine *machine, const Diag *diag);

/* Loads and checks TEXT[0..LEN) via front_load and check_program, resolves
   decl-level positions for check refusals, and writes one errand-check-v1 JSON
   line plus LF to OUT. Returns 0 when accepted, 1 when refused (or OOM), or 2
   when writing to OUT fails. */
int check_json_run(Arena *arena, CheckMode mode, const char *source, const char *text, size_t len, FILE *out, Diag *diag);

/* CLI file input only. Resolves file imports and returns 2 on IO faults. */
int check_json_file(Arena *arena, CheckMode mode, const char *source, const char *text, size_t len, FILE *out, Diag *diag);

/* Same as check_json_run, with extra domain text DOMAIN (for unit tests). */
int check_json_run_domain(Arena *arena, CheckMode mode, const char *source, const char *domain, const char *text, size_t len, FILE *out, Diag *diag);

/* Read-only hint table inspection for unit tests and gate coverage checks. */
size_t check_json_hint_count(void);
const char *check_json_hint_code_at(size_t index);
const char *check_json_hint_text_at(size_t index);
const char *check_json_hint_fallback(void);

#endif
