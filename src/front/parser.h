/* The parser. SHARED by the tcc kits. */
#ifndef LANG_FRONT_PARSER_H
#define LANG_FRONT_PARSER_H

#include "front/ast.h"
#include "front/lexer.h"

typedef struct {
  const char *name;
  int line, col;
} ImportName;

typedef struct Import Import;
struct Import {
  const char *path;
  ImportName *names; /* no names means all definitions */
  size_t count;
  size_t first_token, end_token;
  int line, col;
  Import *next;
};

/* Parses the leading imports and declarations, without opening any file.
   Pass NULL for imports to refuse file references in a text-only context. */
int parse_file(Arena *arena, const char *source, Origin origin, const TokenList *toks, Import **imports, DeclList *list, Diag *diag);

/* Appends the declarations of one source to LIST. Returns 1, or 0 after a
   diagnostic. */
int parse_source(Arena *arena, const char *source, Origin origin, const TokenList *toks, DeclList *list, Diag *diag);

/* Parses one term from TOKS and rejects trailing tokens. Returns the term,
   or NULL after a diagnostic. */
const Term *parse_term_only(Arena *arena, const char *source, const TokenList *toks, Diag *diag);

#endif
