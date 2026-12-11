#include <stdlib.h>
#include <string.h>

#include "front/lexer.h"

typedef struct {
  Arena *arena;
  const char *text;
  size_t len;
  size_t pos;
  int line;
  int col;
  Token *out;
  size_t count;
  Diag *diag;
  const char *source;
  int internal;     /* lex_internal: `.` is a name character (S4) */
  int interp_depth; /* open `{` interpolation holes inside Text literals */
  int interp_line;
  int interp_col;
  Trivia *trivia;      /* NULL: the caller wants no trivia */
  size_t trivia_count;
  size_t trivia_cap;
  int content_line;    /* the last line that holds a token or a comment */
} Lexer;

static const struct {
  const char *word;
  TokKind kind;
} KEYWORDS[] = {
  {"def", TOK_KW_DEF},
  {"rec", TOK_KW_REC},
  {"fun", TOK_KW_FUN},
  {"family", TOK_KW_FAMILY},
  {"axiom", TOK_KW_AXIOM},
  {"Type", TOK_KW_TYPE},
  {"Sigma", TOK_KW_SIGMA},
  {"state", TOK_KW_STATE},
  {"and", TOK_KW_AND},
  {"cofamily", TOK_KW_COFAMILY},
  {"sealed", TOK_KW_SEALED},
  {"law", TOK_KW_LAW},
};

const char *tok_kind_name(TokKind kind) {
  switch (kind) {
    case TOK_EOF: return "end of input";
    case TOK_IDENT: return "a name";
    case TOK_NAT: return "a number literal";
    case TOK_INT: return "an Int literal";
    case TOK_TEXT: return "a Text literal";
    case TOK_TEXT_HEAD: return "an interpolated Text literal";
    case TOK_TEXT_MID: return "'}' continuing a Text literal";
    case TOK_TEXT_TAIL: return "'}' closing a Text literal";
    case TOK_BYTES: return "a Bytes literal";
    case TOK_LPAREN: return "'('";
    case TOK_RPAREN: return "')'";
    case TOK_COLON: return "':'";
    case TOK_DEFINE: return "':='";
    case TOK_ARROW: return "'->'";
    case TOK_FATARROW: return "'=>'";
    case TOK_STAR: return "'*'";
    case TOK_BAR: return "'|'";
    case TOK_AT: return "'@'";
    case TOK_TILDE: return "'~'";
    case TOK_MEET: return "'/\\'";
    case TOK_JOIN: return "'\\/'";
    case TOK_LBRACKET: return "'['";
    case TOK_RBRACKET: return "']'";
    case TOK_COMMA: return "','";
    case TOK_KW_DEF: return "'def'";
    case TOK_KW_REC: return "'rec'";
    case TOK_KW_FUN: return "'fun'";
    case TOK_KW_FAMILY: return "'family'";
    case TOK_KW_AXIOM: return "'axiom'";
    case TOK_KW_TYPE: return "'Type'";
    case TOK_KW_SIGMA: return "'Sigma'";
    case TOK_KW_STATE: return "'state'";
    case TOK_KW_AND: return "'and'";
    case TOK_KW_COFAMILY: return "'cofamily'";
    case TOK_KW_SEALED: return "'sealed'";
    case TOK_KW_LAW: return "'law'";
  }
  return "a token";
}

static int is_digit(char c) {
  return c >= '0' && c <= '9';
}

static int is_ident_start(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

static int is_ident_char(char c) {
  return is_ident_start(c) || is_digit(c) || c == '\'';
}

static char peek(const Lexer *lx, size_t ahead) {
  return lx->pos + ahead < lx->len ? lx->text[lx->pos + ahead] : '\0';
}

static void advance(Lexer *lx, size_t width) {
  for (size_t i = 0; i < width && lx->pos < lx->len; i++) {
    int newline = lx->text[lx->pos] == '\n';
    lx->line += newline;
    lx->col = newline ? 1 : lx->col + 1;
    lx->pos++;
  }
}

static Token *push(Lexer *lx, TokKind kind, size_t start, int line, int col) {
  Token *tok = &lx->out[lx->count];
  lx->count++;
  tok->kind = kind;
  tok->text = lx->text + start;
  tok->len = lx->pos - start;
  tok->nat = 0;
  tok->nat_fits = 0;
  tok->bytes = NULL;
  tok->byte_len = 0u;
  tok->line = line;
  tok->col = col;
  lx->content_line = lx->line;
  return tok;
}

/* Records one trivia item. The table has one slot for each line, and one
   line gives at most one item. */
static void note_trivia(Lexer *lx, TriviaKind kind, int line, int col, size_t start, size_t len) {
  Trivia *item;
  if (lx->trivia == NULL || lx->trivia_count >= lx->trivia_cap) return;
  item = &lx->trivia[lx->trivia_count];
  lx->trivia_count++;
  item->kind = kind;
  item->line = line;
  item->col = col;
  item->text = lx->text + start;
  item->len = len;
  item->tok_index = lx->count;
}

/* Skips white space and `--` comments to the end of the line. */
static void skip_trivia(Lexer *lx) {
  for (;;) {
    char c = peek(lx, 0);
    int space = lx->pos < lx->len && (c == ' ' || c == '\t' || c == '\n' || c == '\r');
    int comment = c == '-' && peek(lx, 1) == '-';
    size_t start = lx->pos;
    size_t end;
    int line = lx->line;
    int col = lx->col;
    if (!space && !comment) return;
    if (space) {
      if (c == '\n' && lx->content_line != line) note_trivia(lx, TRIVIA_BLANK, line, 1, start, 0u);
      advance(lx, 1);
      continue;
    }
    while (lx->pos < lx->len && lx->text[lx->pos] != '\n') advance(lx, 1);
    end = lx->pos;
    while (end > start && lx->text[end - 1u] == '\r') end--;
    note_trivia(lx, TRIVIA_COMMENT, line, col, start, end - start);
    lx->content_line = line;
  }
}

static const char *text_escape_of(unsigned char b) {
  switch (b) {
    case '\\': return "\\\\";
    case '"': return "\\\"";
    case '\n': return "\\n";
    case '\t': return "\\t";
    case '\r': return "\\r";
    case '{': return "\\{";
    default: return NULL;
  }
}

int lit_text_escape(const unsigned char *bytes, size_t len, LitSink sink, void *ctx) {
  size_t i = 0u;
  size_t run = 0u; /* the start of the bytes that go out directly */
  while (i < len) {
    unsigned char b = bytes[i];
    const char *esc = text_escape_of(b);
    char hex[16];
    size_t w = 1u;
    if (esc == NULL && (b < 0x20u || b == 0x7Fu)) {
      snprintf(hex, sizeof hex, "\\u{%x}", (unsigned)b);
      esc = hex;
    }
    if (esc == NULL && b >= 0x80u) {
      w = utf8_step(bytes, len, i, NULL);
      if (w == 0u || w > 4u) return 0;
    }
    if (esc != NULL) {
      if (i > run) sink(ctx, (const char *)bytes + run, i - run);
      sink(ctx, esc, strlen(esc));
      run = i + 1u;
    }
    i += w;
  }
  if (len > run) sink(ctx, (const char *)bytes + run, len - run);
  return 1;
}

void lit_bytes_escape(const unsigned char *bytes, size_t len, LitSink sink, void *ctx) {
  size_t run = 0u;
  for (size_t i = 0u; i < len; i++) {
    unsigned char b = bytes[i];
    const char *esc = b == '{' ? NULL : text_escape_of(b);
    char hex[8];
    if (esc == NULL && (b < 0x20u || b >= 0x7Fu)) {
      snprintf(hex, sizeof hex, "\\x%02x", (unsigned)b);
      esc = hex;
    }
    if (esc == NULL) continue;
    if (i > run) sink(ctx, (const char *)bytes + run, i - run);
    sink(ctx, esc, strlen(esc));
    run = i + 1u;
  }
  if (len > run) sink(ctx, (const char *)bytes + run, len - run);
}

static TokKind keyword_kind(const char *text, size_t len) {
  for (size_t i = 0; i < sizeof KEYWORDS / sizeof KEYWORDS[0]; i++) {
    if (strlen(KEYWORDS[i].word) == len && memcmp(KEYWORDS[i].word, text, len) == 0) return KEYWORDS[i].kind;
  }
  return TOK_IDENT;
}

static int lex_ident(Lexer *lx) {
  size_t start = lx->pos;
  int line = lx->line;
  int col = lx->col;
  while (is_ident_char(peek(lx, 0)) || (lx->internal && peek(lx, 0) == '.')) advance(lx, 1);
  push(lx, keyword_kind(lx->text + start, lx->pos - start), start, line, col);
  return 1;
}

static int hex_digit(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
  if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
  return -1;
}

typedef struct {
  unsigned char *data;
  size_t len;
  size_t cap;
} LexBuf;

static int lex_buf_push(LexBuf *b, unsigned char c) {
  if (b->len == b->cap) {
    size_t next = b->cap == 0u ? 64u : b->cap * 2u;
    unsigned char *grown = realloc(b->data, next);
    if (grown == NULL) return 0;
    b->data = grown;
    b->cap = next;
  }
  b->data[b->len++] = c;
  return 1;
}

static unsigned char *lex_buf_freeze(Lexer *lx, LexBuf *b, int line, int col) {
  unsigned char *copy = arena_alloc(lx->arena, b->len + 1u);
  if (copy == NULL) {
    diag_fail_at(lx->diag, "OOM", NULL, line, col, "%s:%d:%d: out of memory for literal bytes", lx->source, line, col);
    return NULL;
  }
  if (b->len > 0u) memcpy(copy, b->data, b->len);
  copy[b->len] = 0u;
  return copy;
}

static int lex_nat(Lexer *lx) {
  size_t start = lx->pos;
  int line = lx->line;
  int col = lx->col;
  uint64_t value = 0;
  int overflow = 0;
  Token *tok;
  while (is_digit(peek(lx, 0))) {
    uint64_t digit = (uint64_t)(peek(lx, 0) - '0');
    overflow |= value > (UINT64_MAX - digit) / 10u;
    value = overflow ? 0u : value * 10u + digit;
    advance(lx, 1);
  }
  if (is_ident_start(peek(lx, 0))) {
    return diag_fail_at(lx->diag, "LEX_CHAR", NULL, lx->line, lx->col, "%s:%d:%d: a letter follows a number literal", lx->source, lx->line, lx->col);
  }
  tok = push(lx, TOK_NAT, start, line, col);
  tok->nat = value;
  tok->nat_fits = !overflow;
  return 1;
}

static int lex_neg_int(Lexer *lx) {
  size_t start = lx->pos;
  int line = lx->line;
  int col = lx->col;
  advance(lx, 1); /* '-' */
  while (is_digit(peek(lx, 0))) advance(lx, 1);
  if (is_ident_start(peek(lx, 0))) {
    return diag_fail_at(lx->diag, "LEX_CHAR", NULL, lx->line, lx->col, "%s:%d:%d: a letter follows an Int literal", lx->source, lx->line, lx->col);
  }
  push(lx, TOK_INT, start, line, col);
  return 1;
}

static int lex_text_escape(Lexer *lx, LexBuf *buf, int line, int col) {
  char e;
  advance(lx, 1); /* '\' */
  if (lx->pos >= lx->len) {
    return diag_fail_at(lx->diag, "LEX_STRING", NULL, line, col, "%s:%d:%d: unclosed Text literal after backslash", lx->source, line, col);
  }
  e = peek(lx, 0);
  if (e == 'n' || e == 't' || e == 'r' || e == '\\' || e == '"' || e == '{') {
    unsigned char out = e == 'n' ? '\n' : e == 't' ? '\t' : e == 'r' ? '\r' : (unsigned char)e;
    advance(lx, 1);
    return lex_buf_push(buf, out) ? 1 : diag_fail_at(lx->diag, "OOM", NULL, line, col, "%s:%d:%d: out of memory", lx->source, line, col);
  }
  if (e == 'u') {
    uint32_t cp = 0u;
    int digits = 0;
    unsigned char enc[4];
    size_t width;
    size_t i;
    advance(lx, 1);
    if (lx->pos >= lx->len || peek(lx, 0) != '{') {
      return diag_fail_at(lx->diag, "LEX_STRING", NULL, lx->line, lx->col, "%s:%d:%d: expected '{' after \\u in Text literal", lx->source, lx->line, lx->col);
    }
    advance(lx, 1);
    while (lx->pos < lx->len && peek(lx, 0) != '}') {
      int d = hex_digit(peek(lx, 0));
      if (d < 0 || digits >= 6) {
        return diag_fail_at(lx->diag, "LEX_STRING", NULL, lx->line, lx->col, "%s:%d:%d: invalid \\u{...} escape in Text literal", lx->source, lx->line, lx->col);
      }
      cp = (cp << 4) | (uint32_t)d;
      digits++;
      advance(lx, 1);
    }
    if (digits == 0 || lx->pos >= lx->len || peek(lx, 0) != '}') {
      return diag_fail_at(lx->diag, "LEX_STRING", NULL, lx->line, lx->col, "%s:%d:%d: invalid \\u{...} escape in Text literal", lx->source, lx->line, lx->col);
    }
    advance(lx, 1); /* '}' */
    width = utf8_encode(cp, enc);
    if (width == 0u) {
      return diag_fail_at(lx->diag, "LEX_STRING", NULL, line, col, "%s:%d:%d: \\u{%x} is not a valid Unicode scalar value", lx->source, line, col, (unsigned)cp);
    }
    for (i = 0u; i < width; i++) {
      if (!lex_buf_push(buf, enc[i])) {
        return diag_fail_at(lx->diag, "OOM", NULL, line, col, "%s:%d:%d: out of memory", lx->source, line, col);
      }
    }
    return 1;
  }
  return diag_fail_at(lx->diag, "LEX_STRING", NULL, lx->line, lx->col, "%s:%d:%d: unknown escape '\\%c' in Text literal", lx->source, lx->line, lx->col, e);
}

static int lex_text_seg(Lexer *lx, int cont) {
  size_t start = lx->pos;
  int line = lx->line;
  int col = lx->col;
  LexBuf buf = {NULL, 0u, 0u};
  unsigned char *frozen;
  Token *tok;
  advance(lx, 1); /* opening '"' or closing '}' of a hole */
  while (lx->pos < lx->len) {
    unsigned char b = (unsigned char)lx->text[lx->pos];
    if (b == '"') {
      advance(lx, 1);
      frozen = lex_buf_freeze(lx, &buf, line, col);
      free(buf.data);
      if (frozen == NULL) return 0;
      if (cont) lx->interp_depth--;
      tok = push(lx, cont ? TOK_TEXT_TAIL : TOK_TEXT, start, line, col);
      tok->bytes = frozen;
      tok->byte_len = buf.len;
      return 1;
    }
    if (b == '\n' || b == '\r') {
      free(buf.data);
      return diag_fail_at(lx->diag, "LEX_STRING", NULL, line, col, "%s:%d:%d: unclosed Text literal before end of line", lx->source, line, col);
    }
    if (b == '{') {
      int hole_line = lx->line;
      int hole_col = lx->col;
      advance(lx, 1);
      frozen = lex_buf_freeze(lx, &buf, line, col);
      free(buf.data);
      if (frozen == NULL) return 0;
      if (!cont) lx->interp_depth++;
      lx->interp_line = hole_line;
      lx->interp_col = hole_col;
      tok = push(lx, cont ? TOK_TEXT_MID : TOK_TEXT_HEAD, start, line, col);
      tok->bytes = frozen;
      tok->byte_len = buf.len;
      return 1;
    }
    if (b == '\\') {
      if (!lex_text_escape(lx, &buf, line, col)) {
        free(buf.data);
        return 0;
      }
      continue;
    }
    if (b < 0x20u || b == 0x7Fu) {
      free(buf.data);
      return diag_fail_at(lx->diag, "LEX_STRING", NULL, lx->line, lx->col, "%s:%d:%d: unescaped control byte 0x%02x in Text literal", lx->source, lx->line, lx->col, (unsigned)b);
    }
    if (b < 0x80u) {
      if (!lex_buf_push(&buf, b)) {
        free(buf.data);
        return diag_fail_at(lx->diag, "OOM", NULL, line, col, "%s:%d:%d: out of memory", lx->source, line, col);
      }
      advance(lx, 1);
      continue;
    }
    {
      size_t w = utf8_step((const unsigned char *)lx->text, lx->len, lx->pos, NULL);
      size_t i;
      if (w == 0u) {
        free(buf.data);
        return diag_fail_at(lx->diag, "LEX_UTF8", NULL, lx->line, lx->col, "%s:%d:%d: invalid UTF-8 byte sequence in Text literal", lx->source, lx->line, lx->col);
      }
      for (i = 0u; i < w; i++) {
        if (!lex_buf_push(&buf, (unsigned char)lx->text[lx->pos + i])) {
          free(buf.data);
          return diag_fail_at(lx->diag, "OOM", NULL, line, col, "%s:%d:%d: out of memory", lx->source, line, col);
        }
      }
      advance(lx, w);
    }
  }
  free(buf.data);
  return diag_fail_at(lx->diag, "LEX_STRING", NULL, line, col, "%s:%d:%d: unclosed Text literal at end of input", lx->source, line, col);
}

static int lex_bytes_escape(Lexer *lx, LexBuf *buf, int line, int col) {
  char e;
  advance(lx, 1); /* '\' */
  if (lx->pos >= lx->len) {
    return diag_fail_at(lx->diag, "LEX_BYTES", NULL, line, col, "%s:%d:%d: unclosed Bytes literal after backslash", lx->source, line, col);
  }
  e = peek(lx, 0);
  if (e == 'n' || e == 't' || e == 'r' || e == '\\' || e == '"') {
    unsigned char out = e == 'n' ? '\n' : e == 't' ? '\t' : e == 'r' ? '\r' : (unsigned char)e;
    advance(lx, 1);
    return lex_buf_push(buf, out) ? 1 : diag_fail_at(lx->diag, "OOM", NULL, line, col, "%s:%d:%d: out of memory", lx->source, line, col);
  }
  if (e == 'x') {
    int hi;
    int lo;
    advance(lx, 1);
    if (lx->pos + 1u >= lx->len) {
      return diag_fail_at(lx->diag, "LEX_BYTES", NULL, lx->line, lx->col, "%s:%d:%d: incomplete \\xHH escape in Bytes literal", lx->source, lx->line, lx->col);
    }
    hi = hex_digit(peek(lx, 0));
    lo = hex_digit(peek(lx, 1));
    if (hi < 0 || lo < 0) {
      return diag_fail_at(lx->diag, "LEX_BYTES", NULL, lx->line, lx->col, "%s:%d:%d: invalid \\xHH escape in Bytes literal", lx->source, lx->line, lx->col);
    }
    advance(lx, 2);
    return lex_buf_push(buf, (unsigned char)((hi << 4) | lo)) ? 1 : diag_fail_at(lx->diag, "OOM", NULL, line, col, "%s:%d:%d: out of memory", lx->source, line, col);
  }
  return diag_fail_at(lx->diag, "LEX_BYTES", NULL, lx->line, lx->col, "%s:%d:%d: unknown escape '\\%c' in Bytes literal", lx->source, lx->line, lx->col, e);
}

static int lex_bytes_lit(Lexer *lx) {
  size_t start = lx->pos;
  int line = lx->line;
  int col = lx->col;
  LexBuf buf = {NULL, 0u, 0u};
  unsigned char *frozen;
  Token *tok;
  advance(lx, 2); /* b" */
  while (lx->pos < lx->len) {
    unsigned char b = (unsigned char)lx->text[lx->pos];
    if (b == '"') {
      advance(lx, 1);
      frozen = lex_buf_freeze(lx, &buf, line, col);
      free(buf.data);
      if (frozen == NULL) return 0;
      tok = push(lx, TOK_BYTES, start, line, col);
      tok->bytes = frozen;
      tok->byte_len = buf.len;
      return 1;
    }
    if (b == '\n' || b == '\r') {
      free(buf.data);
      return diag_fail_at(lx->diag, "LEX_BYTES", NULL, line, col, "%s:%d:%d: unclosed Bytes literal before end of line", lx->source, line, col);
    }
    if (b == '\\') {
      if (!lex_bytes_escape(lx, &buf, line, col)) {
        free(buf.data);
        return 0;
      }
      continue;
    }
    if (b < 0x20u || b >= 0x7Fu) {
      free(buf.data);
      return diag_fail_at(lx->diag, "LEX_BYTES", NULL, lx->line, lx->col, "%s:%d:%d: non-ASCII or control byte 0x%02x in Bytes literal (use \\xHH)", lx->source, lx->line, lx->col, (unsigned)b);
    }
    if (!lex_buf_push(&buf, b)) {
      free(buf.data);
      return diag_fail_at(lx->diag, "OOM", NULL, line, col, "%s:%d:%d: out of memory", lx->source, line, col);
    }
    advance(lx, 1);
  }
  free(buf.data);
  return diag_fail_at(lx->diag, "LEX_BYTES", NULL, line, col, "%s:%d:%d: unclosed Bytes literal at end of input", lx->source, line, col);
}

static int lex_symbol(Lexer *lx) {
  size_t start = lx->pos;
  int line = lx->line;
  int col = lx->col;
  char c = peek(lx, 0);
  char next = peek(lx, 1);
  TokKind kind = TOK_EOF;
  size_t width = 1;
  switch (c) {
    case '(': kind = TOK_LPAREN; break;
    case ')': kind = TOK_RPAREN; break;
    case '*': kind = TOK_STAR; break;
    case '|': kind = TOK_BAR; break;
    case '@': kind = TOK_AT; break;
    case '~': kind = TOK_TILDE; break;
    case '[': kind = TOK_LBRACKET; break;
    case ']': kind = TOK_RBRACKET; break;
    case ',': kind = TOK_COMMA; break;
    case '/':
      kind = next == '\\' ? TOK_MEET : TOK_EOF;
      width = 2;
      break;
    case '\\':
      kind = next == '/' ? TOK_JOIN : TOK_EOF;
      width = 2;
      break;
    case ':':
      kind = next == '=' ? TOK_DEFINE : TOK_COLON;
      width = next == '=' ? 2 : 1;
      break;
    case '-':
      kind = next == '>' ? TOK_ARROW : TOK_EOF;
      width = 2;
      break;
    case '=':
      kind = next == '>' ? TOK_FATARROW : TOK_EOF;
      width = 2;
      break;
    default: break;
  }
  if (kind == TOK_EOF) {
    return diag_fail_at(lx->diag, "LEX_CHAR", NULL, line, col, "%s:%d:%d: unexpected byte 0x%02x", lx->source, line, col, (unsigned)(unsigned char)c);
  }
  advance(lx, width);
  push(lx, kind, start, line, col);
  return 1;
}

static int lex_text(Arena *arena, const char *source, const char *text, size_t len, int internal, TokenList *out, TriviaList *trivia, Diag *diag) {
  /* Each token takes at least one byte, and one EOF token follows. */
  Token *tokens = arena_alloc(arena, (len + 1) * sizeof(Token));
  Trivia *notes = NULL;
  size_t lines = 1u;
  if (tokens == NULL) return diag_fail(diag, "OOM", NULL, "%s: no memory for the tokens", source);
  if (trivia != NULL) {
    /* One line gives at most one trivia item. */
    for (size_t i = 0u; i < len; i++) lines += text[i] == '\n';
    notes = arena_alloc(arena, lines * sizeof(Trivia));
    if (notes == NULL) return diag_fail(diag, "OOM", NULL, "%s: no memory for the comments", source);
  }
  Lexer lx = {
    .arena = arena, .text = text, .len = len, .pos = 0, .line = 1, .col = 1,
    .out = tokens, .count = 0, .diag = diag, .source = source, .internal = internal,
    .interp_depth = 0, .interp_line = 0, .interp_col = 0,
    .trivia = notes, .trivia_count = 0, .trivia_cap = lines, .content_line = 0,
  };
  for (;;) {
    skip_trivia(&lx);
    if (lx.pos >= lx.len) break;
    char c = peek(&lx, 0);
    int ok;
    if (c == '}' && lx.interp_depth > 0)
      ok = lex_text_seg(&lx, 1);
    else if (c == 'b' && peek(&lx, 1) == '"')
      ok = lex_bytes_lit(&lx);
    else if (c == '"')
      ok = lex_text_seg(&lx, 0);
    else if (c == '-' && is_digit(peek(&lx, 1)))
      ok = lex_neg_int(&lx);
    else if (is_ident_start(c) || (lx.internal && c == '.'))
      ok = lex_ident(&lx);
    else if (is_digit(c))
      ok = lex_nat(&lx);
    else
      ok = lex_symbol(&lx);
    if (!ok) return 0;
  }
  if (lx.interp_depth > 0) {
    return diag_fail_at(lx.diag, "LEX_STRING", NULL, lx.interp_line, lx.interp_col, "%s:%d:%d: unclosed interpolation hole in Text literal", lx.source, lx.interp_line, lx.interp_col);
  }
  push(&lx, TOK_EOF, lx.pos, lx.line, lx.col);
  out->items = tokens;
  out->count = lx.count;
  if (trivia != NULL) {
    trivia->items = notes;
    trivia->count = lx.trivia_count;
  }
  return 1;
}

int lex_source(Arena *arena, const char *source, const char *text, size_t len, TokenList *out, Diag *diag) {
  return lex_text(arena, source, text, len, 0, out, NULL, diag);
}

int lex_internal(Arena *arena, const char *source, const char *text, size_t len, TokenList *out, Diag *diag) {
  return lex_text(arena, source, text, len, 1, out, NULL, diag);
}

int lex_source_trivia(Arena *arena, const char *source, const char *text, size_t len, TokenList *out, TriviaList *trivia, Diag *diag) {
  return lex_text(arena, source, text, len, 0, out, trivia, diag);
}
