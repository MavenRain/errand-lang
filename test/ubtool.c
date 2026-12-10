/* The UB scan of a C99 source of the writer (src/c99.c), errand-lang S6 U3.
 * Port of notary-lang test/ubtool.c (S5 U3). Usage: ubtool FILE.c.
 *
 * Exit 0 and print nothing when FILE.c passes. At the first failure, print
 * one line `ubtool: FILE: REASON` on stderr and exit 1. A usage error, or a
 * file that the tool cannot open or read, gives exit 2.
 *
 * Full rules outside the driver markers (errand-c99-driver-begin /
 * errand-c99-driver-end):
 * - no unmasked shift (`<<`, `>>`, `<<=`, `>>=`): right operand must be a
 *   literal below 64 or `(... & M)` with literal M <= 63;
 * - no signed type (`int`, `long`, `short`, `char`, `signed`, and fixed
 *   signed typedefs `int8_t`..`int64_t`, `intptr_t`, `ptrdiff_t`, `ssize_t`);
 * - no narrow unsigned type (`uint8_t`, `uint16_t` and their `least` and
 *   `fast` forms): C promotes it to signed `int`, so `uint16_t * uint16_t`
 *   can overflow (Q-S6-8 (a)); this rule applies inside the markers too;
 * - no `/` or `%` outside the `d == 0u ? 0u : x / d` (or `%`) guard form,
 *   and no `/=` or `%=`;
 * - no integer literal without a `u`/`U` suffix (and no float or char
 *   literal);
 * - no pointer cast, `union`, `goto`, `malloc`, `setjmp` (or `longjmp`).
 *
 * Driver rules inside the markers: allow `int`, `char`, unsuffixed integer
 * literals, and character literals (such as `'0'`); keep all other rules
 * (shift, `/`, `%`, `long`, `short`, `signed`, narrow unsigned type, pointer
 * cast, `union`, `goto`,
 * `malloc`, `setjmp`). */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum {
  FILE_MAX = 4 << 20, /* 4 MiB max C99 source */
  TOK_MAX = 262144    /* max tokens per source */
};

typedef enum {
  TOK_EOF,
  TOK_IDENT,
  TOK_NUM,
  TOK_STR,
  TOK_CHAR,
  TOK_LPAREN,
  TOK_RPAREN,
  TOK_LBRACK,
  TOK_RBRACK,
  TOK_LBRACE,
  TOK_RBRACE,
  TOK_SEMI,
  TOK_COMMA,
  TOK_QMARK,
  TOK_COLON,
  TOK_STAR,
  TOK_AMP,
  TOK_PIPE,
  TOK_CARET,
  TOK_PLUS,
  TOK_MINUS,
  TOK_TILDE,
  TOK_BANG,
  TOK_DOT,
  TOK_ARROW,
  TOK_PLUSPLUS,
  TOK_MINUSMINUS,
  TOK_ASSIGN,
  TOK_COMP_ASSIGN,
  TOK_EQEQ,
  TOK_NEQ,
  TOK_LT,
  TOK_GT,
  TOK_LE,
  TOK_GE,
  TOK_ANDAND,
  TOK_OROR,
  TOK_SHL,
  TOK_SHR,
  TOK_SHL_EQ,
  TOK_SHR_EQ,
  TOK_DIV,
  TOK_MOD,
  TOK_DIV_EQ,
  TOK_MOD_EQ
} TokKind;

typedef struct {
  TokKind kind;
  size_t pos;
  size_t len;
  int in_driver;
} Tok;

typedef struct {
  const char *src;
  size_t end;
  size_t pos;
  int at_bol;
  int in_driver;
  int driver_seen;
  size_t count;
  const char *why;
} Lexer;

static char buf[FILE_MAX + 1];
static Tok toks[TOK_MAX];

static int fail(Lexer *lx, const char *why) {
  if (lx->why == NULL) lx->why = why;
  return 0;
}

static int is_alpha(int c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

static int is_digit(int c) {
  return c >= '0' && c <= '9';
}

static int is_xdigit(int c) {
  return is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

static int is_alnum(int c) {
  return is_alpha(c) || is_digit(c);
}

static int is_hdr_char(int c) {
  return is_alnum(c) || c == '.' || c == '/' || c == '-';
}

static int tok_eq(const char *src, Tok t, const char *word) {
  size_t n = strlen(word);
  return t.len == n && memcmp(src + t.pos, word, n) == 0;
}

static int tok_same(const char *src, Tok a, Tok b) {
  return a.len == b.len && memcmp(src + a.pos, src + b.pos, a.len) == 0;
}

static int push(Lexer *lx, TokKind kind, size_t pos, size_t len) {
  if (lx->count >= TOK_MAX) return fail(lx, "too many tokens");
  toks[lx->count].kind = kind;
  toks[lx->count].pos = pos;
  toks[lx->count].len = len;
  toks[lx->count].in_driver = lx->in_driver;
  lx->count++;
  lx->at_bol = 0;
  return 1;
}

/* Skips `#include <header>` when at start of line; other directives leave
 * their body tokens to be scanned by all rules. */
static int lex_hash(Lexer *lx) {
  size_t p = lx->pos + 1;
  size_t wstart;
  while (p < lx->end && (buf[p] == ' ' || buf[p] == '\t')) p++;
  wstart = p;
  while (p < lx->end && is_alnum((unsigned char)buf[p])) p++;
  if (p - wstart == 7 && memcmp(buf + wstart, "include", 7) == 0) {
    while (p < lx->end && (buf[p] == ' ' || buf[p] == '\t')) p++;
    if (p >= lx->end || buf[p] != '<') return fail(lx, "invalid include directive");
    p++;
    if (p >= lx->end || !is_hdr_char((unsigned char)buf[p])) return fail(lx, "invalid include directive");
    while (p < lx->end && is_hdr_char((unsigned char)buf[p])) p++;
    if (p >= lx->end || buf[p] != '>') return fail(lx, "invalid include directive");
    p++;
    while (p < lx->end && (buf[p] == ' ' || buf[p] == '\t' || buf[p] == '\r')) p++;
    if (p < lx->end && buf[p] != '\n') return fail(lx, "trailing tokens after include");
    if (p < lx->end && buf[p] == '\n') p++;
    lx->pos = p;
    lx->at_bol = 1;
    return 1;
  }
  lx->pos++;
  lx->at_bol = 0;
  return 1;
}

static int lex_block_comment(Lexer *lx) {
  static const char BEGIN_MARK[] = "/* errand-c99-driver-begin */";
  static const char END_MARK[] = "/* errand-c99-driver-end */";
  size_t start = lx->pos;
  size_t len;
  lx->pos += 2;
  while (lx->pos + 1 < lx->end && !(buf[lx->pos] == '*' && buf[lx->pos + 1] == '/')) lx->pos++;
  if (lx->pos + 1 >= lx->end) return fail(lx, "unterminated comment");
  lx->pos += 2;
  len = lx->pos - start;
  if (len == sizeof BEGIN_MARK - 1 && memcmp(buf + start, BEGIN_MARK, len) == 0) {
    if (lx->in_driver) return fail(lx, "nested driver block");
    if (lx->driver_seen) return fail(lx, "duplicate driver block");
    lx->in_driver = 1;
    lx->driver_seen = 1;
  } else if (len == sizeof END_MARK - 1 && memcmp(buf + start, END_MARK, len) == 0) {
    if (!lx->in_driver) return fail(lx, "unmatched driver end");
    lx->in_driver = 0;
  }
  return 1;
}

static int lex_quoted(Lexer *lx, char quote, TokKind kind) {
  size_t start = lx->pos;
  lx->pos++;
  while (lx->pos < lx->end && buf[lx->pos] != quote) {
    if (buf[lx->pos] == '\n') return fail(lx, "unterminated literal");
    if (buf[lx->pos] == '\\') {
      lx->pos++;
      if (lx->pos >= lx->end) return fail(lx, "unterminated literal");
    }
    lx->pos++;
  }
  if (lx->pos >= lx->end) return fail(lx, "unterminated literal");
  lx->pos++;
  return push(lx, kind, start, lx->pos - start);
}

static int lex_all(Lexer *lx) {
  while (lx->pos < lx->end) {
    unsigned char c = (unsigned char)buf[lx->pos];
    size_t start = lx->pos;
    if (c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v') {
      lx->pos++;
      continue;
    }
    if (c == '\n') {
      lx->pos++;
      lx->at_bol = 1;
      continue;
    }
    if (c == '#' && lx->at_bol) {
      if (!lex_hash(lx)) return 0;
      continue;
    }
    if (c == '/' && lx->pos + 1 < lx->end && buf[lx->pos + 1] == '*') {
      if (!lex_block_comment(lx)) return 0;
      continue;
    }
    if (c == '/' && lx->pos + 1 < lx->end && buf[lx->pos + 1] == '/') {
      while (lx->pos < lx->end && buf[lx->pos] != '\n') lx->pos++;
      continue;
    }
    if (c == '"') {
      if (!lex_quoted(lx, '"', TOK_STR)) return 0;
      continue;
    }
    if (c == '\'') {
      if (!lex_quoted(lx, '\'', TOK_CHAR)) return 0;
      continue;
    }
    if (is_alpha(c)) {
      while (lx->pos < lx->end && is_alnum((unsigned char)buf[lx->pos])) lx->pos++;
      if (!push(lx, TOK_IDENT, start, lx->pos - start)) return 0;
      continue;
    }
    if (is_digit(c) || (c == '.' && lx->pos + 1 < lx->end && is_digit((unsigned char)buf[lx->pos + 1]))) {
      while (lx->pos < lx->end && (is_alnum((unsigned char)buf[lx->pos]) || buf[lx->pos] == '.')) lx->pos++;
      if (!push(lx, TOK_NUM, start, lx->pos - start)) return 0;
      continue;
    }
    if (lx->pos + 2 < lx->end) {
      if (buf[lx->pos] == '<' && buf[lx->pos + 1] == '<' && buf[lx->pos + 2] == '=') {
        lx->pos += 3;
        if (!push(lx, TOK_SHL_EQ, start, 3)) return 0;
        continue;
      }
      if (buf[lx->pos] == '>' && buf[lx->pos + 1] == '>' && buf[lx->pos + 2] == '=') {
        lx->pos += 3;
        if (!push(lx, TOK_SHR_EQ, start, 3)) return 0;
        continue;
      }
    }
    if (lx->pos + 1 < lx->end) {
      char d = buf[lx->pos + 1];
      TokKind two = TOK_EOF;
      if (c == '<' && d == '<') two = TOK_SHL;
      else if (c == '>' && d == '>') two = TOK_SHR;
      else if (c == '=' && d == '=') two = TOK_EQEQ;
      else if (c == '!' && d == '=') two = TOK_NEQ;
      else if (c == '<' && d == '=') two = TOK_LE;
      else if (c == '>' && d == '=') two = TOK_GE;
      else if (c == '&' && d == '&') two = TOK_ANDAND;
      else if (c == '|' && d == '|') two = TOK_OROR;
      else if (c == '-' && d == '>') two = TOK_ARROW;
      else if (c == '+' && d == '+') two = TOK_PLUSPLUS;
      else if (c == '-' && d == '-') two = TOK_MINUSMINUS;
      else if (c == '/' && d == '=') two = TOK_DIV_EQ;
      else if (c == '%' && d == '=') two = TOK_MOD_EQ;
      else if ((c == '+' || c == '-' || c == '*' || c == '&' || c == '|' || c == '^') && d == '=')
        two = TOK_COMP_ASSIGN;
      if (two != TOK_EOF) {
        lx->pos += 2;
        if (!push(lx, two, start, 2)) return 0;
        continue;
      }
    }
    lx->pos++;
    switch (c) {
      case '(': if (!push(lx, TOK_LPAREN, start, 1)) return 0; break;
      case ')': if (!push(lx, TOK_RPAREN, start, 1)) return 0; break;
      case '[': if (!push(lx, TOK_LBRACK, start, 1)) return 0; break;
      case ']': if (!push(lx, TOK_RBRACK, start, 1)) return 0; break;
      case '{': if (!push(lx, TOK_LBRACE, start, 1)) return 0; break;
      case '}': if (!push(lx, TOK_RBRACE, start, 1)) return 0; break;
      case ';': if (!push(lx, TOK_SEMI, start, 1)) return 0; break;
      case ',': if (!push(lx, TOK_COMMA, start, 1)) return 0; break;
      case '?': if (!push(lx, TOK_QMARK, start, 1)) return 0; break;
      case ':': if (!push(lx, TOK_COLON, start, 1)) return 0; break;
      case '*': if (!push(lx, TOK_STAR, start, 1)) return 0; break;
      case '&': if (!push(lx, TOK_AMP, start, 1)) return 0; break;
      case '|': if (!push(lx, TOK_PIPE, start, 1)) return 0; break;
      case '^': if (!push(lx, TOK_CARET, start, 1)) return 0; break;
      case '+': if (!push(lx, TOK_PLUS, start, 1)) return 0; break;
      case '-': if (!push(lx, TOK_MINUS, start, 1)) return 0; break;
      case '~': if (!push(lx, TOK_TILDE, start, 1)) return 0; break;
      case '!': if (!push(lx, TOK_BANG, start, 1)) return 0; break;
      case '.': if (!push(lx, TOK_DOT, start, 1)) return 0; break;
      case '=': if (!push(lx, TOK_ASSIGN, start, 1)) return 0; break;
      case '<': if (!push(lx, TOK_LT, start, 1)) return 0; break;
      case '>': if (!push(lx, TOK_GT, start, 1)) return 0; break;
      case '/': if (!push(lx, TOK_DIV, start, 1)) return 0; break;
      case '%': if (!push(lx, TOK_MOD, start, 1)) return 0; break;
      default: return fail(lx, "unexpected character");
    }
  }
  if (lx->in_driver) return fail(lx, "unclosed driver block");
  return 1;
}

/* Parses an integer literal token: returns 1 if valid integer (not float),
 * setting *val (saturated on >64-bit) and *has_u (1 when suffix has u/U). */
static int parse_int_lit(const char *src, Tok t, uint64_t *val, int *has_u) {
  size_t i = 0;
  uint64_t v = 0;
  int overflow = 0;
  int u_cnt = 0;
  int l_cnt = 0;
  char l_ch = '\0';
  int base = 10;
  const char *s = src + t.pos;
  if (t.len == 0 || !is_digit((unsigned char)s[0])) return 0;
  if (s[0] == '0' && t.len > 1 && (s[1] == 'x' || s[1] == 'X')) {
    base = 16;
    i = 2;
    if (i >= t.len || !is_xdigit((unsigned char)s[i])) return 0;
  } else if (s[0] == '0' && t.len > 1 && is_digit((unsigned char)s[1])) {
    base = 8;
  }
  while (i < t.len) {
    unsigned d;
    unsigned char ch = (unsigned char)s[i];
    if (base == 16 && is_xdigit(ch)) {
      d = is_digit(ch) ? (unsigned)(ch - '0') : (unsigned)((ch | 32u) - 'a' + 10u);
    } else if (base == 8 && ch >= '0' && ch <= '7') {
      d = (unsigned)(ch - '0');
    } else if (base == 10 && is_digit(ch)) {
      d = (unsigned)(ch - '0');
    } else {
      break;
    }
    if (!overflow) {
      if (v > (UINT64_MAX - d) / (uint64_t)base) overflow = 1;
      else v = v * (uint64_t)base + d;
    }
    i++;
  }
  while (i < t.len) {
    char ch = s[i];
    if (ch == 'u' || ch == 'U') {
      if (u_cnt != 0) return 0;
      u_cnt = 1;
      i++;
    } else if (ch == 'l' || ch == 'L') {
      if (l_cnt != 0) return 0;
      l_ch = ch;
      l_cnt = 1;
      i++;
      if (i < t.len && s[i] == l_ch) {
        l_cnt = 2;
        i++;
      }
    } else {
      return 0;
    }
  }
  *val = overflow ? UINT64_MAX : v;
  *has_u = u_cnt == 1;
  return 1;
}

static int is_tighter_than_shift(TokKind k) {
  return k == TOK_PLUS || k == TOK_MINUS || k == TOK_STAR || k == TOK_DIV || k == TOK_MOD ||
         k == TOK_SHL || k == TOK_SHR || k == TOK_LBRACK || k == TOK_LPAREN || k == TOK_DOT ||
         k == TOK_ARROW || k == TOK_PLUSPLUS || k == TOK_MINUSMINUS;
}

static int is_lower_than_bitand(TokKind k) {
  return k == TOK_CARET || k == TOK_PIPE || k == TOK_ANDAND || k == TOK_OROR || k == TOK_QMARK ||
         k == TOK_COLON || k == TOK_COMMA || k == TOK_ASSIGN || k == TOK_COMP_ASSIGN ||
         k == TOK_SHL_EQ || k == TOK_SHR_EQ || k == TOK_DIV_EQ || k == TOK_MOD_EQ;
}

/* Returns the index of the matching ')' for toks[open] == '(', or n if none. */
static size_t match_paren(size_t n, size_t open) {
  size_t depth = 1;
  size_t j;
  for (j = open + 1; j < n; j++) {
    if (toks[j].kind == TOK_LPAREN) depth++;
    else if (toks[j].kind == TOK_RPAREN) {
      depth--;
      if (depth == 0) return j;
    }
  }
  return n;
}

/* Shift right operand at i + 1 must be a literal < 64 or `(... & M)` with
 * M <= 63 (and no tighter trailing operator after the right operand). */
static int shift_safe(const char *src, size_t n, size_t i) {
  uint64_t val = 0;
  int has_u = 0;
  size_t close;
  size_t depth = 0;
  size_t j;
  if (i + 1 >= n) return 0;
  if (toks[i + 1].kind == TOK_NUM) {
    if (!parse_int_lit(src, toks[i + 1], &val, &has_u)) return 0;
    if (!toks[i + 1].in_driver && !has_u) return 0;
    if (val >= 64u) return 0;
    if (i + 2 < n && is_tighter_than_shift(toks[i + 2].kind)) return 0;
    return 1;
  }
  if (toks[i + 1].kind != TOK_LPAREN) return 0;
  close = match_paren(n, i + 1);
  if (close >= n || close <= i + 4) return 0;
  if (close + 1 < n && is_tighter_than_shift(toks[close + 1].kind)) return 0;
  for (j = i + 2; j < close; j++) {
    if (toks[j].kind == TOK_LPAREN) depth++;
    else if (toks[j].kind == TOK_RPAREN) {
      if (depth == 0) return 0;
      depth--;
    } else if (depth == 0 && is_lower_than_bitand(toks[j].kind)) {
      return 0;
    }
  }
  if (toks[close - 2].kind == TOK_AMP && toks[close - 1].kind == TOK_NUM) {
    if (parse_int_lit(src, toks[close - 1], &val, &has_u) && (toks[close - 1].in_driver || has_u) && val <= 63u)
      return 1;
  }
  if (toks[i + 2].kind == TOK_NUM && toks[i + 3].kind == TOK_AMP) {
    if (parse_int_lit(src, toks[i + 2], &val, &has_u) && (toks[i + 2].in_driver || has_u) && val <= 63u)
      return 1;
  }
  return 0;
}

static int is_guard_boundary(const char *src, Tok t) {
  return t.kind == TOK_LPAREN || t.kind == TOK_LBRACE || t.kind == TOK_SEMI ||
         t.kind == TOK_COMMA || t.kind == TOK_QMARK || t.kind == TOK_COLON ||
         t.kind == TOK_ASSIGN || t.kind == TOK_ANDAND || t.kind == TOK_OROR ||
         (t.kind == TOK_IDENT && tok_eq(src, t, "return"));
}

static int is_postfix(TokKind k) {
  return k == TOK_LBRACK || k == TOK_LPAREN || k == TOK_DOT || k == TOK_ARROW ||
         k == TOK_PLUSPLUS || k == TOK_MINUSMINUS;
}

static int is_mutation(TokKind k) {
  return k == TOK_ASSIGN || k == TOK_COMP_ASSIGN || k == TOK_SHL_EQ || k == TOK_SHR_EQ ||
         k == TOK_DIV_EQ || k == TOK_MOD_EQ || k == TOK_PLUSPLUS || k == TOK_MINUSMINUS;
}

/* `/` or `%` at index i must appear in `d == 0u ? 0u : x / d` (or `%`). */
static int div_guarded(const char *src, size_t n, size_t i) {
  size_t j;
  size_t colon = n;
  size_t paren = 0;
  uint64_t v1 = 1;
  uint64_t v2 = 1;
  int u1 = 0;
  int u2 = 0;
  if (i == 0 || i + 1 >= n || toks[i + 1].kind != TOK_IDENT) return 0;
  if (i + 2 < n && is_postfix(toks[i + 2].kind)) return 0;
  for (j = i; j > 0; j--) {
    TokKind k = toks[j - 1].kind;
    if (is_mutation(k)) return 0;
    if (k == TOK_RPAREN) paren++;
    else if (k == TOK_LPAREN) {
      if (paren == 0) return 0;
      paren--;
    } else if (paren == 0) {
      if (k == TOK_COLON) {
        colon = j - 1;
        break;
      }
      if (k == TOK_SEMI || k == TOK_COMMA || k == TOK_QMARK || k == TOK_LBRACE || k == TOK_RBRACE) return 0;
    }
  }
  if (colon >= n || colon + 1 >= i || colon < 5) return 0;
  if (toks[colon - 1].kind != TOK_NUM || !parse_int_lit(src, toks[colon - 1], &v1, &u1) || v1 != 0u) return 0;
  if (!toks[colon - 1].in_driver && !u1) return 0;
  if (toks[colon - 2].kind != TOK_QMARK) return 0;
  if (toks[colon - 3].kind != TOK_NUM || !parse_int_lit(src, toks[colon - 3], &v2, &u2) || v2 != 0u) return 0;
  if (!toks[colon - 3].in_driver && !u2) return 0;
  if (toks[colon - 4].kind != TOK_EQEQ) return 0;
  if (toks[colon - 5].kind != TOK_IDENT || !tok_same(src, toks[colon - 5], toks[i + 1])) return 0;
  if (colon >= 6 && !is_guard_boundary(src, toks[colon - 6])) return 0;
  return 1;
}

static int is_qualifier(const char *src, Tok t) {
  return t.kind == TOK_IDENT &&
         (tok_eq(src, t, "const") || tok_eq(src, t, "volatile") || tok_eq(src, t, "restrict"));
}

/* Detects C99 pointer casts: `(T * [qual]*)` or abstract declarator `(* [qual]*) (` / `[`. */
static int is_ptr_cast(const char *src, size_t n, size_t i) {
  size_t close = match_paren(n, i);
  size_t j;
  if (close >= n || close <= i + 1) return 0;
  if (i > 0 && toks[i - 1].kind == TOK_IDENT && tok_eq(src, toks[i - 1], "sizeof")) return 0;
  j = close - 1;
  while (j > i && is_qualifier(src, toks[j])) j--;
  if (j > i && toks[j].kind == TOK_STAR) return 1;
  if (toks[i + 1].kind == TOK_STAR) {
    j = i + 2;
    while (j < close && (toks[j].kind == TOK_STAR || is_qualifier(src, toks[j]))) j++;
    if (j == close && close + 1 < n && (toks[close + 1].kind == TOK_LPAREN || toks[close + 1].kind == TOK_LBRACK))
      return 1;
  }
  return 0;
}

static int is_always_signed_type(const char *src, Tok t) {
  return tok_eq(src, t, "long") || tok_eq(src, t, "short") || tok_eq(src, t, "signed") ||
         tok_eq(src, t, "int8_t") || tok_eq(src, t, "int16_t") || tok_eq(src, t, "int32_t") ||
         tok_eq(src, t, "int64_t") || tok_eq(src, t, "intptr_t") || tok_eq(src, t, "ptrdiff_t") ||
         tok_eq(src, t, "ssize_t");
}

static int is_narrow_unsigned_type(const char *src, Tok t) {
  return tok_eq(src, t, "uint8_t") || tok_eq(src, t, "uint16_t") || tok_eq(src, t, "uint_least8_t") ||
         tok_eq(src, t, "uint_least16_t") || tok_eq(src, t, "uint_fast8_t") || tok_eq(src, t, "uint_fast16_t");
}

static int check_tokens(Lexer *lx) {
  size_t i;
  size_t n = lx->count;
  const char *src = lx->src;
  for (i = 0; i < n; i++) {
    Tok t = toks[i];
    if (t.kind == TOK_IDENT) {
      if (tok_eq(src, t, "union")) return fail(lx, "union is forbidden");
      if (tok_eq(src, t, "goto")) return fail(lx, "goto is forbidden");
      if (tok_eq(src, t, "malloc")) return fail(lx, "malloc is forbidden");
      if (tok_eq(src, t, "setjmp") || tok_eq(src, t, "longjmp")) return fail(lx, "setjmp is forbidden");
      if (is_always_signed_type(src, t)) return fail(lx, "signed type");
      if (is_narrow_unsigned_type(src, t)) return fail(lx, "narrow unsigned type");
      if (!t.in_driver && (tok_eq(src, t, "int") || tok_eq(src, t, "char"))) return fail(lx, "signed type");
    } else if (t.kind == TOK_NUM) {
      uint64_t val = 0;
      int has_u = 0;
      if (!t.in_driver) {
        if (!parse_int_lit(src, t, &val, &has_u) || !has_u) return fail(lx, "integer literal without u suffix");
      }
    } else if (t.kind == TOK_CHAR) {
      if (!t.in_driver) return fail(lx, "integer literal without u suffix");
    } else if (t.kind == TOK_SHL || t.kind == TOK_SHR || t.kind == TOK_SHL_EQ || t.kind == TOK_SHR_EQ) {
      if (!shift_safe(src, n, i)) return fail(lx, "unmasked shift");
    } else if (t.kind == TOK_DIV || t.kind == TOK_MOD) {
      if (!div_guarded(src, n, i)) return fail(lx, "unguarded division or remainder");
    } else if (t.kind == TOK_DIV_EQ || t.kind == TOK_MOD_EQ) {
      return fail(lx, "unguarded division or remainder");
    } else if (t.kind == TOK_LPAREN) {
      if (is_ptr_cast(src, n, i)) return fail(lx, "pointer cast");
    }
  }
  return 1;
}

int main(int argc, char **argv) {
  Lexer lx = {buf, 0, 0, 1, 0, 0, 0, NULL};
  FILE *f;
  int bad;
  int ok;
  if (argc != 2) {
    fputs("usage: ubtool FILE.c\n", stderr);
    return 2;
  }
  f = fopen(argv[1], "rb");
  if (f == NULL) {
    fprintf(stderr, "ubtool: %s: cannot open the file\n", argv[1]);
    return 2;
  }
  lx.end = fread(buf, 1, sizeof buf, f);
  bad = ferror(f);
  fclose(f);
  if (bad) {
    fprintf(stderr, "ubtool: %s: cannot read the file\n", argv[1]);
    return 2;
  }
  ok = lx.end <= FILE_MAX ? (lex_all(&lx) && check_tokens(&lx)) : fail(&lx, "the file is larger than 4 MiB");
  if (ok) return 0;
  fprintf(stderr, "ubtool: %s: %s\n", argv[1], lx.why == NULL ? "no reason" : lx.why);
  return 1;
}
