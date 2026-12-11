/* Canonical surface syntax printer and structural AST equality (S8 U3,
   Q-S8-0 to Q-S8-2 (a), SPEC section 2.1). Pure C99, TinyCC clean, total
   operations, iterative on left spines. No checker, no Core, no database. */
#ifndef LANG_FMT_H
#define LANG_FMT_H

#include <stddef.h>
#include <stdint.h>

#include "front/ast.h"
#include "front/base.h"
#include "front/lexer.h"

/* Growable text buffer backed by an Arena. FAILED is sticky (no memory).
   BAD_TEXT is sticky (a Text literal that is not valid UTF-8). */
typedef struct {
  Arena *arena;
  char *data;
  size_t len;
  size_t cap;
  int failed;
  int bad_text;
} FmtBuf;

void fmt_buf_init(FmtBuf *b, Arena *arena);
void fmt_buf_put(FmtBuf *b, const char *text, size_t len);
void fmt_buf_puts(FmtBuf *b, const char *text);
void fmt_buf_u64(FmtBuf *b, uint64_t value);

/* Structural equality: compares all AST data except line and col. Nat and
   Int literals are equal when their digits are equal after the leading zeros
   are removed. */
int fmt_term_equal(const Term *a, const Term *b);
int fmt_decls_equal(const DeclList *a, const DeclList *b);

/* Prints LIST in canonical surface syntax into OUT, one declaration on each
   line, with no comments and no blank lines. LIST must be the full list of
   one parse_source call. Returns 1, or 0 with OOM or LEX_UTF8. */
int fmt_decls(const DeclList *list, FmtBuf *out, Diag *diag);

/* Lexes, parses (with ORIGIN) and prints TEXT into OUT, with the comments
   and the blank lines of the lexer side table. Returns 1, or 0 with the
   LEX_*, PARSE_* or OOM diagnostic. */
int fmt_source(Arena *arena, const char *source, Origin origin, const char *text, size_t len, FmtBuf *out, Diag *diag);

#endif
