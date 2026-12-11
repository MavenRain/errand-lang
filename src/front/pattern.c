/* S4 B4 pattern compiler and Pike VM (layers L, C, P; Q-S4-8 to Q-S4-19). */
#include "front/pattern.h"

#include <limits.h>
#include <string.h>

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

static int pat_hook_spend(void *ctx, uint64_t steps) {
  return pat_spend((Machine *)ctx, steps);
}

static void *pat_hook_alloc(void *ctx, size_t size) {
  return arena_alloc(((Machine *)ctx)->arena, size);
}

static uint64_t pat_hook_fuel(void *ctx) {
  return ((Machine *)ctx)->fuel;
}

static void pat_hook_oom(void *ctx) {
  (void)pat_oom((Machine *)ctx);
}

static void pat_hook_internal(void *ctx, const char *what) {
  (void)pat_internal((Machine *)ctx, what);
}

static PatCoreHooks pat_hooks_of(Machine *m) {
  PatCoreHooks h;
  h.ctx = m;
  h.spend = pat_hook_spend;
  h.alloc = pat_hook_alloc;
  h.fuel = pat_hook_fuel;
  h.oom = pat_hook_oom;
  h.internal = pat_hook_internal;
  return h;
}

static PatBuiltinClass pat_builtin_class(Op op) {
  switch ((int)op) {
  case OP_PAT_ANY_CHAR:
    return PAT_CLS_ANY_CHAR;
  case OP_PAT_NOT_NEWLINE:
    return PAT_CLS_NOT_NEWLINE;
  case OP_PAT_DIGIT:
    return PAT_CLS_DIGIT;
  case OP_PAT_LETTER:
    return PAT_CLS_LETTER;
  case OP_PAT_WHITESPACE:
    return PAT_CLS_WHITESPACE;
  default:
    return PAT_CLS_WORD_CHAR;
  }
}

/* Recognizes character-set patterns so anyCharExcept (and char sets) compile
   to 1 PAT_INST_CHARSET instruction. Returns 1 if charset, 0 if not, -1 on
   error (diagnostic set). FOLD > 0 applies ASCII case closure at positive
   leaves before any complement (Q-S4-22 (a)). */
static int pat_as_charset(Machine *m, const Value *v, int fold, PatCharset *out) {
  PatCoreHooks h = pat_hooks_of(m);
  int r;
  if (!pat_enter(m))
    return -1;
  switch ((int)v->op) {
  case OP_PAT_NOTHING:
    pat_core_charset_zero(out);
    m->depth--;
    return 1;
  case OP_PAT_ANY_CHAR:
  case OP_PAT_NOT_NEWLINE:
  case OP_PAT_DIGIT:
  case OP_PAT_LETTER:
  case OP_PAT_WHITESPACE:
  case OP_PAT_WORD_CHAR:
    pat_core_charset_builtin(pat_builtin_class(v->op), out);
    m->depth--;
    return 1;
  case OP_PAT_ONE_OF:
    r = pat_core_charset_from_one_of(&h, v->args[0]->bytes, v->args[0]->byte_len, out) ? 1 : -1;
    if (r == 1 && fold > 0)
      pat_core_charset_fold_ascii(out);
    m->depth--;
    return r;
  case OP_PAT_IN_RANGE:
    r = pat_core_charset_from_in_range(&h, v->args[0]->bytes, v->args[0]->byte_len, v->args[1]->bytes, v->args[1]->byte_len, out) ? 1 : -1;
    if (r == 1 && fold > 0)
      pat_core_charset_fold_ascii(out);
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
    pat_core_charset_zero(out);
    if (cp < 128u) {
      pat_core_charset_set_ascii(out, cp);
      if (fold > 0)
        pat_core_charset_fold_ascii(out);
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
    r = pat_core_charset_or(&h, &ca, &cb, out) ? 1 : -1;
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
    pat_core_charset_not(&inner, out);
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

typedef struct {
  Machine *m;
  PatCoreBuilder core;
} PatBuilder;

static int compile_node(PatBuilder *b, PatInstBuf *dst, const Value *v, int rev);

static int compile_look(PatBuilder *b, const Value *sub_pat, int is_ahead, uint32_t *out_id) {
  PatInstBuf sub;
  pat_core_inst_buf_init(&sub);
  if (!compile_node(b, &sub, sub_pat, is_ahead ? 1 : 0))
    return 0;
  return pat_core_finish_look(&b->core, &sub, is_ahead, out_id);
}

static int compile_repeat(PatBuilder *b, PatInstBuf *dst, uint64_t lo, uint64_t hi, int unbounded, int fewest, const Value *body, int rev) {
  PatInstBuf sub;
  if (!unbounded && lo > hi) {
    PatInst ins;
    ins.op = PAT_INST_FAIL;
    ins.out1 = 0u;
    ins.out2 = 0u;
    ins.arg = 0u;
    return pat_core_inst_emit(&b->core.hooks, dst, ins, NULL);
  }
  if (!unbounded && hi == 0u)
    return 1;
  {
    PatCharset cs;
    int is_cs = pat_as_charset(b->m, body, b->core.fold, &cs);
    if (is_cs < 0)
      return 0;
    if (is_cs == 1)
      return pat_core_emit_repeat_cs(&b->core, dst, &cs, lo, hi, unbounded, fewest);
  }
  pat_core_inst_buf_init(&sub);
  if (!compile_node(b, &sub, body, rev))
    return 0;
  return pat_core_emit_repeat_sub(&b->core, dst, &sub, lo, hi, unbounded, fewest);
}

static int compile_node(PatBuilder *b, PatInstBuf *dst, const Value *v, int rev) {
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
    ok = pat_core_inst_emit(&b->core.hooks, dst, ins, NULL);
    break;
  }
  case OP_PAT_EMPTY:
  case OP_PAT_PURE:
    ok = 1;
    break;
  case OP_PAT_LITERAL:
    ok = pat_core_emit_literal_bytes(&b->core, dst, v->args[0]->bytes, v->args[0]->byte_len, rev);
    break;
  case OP_PAT_ANY_CHAR:
  case OP_PAT_NOT_NEWLINE:
  case OP_PAT_DIGIT:
  case OP_PAT_LETTER:
  case OP_PAT_WHITESPACE:
  case OP_PAT_WORD_CHAR: {
    PatCharset cs;
    pat_core_charset_builtin(pat_builtin_class(v->op), &cs);
    ok = pat_core_emit_charset(&b->core, dst, &cs);
    break;
  }
  case OP_PAT_ONE_OF: {
    PatCharset cs;
    ok = pat_core_charset_from_one_of(&b->core.hooks, v->args[0]->bytes, v->args[0]->byte_len, &cs);
    if (ok && b->core.fold > 0)
      pat_core_charset_fold_ascii(&cs);
    if (ok)
      ok = pat_core_emit_charset(&b->core, dst, &cs);
    break;
  }
  case OP_PAT_IN_RANGE: {
    PatCharset cs;
    ok = pat_core_charset_from_in_range(&b->core.hooks, v->args[0]->bytes, v->args[0]->byte_len, v->args[1]->bytes, v->args[1]->byte_len, &cs);
    if (ok && b->core.fold > 0)
      pat_core_charset_fold_ascii(&cs);
    if (ok)
      ok = pat_core_emit_charset(&b->core, dst, &cs);
    break;
  }
  case OP_PAT_ANY_CHAR_EXCEPT: {
    PatCharset cs;
    int is_cs = pat_as_charset(b->m, v->args[0], b->core.fold, &cs);
    if (is_cs < 0) {
      ok = 0;
    } else if (is_cs == 1) {
      PatCharset comp;
      pat_core_charset_not(&cs, &comp);
      ok = pat_core_emit_charset(&b->core, dst, &comp);
    } else {
      /* General derived meaning: notAhead p then anyChar (reversed when rev=1). */
      uint32_t id = 0u;
      PatCharset any;
      pat_core_charset_any(&any);
      if (!compile_look(b, v->args[0], 1, &id)) {
        ok = 0;
      } else if (!rev) {
        ok = pat_core_emit_test(&b->core, dst, PAT_TEST_LOOK_NEG, id) && pat_core_emit_charset(&b->core, dst, &any);
      } else {
        ok = pat_core_emit_charset(&b->core, dst, &any) && pat_core_emit_test(&b->core, dst, PAT_TEST_LOOK_NEG, id);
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
    ok = pat_core_inst_emit(&b->core.hooks, dst, ins, &s_pc);
    if (ok) {
      l1 = dst->len;
      ok = compile_node(b, dst, v->args[0], rev);
    }
    if (ok) {
      ins.op = PAT_INST_JMP;
      ins.out1 = 0u;
      ok = pat_core_inst_emit(&b->core.hooks, dst, ins, &j_pc);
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
    ok = pat_core_inst_emit(&b->core.hooks, dst, ins, &s_pc);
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
    ok = pat_core_emit_test(&b->core, dst, PAT_TEST_TEXT_START, 0u);
    break;
  case OP_PAT_TEXT_END:
    ok = pat_core_emit_test(&b->core, dst, PAT_TEST_TEXT_END, 0u);
    break;
  case OP_PAT_LINE_START:
    ok = pat_core_emit_test(&b->core, dst, PAT_TEST_LINE_START, 0u);
    break;
  case OP_PAT_LINE_END:
    ok = pat_core_emit_test(&b->core, dst, PAT_TEST_LINE_END, 0u);
    break;
  case OP_PAT_WORD_BOUNDARY:
    ok = pat_core_emit_test(&b->core, dst, PAT_TEST_WORD_BOUNDARY, 0u);
    break;
  case OP_PAT_NOT_WORD_BOUNDARY:
    ok = pat_core_emit_test(&b->core, dst, PAT_TEST_NOT_WORD_BOUNDARY, 0u);
    break;
  case OP_PAT_AHEAD:
  case OP_PAT_NOT_AHEAD: {
    uint32_t id = 0u;
    ok = compile_look(b, v->args[0], 1, &id) &&
         pat_core_emit_test(&b->core, dst, v->op == OP_PAT_AHEAD ? PAT_TEST_LOOK_POS : PAT_TEST_LOOK_NEG, id);
    break;
  }
  case OP_PAT_BEHIND:
  case OP_PAT_NOT_BEHIND: {
    uint32_t id = 0u;
    ok = compile_look(b, v->args[0], 0, &id) &&
         pat_core_emit_test(&b->core, dst, v->op == OP_PAT_BEHIND ? PAT_TEST_LOOK_POS : PAT_TEST_LOOK_NEG, id);
    break;
  }
  case OP_PAT_IGNORE_CASE:
    b->core.fold++;
    ok = compile_node(b, dst, v->args[0], rev);
    b->core.fold--;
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
  PatCoreHooks h = pat_hooks_of(m);
  PatInstBuf main_buf;
  const PatProg *prog;
  if (pat->pat_prog != NULL)
    return (const PatProg *)pat->pat_prog;
  b.m = m;
  pat_core_builder_init(&b.core, &h);
  pat_core_inst_buf_init(&main_buf);
  if (!compile_node(&b, &main_buf, pat, 0))
    return NULL;
  prog = pat_core_finish_prog(&b.core, &main_buf);
  if (prog == NULL)
    return NULL;
  if (m->reclaim_mark == NULL || arena_after_mark(m->arena, m->reclaim_mark, pat)) {
    if (m->fold_gc != NULL) {
      PatLog *node = arena_alloc(m->arena, sizeof *node);
      if (node != NULL) {
        node->pat = pat;
        node->next = m->pat_log;
        m->pat_log = node;
        ((Value *)pat)->pat_prog = prog;
      }
    } else {
      ((Value *)pat)->pat_prog = prog;
    }
  }
  return prog;
}

int pat_ctx_init(PatCtx *ctx, Machine *m, const Value *pat, const Value *text) {
  const PatProg *prog;
  PatCoreHooks h = pat_hooks_of(m);
  memset(ctx, 0, sizeof *ctx);
  ctx->m = m;
  ctx->pat = pat;
  ctx->text = text;
  prog = pat_compile(m, pat);
  if (prog == NULL)
    return 0;
  if (!pat_core_ctx_init(&ctx->core, &h, prog, text->bytes, text->byte_len))
    return 0;
  ctx->cps = ctx->core.cps;
  ctx->byte_off = ctx->core.byte_off;
  ctx->cp_len = ctx->core.cp_len;
  return 1;
}

int pat_run_whole(PatCtx *ctx, int *matched) {
  return pat_core_run_whole(&ctx->core, matched);
}

int pat_run_prefix(PatCtx *ctx, int *matched, size_t *end) {
  return pat_core_run_prefix(&ctx->core, matched, end);
}

int pat_run_find_from(PatCtx *ctx, size_t from_pos, int *matched, size_t *start, size_t *end) {
  return pat_core_run_find_from(&ctx->core, from_pos, matched, start, end);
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
  if (!pat_core_run_trace(&ctx->core, whole, start, end, &hit, &got_start, &got_end))
    return NULL;
  if (!hit || got_start != start || got_end != end) {
    pat_internal(ctx->m, "trace pass did not reproduce selected match");
    return NULL;
  }
  for (p = ctx->core.best_tr; p != NULL; p = p->prev)
    ev_len++;
  if (ev_len > 0u) {
    size_t idx = ev_len;
    evs = pat_alloc_array(ctx->m, ev_len, sizeof *evs);
    if (evs == NULL)
      return NULL;
    for (p = ctx->core.best_tr; p != NULL; p = p->prev) {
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
