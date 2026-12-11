/* Tokens of the DSL. SHARED by the tcc kits. */
#ifndef LANG_FRONT_LEXER_H
#define LANG_FRONT_LEXER_H

#include "front/base.h"

typedef enum {
  TOK_EOF,
  TOK_IDENT,
  TOK_NAT,
  TOK_INT,      /* negative integer literal -[0-9]+ */
  TOK_TEXT,      /* "..." UTF-8 text literal */
  TOK_TEXT_HEAD, /* "...{ start of an interpolated Text literal (S4 B3) */
  TOK_TEXT_MID,  /* }...{ segment between two interpolation holes */
  TOK_TEXT_TAIL, /* }..." closing segment of an interpolated Text literal */
  TOK_BYTES,     /* b"..." bytes literal */
  TOK_LPAREN,
  TOK_RPAREN,
  TOK_COLON,
  TOK_DEFINE,   /* := */
  TOK_ARROW,    /* -> */
  TOK_FATARROW, /* => */
  TOK_STAR,
  TOK_BAR,
  TOK_AT,       /* @ */
  TOK_TILDE,    /* ~ */
  TOK_MEET,     /* /\ */
  TOK_JOIN,     /* \/ */
  TOK_LBRACKET, /* [ */
  TOK_RBRACKET, /* ] */
  TOK_COMMA,
  TOK_KW_DEF,
  TOK_KW_REC,
  TOK_KW_FUN,
  TOK_KW_FAMILY,
  TOK_KW_AXIOM,
  TOK_KW_TYPE,
  TOK_KW_SIGMA,
  TOK_KW_STATE,
  TOK_KW_AND,
  TOK_KW_COFAMILY,
  TOK_KW_SEALED, /* domain-only modifier of a family (S5) */
  TOK_KW_LAW     /* domain-only modifier of a def (S5) */
} TokKind;

typedef struct {
  TokKind kind;
  const char *text;
  size_t len;
  uint64_t nat;
  int nat_fits;
  const unsigned char *bytes;
  size_t byte_len;
  int line;
  int col;
} Token;

/* The last token is TOK_EOF. */
typedef struct {
  const Token *items;
  size_t count;
} TokenList;

/* The trivia of a source (S8, Q-S8-1 (a)): each `--` comment and each blank
   line, in source order. The token stream does not hold them. A blank line
   ends with LF and holds only spaces, tabs and CR. */
typedef enum {
  TRIVIA_COMMENT,
  TRIVIA_BLANK
} TriviaKind;

typedef struct {
  TriviaKind kind;
  int line;         /* 1-based */
  int col;          /* 1-based column of the first `-`; 1 for a blank line */
  const char *text; /* comment: starts at the first `-`, has no CR or LF at the end, has no NUL terminator */
  size_t len;       /* 0 for a blank line */
  size_t tok_index; /* the number of tokens before the trivia */
} Trivia;

typedef struct {
  const Trivia *items;
  size_t count;
} TriviaList;

/* The sink of a literal escape printer: takes TEXT[0, LEN). */
typedef void (*LitSink)(void *ctx, const char *text, size_t len);

/* Writes the body of the Text literal of BYTES (no quotes) to SINK: `\\`,
   `\"`, `\n`, `\t`, `\r`, `\{`; `\u{HEX}` (lowercase, no leading zeros) for
   a byte below 0x20 and for 0x7F; all other ASCII and each valid UTF-8
   sequence directly. Returns 1, or 0 at the first ill-formed UTF-8 byte.
   SHARED by `langc fmt` and `langc export`. */
int lit_text_escape(const unsigned char *bytes, size_t len, LitSink sink, void *ctx);
/* Writes the body of the Bytes literal of BYTES (no `b` and no quotes) to
   SINK: `\\`, `\"`, `\n`, `\t`, `\r`; 0x20 to 0x7E directly; `\xHH` (2
   lowercase hex digits) for all other bytes. */
void lit_bytes_escape(const unsigned char *bytes, size_t len, LitSink sink, void *ctx);

/* SOURCE names the input in diagnostics. Returns 1, or 0 after a diagnostic. */
int lex_source(Arena *arena, const char *source, const char *text, size_t len, TokenList *out, Diag *diag);
/* As lex_source, and `.` is also a name character (S4): the text of the
   declarations that the checker generates for a cofamily. */
int lex_internal(Arena *arena, const char *source, const char *text, size_t len, TokenList *out, Diag *diag);
/* As lex_source, and also fills TRIVIA (S8). The tokens are the tokens that
   lex_source gives. */
int lex_source_trivia(Arena *arena, const char *source, const char *text, size_t len, TokenList *out, TriviaList *trivia, Diag *diag);
const char *tok_kind_name(TokKind kind);

#endif
