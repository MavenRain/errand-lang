/* S4 B4 pattern compiler and Pike VM (layers L, C, P; Q-S4-8 to Q-S4-19). */
#include "front/pattern.h"

#include <limits.h>
#include <string.h>

typedef struct {
  uint32_t lo;
  uint32_t hi;
} PatRange;

typedef struct {
  uint64_t ascii[2];
  const PatRange *ranges;
  uint32_t range_count;
  int non_ascii_invert;
} PatCharset;

typedef enum {
  PAT_TEST_TEXT_START,
  PAT_TEST_TEXT_END,
  PAT_TEST_LINE_START,
  PAT_TEST_LINE_END,
  PAT_TEST_WORD_BOUNDARY,
  PAT_TEST_NOT_WORD_BOUNDARY,
  PAT_TEST_LOOK_POS,
  PAT_TEST_LOOK_NEG
} PatTestKind;

typedef enum {
  PAT_INST_CHAR,
  PAT_INST_CHARSET,
  PAT_INST_REP_CS,
  PAT_INST_TEST,
  PAT_INST_SPLIT,
  PAT_INST_JMP,
  PAT_INST_MATCH,
  PAT_INST_FAIL
} PatInstOp;

typedef struct {
  PatInstOp op;
  uint32_t out1;
  uint32_t out2;
  uint32_t arg;
} PatInst;

typedef struct {
  uint32_t cs_id;
  uint64_t lo;
  uint64_t hi;
  int unbounded;
  int fewest;
} PatRep;

typedef struct {
  int is_ahead;
  uint32_t start_pc;
  uint32_t end_pc;
} PatLook;

struct PatProg {
  const PatInst *insts;
  uint32_t inst_count;
  uint32_t main_start;
  const PatCharset *charsets;
  uint32_t charset_count;
  const PatRep *reps;
  uint32_t rep_count;
  const PatLook *looks;
  uint32_t look_count;
};

#define DFS_EMIT_REP0 0x80000000u

typedef enum {
  PAT_TR_ARM,
  PAT_TR_REP
} PatTrKind;

struct PatTrace {
  const PatTrace *prev;
  uint32_t kind;
  uint64_t n;
};

typedef struct {
  uint32_t pc;
  size_t start;
  uint64_t rep_lo;
  uint64_t rep_hi;
  uint64_t base_sum;
  const PatTrace *tr;
} PatThread;

typedef struct {
  PatThread *items;
  uint32_t len;
  uint32_t cap;
} ThreadBuf;

typedef enum {
  PAT_MODE_WHOLE,
  PAT_MODE_PREFIX,
  PAT_MODE_FIND
} PatMode;

static int pat_oom(Machine *m) {
  diag_fail(m->diag, "OOM", m->def, "the arena limit is reached");
  return 0;
}

static int pat_internal(Machine *m, const char *what) {
  diag_fail(m->diag, "INTERNAL", m->def, "the evaluator found %s", what);
  return 0;
}

static int pat_spend(Machine *m, uint64_t steps) {
  if (m->fuel >= steps) {
    m->fuel -= steps;
    return 1;
  }
  m->fuel = 0;
  return diag_fail(m->diag, "EVAL_FUEL", m->def, "the evaluation takes more than %u steps", EVAL_FUEL_STEPS);
}

static int pat_spend_bytes(Machine *m, uint64_t len) {
  return pat_spend(m, (len >> 4) + 1u);
}

static int pat_enter(Machine *m) {
  if (m->depth < EVAL_DEPTH_LIMIT) {
    m->depth++;
    return 1;
  }
  return diag_fail(m->diag, "EVAL_DEPTH", m->def, "the evaluation nests deeper than %u levels", EVAL_DEPTH_LIMIT);
}

static void *pat_alloc_array(Machine *m, size_t count, size_t elem_size) {
  void *p;
  if (elem_size != 0u && count > SIZE_MAX / elem_size) {
    pat_oom(m);
    return NULL;
  }
  p = arena_alloc(m->arena, count == 0u ? 1u : count * elem_size);
  if (p == NULL)
    pat_oom(m);
  return p;
}

static int val_is_neutral(const Value *v) {
  if (v == NULL)
    return 0;
  return v->kind == VAL_VAR || v->kind == VAL_APP || v->kind == VAL_STUCK || v->kind == VAL_PAPP;
}

static int is_ascii_word(uint32_t cp) {
  return (cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z') || (cp >= '0' && cp <= '9') || cp == '_';
}

static int is_ascii_letter(uint32_t cp) {
  return (cp >= 65u && cp <= 90u) || (cp >= 97u && cp <= 122u);
}

/* ---- PatCharset ---- */

static void charset_zero(PatCharset *cs) {
  cs->ascii[0] = 0u;
  cs->ascii[1] = 0u;
  cs->ranges = NULL;
  cs->range_count = 0u;
  cs->non_ascii_invert = 0;
}

static void charset_fold_ascii(PatCharset *cs) {
  uint64_t upper_mask = ((UINT64_C(1) << 26) - UINT64_C(1)) << 1;
  uint64_t lower_mask = ((UINT64_C(1) << 26) - UINT64_C(1)) << 33;
  uint64_t hi = cs->ascii[1];
  uint64_t u = hi & upper_mask;
  uint64_t l = hi & lower_mask;
  cs->ascii[1] = hi | (u << 32) | (l >> 32);
}

static void charset_set_ascii(PatCharset *cs, uint32_t cp) {
  if (cp < 64u)
    cs->ascii[0] |= ((uint64_t)1u << cp);
  else if (cp < 128u)
    cs->ascii[1] |= ((uint64_t)1u << (cp - 64u));
}

static void charset_set_ascii_range(PatCharset *cs, uint32_t lo, uint32_t hi) {
  uint32_t c;
  if (lo > hi)
    return;
  if (hi >= 128u)
    hi = 127u;
  for (c = lo; c <= hi; c++)
    charset_set_ascii(cs, c);
}

static int charset_has(const PatCharset *cs, uint32_t cp) {
  uint32_t lo = 0u;
  uint32_t hi = cs->range_count;
  int hit = 0;
  if (cp < 64u)
    return (int)((cs->ascii[0] >> cp) & 1u);
  if (cp < 128u)
    return (int)((cs->ascii[1] >> (cp - 64u)) & 1u);
  while (lo < hi) {
    uint32_t mid = lo + (hi - lo) / 2u;
    if (cp < cs->ranges[mid].lo)
      hi = mid;
    else if (cp > cs->ranges[mid].hi)
      lo = mid + 1u;
    else {
      hit = 1;
      break;
    }
  }
  return cs->non_ascii_invert ? !hit : hit;
}

static void charset_not(const PatCharset *in, PatCharset *out) {
  out->ascii[0] = ~in->ascii[0];
  out->ascii[1] = ~in->ascii[1];
  out->ranges = in->ranges;
  out->range_count = in->range_count;
  out->non_ascii_invert = !in->non_ascii_invert;
}

static void range_sift_down(PatRange *a, uint32_t start, uint32_t end) {
  uint32_t root = start;
  while (root * 2u + 1u <= end) {
    uint32_t child = root * 2u + 1u;
    uint32_t swap_idx = root;
    if (a[swap_idx].lo < a[child].lo || (a[swap_idx].lo == a[child].lo && a[swap_idx].hi < a[child].hi))
      swap_idx = child;
    if (child + 1u <= end && (a[swap_idx].lo < a[child + 1u].lo || (a[swap_idx].lo == a[child + 1u].lo && a[swap_idx].hi < a[child + 1u].hi)))
      swap_idx = child + 1u;
    if (swap_idx == root)
      return;
    {
      PatRange tmp = a[root];
      a[root] = a[swap_idx];
      a[swap_idx] = tmp;
    }
    root = swap_idx;
  }
}

static void sort_ranges(PatRange *a, uint32_t n) {
  uint32_t start;
  uint32_t end;
  if (n < 2u)
    return;
  start = n / 2u;
  while (start > 0u) {
    start--;
    range_sift_down(a, start, n - 1u);
  }
  end = n - 1u;
  while (end > 0u) {
    PatRange tmp = a[end];
    a[end] = a[0];
    a[0] = tmp;
    end--;
    range_sift_down(a, 0u, end);
  }
}

static uint32_t coalesce_ranges(PatRange *a, uint32_t n) {
  uint32_t out = 0u;
  uint32_t i;
  if (n == 0u)
    return 0u;
  sort_ranges(a, n);
  for (i = 0u; i < n; i++) {
    if (out > 0u && a[i].lo <= a[out - 1u].hi + 1u) {
      if (a[i].hi > a[out - 1u].hi)
        a[out - 1u].hi = a[i].hi;
    } else {
      a[out++] = a[i];
    }
  }
  return out;
}

/* Converts non-ASCII membership of CS into positive disjoint sorted ranges in
   [0x80, 0x10FFFF]. */
static int charset_pos_ranges(Machine *m, const PatCharset *cs, const PatRange **out_ranges, uint32_t *out_count) {
  PatRange *buf;
  uint32_t cur = 0x80u;
  uint32_t count = 0u;
  uint32_t i;
  if (!cs->non_ascii_invert) {
    *out_ranges = cs->ranges;
    *out_count = cs->range_count;
    return 1;
  }
  buf = pat_alloc_array(m, (size_t)cs->range_count + 1u, sizeof *buf);
  if (buf == NULL)
    return 0;
  for (i = 0u; i < cs->range_count; i++) {
    if (cur < cs->ranges[i].lo) {
      buf[count].lo = cur;
      buf[count].hi = cs->ranges[i].lo - 1u;
      count++;
    }
    if (cs->ranges[i].hi >= 0x10FFFFu) {
      cur = 0x110000u;
      break;
    }
    cur = cs->ranges[i].hi + 1u;
  }
  if (cur <= 0x10FFFFu) {
    buf[count].lo = cur;
    buf[count].hi = 0x10FFFFu;
    count++;
  }
  *out_ranges = buf;
  *out_count = count;
  return 1;
}

static int charset_or(Machine *m, const PatCharset *a, const PatCharset *b, PatCharset *out) {
  const PatRange *ra = NULL;
  const PatRange *rb = NULL;
  uint32_t ca = 0u;
  uint32_t cb = 0u;
  PatRange *merged;
  uint32_t total;
  uint32_t i;
  out->ascii[0] = a->ascii[0] | b->ascii[0];
  out->ascii[1] = a->ascii[1] | b->ascii[1];
  if (a->range_count == 0u && b->range_count == 0u) {
    out->ranges = NULL;
    out->range_count = 0u;
    out->non_ascii_invert = a->non_ascii_invert || b->non_ascii_invert;
    return 1;
  }
  if (!charset_pos_ranges(m, a, &ra, &ca) || !charset_pos_ranges(m, b, &rb, &cb))
    return 0;
  if (ca > UINT32_MAX - cb)
    return pat_oom(m);
  total = ca + cb;
  if (total == 0u) {
    out->ranges = NULL;
    out->range_count = 0u;
    out->non_ascii_invert = 0;
    return 1;
  }
  merged = pat_alloc_array(m, total, sizeof *merged);
  if (merged == NULL)
    return 0;
  for (i = 0u; i < ca; i++)
    merged[i] = ra[i];
  for (i = 0u; i < cb; i++)
    merged[ca + i] = rb[i];
  total = coalesce_ranges(merged, total);
  if (total == 1u && merged[0].lo == 0x80u && merged[0].hi == 0x10FFFFu) {
    out->ranges = NULL;
    out->range_count = 0u;
    out->non_ascii_invert = 1;
  } else {
    out->ranges = merged;
    out->range_count = total;
    out->non_ascii_invert = 0;
  }
  return 1;
}

static int charset_from_one_of(Machine *m, const Value *s, PatCharset *out) {
  size_t pos = 0u;
  uint32_t non_ascii = 0u;
  PatRange *ranges = NULL;
  uint32_t ri = 0u;
  charset_zero(out);
  if (!pat_spend_bytes(m, s->byte_len))
    return 0;
  while (pos < s->byte_len) {
    uint32_t cp = 0u;
    size_t w = utf8_step(s->bytes, s->byte_len, pos, &cp);
    if (w == 0u)
      return pat_internal(m, "invalid UTF-8 in a oneOf Text");
    if (cp < 128u)
      charset_set_ascii(out, cp);
    else
      non_ascii++;
    pos += w;
  }
  if (non_ascii == 0u)
    return 1;
  ranges = pat_alloc_array(m, non_ascii, sizeof *ranges);
  if (ranges == NULL)
    return 0;
  pos = 0u;
  while (pos < s->byte_len) {
    uint32_t cp = 0u;
    size_t w = utf8_step(s->bytes, s->byte_len, pos, &cp);
    if (cp >= 128u) {
      ranges[ri].lo = cp;
      ranges[ri].hi = cp;
      ri++;
    }
    pos += w;
  }
  out->ranges = ranges;
  out->range_count = coalesce_ranges(ranges, ri);
  return 1;
}

static int charset_from_in_range(Machine *m, const Value *a, const Value *b, PatCharset *out) {
  uint32_t lo = 0u;
  uint32_t hi = 0u;
  size_t wa = a->byte_len == 0u ? 0u : utf8_step(a->bytes, a->byte_len, 0u, &lo);
  size_t wb = b->byte_len == 0u ? 0u : utf8_step(b->bytes, b->byte_len, 0u, &hi);
  charset_zero(out);
  if (wa == 0u || wa != a->byte_len || wb == 0u || wb != b->byte_len)
    return pat_internal(m, "an inRange bound that is not 1 code point");
  if (lo > hi)
    return 1;
  if (lo < 128u)
    charset_set_ascii_range(out, lo, hi);
  if (hi >= 128u) {
    PatRange *r = pat_alloc_array(m, 1u, sizeof *r);
    if (r == NULL)
      return 0;
    r[0].lo = lo > 128u ? lo : 128u;
    r[0].hi = hi;
    out->ranges = r;
    out->range_count = 1u;
  }
  return 1;
}

static void charset_any(PatCharset *out) {
  out->ascii[0] = ~(uint64_t)0u;
  out->ascii[1] = ~(uint64_t)0u;
  out->ranges = NULL;
  out->range_count = 0u;
  out->non_ascii_invert = 1;
}

static void charset_builtin(Op op, PatCharset *out) {
  charset_zero(out);
  if (op == OP_PAT_ANY_CHAR) {
    charset_any(out);
  } else if (op == OP_PAT_NOT_NEWLINE) {
    charset_any(out);
    out->ascii[0] &= ~((uint64_t)1u << '\n');
  } else if (op == OP_PAT_DIGIT) {
    charset_set_ascii_range(out, '0', '9');
  } else if (op == OP_PAT_LETTER) {
    charset_set_ascii_range(out, 'A', 'Z');
    charset_set_ascii_range(out, 'a', 'z');
  } else if (op == OP_PAT_WHITESPACE) {
    charset_set_ascii(out, ' ');
    charset_set_ascii(out, '\t');
    charset_set_ascii(out, '\n');
    charset_set_ascii(out, '\v');
    charset_set_ascii(out, '\f');
    charset_set_ascii(out, '\r');
  } else if (op == OP_PAT_WORD_CHAR) {
    charset_set_ascii_range(out, 'A', 'Z');
    charset_set_ascii_range(out, 'a', 'z');
    charset_set_ascii_range(out, '0', '9');
    charset_set_ascii(out, '_');
  }
}

/* Recognizes character-set patterns so anyCharExcept (and char sets) compile
   to 1 PAT_INST_CHARSET instruction. Returns 1 if charset, 0 if not, -1 on
   error (diagnostic set). FOLD > 0 applies ASCII case closure at positive
   leaves before any complement (Q-S4-22 (a)). */
static int pat_as_charset(Machine *m, const Value *v, int fold, PatCharset *out) {
  int r;
  if (!pat_enter(m))
    return -1;
  switch ((int)v->op) {
  case OP_PAT_NOTHING:
    charset_zero(out);
    m->depth--;
    return 1;
  case OP_PAT_ANY_CHAR:
  case OP_PAT_NOT_NEWLINE:
  case OP_PAT_DIGIT:
  case OP_PAT_LETTER:
  case OP_PAT_WHITESPACE:
  case OP_PAT_WORD_CHAR:
    charset_builtin(v->op, out);
    m->depth--;
    return 1;
  case OP_PAT_ONE_OF:
    r = charset_from_one_of(m, v->args[0], out) ? 1 : -1;
    if (r == 1 && fold > 0)
      charset_fold_ascii(out);
    m->depth--;
    return r;
  case OP_PAT_IN_RANGE:
    r = charset_from_in_range(m, v->args[0], v->args[1], out) ? 1 : -1;
    if (r == 1 && fold > 0)
      charset_fold_ascii(out);
    m->depth--;
    return r;
  case OP_PAT_LITERAL: {
    const Value *s = v->args[0];
    uint32_t cp = 0u;
    size_t w = s->byte_len == 0u ? 0u : utf8_step(s->bytes, s->byte_len, 0u, &cp);
    if (w == 0u || w != s->byte_len) {
      m->depth--;
      return 0;
    }
    charset_zero(out);
    if (cp < 128u) {
      charset_set_ascii(out, cp);
      if (fold > 0)
        charset_fold_ascii(out);
    } else {
      PatRange *rng = pat_alloc_array(m, 1u, sizeof *rng);
      if (rng == NULL) {
        m->depth--;
        return -1;
      }
      rng[0].lo = cp;
      rng[0].hi = cp;
      out->ranges = rng;
      out->range_count = 1u;
    }
    m->depth--;
    return 1;
  }
  case OP_PAT_OR: {
    PatCharset ca;
    PatCharset cb;
    r = pat_as_charset(m, v->args[0], fold, &ca);
    if (r <= 0) {
      m->depth--;
      return r;
    }
    r = pat_as_charset(m, v->args[1], fold, &cb);
    if (r <= 0) {
      m->depth--;
      return r;
    }
    r = charset_or(m, &ca, &cb, out) ? 1 : -1;
    m->depth--;
    return r;
  }
  case OP_PAT_ANY_CHAR_EXCEPT: {
    PatCharset inner;
    r = pat_as_charset(m, v->args[0], fold, &inner);
    if (r <= 0) {
      m->depth--;
      return r;
    }
    charset_not(&inner, out);
    m->depth--;
    return 1;
  }
  case OP_PAT_IGNORE_CASE:
    r = pat_as_charset(m, v->args[0], 1, out);
    m->depth--;
    return r;
  default:
    m->depth--;
    return 0;
  }
}

/* ---- Neutrality check ---- */

int pat_check_neutral(Machine *m, const Value *v) {
  int r;
  if (v == NULL)
    return -1;
  if (val_is_neutral(v))
    return 1;
  if (v->kind != VAL_OP) {
    pat_internal(m, "a Pattern operation on a value that is not a Pattern");
    return -1;
  }
  if (v->pat_prog != NULL)
    return 0;
  if (!pat_enter(m))
    return -1;
  switch ((int)v->op) {
  case OP_PAT_NOTHING:
  case OP_PAT_EMPTY:
  case OP_PAT_ANY_CHAR:
  case OP_PAT_NOT_NEWLINE:
  case OP_PAT_DIGIT:
  case OP_PAT_LETTER:
  case OP_PAT_WHITESPACE:
  case OP_PAT_WORD_CHAR:
  case OP_PAT_TEXT_START:
  case OP_PAT_TEXT_END:
  case OP_PAT_LINE_START:
  case OP_PAT_LINE_END:
  case OP_PAT_WORD_BOUNDARY:
  case OP_PAT_NOT_WORD_BOUNDARY:
  case OP_PAT_PURE:
    r = 0;
    break;
  case OP_PAT_LITERAL:
  case OP_PAT_ONE_OF:
    if (val_is_neutral(v->args[0]))
      r = 1;
    else if (v->args[0]->kind != VAL_TEXT) {
      pat_internal(m, "a pattern text argument that is not a Text");
      r = -1;
    } else
      r = 0;
    break;
  case OP_PAT_IN_RANGE:
    if (val_is_neutral(v->args[0]) || val_is_neutral(v->args[1]))
      r = 1;
    else if (v->args[0]->kind != VAL_TEXT || v->args[1]->kind != VAL_TEXT) {
      pat_internal(m, "an inRange bound that is not a Text");
      r = -1;
    } else
      r = 0;
    break;
  case OP_PAT_ANY_CHAR_EXCEPT:
  case OP_PAT_ZERO_OR_MORE:
  case OP_PAT_ONE_OR_MORE:
  case OP_PAT_OPTIONAL:
  case OP_PAT_ZERO_OR_MORE_FEWEST:
  case OP_PAT_ONE_OR_MORE_FEWEST:
  case OP_PAT_OPTIONAL_FEWEST:
  case OP_PAT_AHEAD:
  case OP_PAT_NOT_AHEAD:
  case OP_PAT_BEHIND:
  case OP_PAT_NOT_BEHIND:
  case OP_PAT_IGNORE_CASE:
  case OP_PAT_MATCHED:
  case OP_PAT_SPAN:
    r = pat_check_neutral(m, v->args[0]);
    break;
  case OP_PAT_MAP:
    if (val_is_neutral(v->args[0]))
      r = 1;
    else
      r = pat_check_neutral(m, v->args[1]);
    break;
  case OP_PAT_THEN:
  case OP_PAT_THEN_SKIP:
  case OP_PAT_SKIP_THEN:
  case OP_PAT_OR:
    r = pat_check_neutral(m, v->args[0]);
    if (r == 0)
      r = pat_check_neutral(m, v->args[1]);
    break;
  case OP_PAT_EXACTLY:
  case OP_PAT_AT_LEAST:
  case OP_PAT_AT_LEAST_FEWEST:
    if (val_is_neutral(v->args[0]))
      r = 1;
    else if (v->args[0]->kind != VAL_NAT) {
      pat_internal(m, "a pattern repeat count that is not a Nat");
      r = -1;
    } else
      r = pat_check_neutral(m, v->args[1]);
    break;
  case OP_PAT_BETWEEN:
  case OP_PAT_BETWEEN_FEWEST:
    if (val_is_neutral(v->args[0]) || val_is_neutral(v->args[1]))
      r = 1;
    else if (v->args[0]->kind != VAL_NAT || v->args[1]->kind != VAL_NAT) {
      pat_internal(m, "a pattern repeat bound that is not a Nat");
      r = -1;
    } else
      r = pat_check_neutral(m, v->args[2]);
    break;
  default:
    pat_internal(m, "an unknown Pattern constructor");
    r = -1;
    break;
  }
  m->depth--;
  return r;
}

/* ---- Compiler ---- */

typedef struct {
  PatInst *items;
  uint32_t len;
  uint32_t cap;
} InstBuf;

typedef struct {
  Machine *m;
  InstBuf look_insts;
  PatCharset *charsets;
  uint32_t cs_len;
  uint32_t cs_cap;
  PatRep *reps;
  uint32_t rep_len;
  uint32_t rep_cap;
  PatLook *looks;
  uint32_t look_len;
  uint32_t look_cap;
  int fold;
} PatBuilder;

static void inst_buf_init(InstBuf *buf) {
  buf->items = NULL;
  buf->len = 0u;
  buf->cap = 0u;
}

static int inst_emit(Machine *m, InstBuf *buf, PatInst inst, uint32_t *out_pc) {
  if (!pat_spend(m, 1u))
    return 0;
  if (buf->len >= buf->cap) {
    uint32_t cap = buf->cap == 0u ? 16u : buf->cap * 2u;
    PatInst *grown;
    if (cap < buf->cap || cap > (UINT32_MAX / 4u))
      return pat_oom(m);
    grown = pat_alloc_array(m, cap, sizeof *grown);
    if (grown == NULL)
      return 0;
    if (buf->len > 0u)
      memcpy(grown, buf->items, (size_t)buf->len * sizeof *grown);
    buf->items = grown;
    buf->cap = cap;
  }
  if (out_pc != NULL)
    *out_pc = buf->len;
  buf->items[buf->len++] = inst;
  return 1;
}

/* Appends all instructions of SRC into DST, relocating JMP and SPLIT targets. */
static int inst_append_reloc(Machine *m, InstBuf *dst, const InstBuf *src) {
  uint32_t base = dst->len;
  uint32_t i;
  for (i = 0u; i < src->len; i++) {
    PatInst ins = src->items[i];
    if (ins.op == PAT_INST_JMP) {
      ins.out1 += base;
    } else if (ins.op == PAT_INST_SPLIT) {
      ins.out1 += base;
      ins.out2 += base;
    }
    if (!inst_emit(m, dst, ins, NULL))
      return 0;
  }
  return 1;
}

static int builder_add_charset(PatBuilder *b, const PatCharset *cs, uint32_t *out_id) {
  if (b->cs_len >= b->cs_cap) {
    uint32_t cap = b->cs_cap == 0u ? 8u : b->cs_cap * 2u;
    PatCharset *grown;
    if (cap < b->cs_cap)
      return pat_oom(b->m);
    grown = pat_alloc_array(b->m, cap, sizeof *grown);
    if (grown == NULL)
      return 0;
    if (b->cs_len > 0u)
      memcpy(grown, b->charsets, (size_t)b->cs_len * sizeof *grown);
    b->charsets = grown;
    b->cs_cap = cap;
  }
  *out_id = b->cs_len;
  b->charsets[b->cs_len++] = *cs;
  return 1;
}

static int builder_add_look(PatBuilder *b, PatLook lk, uint32_t *out_id) {
  if (b->look_len >= b->look_cap) {
    uint32_t cap = b->look_cap == 0u ? 4u : b->look_cap * 2u;
    PatLook *grown;
    if (cap < b->look_cap)
      return pat_oom(b->m);
    grown = pat_alloc_array(b->m, cap, sizeof *grown);
    if (grown == NULL)
      return 0;
    if (b->look_len > 0u)
      memcpy(grown, b->looks, (size_t)b->look_len * sizeof *grown);
    b->looks = grown;
    b->look_cap = cap;
  }
  *out_id = b->look_len;
  b->looks[b->look_len++] = lk;
  return 1;
}

static int compile_node(PatBuilder *b, InstBuf *dst, const Value *v, int rev);

static int compile_look(PatBuilder *b, const Value *sub_pat, int is_ahead, uint32_t *out_id) {
  InstBuf sub;
  PatInst match_ins;
  PatLook lk;
  inst_buf_init(&sub);
  if (!compile_node(b, &sub, sub_pat, is_ahead ? 1 : 0))
    return 0;
  match_ins.op = PAT_INST_MATCH;
  match_ins.out1 = 0u;
  match_ins.out2 = 0u;
  match_ins.arg = 0u;
  if (!inst_emit(b->m, &sub, match_ins, NULL))
    return 0;
  lk.is_ahead = is_ahead;
  lk.start_pc = b->look_insts.len;
  if (!inst_append_reloc(b->m, &b->look_insts, &sub))
    return 0;
  lk.end_pc = b->look_insts.len;
  return builder_add_look(b, lk, out_id);
}

static int emit_charset_inst(PatBuilder *b, InstBuf *dst, const PatCharset *cs) {
  uint32_t id = 0u;
  PatInst ins;
  if (!builder_add_charset(b, cs, &id))
    return 0;
  ins.op = PAT_INST_CHARSET;
  ins.out1 = 0u;
  ins.out2 = 0u;
  ins.arg = id;
  return inst_emit(b->m, dst, ins, NULL);
}

static int emit_test_inst(PatBuilder *b, InstBuf *dst, PatTestKind kind, uint32_t look_id) {
  PatInst ins;
  ins.op = PAT_INST_TEST;
  ins.out1 = 0u;
  ins.out2 = (uint32_t)kind;
  ins.arg = look_id;
  return inst_emit(b->m, dst, ins, NULL);
}

static int emit_zero_or_more_buf(PatBuilder *b, InstBuf *dst, const InstBuf *sub, int fewest) {
  uint32_t l_loop = 0u;
  uint32_t l_body;
  uint32_t l_exit;
  PatInst ins;
  ins.op = PAT_INST_SPLIT;
  ins.out1 = 0u;
  ins.out2 = 0u;
  ins.arg = 0u;
  if (!inst_emit(b->m, dst, ins, &l_loop))
    return 0;
  l_body = dst->len;
  if (!inst_append_reloc(b->m, dst, sub))
    return 0;
  ins.op = PAT_INST_JMP;
  ins.out1 = l_loop;
  ins.out2 = 0u;
  ins.arg = 0u;
  if (!inst_emit(b->m, dst, ins, NULL))
    return 0;
  l_exit = dst->len;
  if (fewest) {
    dst->items[l_loop].out1 = l_exit;
    dst->items[l_loop].out2 = l_body;
  } else {
    dst->items[l_loop].out1 = l_body;
    dst->items[l_loop].out2 = l_exit;
  }
  return 1;
}

static int builder_add_rep(PatBuilder *b, PatRep rep, uint32_t *out_id) {
  if (b->rep_len >= b->rep_cap) {
    uint32_t cap = b->rep_cap == 0u ? 8u : b->rep_cap * 2u;
    PatRep *grown;
    if (cap < b->rep_cap)
      return pat_oom(b->m);
    grown = pat_alloc_array(b->m, cap, sizeof *grown);
    if (grown == NULL)
      return 0;
    if (b->rep_len > 0u)
      memcpy(grown, b->reps, (size_t)b->rep_len * sizeof *grown);
    b->reps = grown;
    b->rep_cap = cap;
  }
  *out_id = b->rep_len;
  b->reps[b->rep_len++] = rep;
  return 1;
}

static int compile_repeat(PatBuilder *b, InstBuf *dst, uint64_t lo, uint64_t hi, int unbounded, int fewest, const Value *body, int rev) {
  InstBuf sub;
  uint64_t i;
  uint64_t extra;
  uint32_t *splits;
  uint32_t l_end;
  if (!unbounded && lo > hi) {
    PatInst ins;
    ins.op = PAT_INST_FAIL;
    ins.out1 = 0u;
    ins.out2 = 0u;
    ins.arg = 0u;
    return inst_emit(b->m, dst, ins, NULL);
  }
  if (!unbounded && hi == 0u)
    return 1;
  {
    PatCharset cs;
    int is_cs = pat_as_charset(b->m, body, b->fold, &cs);
    if (is_cs < 0)
      return 0;
    if (is_cs == 1) {
      uint32_t cs_id = 0u;
      uint32_t rep_id = 0u;
      PatRep rep;
      PatInst ins;
      if (!builder_add_charset(b, &cs, &cs_id))
        return 0;
      rep.cs_id = cs_id;
      rep.lo = lo;
      rep.hi = hi;
      rep.unbounded = unbounded;
      rep.fewest = fewest;
      if (!builder_add_rep(b, rep, &rep_id))
        return 0;
      ins.op = PAT_INST_REP_CS;
      ins.out1 = 0u;
      ins.out2 = 0u;
      ins.arg = rep_id;
      return inst_emit(b->m, dst, ins, NULL);
    }
  }
  inst_buf_init(&sub);
  if (!compile_node(b, &sub, body, rev))
    return 0;
  if (sub.len == 0u)
    return 1;
  if (lo > 0u) {
    if (lo > b->m->fuel)
      return pat_spend(b->m, lo);
    for (i = 0u; i < lo; i++) {
      if (!inst_append_reloc(b->m, dst, &sub))
        return 0;
    }
  }
  if (unbounded)
    return emit_zero_or_more_buf(b, dst, &sub, fewest);
  extra = hi - lo;
  if (extra == 0u)
    return 1;
  if (extra > b->m->fuel)
    return pat_spend(b->m, extra);
  splits = pat_alloc_array(b->m, (size_t)extra, sizeof *splits);
  if (splits == NULL)
    return 0;
  for (i = 0u; i < extra; i++) {
    uint32_t sp = 0u;
    uint32_t body_pc;
    PatInst ins;
    ins.op = PAT_INST_SPLIT;
    ins.out1 = 0u;
    ins.out2 = 0u;
    ins.arg = 0u;
    if (!inst_emit(b->m, dst, ins, &sp))
      return 0;
    splits[i] = sp;
    body_pc = dst->len;
    if (!inst_append_reloc(b->m, dst, &sub))
      return 0;
    if (fewest)
      dst->items[sp].out2 = body_pc;
    else
      dst->items[sp].out1 = body_pc;
  }
  l_end = dst->len;
  for (i = 0u; i < extra; i++) {
    if (fewest)
      dst->items[splits[i]].out1 = l_end;
    else
      dst->items[splits[i]].out2 = l_end;
  }
  return 1;
}

static int emit_literal_cp(PatBuilder *b, InstBuf *dst, uint32_t cp) {
  if (b->fold > 0 && is_ascii_letter(cp)) {
    PatCharset cs;
    charset_zero(&cs);
    charset_set_ascii(&cs, cp);
    charset_fold_ascii(&cs);
    return emit_charset_inst(b, dst, &cs);
  }
  {
    PatInst ins;
    ins.op = PAT_INST_CHAR;
    ins.out1 = 0u;
    ins.out2 = 0u;
    ins.arg = cp;
    return inst_emit(b->m, dst, ins, NULL);
  }
}

static int compile_literal(PatBuilder *b, InstBuf *dst, const Value *s, int rev) {
  size_t pos = 0u;
  uint32_t count = 0u;
  uint32_t *cps = NULL;
  uint32_t i;
  if (s->byte_len == 0u)
    return 1;
  if (!pat_spend_bytes(b->m, s->byte_len))
    return 0;
  if (!rev) {
    while (pos < s->byte_len) {
      uint32_t cp = 0u;
      size_t w = utf8_step(s->bytes, s->byte_len, pos, &cp);
      if (w == 0u)
        return pat_internal(b->m, "invalid UTF-8 in a literal Text");
      if (!emit_literal_cp(b, dst, cp))
        return 0;
      pos += w;
    }
    return 1;
  }
  while (pos < s->byte_len) {
    uint32_t cp = 0u;
    size_t w = utf8_step(s->bytes, s->byte_len, pos, &cp);
    if (w == 0u)
      return pat_internal(b->m, "invalid UTF-8 in a literal Text");
    count++;
    pos += w;
  }
  cps = pat_alloc_array(b->m, count, sizeof *cps);
  if (cps == NULL)
    return 0;
  pos = 0u;
  i = 0u;
  while (pos < s->byte_len) {
    uint32_t cp = 0u;
    size_t w = utf8_step(s->bytes, s->byte_len, pos, &cp);
    cps[i++] = cp;
    pos += w;
  }
  for (i = count; i > 0u; i--) {
    if (!emit_literal_cp(b, dst, cps[i - 1u]))
      return 0;
  }
  return 1;
}

static int compile_node(PatBuilder *b, InstBuf *dst, const Value *v, int rev) {
  int ok = 1;
  if (!pat_enter(b->m))
    return 0;
  switch ((int)v->op) {
  case OP_PAT_NOTHING: {
    PatInst ins;
    ins.op = PAT_INST_FAIL;
    ins.out1 = 0u;
    ins.out2 = 0u;
    ins.arg = 0u;
    ok = inst_emit(b->m, dst, ins, NULL);
    break;
  }
  case OP_PAT_EMPTY:
  case OP_PAT_PURE:
    ok = 1;
    break;
  case OP_PAT_LITERAL:
    ok = compile_literal(b, dst, v->args[0], rev);
    break;
  case OP_PAT_ANY_CHAR:
  case OP_PAT_NOT_NEWLINE:
  case OP_PAT_DIGIT:
  case OP_PAT_LETTER:
  case OP_PAT_WHITESPACE:
  case OP_PAT_WORD_CHAR: {
    PatCharset cs;
    charset_builtin(v->op, &cs);
    ok = emit_charset_inst(b, dst, &cs);
    break;
  }
  case OP_PAT_ONE_OF: {
    PatCharset cs;
    ok = charset_from_one_of(b->m, v->args[0], &cs);
    if (ok && b->fold > 0)
      charset_fold_ascii(&cs);
    if (ok)
      ok = emit_charset_inst(b, dst, &cs);
    break;
  }
  case OP_PAT_IN_RANGE: {
    PatCharset cs;
    ok = charset_from_in_range(b->m, v->args[0], v->args[1], &cs);
    if (ok && b->fold > 0)
      charset_fold_ascii(&cs);
    if (ok)
      ok = emit_charset_inst(b, dst, &cs);
    break;
  }
  case OP_PAT_ANY_CHAR_EXCEPT: {
    PatCharset cs;
    int is_cs = pat_as_charset(b->m, v->args[0], b->fold, &cs);
    if (is_cs < 0) {
      ok = 0;
    } else if (is_cs == 1) {
      PatCharset comp;
      charset_not(&cs, &comp);
      ok = emit_charset_inst(b, dst, &comp);
    } else {
      /* General derived meaning: notAhead p then anyChar (reversed when rev=1). */
      uint32_t id = 0u;
      PatCharset any;
      charset_any(&any);
      if (!compile_look(b, v->args[0], 1, &id)) {
        ok = 0;
      } else if (!rev) {
        ok = emit_test_inst(b, dst, PAT_TEST_LOOK_NEG, id) && emit_charset_inst(b, dst, &any);
      } else {
        ok = emit_charset_inst(b, dst, &any) && emit_test_inst(b, dst, PAT_TEST_LOOK_NEG, id);
      }
    }
    break;
  }
  case OP_PAT_THEN:
  case OP_PAT_THEN_SKIP:
  case OP_PAT_SKIP_THEN:
    if (!rev)
      ok = compile_node(b, dst, v->args[0], 0) && compile_node(b, dst, v->args[1], 0);
    else
      ok = compile_node(b, dst, v->args[1], 1) && compile_node(b, dst, v->args[0], 1);
    break;
  case OP_PAT_OR: {
    uint32_t s_pc = 0u;
    uint32_t l1;
    uint32_t j_pc = 0u;
    uint32_t l2;
    PatInst ins;
    ins.op = PAT_INST_SPLIT;
    ins.out1 = 0u;
    ins.out2 = 0u;
    ins.arg = 0u;
    ok = inst_emit(b->m, dst, ins, &s_pc);
    if (ok) {
      l1 = dst->len;
      ok = compile_node(b, dst, v->args[0], rev);
    }
    if (ok) {
      ins.op = PAT_INST_JMP;
      ins.out1 = 0u;
      ok = inst_emit(b->m, dst, ins, &j_pc);
    }
    if (ok) {
      l2 = dst->len;
      ok = compile_node(b, dst, v->args[1], rev);
    }
    if (ok) {
      dst->items[s_pc].out1 = l1;
      dst->items[s_pc].out2 = l2;
      dst->items[j_pc].out1 = dst->len;
    }
    break;
  }
  case OP_PAT_ZERO_OR_MORE:
  case OP_PAT_ZERO_OR_MORE_FEWEST:
    ok = compile_repeat(b, dst, 0u, 0u, 1, v->op == OP_PAT_ZERO_OR_MORE_FEWEST, v->args[0], rev);
    break;
  case OP_PAT_ONE_OR_MORE:
  case OP_PAT_ONE_OR_MORE_FEWEST:
    ok = compile_repeat(b, dst, 1u, 0u, 1, v->op == OP_PAT_ONE_OR_MORE_FEWEST, v->args[0], rev);
    break;
  case OP_PAT_OPTIONAL:
  case OP_PAT_OPTIONAL_FEWEST: {
    uint32_t s_pc = 0u;
    uint32_t l_body;
    uint32_t l_exit;
    PatInst ins;
    ins.op = PAT_INST_SPLIT;
    ins.out1 = 0u;
    ins.out2 = 0u;
    ins.arg = 0u;
    ok = inst_emit(b->m, dst, ins, &s_pc);
    if (ok) {
      l_body = dst->len;
      ok = compile_node(b, dst, v->args[0], rev);
    }
    if (ok) {
      l_exit = dst->len;
      if (v->op == OP_PAT_OPTIONAL_FEWEST) {
        dst->items[s_pc].out1 = l_exit;
        dst->items[s_pc].out2 = l_body;
      } else {
        dst->items[s_pc].out1 = l_body;
        dst->items[s_pc].out2 = l_exit;
      }
    }
    break;
  }
  case OP_PAT_EXACTLY:
    ok = compile_repeat(b, dst, v->args[0]->nat, v->args[0]->nat, 0, 0, v->args[1], rev);
    break;
  case OP_PAT_AT_LEAST:
  case OP_PAT_AT_LEAST_FEWEST:
    ok = compile_repeat(b, dst, v->args[0]->nat, 0u, 1, v->op == OP_PAT_AT_LEAST_FEWEST, v->args[1], rev);
    break;
  case OP_PAT_BETWEEN:
  case OP_PAT_BETWEEN_FEWEST:
    ok = compile_repeat(b, dst, v->args[0]->nat, v->args[1]->nat, 0, v->op == OP_PAT_BETWEEN_FEWEST, v->args[2], rev);
    break;
  case OP_PAT_TEXT_START:
    ok = emit_test_inst(b, dst, PAT_TEST_TEXT_START, 0u);
    break;
  case OP_PAT_TEXT_END:
    ok = emit_test_inst(b, dst, PAT_TEST_TEXT_END, 0u);
    break;
  case OP_PAT_LINE_START:
    ok = emit_test_inst(b, dst, PAT_TEST_LINE_START, 0u);
    break;
  case OP_PAT_LINE_END:
    ok = emit_test_inst(b, dst, PAT_TEST_LINE_END, 0u);
    break;
  case OP_PAT_WORD_BOUNDARY:
    ok = emit_test_inst(b, dst, PAT_TEST_WORD_BOUNDARY, 0u);
    break;
  case OP_PAT_NOT_WORD_BOUNDARY:
    ok = emit_test_inst(b, dst, PAT_TEST_NOT_WORD_BOUNDARY, 0u);
    break;
  case OP_PAT_AHEAD:
  case OP_PAT_NOT_AHEAD: {
    uint32_t id = 0u;
    ok = compile_look(b, v->args[0], 1, &id) &&
         emit_test_inst(b, dst, v->op == OP_PAT_AHEAD ? PAT_TEST_LOOK_POS : PAT_TEST_LOOK_NEG, id);
    break;
  }
  case OP_PAT_BEHIND:
  case OP_PAT_NOT_BEHIND: {
    uint32_t id = 0u;
    ok = compile_look(b, v->args[0], 0, &id) &&
         emit_test_inst(b, dst, v->op == OP_PAT_BEHIND ? PAT_TEST_LOOK_POS : PAT_TEST_LOOK_NEG, id);
    break;
  }
  case OP_PAT_IGNORE_CASE:
    b->fold++;
    ok = compile_node(b, dst, v->args[0], rev);
    b->fold--;
    break;
  case OP_PAT_MAP:
    ok = compile_node(b, dst, v->args[1], rev);
    break;
  case OP_PAT_MATCHED:
  case OP_PAT_SPAN:
    ok = compile_node(b, dst, v->args[0], rev);
    break;
  default:
    ok = pat_internal(b->m, "an unknown Pattern constructor");
    break;
  }
  b->m->depth--;
  return ok;
}

static const PatProg *pat_compile(Machine *m, const Value *pat) {
  PatBuilder b;
  InstBuf main_buf;
  PatInst match_ins;
  PatProg *prog;
  uint32_t main_start;
  if (pat->pat_prog != NULL)
    return (const PatProg *)pat->pat_prog;
  memset(&b, 0, sizeof b);
  b.m = m;
  inst_buf_init(&b.look_insts);
  inst_buf_init(&main_buf);
  if (!compile_node(&b, &main_buf, pat, 0))
    return NULL;
  match_ins.op = PAT_INST_MATCH;
  match_ins.out1 = 0u;
  match_ins.out2 = 0u;
  match_ins.arg = 0u;
  if (!inst_emit(m, &main_buf, match_ins, NULL))
    return NULL;
  main_start = b.look_insts.len;
  if (!inst_append_reloc(m, &b.look_insts, &main_buf))
    return NULL;
  prog = arena_alloc(m->arena, sizeof *prog);
  if (prog == NULL) {
    pat_oom(m);
    return NULL;
  }
  prog->insts = b.look_insts.items;
  prog->inst_count = b.look_insts.len;
  prog->main_start = main_start;
  prog->charsets = b.charsets;
  prog->charset_count = b.cs_len;
  prog->reps = b.reps;
  prog->rep_count = b.rep_len;
  prog->looks = b.looks;
  prog->look_count = b.look_len;
  ((Value *)pat)->pat_prog = prog;
  return prog;
}

/* ---- Runtime tests and lookaround precomputation ---- */

static uint32_t next_gen(PatCtx *ctx) {
  if (ctx->gen == UINT32_MAX) {
    memset(ctx->seen, 0, (size_t)ctx->prog->inst_count * sizeof *ctx->seen);
    ctx->gen = 1u;
  } else {
    ctx->gen++;
  }
  return ctx->gen;
}

static int pat_eval_test(const PatCtx *ctx, PatInst ins, size_t pos) {
  PatTestKind kind = (PatTestKind)ins.out2;
  switch (kind) {
  case PAT_TEST_TEXT_START:
    return pos == 0u;
  case PAT_TEST_TEXT_END:
    return pos == ctx->cp_len;
  case PAT_TEST_LINE_START:
    return pos == 0u || ctx->cps[pos - 1u] == '\n';
  case PAT_TEST_LINE_END:
    return pos == ctx->cp_len || ctx->cps[pos] == '\n';
  case PAT_TEST_WORD_BOUNDARY: {
    int left = pos > 0u && is_ascii_word(ctx->cps[pos - 1u]);
    int right = pos < ctx->cp_len && is_ascii_word(ctx->cps[pos]);
    return left != right;
  }
  case PAT_TEST_NOT_WORD_BOUNDARY: {
    int left = pos > 0u && is_ascii_word(ctx->cps[pos - 1u]);
    int right = pos < ctx->cp_len && is_ascii_word(ctx->cps[pos]);
    return left == right;
  }
  case PAT_TEST_LOOK_POS:
    return ctx->look_tables[ins.arg][pos] != 0u;
  case PAT_TEST_LOOK_NEG:
    return ctx->look_tables[ins.arg][pos] == 0u;
  }
  return 0;
}

static int pat_inst_matches_cp(const PatProg *prog, PatInst ins, uint32_t cp) {
  if (ins.op == PAT_INST_CHAR)
    return cp == ins.arg;
  return charset_has(&prog->charsets[ins.arg], cp);
}

static void tbuf_init(ThreadBuf *tb) {
  tb->items = NULL;
  tb->len = 0u;
  tb->cap = 0u;
}

static int tbuf_push(Machine *m, ThreadBuf *tb, PatThread t) {
  if (tb->len >= tb->cap) {
    uint32_t cap = tb->cap == 0u ? 16u : tb->cap * 2u;
    PatThread *grown;
    if (cap < tb->cap)
      return pat_oom(m);
    grown = pat_alloc_array(m, cap, sizeof *grown);
    if (grown == NULL)
      return 0;
    if (tb->len > 0u)
      memcpy(grown, tb->items, (size_t)tb->len * sizeof *grown);
    tb->items = grown;
    tb->cap = cap;
  }
  tb->items[tb->len++] = t;
  return 1;
}

static PatThread make_thread(uint32_t pc, size_t start, uint64_t rlo, uint64_t rhi, uint64_t bsum, const PatTrace *tr) {
  PatThread t;
  t.pc = pc;
  t.start = start;
  t.rep_lo = rlo;
  t.rep_hi = rhi;
  t.base_sum = bsum;
  t.tr = tr;
  return t;
}

static int look_expand_pc(PatCtx *ctx, uint32_t entry_pc, size_t pos, uint32_t gen, ThreadBuf *active, int *hit) {
  const PatProg *prog = ctx->prog;
  uint32_t dfs_top = 0u;
  ctx->dfs_stack[dfs_top++] = entry_pc;
  while (dfs_top > 0u) {
    uint32_t pc = ctx->dfs_stack[--dfs_top];
    PatInst ins;
    if (ctx->seen[pc] == gen)
      continue;
    ctx->seen[pc] = gen;
    if (!pat_spend(ctx->m, 1u))
      return 0;
    ins = prog->insts[pc];
    switch (ins.op) {
    case PAT_INST_CHAR:
    case PAT_INST_CHARSET:
      if (!tbuf_push(ctx->m, active, make_thread(pc, 0u, 0u, 0u, 0u, NULL)))
        return 0;
      break;
    case PAT_INST_REP_CS: {
      PatRep rep = prog->reps[ins.arg];
      if (rep.lo == 0u)
        ctx->dfs_stack[dfs_top++] = pc + 1u;
      if (!tbuf_push(ctx->m, active, make_thread(pc, 0u, 0u, 0u, 0u, NULL)))
        return 0;
      break;
    }
    case PAT_INST_TEST:
      if (pat_eval_test(ctx, ins, pos))
        ctx->dfs_stack[dfs_top++] = pc + 1u;
      break;
    case PAT_INST_JMP:
      ctx->dfs_stack[dfs_top++] = ins.out1;
      break;
    case PAT_INST_SPLIT:
      ctx->dfs_stack[dfs_top++] = ins.out2;
      ctx->dfs_stack[dfs_top++] = ins.out1;
      break;
    case PAT_INST_MATCH:
      *hit = 1;
      break;
    case PAT_INST_FAIL:
      break;
    }
  }
  return 1;
}

/* Computes lookaround table K using a single forward pass (behind) or backward
   pass (ahead). Layer C only: explores all reachable states at each pos without
   early cutoff on MATCH. */
static int compute_one_look(PatCtx *ctx, uint32_t k) {
  const PatProg *prog = ctx->prog;
  PatLook lk = prog->looks[k];
  uint8_t *table = ctx->look_tables[k];
  ThreadBuf raw;
  ThreadBuf active;
  ThreadBuf next_raw;
  size_t step;
  size_t total_steps = ctx->cp_len + 1u;
  tbuf_init(&raw);
  tbuf_init(&active);
  tbuf_init(&next_raw);
  for (step = 0u; step < total_steps; step++) {
    size_t pos = lk.is_ahead ? (ctx->cp_len - step) : step;
    uint32_t gen = next_gen(ctx);
    uint32_t i;
    int hit = 0;
    active.len = 0u;
    for (i = 0u; i < raw.len; i++) {
      uint32_t pc = raw.items[i].pc;
      if (prog->insts[pc].op == PAT_INST_REP_CS && raw.items[i].rep_lo > 0u) {
        PatRep rep = prog->reps[prog->insts[pc].arg];
        if (!pat_spend(ctx->m, 1u))
          return 0;
        if (raw.items[i].rep_hi >= rep.lo) {
          if (!look_expand_pc(ctx, pc + 1u, pos, gen, &active, &hit))
            return 0;
        }
        if (rep.unbounded || raw.items[i].rep_lo < rep.hi) {
          uint64_t shi = (!rep.unbounded && raw.items[i].rep_hi >= rep.hi) ? (rep.hi - 1u) : raw.items[i].rep_hi;
          if (!tbuf_push(ctx->m, &active, make_thread(pc, 0u, raw.items[i].rep_lo, shi, 0u, NULL)))
            return 0;
        }
      } else {
        if (!look_expand_pc(ctx, pc, pos, gen, &active, &hit))
          return 0;
      }
    }
    if (!look_expand_pc(ctx, lk.start_pc, pos, gen, &active, &hit))
      return 0;
    table[pos] = hit ? 1u : 0u;
    if (step + 1u < total_steps) {
      uint32_t cp = lk.is_ahead ? ctx->cps[pos - 1u] : ctx->cps[pos];
      next_raw.len = 0u;
      for (i = 0u; i < active.len; i++) {
        uint32_t pc = active.items[i].pc;
        PatInst ins = prog->insts[pc];
        if (!pat_spend(ctx->m, 1u))
          return 0;
        if (ins.op == PAT_INST_REP_CS) {
          PatRep rep = prog->reps[ins.arg];
          if (charset_has(&prog->charsets[rep.cs_id], cp)) {
            uint64_t nlo = active.items[i].rep_lo + 1u;
            uint64_t nhi = active.items[i].rep_hi + 1u;
            uint32_t j;
            int merged = 0;
            if (rep.unbounded) {
              uint64_t cap = rep.lo > 0u ? rep.lo : 1u;
              if (nlo > cap)
                nlo = cap;
              if (nhi > cap)
                nhi = cap;
            }
            for (j = 0u; j < next_raw.len; j++) {
              if (next_raw.items[j].pc == pc && next_raw.items[j].rep_lo > 0u &&
                  nlo <= next_raw.items[j].rep_hi + 1u && next_raw.items[j].rep_lo <= nhi + 1u) {
                if (nlo < next_raw.items[j].rep_lo)
                  next_raw.items[j].rep_lo = nlo;
                if (nhi > next_raw.items[j].rep_hi)
                  next_raw.items[j].rep_hi = nhi;
                merged = 1;
                break;
              }
            }
            if (!merged && !tbuf_push(ctx->m, &next_raw, make_thread(pc, 0u, nlo, nhi, 0u, NULL)))
              return 0;
          }
        } else if (pat_inst_matches_cp(prog, ins, cp)) {
          if (!tbuf_push(ctx->m, &next_raw, make_thread(pc + 1u, 0u, 0u, 0u, 0u, NULL)))
            return 0;
        }
      }
      {
        ThreadBuf tmp = raw;
        raw = next_raw;
        next_raw = tmp;
      }
    }
  }
  return 1;
}

int pat_ctx_init(PatCtx *ctx, Machine *m, const Value *pat, const Value *text) {
  const PatProg *prog;
  uint32_t *cps;
  size_t *byte_off;
  size_t pos = 0u;
  size_t count = 0u;
  size_t i;
  uint32_t k;
  memset(ctx, 0, sizeof *ctx);
  ctx->m = m;
  ctx->pat = pat;
  ctx->text = text;
  prog = pat_compile(m, pat);
  if (prog == NULL)
    return 0;
  ctx->prog = prog;
  if (!pat_spend_bytes(m, text->byte_len))
    return 0;
  while (pos < text->byte_len) {
    uint32_t cp = 0u;
    size_t w = utf8_step(text->bytes, text->byte_len, pos, &cp);
    if (w == 0u)
      return pat_internal(m, "invalid UTF-8 in a Text value");
    count++;
    pos += w;
  }
  cps = pat_alloc_array(m, count, sizeof *cps);
  byte_off = pat_alloc_array(m, count + 1u, sizeof *byte_off);
  if (cps == NULL || byte_off == NULL)
    return 0;
  pos = 0u;
  i = 0u;
  while (pos < text->byte_len) {
    uint32_t cp = 0u;
    size_t w = utf8_step(text->bytes, text->byte_len, pos, &cp);
    byte_off[i] = pos;
    cps[i] = cp;
    i++;
    pos += w;
  }
  byte_off[count] = text->byte_len;
  ctx->cps = cps;
  ctx->byte_off = byte_off;
  ctx->cp_len = count;
  ctx->seen = pat_alloc_array(m, prog->inst_count, sizeof *ctx->seen);
  ctx->dfs_stack = pat_alloc_array(m, (size_t)prog->inst_count * 3u + 4u, sizeof *ctx->dfs_stack);
  if (ctx->seen == NULL || ctx->dfs_stack == NULL)
    return 0;
  if (prog->look_count > 0u) {
    ctx->look_tables = pat_alloc_array(m, prog->look_count, sizeof *ctx->look_tables);
    if (ctx->look_tables == NULL)
      return 0;
    for (k = 0u; k < prog->look_count; k++) {
      ctx->look_tables[k] = pat_alloc_array(m, count + 1u, sizeof(uint8_t));
      if (ctx->look_tables[k] == NULL)
        return 0;
      if (!compute_one_look(ctx, k))
        return 0;
    }
  }
  return 1;
}

/* ---- Ordered-thread Pike VM ---- */

static int trace_push(PatCtx *ctx, const PatTrace *prev, PatTrKind kind, uint64_t n, const PatTrace **out) {
  PatTrace *node;
  if (!ctx->trace_on) {
    *out = NULL;
    return 1;
  }
  node = pat_alloc_array(ctx->m, 1u, sizeof *node);
  if (node == NULL)
    return 0;
  node->prev = prev;
  node->kind = (uint32_t)kind;
  node->n = n;
  *out = node;
  return 1;
}

static int vm_add_thread(PatCtx *ctx, uint32_t entry_pc, size_t start, size_t pos, uint32_t gen, int whole_only, const PatTrace *entry_tr, ThreadBuf *active, int *matched_here, size_t *best_start, size_t *best_end) {
  const PatProg *prog = ctx->prog;
  uint32_t dfs_top = 0u;
  ctx->dfs_stack[dfs_top] = entry_pc;
  if (ctx->trace_on)
    ctx->dfs_tr[dfs_top] = entry_tr;
  dfs_top++;
  while (dfs_top > 0u) {
    uint32_t raw_pc;
    const PatTrace *tr;
    uint32_t pc;
    PatInst ins;
    dfs_top--;
    raw_pc = ctx->dfs_stack[dfs_top];
    tr = ctx->trace_on ? ctx->dfs_tr[dfs_top] : NULL;
    if ((raw_pc & DFS_EMIT_REP0) != 0u) {
      pc = raw_pc & ~DFS_EMIT_REP0;
      if (!tbuf_push(ctx->m, active, make_thread(pc, start, 0u, 0u, (uint64_t)start, tr)))
        return 0;
      continue;
    }
    pc = raw_pc;
    if (ctx->seen[pc] == gen)
      continue;
    ctx->seen[pc] = gen;
    if (!pat_spend(ctx->m, 1u))
      return 0;
    ins = prog->insts[pc];
    switch (ins.op) {
    case PAT_INST_CHAR:
    case PAT_INST_CHARSET:
      if (!tbuf_push(ctx->m, active, make_thread(pc, start, 0u, 0u, 0u, tr)))
        return 0;
      break;
    case PAT_INST_REP_CS: {
      PatRep rep = prog->reps[ins.arg];
      if (rep.lo > 0u) {
        if (!tbuf_push(ctx->m, active, make_thread(pc, start, 0u, 0u, (uint64_t)start, tr)))
          return 0;
      } else if (!rep.fewest) {
        const PatTrace *exit_tr = NULL;
        if (!tbuf_push(ctx->m, active, make_thread(pc, start, 0u, 0u, (uint64_t)start, tr)))
          return 0;
        if (!trace_push(ctx, tr, PAT_TR_REP, 0u, &exit_tr))
          return 0;
        ctx->dfs_stack[dfs_top] = pc + 1u;
        if (ctx->trace_on)
          ctx->dfs_tr[dfs_top] = exit_tr;
        dfs_top++;
      } else {
        const PatTrace *exit_tr = NULL;
        if (!trace_push(ctx, tr, PAT_TR_REP, 0u, &exit_tr))
          return 0;
        ctx->dfs_stack[dfs_top] = pc | DFS_EMIT_REP0;
        if (ctx->trace_on)
          ctx->dfs_tr[dfs_top] = tr;
        dfs_top++;
        ctx->dfs_stack[dfs_top] = pc + 1u;
        if (ctx->trace_on)
          ctx->dfs_tr[dfs_top] = exit_tr;
        dfs_top++;
      }
      break;
    }
    case PAT_INST_TEST:
      if (pat_eval_test(ctx, ins, pos)) {
        ctx->dfs_stack[dfs_top] = pc + 1u;
        if (ctx->trace_on)
          ctx->dfs_tr[dfs_top] = tr;
        dfs_top++;
      }
      break;
    case PAT_INST_JMP:
      ctx->dfs_stack[dfs_top] = ins.out1;
      if (ctx->trace_on)
        ctx->dfs_tr[dfs_top] = tr;
      dfs_top++;
      break;
    case PAT_INST_SPLIT: {
      const PatTrace *tr1 = NULL;
      const PatTrace *tr0 = NULL;
      if (!trace_push(ctx, tr, PAT_TR_ARM, 1u, &tr1) || !trace_push(ctx, tr, PAT_TR_ARM, 0u, &tr0))
        return 0;
      ctx->dfs_stack[dfs_top] = ins.out2;
      if (ctx->trace_on)
        ctx->dfs_tr[dfs_top] = tr1;
      dfs_top++;
      ctx->dfs_stack[dfs_top] = ins.out1;
      if (ctx->trace_on)
        ctx->dfs_tr[dfs_top] = tr0;
      dfs_top++;
      break;
    }
    case PAT_INST_MATCH:
      if (!whole_only || pos == ctx->cp_len) {
        *matched_here = 1;
        *best_start = start;
        *best_end = pos;
        if (ctx->trace_on)
          ctx->best_tr = tr;
        return 1;
      }
      break;
    case PAT_INST_FAIL:
      break;
    }
  }
  return 1;
}

static int pat_vm_run(PatCtx *ctx, PatMode mode, size_t from_pos, int has_limit, size_t stop_pos, int *matched, size_t *out_start, size_t *out_end) {
  const PatProg *prog = ctx->prog;
  ThreadBuf raw;
  ThreadBuf active;
  ThreadBuf next_raw;
  int has_match = 0;
  size_t best_start = 0u;
  size_t best_end = 0u;
  int whole_only = mode == PAT_MODE_WHOLE;
  size_t pos;
  tbuf_init(&raw);
  tbuf_init(&active);
  tbuf_init(&next_raw);
  for (pos = from_pos; pos <= ctx->cp_len; pos++) {
    uint32_t gen = next_gen(ctx);
    int matched_here = 0;
    uint32_t i;
    active.len = 0u;
    for (i = 0u; i < raw.len; i++) {
      PatThread t = raw.items[i];
      if (prog->insts[t.pc].op == PAT_INST_REP_CS && t.rep_lo > 0u) {
        PatRep rep = prog->reps[prog->insts[t.pc].arg];
        size_t front_start = (size_t)(t.base_sum - t.rep_hi);
        if (!pat_spend(ctx->m, 1u))
          return 0;
        if (ctx->trace_on && t.rep_lo != t.rep_hi)
          return pat_internal(ctx->m, "merged repeat thread in trace mode");
        if (t.rep_hi < rep.lo) {
          if (!tbuf_push(ctx->m, &active, make_thread(t.pc, front_start, t.rep_lo, t.rep_hi, t.base_sum, t.tr)))
            return 0;
        } else if (!rep.fewest) {
          if (!rep.unbounded && t.rep_hi == rep.hi) {
            const PatTrace *exit_tr = NULL;
            if (!trace_push(ctx, t.tr, PAT_TR_REP, t.rep_hi, &exit_tr))
              return 0;
            if (!vm_add_thread(ctx, t.pc + 1u, front_start, pos, gen, whole_only, exit_tr, &active, &matched_here, &best_start, &best_end))
              return 0;
            if (matched_here) {
              has_match = 1;
              break;
            }
            if (t.rep_lo < t.rep_hi) {
              uint64_t nhi = t.rep_hi - 1u;
              if (!tbuf_push(ctx->m, &active, make_thread(t.pc, (size_t)(t.base_sum - nhi), t.rep_lo, nhi, t.base_sum, t.tr)))
                return 0;
            }
          } else {
            const PatTrace *exit_tr = NULL;
            if (!tbuf_push(ctx->m, &active, make_thread(t.pc, front_start, t.rep_hi, t.rep_hi, t.base_sum, t.tr)))
              return 0;
            if (!trace_push(ctx, t.tr, PAT_TR_REP, t.rep_hi, &exit_tr))
              return 0;
            if (!vm_add_thread(ctx, t.pc + 1u, front_start, pos, gen, whole_only, exit_tr, &active, &matched_here, &best_start, &best_end))
              return 0;
            if (matched_here) {
              has_match = 1;
              break;
            }
            if (t.rep_lo < t.rep_hi) {
              uint64_t nhi = t.rep_hi - 1u;
              if (!tbuf_push(ctx->m, &active, make_thread(t.pc, (size_t)(t.base_sum - nhi), t.rep_lo, nhi, t.base_sum, t.tr)))
                return 0;
            }
          }
        } else {
          const PatTrace *exit_tr = NULL;
          if (!trace_push(ctx, t.tr, PAT_TR_REP, t.rep_hi, &exit_tr))
            return 0;
          if (!vm_add_thread(ctx, t.pc + 1u, front_start, pos, gen, whole_only, exit_tr, &active, &matched_here, &best_start, &best_end))
            return 0;
          if (matched_here) {
            has_match = 1;
            break;
          }
          {
            uint64_t stay_hi = (!rep.unbounded && t.rep_hi == rep.hi) ? (t.rep_hi - 1u) : t.rep_hi;
            if (t.rep_lo <= stay_hi) {
              if (!tbuf_push(ctx->m, &active, make_thread(t.pc, (size_t)(t.base_sum - stay_hi), t.rep_lo, stay_hi, t.base_sum, t.tr)))
                return 0;
            }
          }
        }
      } else {
        if (!vm_add_thread(ctx, t.pc, t.start, pos, gen, whole_only, t.tr, &active, &matched_here, &best_start, &best_end))
          return 0;
        if (matched_here) {
          has_match = 1;
          break;
        }
      }
    }
    if (!matched_here) {
      int spawn = (mode == PAT_MODE_FIND) ? !has_match : (pos == from_pos);
      if (spawn) {
        if (!vm_add_thread(ctx, prog->main_start, pos, pos, gen, whole_only, NULL, &active, &matched_here, &best_start, &best_end))
          return 0;
        if (matched_here)
          has_match = 1;
      }
    }
    if (has_limit && pos == stop_pos)
      break;
    if (active.len == 0u) {
      if (has_match || mode != PAT_MODE_FIND)
        break;
    }
    if (pos == ctx->cp_len)
      break;
    {
      uint32_t cp = ctx->cps[pos];
      next_raw.len = 0u;
      for (i = 0u; i < active.len; i++) {
        PatThread t = active.items[i];
        PatInst ins = prog->insts[t.pc];
        if (!pat_spend(ctx->m, 1u))
          return 0;
        if (ins.op == PAT_INST_REP_CS) {
          PatRep rep = prog->reps[ins.arg];
          if (charset_has(&prog->charsets[rep.cs_id], cp)) {
            uint64_t nlo = t.rep_lo + 1u;
            uint64_t nhi = t.rep_hi + 1u;
            uint64_t nsum = t.base_sum + 1u;
            if (!ctx->trace_on && next_raw.len > 0u) {
              PatThread *prev = &next_raw.items[next_raw.len - 1u];
              if (prev->pc == t.pc && prev->rep_lo > 0u && prev->base_sum == nsum && nhi + 1u == prev->rep_lo) {
                prev->rep_lo = nlo;
                continue;
              }
            }
            if (!tbuf_push(ctx->m, &next_raw, make_thread(t.pc, (size_t)(nsum - nhi), nlo, nhi, nsum, t.tr)))
              return 0;
          }
        } else if (pat_inst_matches_cp(prog, ins, cp)) {
          if (!tbuf_push(ctx->m, &next_raw, make_thread(t.pc + 1u, t.start, 0u, 0u, 0u, t.tr)))
            return 0;
        }
      }
      {
        ThreadBuf tmp = raw;
        raw = next_raw;
        next_raw = tmp;
      }
    }
  }
  *matched = has_match;
  if (out_start != NULL)
    *out_start = best_start;
  if (out_end != NULL)
    *out_end = best_end;
  return 1;
}

int pat_run_whole(PatCtx *ctx, int *matched) {
  return pat_vm_run(ctx, PAT_MODE_WHOLE, 0u, 0, 0u, matched, NULL, NULL);
}

int pat_run_prefix(PatCtx *ctx, int *matched, size_t *end) {
  return pat_vm_run(ctx, PAT_MODE_PREFIX, 0u, 0, 0u, matched, NULL, end);
}

int pat_run_find_from(PatCtx *ctx, size_t from_pos, int *matched, size_t *start, size_t *end) {
  if (from_pos > ctx->cp_len) {
    *matched = 0;
    return 1;
  }
  return pat_vm_run(ctx, PAT_MODE_FIND, from_pos, 0, 0u, matched, start, end);
}

/* ---- Layer V value builder (U5c) ---- */

typedef struct {
  uint32_t kind;
  uint64_t n;
} PatEvent;

typedef struct {
  const Value **items;
  size_t len;
  size_t cap;
} PatValBuf;

typedef struct {
  PatCtx *ctx;
  Machine *m;
  const PatEvent *evs;
  size_t ev_len;
  size_t ev_idx;
  size_t pos;
  int stuck;
} PatValBuilder;

static void pvbuf_init(PatValBuf *b) {
  b->items = NULL;
  b->len = 0u;
  b->cap = 0u;
}

static int pvbuf_push(Machine *m, PatValBuf *b, const Value *v) {
  if (b->len == b->cap) {
    size_t cap = b->cap == 0u ? 8u : b->cap * 2u;
    const Value **grown;
    if (cap < b->cap)
      return pat_oom(m);
    grown = pat_alloc_array(m, cap, sizeof *grown);
    if (grown == NULL)
      return 0;
    if (b->len > 0u)
      memcpy(grown, b->items, b->len * sizeof *grown);
    b->items = grown;
    b->cap = cap;
  }
  b->items[b->len++] = v;
  return 1;
}

static const Value *pat_slice_text(PatCtx *ctx, size_t p0, size_t p1) {
  size_t b0 = ctx->byte_off[p0];
  size_t b1 = ctx->byte_off[p1];
  size_t blen = b1 - b0;
  return val_text(ctx->m, blen == 0u ? NULL : ctx->text->bytes + b0, blen);
}

static int pat_build_repeat_list(Machine *m, const Value *elem, uint64_t count, const Value **out) {
  const Value *acc = val_make(m, OP_NIL, 0u, 0u, NULL, NULL, NULL);
  uint64_t k;
  if (acc == NULL)
    return 0;
  for (k = 0u; k < count; k++) {
    if (!pat_spend(m, 1u))
      return 0;
    acc = val_make(m, OP_CONS, 0u, 2u, elem, acc, NULL);
    if (acc == NULL)
      return 0;
  }
  *out = acc;
  return 1;
}

static int pat_build_val_list(Machine *m, const PatValBuf *elems, const Value **out) {
  const Value *acc = val_make(m, OP_NIL, 0u, 0u, NULL, NULL, NULL);
  size_t k;
  if (acc == NULL)
    return 0;
  for (k = elems->len; k > 0u; k--) {
    if (!pat_spend(m, 1u))
      return 0;
    acc = val_make(m, OP_CONS, 0u, 2u, elems->items[k - 1u], acc, NULL);
    if (acc == NULL)
      return 0;
  }
  *out = acc;
  return 1;
}

static int pat_repeat_params(const Value *v, uint64_t *lo, uint64_t *hi, int *unbounded, int *fewest, const Value **body) {
  switch ((int)v->op) {
  case OP_PAT_ZERO_OR_MORE:
  case OP_PAT_ZERO_OR_MORE_FEWEST:
    *lo = 0u;
    *hi = 0u;
    *unbounded = 1;
    *fewest = v->op == OP_PAT_ZERO_OR_MORE_FEWEST;
    *body = v->args[0];
    return 1;
  case OP_PAT_ONE_OR_MORE:
  case OP_PAT_ONE_OR_MORE_FEWEST:
    *lo = 1u;
    *hi = 0u;
    *unbounded = 1;
    *fewest = v->op == OP_PAT_ONE_OR_MORE_FEWEST;
    *body = v->args[0];
    return 1;
  case OP_PAT_EXACTLY:
    *lo = v->args[0]->nat;
    *hi = v->args[0]->nat;
    *unbounded = 0;
    *fewest = 0;
    *body = v->args[1];
    return 1;
  case OP_PAT_AT_LEAST:
  case OP_PAT_AT_LEAST_FEWEST:
    *lo = v->args[0]->nat;
    *hi = 0u;
    *unbounded = 1;
    *fewest = v->op == OP_PAT_AT_LEAST_FEWEST;
    *body = v->args[1];
    return 1;
  case OP_PAT_BETWEEN:
  case OP_PAT_BETWEEN_FEWEST:
    *lo = v->args[0]->nat;
    *hi = v->args[1]->nat;
    *unbounded = 0;
    *fewest = v->op == OP_PAT_BETWEEN_FEWEST;
    *body = v->args[2];
    return 1;
  default:
    return 0;
  }
}

/* Returns 1 iff compile_node emits 0 instructions for V, 0 if >= 1, -1 on error. */
static int pat_code_empty(Machine *m, const Value *v) {
  int r;
  if (!pat_enter(m))
    return -1;
  switch ((int)v->op) {
  case OP_PAT_EMPTY:
  case OP_PAT_PURE:
    r = 1;
    break;
  case OP_PAT_LITERAL:
    r = v->args[0]->byte_len == 0u ? 1 : 0;
    break;
  case OP_PAT_THEN:
  case OP_PAT_THEN_SKIP:
  case OP_PAT_SKIP_THEN:
    r = pat_code_empty(m, v->args[0]);
    if (r == 1)
      r = pat_code_empty(m, v->args[1]);
    break;
  case OP_PAT_IGNORE_CASE:
  case OP_PAT_MATCHED:
  case OP_PAT_SPAN:
    r = pat_code_empty(m, v->args[0]);
    break;
  case OP_PAT_MAP:
    r = pat_code_empty(m, v->args[1]);
    break;
  case OP_PAT_ZERO_OR_MORE:
  case OP_PAT_ZERO_OR_MORE_FEWEST:
  case OP_PAT_ONE_OR_MORE:
  case OP_PAT_ONE_OR_MORE_FEWEST:
  case OP_PAT_EXACTLY:
  case OP_PAT_AT_LEAST:
  case OP_PAT_AT_LEAST_FEWEST:
  case OP_PAT_BETWEEN:
  case OP_PAT_BETWEEN_FEWEST: {
    uint64_t lo = 0u;
    uint64_t hi = 0u;
    int unbounded = 0;
    int fewest = 0;
    const Value *body = NULL;
    PatCharset cs;
    pat_repeat_params(v, &lo, &hi, &unbounded, &fewest, &body);
    if (!unbounded && lo > hi) {
      r = 0;
    } else if (!unbounded && hi == 0u) {
      r = 1;
    } else {
      int is_cs = pat_as_charset(m, body, 0, &cs);
      if (is_cs < 0)
        r = -1;
      else if (is_cs == 1)
        r = 0;
      else
        r = pat_code_empty(m, body);
    }
    break;
  }
  default:
    r = 0;
    break;
  }
  m->depth--;
  return r;
}

static int pat_take_event(PatValBuilder *b, PatTrKind want, uint64_t *out_n) {
  PatEvent ev;
  if (b->ev_idx >= b->ev_len)
    return pat_internal(b->m, "trace underflow in value builder");
  ev = b->evs[b->ev_idx++];
  if (ev.kind != (uint32_t)want)
    return pat_internal(b->m, "trace event kind mismatch in value builder");
  *out_n = ev.n;
  return 1;
}

static int pat_build(PatValBuilder *b, const Value *v, int skip, const Value **out);

static int pat_build_repeat(PatValBuilder *b, const Value *v, int skip, const Value **out) {
  uint64_t lo = 0u;
  uint64_t hi = 0u;
  int unbounded = 0;
  int fewest = 0;
  const Value *body = NULL;
  PatCharset cs;
  int is_cs;
  int is_empty;
  PatValBuf elems;
  uint64_t i;
  uint64_t enter_arm;
  pat_repeat_params(v, &lo, &hi, &unbounded, &fewest, &body);
  if (!unbounded && lo > hi)
    return pat_internal(b->m, "impossible repeat range in value builder");
  if (!unbounded && hi == 0u) {
    if (!skip) {
      *out = val_make(b->m, OP_NIL, 0u, 0u, NULL, NULL, NULL);
      return *out != NULL;
    }
    return 1;
  }
  is_cs = pat_as_charset(b->m, body, 0, &cs);
  if (is_cs < 0)
    return 0;
  if (is_cs == 1) {
    uint64_t count = 0u;
    if (!pat_take_event(b, PAT_TR_REP, &count))
      return 0;
    if (count > (uint64_t)(b->ctx->cp_len - b->pos))
      return pat_internal(b->m, "repeat count exceeds input in value builder");
    b->pos += (size_t)count;
    if (!skip) {
      const Value *u = count > 0u ? val_make(b->m, OP_UNIT_VAL, 0u, 0u, NULL, NULL, NULL) : NULL;
      if (count > 0u && u == NULL)
        return 0;
      return pat_build_repeat_list(b->m, u, count, out);
    }
    return 1;
  }
  is_empty = pat_code_empty(b->m, body);
  if (is_empty < 0)
    return 0;
  if (is_empty == 1) {
    uint64_t count = (!unbounded && !fewest) ? hi : lo;
    if (skip)
      return 1;
    if (count == 0u) {
      *out = val_make(b->m, OP_NIL, 0u, 0u, NULL, NULL, NULL);
      return *out != NULL;
    }
    {
      const Value *elem = NULL;
      if (!pat_build(b, body, 0, &elem))
        return 0;
      if (b->stuck)
        return 1;
      return pat_build_repeat_list(b->m, elem, count, out);
    }
  }
  pvbuf_init(&elems);
  for (i = 0u; i < lo; i++) {
    const Value *elem = NULL;
    if (!pat_build(b, body, skip, &elem))
      return 0;
    if (b->stuck)
      return 1;
    if (!skip && !pvbuf_push(b->m, &elems, elem))
      return 0;
  }
  enter_arm = fewest ? 1u : 0u;
  if (unbounded) {
    for (;;) {
      uint64_t arm = 0u;
      const Value *elem = NULL;
      if (!pat_take_event(b, PAT_TR_ARM, &arm))
        return 0;
      if (arm == 1u - enter_arm)
        break;
      if (arm != enter_arm)
        return pat_internal(b->m, "invalid split arm in repeat value builder");
      if (!pat_build(b, body, skip, &elem))
        return 0;
      if (b->stuck)
        return 1;
      if (!skip && !pvbuf_push(b->m, &elems, elem))
        return 0;
    }
  } else {
    uint64_t extra = hi - lo;
    for (i = 0u; i < extra; i++) {
      uint64_t arm = 0u;
      const Value *elem = NULL;
      if (!pat_take_event(b, PAT_TR_ARM, &arm))
        return 0;
      if (arm == 1u - enter_arm)
        break;
      if (arm != enter_arm)
        return pat_internal(b->m, "invalid split arm in bounded repeat value builder");
      if (!pat_build(b, body, skip, &elem))
        return 0;
      if (b->stuck)
        return 1;
      if (!skip && !pvbuf_push(b->m, &elems, elem))
        return 0;
    }
  }
  if (!skip)
    return pat_build_val_list(b->m, &elems, out);
  return 1;
}

static int pat_build(PatValBuilder *b, const Value *v, int skip, const Value **out) {
  int ok = 1;
  if (!pat_enter(b->m))
    return 0;
  if (!pat_spend(b->m, 1u)) {
    b->m->depth--;
    return 0;
  }
  switch ((int)v->op) {
  case OP_PAT_NOTHING:
    ok = pat_internal(b->m, "nothing matched in value builder");
    break;
  case OP_PAT_EMPTY:
  case OP_PAT_TEXT_START:
  case OP_PAT_TEXT_END:
  case OP_PAT_LINE_START:
  case OP_PAT_LINE_END:
  case OP_PAT_WORD_BOUNDARY:
  case OP_PAT_NOT_WORD_BOUNDARY:
  case OP_PAT_AHEAD:
  case OP_PAT_NOT_AHEAD:
  case OP_PAT_BEHIND:
  case OP_PAT_NOT_BEHIND:
    if (!skip) {
      *out = val_make(b->m, OP_UNIT_VAL, 0u, 0u, NULL, NULL, NULL);
      ok = *out != NULL;
    }
    break;
  case OP_PAT_PURE:
    if (!skip)
      *out = v->args[0];
    break;
  case OP_PAT_LITERAL: {
    const Value *s = v->args[0];
    size_t bp = 0u;
    size_t cps = 0u;
    if (!pat_spend_bytes(b->m, s->byte_len)) {
      ok = 0;
      break;
    }
    while (bp < s->byte_len) {
      uint32_t cp = 0u;
      size_t w = utf8_step(s->bytes, s->byte_len, bp, &cp);
      if (w == 0u) {
        ok = pat_internal(b->m, "invalid UTF-8 in a literal Text");
        break;
      }
      cps++;
      bp += w;
    }
    if (ok) {
      b->pos += cps;
      if (!skip) {
        *out = val_make(b->m, OP_UNIT_VAL, 0u, 0u, NULL, NULL, NULL);
        ok = *out != NULL;
      }
    }
    break;
  }
  case OP_PAT_ANY_CHAR:
  case OP_PAT_NOT_NEWLINE:
  case OP_PAT_DIGIT:
  case OP_PAT_LETTER:
  case OP_PAT_WHITESPACE:
  case OP_PAT_WORD_CHAR:
  case OP_PAT_ONE_OF:
  case OP_PAT_IN_RANGE:
  case OP_PAT_ANY_CHAR_EXCEPT:
    b->pos += 1u;
    if (!skip) {
      *out = val_make(b->m, OP_UNIT_VAL, 0u, 0u, NULL, NULL, NULL);
      ok = *out != NULL;
    }
    break;
  case OP_PAT_THEN: {
    const Value *va = NULL;
    const Value *vb = NULL;
    ok = pat_build(b, v->args[0], skip, &va);
    if (ok && !b->stuck)
      ok = pat_build(b, v->args[1], skip, &vb);
    if (ok && !b->stuck && !skip) {
      *out = val_make(b->m, OP_PAIR, 0u, 2u, va, vb, NULL);
      ok = *out != NULL;
    }
    break;
  }
  case OP_PAT_THEN_SKIP: {
    const Value *va = NULL;
    const Value *vb = NULL;
    ok = pat_build(b, v->args[0], skip, &va);
    if (ok && !b->stuck)
      ok = pat_build(b, v->args[1], 1, &vb);
    if (ok && !b->stuck && !skip)
      *out = va;
    break;
  }
  case OP_PAT_SKIP_THEN: {
    const Value *va = NULL;
    const Value *vb = NULL;
    ok = pat_build(b, v->args[0], 1, &va);
    if (ok && !b->stuck)
      ok = pat_build(b, v->args[1], skip, &vb);
    if (ok && !b->stuck && !skip)
      *out = vb;
    break;
  }
  case OP_PAT_OR: {
    uint64_t arm = 0u;
    ok = pat_take_event(b, PAT_TR_ARM, &arm);
    if (ok) {
      if (arm == 0u)
        ok = pat_build(b, v->args[0], skip, out);
      else if (arm == 1u)
        ok = pat_build(b, v->args[1], skip, out);
      else
        ok = pat_internal(b->m, "invalid or arm in value builder");
    }
    break;
  }
  case OP_PAT_OPTIONAL:
  case OP_PAT_OPTIONAL_FEWEST: {
    uint64_t arm = 0u;
    uint64_t enter_arm = v->op == OP_PAT_OPTIONAL_FEWEST ? 1u : 0u;
    ok = pat_take_event(b, PAT_TR_ARM, &arm);
    if (ok) {
      if (arm == enter_arm) {
        const Value *vb = NULL;
        ok = pat_build(b, v->args[0], skip, &vb);
        if (ok && !b->stuck && !skip) {
          *out = val_make(b->m, OP_SOME, 0u, 1u, vb, NULL, NULL);
          ok = *out != NULL;
        }
      } else if (arm == 1u - enter_arm) {
        if (!skip) {
          *out = val_make(b->m, OP_NONE, 0u, 0u, NULL, NULL, NULL);
          ok = *out != NULL;
        }
      } else {
        ok = pat_internal(b->m, "invalid optional arm in value builder");
      }
    }
    break;
  }
  case OP_PAT_ZERO_OR_MORE:
  case OP_PAT_ZERO_OR_MORE_FEWEST:
  case OP_PAT_ONE_OR_MORE:
  case OP_PAT_ONE_OR_MORE_FEWEST:
  case OP_PAT_EXACTLY:
  case OP_PAT_AT_LEAST:
  case OP_PAT_AT_LEAST_FEWEST:
  case OP_PAT_BETWEEN:
  case OP_PAT_BETWEEN_FEWEST:
    ok = pat_build_repeat(b, v, skip, out);
    break;
  case OP_PAT_IGNORE_CASE:
    ok = pat_build(b, v->args[0], skip, out);
    break;
  case OP_PAT_MAP: {
    const Value *vp = NULL;
    ok = pat_build(b, v->args[1], skip, &vp);
    if (ok && !b->stuck && !skip) {
      const Value *res = apply_value(b->m, v->args[0], vp);
      if (res == NULL) {
        ok = 0;
      } else if (val_is_neutral(res)) {
        b->stuck = 1;
      } else {
        *out = res;
      }
    }
    break;
  }
  case OP_PAT_MATCHED: {
    size_t p0 = b->pos;
    const Value *ignored = NULL;
    ok = pat_build(b, v->args[0], 1, &ignored);
    if (ok && !b->stuck) {
      size_t p1 = b->pos;
      if (p1 < p0 || p1 > b->ctx->cp_len) {
        ok = pat_internal(b->m, "matched span out of range in value builder");
      } else if (!skip) {
        *out = pat_slice_text(b->ctx, p0, p1);
        ok = *out != NULL;
      }
    }
    break;
  }
  case OP_PAT_SPAN: {
    size_t p0 = b->pos;
    const Value *ignored = NULL;
    ok = pat_build(b, v->args[0], 1, &ignored);
    if (ok && !b->stuck) {
      size_t p1 = b->pos;
      if (p1 < p0 || p1 > b->ctx->cp_len) {
        ok = pat_internal(b->m, "span out of range in value builder");
      } else if (!skip) {
        *out = val_make(b->m, OP_PAIR, 0u, 2u, val_nat(b->m, (uint64_t)p0), val_nat(b->m, (uint64_t)p1), NULL);
        ok = *out != NULL;
      }
    }
    break;
  }
  default:
    ok = pat_internal(b->m, "an unknown Pattern constructor in value builder");
    break;
  }
  b->m->depth--;
  return ok;
}

static const Value *pat_try_static_value(PatCtx *ctx, size_t start, size_t end, int *handled) {
  const Value *top = ctx->pat;
  *handled = 0;
  while (top->op == OP_PAT_IGNORE_CASE)
    top = top->args[0];
  switch ((int)top->op) {
  case OP_PAT_MATCHED:
    *handled = 1;
    return pat_slice_text(ctx, start, end);
  case OP_PAT_SPAN:
    *handled = 1;
    return val_make(ctx->m, OP_PAIR, 0u, 2u, val_nat(ctx->m, (uint64_t)start), val_nat(ctx->m, (uint64_t)end), NULL);
  case OP_PAT_PURE:
    *handled = 1;
    return top->args[0];
  case OP_PAT_NOTHING:
  case OP_PAT_EMPTY:
  case OP_PAT_LITERAL:
  case OP_PAT_ANY_CHAR:
  case OP_PAT_NOT_NEWLINE:
  case OP_PAT_DIGIT:
  case OP_PAT_LETTER:
  case OP_PAT_WHITESPACE:
  case OP_PAT_WORD_CHAR:
  case OP_PAT_ONE_OF:
  case OP_PAT_IN_RANGE:
  case OP_PAT_ANY_CHAR_EXCEPT:
  case OP_PAT_TEXT_START:
  case OP_PAT_TEXT_END:
  case OP_PAT_LINE_START:
  case OP_PAT_LINE_END:
  case OP_PAT_WORD_BOUNDARY:
  case OP_PAT_NOT_WORD_BOUNDARY:
  case OP_PAT_AHEAD:
  case OP_PAT_NOT_AHEAD:
  case OP_PAT_BEHIND:
  case OP_PAT_NOT_BEHIND:
    *handled = 1;
    return val_make(ctx->m, OP_UNIT_VAL, 0u, 0u, NULL, NULL, NULL);
  default:
    return NULL;
  }
}

const Value *pat_match_value(PatCtx *ctx, int whole, size_t start, size_t end, int *stuck) {
  int handled = 0;
  const Value *sval;
  int hit = 0;
  size_t got_start = 0u;
  size_t got_end = 0u;
  size_t ev_len = 0u;
  const PatTrace *p;
  PatEvent *evs = NULL;
  PatValBuilder vb;
  const Value *val = NULL;
  *stuck = 0;
  sval = pat_try_static_value(ctx, start, end, &handled);
  if (handled)
    return sval;
  if (ctx->dfs_tr == NULL) {
    ctx->dfs_tr = pat_alloc_array(ctx->m, (size_t)ctx->prog->inst_count * 3u + 4u, sizeof *ctx->dfs_tr);
    if (ctx->dfs_tr == NULL)
      return NULL;
  }
  ctx->trace_on = 1;
  ctx->best_tr = NULL;
  if (!pat_vm_run(ctx, whole ? PAT_MODE_WHOLE : PAT_MODE_PREFIX, start, 1, end, &hit, &got_start, &got_end)) {
    ctx->trace_on = 0;
    return NULL;
  }
  ctx->trace_on = 0;
  if (!hit || got_start != start || got_end != end) {
    pat_internal(ctx->m, "trace pass did not reproduce selected match");
    return NULL;
  }
  for (p = ctx->best_tr; p != NULL; p = p->prev)
    ev_len++;
  if (ev_len > 0u) {
    size_t idx = ev_len;
    evs = pat_alloc_array(ctx->m, ev_len, sizeof *evs);
    if (evs == NULL)
      return NULL;
    for (p = ctx->best_tr; p != NULL; p = p->prev) {
      idx--;
      evs[idx].kind = p->kind;
      evs[idx].n = p->n;
    }
  }
  vb.ctx = ctx;
  vb.m = ctx->m;
  vb.evs = evs;
  vb.ev_len = ev_len;
  vb.ev_idx = 0u;
  vb.pos = start;
  vb.stuck = 0;
  if (!pat_build(&vb, ctx->pat, 0, &val))
    return NULL;
  if (vb.stuck) {
    *stuck = 1;
    return NULL;
  }
  if (vb.ev_idx != vb.ev_len || vb.pos != end) {
    pat_internal(ctx->m, "trace mismatch in value builder");
    return NULL;
  }
  return val;
}
