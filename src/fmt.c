/* Canonical surface syntax printer and structural AST equality (S8 U3,
   Q-S8-0 to Q-S8-2 (a), SPEC section 2.1). The frame (FmtBuf, the 6 levels,
   the left-spine loop) is the notary-lang S10 frame; the printer body is
   for the errand-lang terms. */
#include <string.h>

#include "fmt.h"
#include "front/parser.h"

#define FMT_BUF_INIT_CAP 256u
#define FMT_SPINE_STACK 64u

typedef enum {
  FMT_L0_TERM = 0,
  FMT_L1_JOIN = 1,
  FMT_L2_MEET = 2,
  FMT_L3_PAPP = 3,
  FMT_L4_APP = 4,
  FMT_L5_ATOM = 5
} FmtLevel;

void fmt_buf_init(FmtBuf *b, Arena *arena) {
  b->arena = arena;
  b->data = NULL;
  b->len = 0u;
  b->cap = 0u;
  b->failed = 0;
  b->bad_text = 0;
}

static int fmt_buf_grow(FmtBuf *b, size_t need) {
  size_t cap = b->cap == 0u ? FMT_BUF_INIT_CAP : b->cap;
  char *grown;
  if (b->failed) return 0;
  if (need <= b->cap) return 1;
  while (cap < need && cap <= SIZE_MAX / 2u) cap *= 2u;
  grown = cap < need ? NULL : arena_alloc(b->arena, cap);
  if (grown == NULL) {
    b->failed = 1;
    return 0;
  }
  if (b->len > 0u) memcpy(grown, b->data, b->len);
  b->data = grown;
  b->cap = cap;
  return 1;
}

void fmt_buf_put(FmtBuf *b, const char *text, size_t len) {
  if (len == 0u || text == NULL) return;
  if (len > SIZE_MAX - b->len) {
    b->failed = 1;
    return;
  }
  if (!fmt_buf_grow(b, b->len + len)) return;
  memcpy(b->data + b->len, text, len);
  b->len += len;
}

void fmt_buf_puts(FmtBuf *b, const char *text) {
  if (text != NULL) fmt_buf_put(b, text, strlen(text));
}

void fmt_buf_u64(FmtBuf *b, uint64_t value) {
  char digits[20];
  size_t at = sizeof digits;
  do {
    at--;
    digits[at] = (char)('0' + (int)(value % 10u));
    value /= 10u;
  } while (value > 0u);
  fmt_buf_put(b, digits + at, sizeof digits - at);
}

static void fmt_sink(void *ctx, const char *text, size_t len) {
  fmt_buf_put(ctx, text, len);
}

/* ---- Structural equality ---- */

static int str_equal(const char *a, const char *b) {
  if (a == NULL || b == NULL) return a == b;
  return strcmp(a, b) == 0;
}

typedef struct {
  const char *text; /* NULL: the literal has no source text */
  size_t len;
} Digits;

/* The digits of a Nat or Int literal without the sign and without the
   leading zeros. At least one digit stays. */
static Digits term_digits(const Term *t) {
  Digits d = {t->text, t->text == NULL ? 0u : t->text_len};
  if (d.len > 0u && d.text[0] == '-') {
    d.text++;
    d.len--;
  }
  while (d.len > 1u && d.text[0] == '0') {
    d.text++;
    d.len--;
  }
  return d;
}

static int digits_equal(const Term *a, const Term *b) {
  Digits x = term_digits(a);
  Digits y = term_digits(b);
  if (x.text == NULL || y.text == NULL) return x.text == y.text && a->nat == b->nat;
  return x.len == y.len && memcmp(x.text, y.text, x.len) == 0;
}

/* Compares the data of the 2 nodes; the children are not compared here. */
static int node_equal(const Term *a, const Term *b) {
  switch (a->kind) {
    case TERM_VAR:
    case TERM_LAM:
    case TERM_PI:
    case TERM_SIGMA:
      return str_equal(a->name, b->name);
    case TERM_NAT:
    case TERM_INT:
      return digits_equal(a, b);
    case TERM_TEXT:
    case TERM_BYTES:
      return a->byte_len == b->byte_len && (a->byte_len == 0u || memcmp(a->bytes, b->bytes, a->byte_len) == 0);
    case TERM_UNIV:
      return a->nat == b->nat;
    case TERM_APP:
    case TERM_PAPP:
    case TERM_INEG:
    case TERM_IMEET:
    case TERM_IJOIN:
    case TERM_LIST:
    case TERM_INTERP:
    case TERM_SYSTEM:
    case TERM_BRANCH:
      return 1;
  }
  return 0;
}

static int left_spine(TermKind kind) {
  return kind == TERM_APP || kind == TERM_PAPP || kind == TERM_IMEET || kind == TERM_IJOIN;
}

/* The loop follows the long side of each kind: the left side of the 4
   chain kinds, the right side of all other kinds (cells and binders). */
int fmt_term_equal(const Term *a, const Term *b) {
  for (;;) {
    if (a == NULL || b == NULL) return a == b;
    if (a->kind != b->kind || !node_equal(a, b)) return 0;
    if (left_spine(a->kind)) {
      if (!fmt_term_equal(a->right, b->right)) return 0;
      a = a->left;
      b = b->left;
    } else {
      if (!fmt_term_equal(a->left, b->left)) return 0;
      a = a->right;
      b = b->right;
    }
  }
}

static int fields_equal(const Field *a, size_t ac, const Field *b, size_t bc) {
  if (ac != bc) return 0;
  for (size_t i = 0u; i < ac; i++) {
    if (!str_equal(a[i].name, b[i].name) || a[i].history != b[i].history) return 0;
    if (!fmt_term_equal(a[i].type, b[i].type)) return 0;
  }
  return 1;
}

static int ctor_equal(const Ctor *a, const Ctor *b) {
  return str_equal(a->name, b->name) && fields_equal(a->fields, a->field_count, b->fields, b->field_count)
      && fmt_term_equal(a->result, b->result) && fmt_term_equal(a->boundary, b->boundary);
}

/* The parser sets only the fields of the kind, so the compare is by kind. */
static int decl_equal(const Decl *a, const Decl *b) {
  if (a->kind != b->kind || a->origin != b->origin || !str_equal(a->name, b->name)) return 0;
  if (a->is_state != b->is_state || a->is_sealed != b->is_sealed || a->is_law != b->is_law) return 0;
  if (a->block_first != b->block_first || a->block_count != b->block_count) return 0;
  switch (a->kind) {
    case DECL_DEF:
      return a->is_rec == b->is_rec && fmt_term_equal(a->type, b->type) && fmt_term_equal(a->body, b->body);
    case DECL_AXIOM:
      return fmt_term_equal(a->type, b->type);
    case DECL_FAMILY:
    case DECL_COFAMILY:
      if (!fields_equal(a->params, a->param_count, b->params, b->param_count)) return 0;
      if (!fmt_term_equal(a->index, b->index) || a->ctor_count != b->ctor_count) return 0;
      for (size_t i = 0u; i < a->ctor_count; i++) {
        if (!ctor_equal(&a->ctors[i], &b->ctors[i])) return 0;
      }
      return 1;
  }
  return 0;
}

int fmt_decls_equal(const DeclList *a, const DeclList *b) {
  if (a->count != b->count) return 0;
  for (size_t i = 0u; i < a->count; i++) {
    if (!decl_equal(&a->items[i], &b->items[i])) return 0;
  }
  return 1;
}

/* ---- Terms ---- */

static FmtLevel term_level(TermKind kind) {
  switch (kind) {
    case TERM_LAM:
    case TERM_PI:
    case TERM_BRANCH:
      return FMT_L0_TERM;
    case TERM_IJOIN:
      return FMT_L1_JOIN;
    case TERM_IMEET:
      return FMT_L2_MEET;
    case TERM_PAPP:
      return FMT_L3_PAPP;
    case TERM_APP:
      return FMT_L4_APP;
    case TERM_VAR:
    case TERM_NAT:
    case TERM_INT:
    case TERM_TEXT:
    case TERM_BYTES:
    case TERM_UNIV:
    case TERM_SIGMA:
    case TERM_INEG:
    case TERM_LIST:
    case TERM_INTERP:
    case TERM_SYSTEM:
      return FMT_L5_ATOM;
  }
  return FMT_L0_TERM;
}

/* STOP is 1 in the result type of a constructor: there the parser does not
   take `[` as an argument (parser.c stop_bracket), so a List argument takes
   parentheses. Parentheses, List items and interpolation holes reset it. */
static void fmt_term(FmtBuf *out, const Term *t, FmtLevel min_level, int stop);

/* 1 when the text of T at MIN_LEVEL starts with the `[` of a List literal. */
static int starts_with_list(const Term *t, FmtLevel min_level) {
  while (t != NULL && term_level(t->kind) >= min_level) {
    switch (t->kind) {
      case TERM_LIST:
        return 1;
      case TERM_APP:
        min_level = FMT_L4_APP;
        break;
      case TERM_PAPP:
        min_level = FMT_L3_PAPP;
        break;
      case TERM_IMEET:
        min_level = FMT_L2_MEET;
        break;
      case TERM_IJOIN:
        min_level = FMT_L1_JOIN;
        break;
      case TERM_PI:
        if (t->name != NULL) return 0;
        min_level = FMT_L1_JOIN;
        break;
      case TERM_VAR:
      case TERM_NAT:
      case TERM_INT:
      case TERM_TEXT:
      case TERM_BYTES:
      case TERM_LAM:
      case TERM_SIGMA:
      case TERM_UNIV:
      case TERM_INEG:
      case TERM_INTERP:
      case TERM_SYSTEM:
      case TERM_BRANCH:
        return 0;
    }
    t = t->left;
  }
  return 0;
}

static void fmt_parens(FmtBuf *out, const Term *t) {
  fmt_buf_put(out, "(", 1u);
  fmt_term(out, t, FMT_L0_TERM, 0);
  fmt_buf_put(out, ")", 1u);
}

static void fmt_text_body(FmtBuf *out, const Term *t) {
  if (t == NULL || t->byte_len == 0u) return;
  if (!lit_text_escape(t->bytes, t->byte_len, fmt_sink, out)) out->bad_text = 1;
}

static void fmt_digits(FmtBuf *out, const Term *t) {
  Digits d = term_digits(t);
  if (t->kind == TERM_INT) fmt_buf_put(out, "-", 1u);
  if (d.text == NULL)
    fmt_buf_u64(out, t->nat);
  else
    fmt_buf_put(out, d.text, d.len);
}

/* `(x y : T)`: T and the nodes after it of the same kind that have a name
   and an equal type. Returns the term after the group. */
static const Term *fmt_group(FmtBuf *out, const Term *t, int stop) {
  TermKind kind = t->kind;
  const Term *type = t->left;
  fmt_buf_put(out, "(", 1u);
  fmt_buf_puts(out, t->name);
  t = t->right;
  while (t != NULL && t->kind == kind && t->name != NULL && t->left != NULL && fmt_term_equal(t->left, type)) {
    fmt_buf_put(out, " ", 1u);
    fmt_buf_puts(out, t->name);
    t = t->right;
  }
  fmt_buf_puts(out, " : ");
  fmt_term(out, type, FMT_L0_TERM, stop);
  fmt_buf_put(out, ")", 1u);
  return t;
}

static void fmt_branch(FmtBuf *out, const Term *branch, int stop) {
  fmt_term(out, branch->left, FMT_L1_JOIN, stop);
  fmt_buf_puts(out, " -> ");
  fmt_term(out, branch->right, FMT_L0_TERM, stop);
}

/* `[ k1 -> t1, k2 -> t2 ]`, or `[ ]`. */
static void fmt_system(FmtBuf *out, const Term *sys, int stop) {
  int first = 1;
  if (sys == NULL || sys->kind != TERM_SYSTEM || sys->left == NULL) {
    fmt_buf_puts(out, "[ ]");
    return;
  }
  fmt_buf_puts(out, "[ ");
  for (; sys != NULL && sys->kind == TERM_SYSTEM && sys->left != NULL && !out->failed; sys = sys->right) {
    if (!first) fmt_buf_puts(out, ", ");
    first = 0;
    fmt_branch(out, sys->left, stop);
  }
  fmt_buf_puts(out, " ]");
}

/* `[a, b, c]`, or `[]`. An item is a `fun`, a binder type or a join-level
   term (parser.c parse_list_item). */
static void fmt_list(FmtBuf *out, const Term *list) {
  int first = 1;
  fmt_buf_put(out, "[", 1u);
  for (; list != NULL && list->kind == TERM_LIST && list->left != NULL && !out->failed; list = list->right) {
    const Term *item = list->left;
    int open = item->kind == TERM_LAM || (item->kind == TERM_PI && item->name != NULL);
    if (!first) fmt_buf_puts(out, ", ");
    first = 0;
    fmt_term(out, item, open ? FMT_L0_TERM : FMT_L1_JOIN, 0);
  }
  fmt_buf_put(out, "]", 1u);
}

/* The cells are segment, hole, segment, ..., segment. */
static void fmt_interp(FmtBuf *out, const Term *cell) {
  int hole = 0;
  fmt_buf_put(out, "\"", 1u);
  for (; cell != NULL && cell->kind == TERM_INTERP && !out->failed; cell = cell->right) {
    if (hole) {
      fmt_buf_put(out, "{", 1u);
      fmt_term(out, cell->left, FMT_L0_TERM, 0);
      fmt_buf_put(out, "}", 1u);
    } else {
      fmt_text_body(out, cell->left);
    }
    hole = !hole;
  }
  fmt_buf_put(out, "\"", 1u);
}

/* A left-associative chain of one kind: the head, then each right operand
   one level above the chain. The loop does not recurse on the left spine. */
static void fmt_chain(FmtBuf *out, const Term *t, FmtLevel lvl, int stop) {
  TermKind kind = t->kind;
  const char *sep = kind == TERM_APP ? " " : kind == TERM_PAPP ? " @ " : kind == TERM_IMEET ? " /\\ " : " \\/ ";
  const Term *small[FMT_SPINE_STACK];
  const Term **nodes = small;
  const Term *head;
  size_t n = 0u;
  for (head = t; head != NULL && head->kind == kind; head = head->left) n++;
  if (n > FMT_SPINE_STACK) {
    nodes = n > SIZE_MAX / sizeof *nodes ? NULL : arena_alloc(out->arena, n * sizeof *nodes);
    if (nodes == NULL) {
      out->failed = 1;
      return;
    }
  }
  head = t;
  for (size_t i = n; i > 0u; i--) {
    nodes[i - 1u] = head;
    head = head->left;
  }
  fmt_term(out, head, lvl, stop);
  for (size_t i = 0u; i < n && !out->failed; i++) {
    const Term *arg = nodes[i]->right;
    fmt_buf_puts(out, sep);
    if (stop && kind == TERM_APP && arg != NULL && arg->kind == TERM_LIST)
      fmt_parens(out, arg);
    else
      fmt_term(out, arg, (FmtLevel)(lvl + 1), stop);
  }
}

static void fmt_term(FmtBuf *out, const Term *t, FmtLevel min_level, int stop) {
  while (t != NULL && !out->failed) {
    FmtLevel lvl = term_level(t->kind);
    if (lvl < min_level) {
      fmt_parens(out, t);
      return;
    }
    switch (t->kind) {
      case TERM_VAR:
        fmt_buf_puts(out, t->name);
        return;
      case TERM_NAT:
      case TERM_INT:
        fmt_digits(out, t);
        return;
      case TERM_TEXT:
        fmt_buf_put(out, "\"", 1u);
        fmt_text_body(out, t);
        fmt_buf_put(out, "\"", 1u);
        return;
      case TERM_BYTES:
        fmt_buf_puts(out, "b\"");
        if (t->byte_len > 0u) lit_bytes_escape(t->bytes, t->byte_len, fmt_sink, out);
        fmt_buf_put(out, "\"", 1u);
        return;
      case TERM_UNIV:
        fmt_buf_puts(out, "Type ");
        fmt_buf_u64(out, t->nat);
        return;
      case TERM_INEG:
        fmt_buf_put(out, "~", 1u);
        t = t->left;
        min_level = FMT_L5_ATOM;
        continue;
      case TERM_APP:
      case TERM_PAPP:
      case TERM_IMEET:
      case TERM_IJOIN:
        fmt_chain(out, t, lvl, stop);
        return;
      case TERM_LIST:
        fmt_list(out, t);
        return;
      case TERM_INTERP:
        fmt_interp(out, t);
        return;
      case TERM_SYSTEM:
        fmt_system(out, t, stop);
        return;
      case TERM_BRANCH:
        fmt_branch(out, t, stop);
        return;
      case TERM_SIGMA:
        /* Always `Sigma (x : A) B`; B is an atom (parser.c parse_sigma_tail). */
        fmt_buf_puts(out, "Sigma ");
        t = fmt_group(out, t, stop);
        fmt_buf_put(out, " ", 1u);
        min_level = FMT_L5_ATOM;
        continue;
      case TERM_PI:
        if (t->name == NULL) {
          fmt_term(out, t->left, FMT_L1_JOIN, stop);
          t = t->right;
        } else {
          t = fmt_group(out, t, stop);
        }
        fmt_buf_puts(out, " -> ");
        min_level = FMT_L0_TERM;
        continue;
      case TERM_LAM:
        /* Curried heads merge: `fun x (y z : A) => body`. */
        fmt_buf_puts(out, "fun");
        while (t != NULL && t->kind == TERM_LAM) {
          fmt_buf_put(out, " ", 1u);
          if (t->left == NULL) {
            fmt_buf_puts(out, t->name);
            t = t->right;
          } else {
            t = fmt_group(out, t, stop);
          }
        }
        fmt_buf_puts(out, " => ");
        if (t != NULL && t->kind == TERM_SYSTEM) {
          fmt_system(out, t, stop);
          return;
        }
        /* After `=>` a `[` starts a system, so a List takes parentheses. */
        if (starts_with_list(t, FMT_L0_TERM)) {
          fmt_parens(out, t);
          return;
        }
        min_level = FMT_L0_TERM;
        continue;
    }
    return;
  }
}

/* ---- Declarations ---- */

/* ` (a b : T)` or ` history (a b : T)` for each run of fields that have an
   equal type and an equal history mark. */
static void fmt_fields(FmtBuf *out, const Field *fields, size_t count) {
  size_t i = 0u;
  while (i < count && !out->failed) {
    const Term *type = fields[i].type;
    int history = fields[i].history;
    fmt_buf_puts(out, history ? " history (" : " (");
    fmt_buf_puts(out, fields[i].name);
    i++;
    while (i < count && fields[i].history == history && fmt_term_equal(fields[i].type, type)) {
      fmt_buf_put(out, " ", 1u);
      fmt_buf_puts(out, fields[i].name);
      i++;
    }
    fmt_buf_puts(out, " : ");
    fmt_term(out, type, FMT_L0_TERM, 0);
    fmt_buf_put(out, ")", 1u);
  }
}

static const char *family_keyword(const Decl *d, int is_and) {
  if (is_and) return "and ";
  if (d->kind == DECL_COFAMILY) return "cofamily ";
  if (d->is_state) return "state ";
  return d->is_sealed ? "sealed family " : "family ";
}

static void fmt_family(FmtBuf *out, const Decl *d, int is_and) {
  fmt_buf_puts(out, family_keyword(d, is_and));
  fmt_buf_puts(out, d->name);
  fmt_fields(out, d->params, d->param_count);
  if (d->index != NULL) {
    fmt_buf_puts(out, " : ");
    fmt_term(out, d->index, FMT_L0_TERM, 0);
  }
  fmt_buf_puts(out, " :=");
  for (size_t i = 0u; i < d->ctor_count && !out->failed; i++) {
    const Ctor *c = &d->ctors[i];
    fmt_buf_puts(out, i == 0u ? " " : " | ");
    fmt_buf_puts(out, c->name);
    fmt_fields(out, c->fields, c->field_count);
    if (c->result != NULL) {
      fmt_buf_puts(out, " : ");
      fmt_term(out, c->result, FMT_L0_TERM, 1);
    }
    if (c->boundary != NULL) {
      fmt_buf_put(out, " ", 1u);
      fmt_system(out, c->boundary, 0);
    }
  }
}

/* One declaration on one line, with no line end. INDEX is the position of
   D in its list: a family after the first one of its block is an `and`. */
static void fmt_decl(FmtBuf *out, const Decl *d, size_t index) {
  switch (d->kind) {
    case DECL_DEF:
      fmt_buf_puts(out, d->is_law ? "law def " : "def ");
      if (d->is_rec) fmt_buf_puts(out, "rec ");
      fmt_buf_puts(out, d->name);
      fmt_buf_puts(out, " : ");
      fmt_term(out, d->type, FMT_L0_TERM, 0);
      fmt_buf_puts(out, " := ");
      fmt_term(out, d->body, FMT_L0_TERM, 0);
      return;
    case DECL_AXIOM:
      fmt_buf_puts(out, "axiom ");
      fmt_buf_puts(out, d->name);
      fmt_buf_puts(out, " : ");
      fmt_term(out, d->type, FMT_L0_TERM, 0);
      return;
    case DECL_FAMILY:
    case DECL_COFAMILY:
      fmt_family(out, d, d->block_first != index);
      return;
  }
}

static int fmt_finish(const FmtBuf *out, const char *source, Diag *diag) {
  if (out->failed) return diag_fail(diag, "OOM", NULL, "%s: no memory for the canonical text", source);
  if (out->bad_text) return diag_fail(diag, "LEX_UTF8", NULL, "%s: a Text literal is not valid UTF-8", source);
  return 1;
}

int fmt_decls(const DeclList *list, FmtBuf *out, Diag *diag) {
  for (size_t i = 0u; i < list->count && !out->failed; i++) {
    fmt_decl(out, &list->items[i], i);
    fmt_buf_put(out, "\n", 1u);
  }
  return fmt_finish(out, "fmt", diag);
}

/* ---- Layout with the comments and the blank lines ---- */

typedef struct {
  FmtBuf *out;
  int first; /* 1 until the first line is printed */
  int blank; /* 1 when the source has a blank line before the next line */
} Layout;

/* Starts one top-level line: one blank line goes out where the source has
   one or more, but not at the start of the file. */
static void layout_line(Layout *l) {
  if (l->blank && !l->first) fmt_buf_put(l->out, "\n", 1u);
  l->blank = 0;
  l->first = 0;
}

static void layout_comment(Layout *l, const Trivia *c) {
  layout_line(l);
  fmt_buf_put(l->out, c->text, c->len);
  fmt_buf_put(l->out, "\n", 1u);
}

/* The index of the token at the position of D, from FROM. */
static size_t decl_token(const TokenList *toks, size_t count, size_t from, const Decl *d) {
  while (from < count && !(toks->items[from].line == d->line && toks->items[from].col == d->col)) from++;
  return from;
}

static void fmt_import(FmtBuf *out, const Import *item) {
  fmt_buf_puts(out, "import \"");
  if (!lit_text_escape((const unsigned char *)item->path, strlen(item->path), fmt_sink, out)) out->bad_text = 1;
  fmt_buf_puts(out, "\"");
  for (size_t i = 0; i < item->count; i++) {
    fmt_buf_puts(out, i == 0 ? " (" : ", ");
    fmt_buf_puts(out, item->names[i].name);
  }
  if (item->count != 0) fmt_buf_puts(out, ")");
}

/* A comment block before a declaration stays before it. A comment inside a
   declaration, or after its last token on the same line, moves before the
   declaration; a blank line inside a declaration is dropped. The comments
   after the last declaration stay at the end. */
static void fmt_layout(const Import *imports, const DeclList *list, const TokenList *toks, const TriviaList *trivia, FmtBuf *out) {
  size_t count = toks->count > 0u ? toks->count - 1u : 0u; /* without TOK_EOF */
  size_t next = list->count > 0u ? decl_token(toks, count, 0u, &list->items[0]) : count;
  size_t i = 0u, q = 0u;
  Layout l = {out, 1, 0};
  while ((imports != NULL || i < list->count) && !out->failed) {
    size_t start = imports != NULL ? imports->first_token : next;
    size_t end = imports != NULL ? imports->end_token :
                 i + 1u < list->count ? decl_token(toks, count, start, &list->items[i + 1u]) : count;
    for (; q < trivia->count && trivia->items[q].tok_index <= start; q++) {
      const Trivia *c = &trivia->items[q];
      if (c->kind == TRIVIA_BLANK)
        l.blank = 1;
      else
        layout_comment(&l, c);
    }
    for (; q < trivia->count; q++) {
      const Trivia *c = &trivia->items[q];
      int same_line = c->tok_index == end && end > 0u && c->kind == TRIVIA_COMMENT && c->line == toks->items[end - 1u].line;
      if (c->tok_index >= end && !same_line) break;
      if (c->kind == TRIVIA_COMMENT) layout_comment(&l, c);
    }
    layout_line(&l);
    if (imports != NULL) {
      fmt_import(out, imports);
      imports = imports->next;
    } else {
      fmt_decl(out, &list->items[i], i);
      next = end;
      i++;
    }
    fmt_buf_put(out, "\n", 1u);
  }
  for (; q < trivia->count && !out->failed; q++) {
    const Trivia *c = &trivia->items[q];
    if (c->kind == TRIVIA_BLANK)
      l.blank = 1;
    else
      layout_comment(&l, c);
  }
}

int fmt_source(Arena *arena, const char *source, Origin origin, const char *text, size_t len, FmtBuf *out, Diag *diag) {
  TokenList toks = {NULL, 0u};
  TriviaList trivia = {NULL, 0u};
  DeclList list = {NULL, 0u, 0u};
  Import *imports;
  fmt_buf_init(out, arena);
  if (!lex_source_trivia(arena, source, text, len, &toks, &trivia, diag)) return 0;
  if (!parse_file(arena, source, origin, &toks, &imports, &list, diag)) return 0;
  fmt_layout(imports, &list, &toks, &trivia, out);
  return fmt_finish(out, source, diag);
}
