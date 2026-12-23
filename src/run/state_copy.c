/* Bounded state deep copy for Serve per-step reclaim (S7 U5, SPEC 6.2).
   Two passes copy the next state into R->state_buf while keeping DAG sharing
   and refusing run-time Core terms or states over state_cap. */
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "run/run.h"

typedef struct {
  const void *src;
  void *dst;
} FwdSlot;

typedef struct {
  FwdSlot *slots;
  size_t cap;
  size_t count;
} FwdTable;

typedef struct {
  const void *src;
  void *dst;
  int is_env;
} WorkItem;

typedef struct {
  WorkItem *items;
  size_t cap;
  size_t head;
  size_t tail;
} WorkQueue;

typedef struct {
  RunState *r;
  Arena *arena;
  const ArenaMark *mark;
  int pass;
  size_t need_bytes;
  unsigned char *buf;
  size_t buf_cap;
  size_t buf_used;
  FwdTable fwd;
  WorkQueue work;
} StateCopy;

static int sc_fail_oom(StateCopy *c) {
  if (c->r != NULL)
    run_fail(c->r, CODE_RUN_OOM, 125, "out of memory while copying state");
  return 0;
}

static int sc_fail_state(StateCopy *c) {
  if (c->r != NULL)
    run_fail(c->r, CODE_RUN_STATE, 125, "state is over statecap");
  return 0;
}

static int sc_fail_internal(StateCopy *c, const char *msg) {
  if (c->r != NULL)
    run_fail(c->r, CODE_RUN_INTERNAL, 125, msg);
  return 0;
}

static int align16(size_t n, size_t *out) {
  size_t rounded = (n + 15u) & ~(size_t)15u;
  if (rounded < n)
    return 0;
  *out = rounded;
  return 1;
}

static int ptr_in_range(const void *ptr, const unsigned char *base, size_t len) {
  uintptr_t p;
  uintptr_t lo;
  uintptr_t hi;
  if (ptr == NULL || base == NULL || len == 0u)
    return 0;
  p = (uintptr_t)ptr;
  lo = (uintptr_t)base;
  hi = (uintptr_t)(base + len);
  return p >= lo && p < hi;
}

static int needs_copy_node(const StateCopy *c, const void *ptr) {
  if (ptr == NULL)
    return 0;
  if (arena_after_mark(c->arena, c->mark, ptr))
    return 1;
  if (c->r == NULL)
    return 0;
  return ptr_in_range(ptr, c->r->state_buf, (size_t)c->r->state_cap);
}

static int needs_copy_bytes(const StateCopy *c, const unsigned char *ptr) {
  if (ptr == NULL)
    return 0;
  if (arena_after_mark(c->arena, c->mark, ptr))
    return 1;
  if (c->r == NULL)
    return 0;
  /* Covers state_buf, frame_buf, carry_buf, and world ledger. */
  return ptr_in_range(ptr, (const unsigned char *)c->r->reserve_base, (size_t)c->r->budget);
}

static size_t ptr_hash(const void *ptr) {
  uint64_t x = (uint64_t)(uintptr_t)ptr;
  x ^= x >> 33;
  x *= UINT64_C(0xff51afd7ed558ccd);
  x ^= x >> 33;
  x *= UINT64_C(0xc4ceb9fe1a85ec53);
  x ^= x >> 33;
  return (size_t)x;
}

static int fwd_init(StateCopy *c) {
  size_t cap = 64u;
  FwdSlot *slots = arena_alloc(c->arena, cap * sizeof *slots);
  if (slots == NULL)
    return sc_fail_oom(c);
  c->fwd.slots = slots;
  c->fwd.cap = cap;
  c->fwd.count = 0u;
  return 1;
}

static void fwd_reset(FwdTable *f) {
  memset(f->slots, 0, f->cap * sizeof *f->slots);
  f->count = 0u;
}

static int fwd_grow(StateCopy *c) {
  size_t old_cap = c->fwd.cap;
  size_t new_cap;
  FwdSlot *old_slots = c->fwd.slots;
  FwdSlot *new_slots;
  size_t i;
  if (old_cap > SIZE_MAX / 2u || old_cap * 2u > SIZE_MAX / sizeof *new_slots)
    return sc_fail_oom(c);
  new_cap = old_cap * 2u;
  new_slots = arena_alloc(c->arena, new_cap * sizeof *new_slots);
  if (new_slots == NULL)
    return sc_fail_oom(c);
  for (i = 0u; i < old_cap; i++) {
    if (old_slots[i].src != NULL) {
      size_t idx = ptr_hash(old_slots[i].src) & (new_cap - 1u);
      while (new_slots[idx].src != NULL)
        idx = (idx + 1u) & (new_cap - 1u);
      new_slots[idx] = old_slots[i];
    }
  }
  c->fwd.slots = new_slots;
  c->fwd.cap = new_cap;
  return 1;
}

static void *fwd_find(const FwdTable *f, const void *src) {
  size_t idx = ptr_hash(src) & (f->cap - 1u);
  for (;;) {
    if (f->slots[idx].src == NULL)
      return NULL;
    if (f->slots[idx].src == src)
      return f->slots[idx].dst;
    idx = (idx + 1u) & (f->cap - 1u);
  }
}

static int fwd_put(StateCopy *c, const void *src, void *dst) {
  size_t idx;
  if ((c->fwd.count + 1u) * 2u > c->fwd.cap && !fwd_grow(c))
    return 0;
  idx = ptr_hash(src) & (c->fwd.cap - 1u);
  while (c->fwd.slots[idx].src != NULL)
    idx = (idx + 1u) & (c->fwd.cap - 1u);
  c->fwd.slots[idx].src = src;
  c->fwd.slots[idx].dst = dst;
  c->fwd.count++;
  return 1;
}

static int work_init(StateCopy *c) {
  size_t cap = 64u;
  WorkItem *items = arena_alloc(c->arena, cap * sizeof *items);
  if (items == NULL)
    return sc_fail_oom(c);
  c->work.items = items;
  c->work.cap = cap;
  c->work.head = 0u;
  c->work.tail = 0u;
  return 1;
}

static void work_reset(WorkQueue *q) {
  q->head = 0u;
  q->tail = 0u;
}

static int work_push(StateCopy *c, const void *src, void *dst, int is_env) {
  WorkQueue *q = &c->work;
  if (q->tail == q->cap) {
    size_t live = q->tail - q->head;
    size_t new_cap = q->cap;
    WorkItem *next_items;
    if (live * 2u >= q->cap) {
      if (q->cap > SIZE_MAX / 2u || q->cap * 2u > SIZE_MAX / sizeof *next_items)
        return sc_fail_oom(c);
      new_cap = q->cap * 2u;
    }
    if (new_cap != q->cap) {
      next_items = arena_alloc(c->arena, new_cap * sizeof *next_items);
      if (next_items == NULL)
        return sc_fail_oom(c);
      if (live > 0u)
        memcpy(next_items, q->items + q->head, live * sizeof *next_items);
      q->items = next_items;
      q->cap = new_cap;
    } else if (live > 0u) {
      memmove(q->items, q->items + q->head, live * sizeof *q->items);
    }
    q->head = 0u;
    q->tail = live;
  }
  q->items[q->tail].src = src;
  q->items[q->tail].dst = dst;
  q->items[q->tail].is_env = is_env;
  q->tail++;
  return 1;
}

static void *sc_alloc(StateCopy *c, size_t size) {
  size_t need;
  void *out;
  if (!align16(size, &need)) {
    sc_fail_state(c);
    return NULL;
  }
  if (c->pass == 1) {
    if (c->r != NULL) {
      if (need > (size_t)c->r->state_cap || c->need_bytes > (size_t)c->r->state_cap - need) {
        sc_fail_state(c);
        return NULL;
      }
    } else if (c->need_bytes > SIZE_MAX - need) {
      return NULL;
    }
    c->need_bytes += need;
    out = arena_alloc(c->arena, need);
    if (out == NULL) {
      sc_fail_oom(c);
      return NULL;
    }
    return out;
  }
  if (need > c->buf_cap - c->buf_used) {
    sc_fail_internal(c, "state copy pass mismatch");
    return NULL;
  }
  out = c->buf + c->buf_used;
  c->buf_used += need;
  memset(out, 0, need);
  return out;
}

static int copy_val_ref(StateCopy *c, const Value *src, const Value **out) {
  Value *dst;
  void *hit;
  if (src == NULL) {
    *out = NULL;
    return 1;
  }
  if (!needs_copy_node(c, src)) {
    *out = src;
    return 1;
  }
  hit = fwd_find(&c->fwd, src);
  if (hit != NULL) {
    *out = (const Value *)hit;
    return 1;
  }
  dst = sc_alloc(c, sizeof *dst);
  if (dst == NULL)
    return 0;
  if (!fwd_put(c, src, dst) || !work_push(c, src, dst, 0))
    return 0;
  *out = dst;
  return 1;
}

static int copy_env_ref(StateCopy *c, const Env *src, const Env **out) {
  Env *dst;
  void *hit;
  if (src == NULL) {
    *out = NULL;
    return 1;
  }
  if (!needs_copy_node(c, src)) {
    *out = src;
    return 1;
  }
  hit = fwd_find(&c->fwd, src);
  if (hit != NULL) {
    *out = (const Env *)hit;
    return 1;
  }
  dst = sc_alloc(c, sizeof *dst);
  if (dst == NULL)
    return 0;
  if (!fwd_put(c, src, dst) || !work_push(c, src, dst, 1))
    return 0;
  *out = dst;
  return 1;
}

static int copy_args(StateCopy *c, const Value *const *src, uint32_t argc, uint32_t alloc_slots,
                     const Value *const **out) {
  const Value **arr;
  uint32_t i;
  if (alloc_slots == 0u) {
    *out = NULL;
    return 1;
  }
  if (argc > alloc_slots || (argc > 0u && src == NULL))
    return sc_fail_internal(c, "invalid state argument array");
  if ((size_t)alloc_slots > SIZE_MAX / sizeof *arr)
    return sc_fail_state(c);
  arr = sc_alloc(c, (size_t)alloc_slots * sizeof *arr);
  if (arr == NULL)
    return 0;
  for (i = 0u; i < argc; i++) {
    if (!copy_val_ref(c, src[i], &arr[i]))
      return 0;
  }
  for (i = argc; i < alloc_slots; i++)
    arr[i] = NULL;
  *out = arr;
  return 1;
}

static int check_body_and_name(StateCopy *c, const Core *body, const char *name) {
  if (body != NULL && arena_after_mark(c->arena, c->mark, body))
    return sc_fail_internal(c, "state holds a run-time term");
  if (name != NULL && arena_after_mark(c->arena, c->mark, name))
    return sc_fail_internal(c, "state holds a run-time name");
  return 1;
}

static int fill_closure(StateCopy *c, const Value *src, Value *dst) {
  if (!check_body_and_name(c, src->body, src->name))
    return 0;
  dst->name = src->name;
  dst->tag = src->tag;
  dst->field = src->field;
  switch (src->tag) {
  case CLOS_CORE:
    if (!copy_val_ref(c, src->dom, &dst->dom) || !copy_val_ref(c, src->arg, &dst->arg) ||
        !copy_env_ref(c, src->env, &dst->env))
      return 0;
    dst->body = src->body;
    return 1;
  case CLOS_NATIVE:
    dst->argc = src->argc;
    return copy_args(c, src->args, src->argc, src->argc, &dst->args);
  case CLOS_LINE_PART:
  case CLOS_PI_DOM:
  case CLOS_PI_COD:
  case CLOS_TRANSP_PI:
  case CLOS_SIGMA_DOM:
  case CLOS_SIGMA_COD:
  case CLOS_CONST:
  case CLOS_SYS_APP:
  case CLOS_SYS_PAPP:
  case CLOS_SYS_SIGMA:
  case CLOS_SYS_ARG:
  case CLOS_SYS_MEET:
  case CLOS_COMP_BRANCH:
  case CLOS_LINE_JOIN:
  case CLOS_HCOMP_PI:
  case CLOS_HCOMP_PATHP:
  case CLOS_SIGMA_FILL_COD:
  case CLOS_TRANSP_PATHP:
  case CLOS_COMP_TURN:
  case CLOS_PATHP_LINE:
  case CLOS_PATHP_END:
  case CLOS_SYS_FOLD:
  case CLOS_FAMILY_FIELD:
  case CLOS_SYS_TRANSP:
  case CLOS_LINE_MEET:
  case CLOS_FOLD_PATH:
  case CLOS_FOLD_FACE:
  case CLOS_GLUE_BASE:
  case CLOS_GLUE_T:
  case CLOS_GLUE_FILL:
  case CLOS_CONTR_AT:
  case CLOS_PATH_AT:
  case CLOS_SYS_UNGLUE:
  case CLOS_GLUE_HFILL:
  case CLOS_SYS_RESTRICT:
  case CLOS_EQUIV_LINE:
  case CLOS_SCRIPT_BIND:
    if (src->argc > 4u)
      return sc_fail_internal(c, "invalid closure argument count");
    dst->argc = src->argc;
    return copy_args(c, src->args, src->argc, 4u, &dst->args);
  }
  return sc_fail_internal(c, "unknown closure tag in state");
}

static int fill_value(StateCopy *c, const Value *src, Value *dst) {
  dst->kind = src->kind;
  dst->nat = 0u;
  dst->bigint.neg = 0;
  dst->bigint.len = 0u;
  dst->bigint.limbs = NULL;
  dst->bytes = NULL;
  dst->byte_len = 0u;
  dst->op = (Op)0;
  dst->inst = 0u;
  dst->field = 0u;
  dst->args = NULL;
  dst->argc = 0u;
  dst->name = NULL;
  dst->dom = NULL;
  dst->arg = NULL;
  dst->env = NULL;
  dst->body = NULL;
  dst->tag = CLOS_CORE;
  dst->conj = NULL;
  dst->conj_count = 0u;
  dst->pat_prog = NULL;

  switch (src->kind) {
  case VAL_NAT:
  case VAL_UNIV:
  case VAL_VAR:
    dst->nat = src->nat;
    return 1;
  case VAL_INT:
    dst->bigint.neg = src->bigint.neg;
    dst->bigint.len = src->bigint.len;
    if (src->bigint.len > 0u) {
      uint32_t *limbs;
      if (src->bigint.limbs == NULL)
        return sc_fail_internal(c, "missing integer limbs in state");
      if ((size_t)src->bigint.len > SIZE_MAX / sizeof *limbs)
        return sc_fail_state(c);
      limbs = sc_alloc(c, (size_t)src->bigint.len * sizeof *limbs);
      if (limbs == NULL)
        return 0;
      memcpy(limbs, src->bigint.limbs, (size_t)src->bigint.len * sizeof *limbs);
      dst->bigint.limbs = limbs;
    }
    return 1;
  case VAL_TEXT:
  case VAL_BYTES:
    dst->byte_len = src->byte_len;
    if (src->byte_len > 0u) {
      if (src->bytes == NULL)
        return sc_fail_internal(c, "missing bytes payload in state");
      if (needs_copy_bytes(c, src->bytes)) {
        unsigned char *copy = sc_alloc(c, src->byte_len);
        if (copy == NULL)
          return 0;
        memcpy(copy, src->bytes, src->byte_len);
        dst->bytes = copy;
      } else {
        dst->bytes = src->bytes;
      }
    }
    return 1;
  case VAL_OP:
  case VAL_STUCK:
    dst->op = src->op;
    dst->inst = src->inst;
    dst->field = src->field;
    dst->argc = src->argc;
    return copy_args(c, src->args, src->argc, src->argc, &dst->args);
  case VAL_APP:
    return copy_val_ref(c, src->dom, &dst->dom) && copy_val_ref(c, src->arg, &dst->arg);
  case VAL_PAPP:
    dst->argc = src->argc;
    return copy_val_ref(c, src->dom, &dst->dom) && copy_val_ref(c, src->arg, &dst->arg) &&
           copy_args(c, src->args, src->argc, src->argc, &dst->args);
  case VAL_PI:
  case VAL_SIGMA:
    if (!check_body_and_name(c, src->body, src->name))
      return 0;
    dst->name = src->name;
    dst->body = src->body;
    return copy_val_ref(c, src->dom, &dst->dom) && copy_val_ref(c, src->arg, &dst->arg) &&
           copy_env_ref(c, src->env, &dst->env);
  case VAL_PATHP:
    if (!check_body_and_name(c, src->body, src->name))
      return 0;
    dst->name = src->name;
    dst->tag = src->tag;
    dst->field = src->field;
    dst->body = src->body;
    dst->argc = src->argc;
    return copy_val_ref(c, src->dom, &dst->dom) && copy_val_ref(c, src->arg, &dst->arg) &&
           copy_env_ref(c, src->env, &dst->env) &&
           copy_args(c, src->args, src->argc, src->argc, &dst->args);
  case VAL_LAM:
  case VAL_PLAM:
    return fill_closure(c, src, dst);
  case VAL_IVAL:
    dst->conj_count = src->conj_count;
    if (src->conj_count > 0u) {
      IConj *conj;
      uint32_t i;
      if (src->conj == NULL)
        return sc_fail_internal(c, "missing interval data in state");
      if ((size_t)src->conj_count > SIZE_MAX / sizeof *conj)
        return sc_fail_state(c);
      conj = sc_alloc(c, (size_t)src->conj_count * sizeof *conj);
      if (conj == NULL)
        return 0;
      for (i = 0u; i < src->conj_count; i++) {
        conj[i].count = src->conj[i].count;
        if (src->conj[i].count > 0u) {
          uint32_t *lits;
          if (src->conj[i].lits == NULL)
            return sc_fail_internal(c, "missing interval literals in state");
          if ((size_t)src->conj[i].count > SIZE_MAX / sizeof *lits)
            return sc_fail_state(c);
          lits = sc_alloc(c, (size_t)src->conj[i].count * sizeof *lits);
          if (lits == NULL)
            return 0;
          memcpy(lits, src->conj[i].lits, (size_t)src->conj[i].count * sizeof *lits);
          conj[i].lits = lits;
        } else {
          conj[i].lits = NULL;
        }
      }
      dst->conj = conj;
    }
    return 1;
  }
  return sc_fail_internal(c, "unknown value kind in state");
}

static int fill_env(StateCopy *c, const Env *src, Env *dst) {
  return copy_val_ref(c, src->value, &dst->value) && copy_env_ref(c, src->next, &dst->next);
}

static int run_pass(StateCopy *c, const Value *root, const Value **out_root) {
  if (!copy_val_ref(c, root, out_root))
    return 0;
  while (c->work.head < c->work.tail) {
    WorkItem item = c->work.items[c->work.head++];
    if (item.is_env) {
      if (!fill_env(c, (const Env *)item.src, (Env *)item.dst))
        return 0;
    } else {
      if (!fill_value(c, (const Value *)item.src, (Value *)item.dst))
        return 0;
    }
  }
  return 1;
}

const Value *run_state_copy(RunState *r, const ArenaMark *mark, const Value *root) {
  StateCopy c;
  const Value *tmp = NULL;
  const Value *final_root = NULL;
  size_t pass1_need;

  memset(&c, 0, sizeof c);
  c.r = r;
  c.arena = r->m->arena;
  c.mark = mark;
  if (root == NULL) {
    sc_fail_internal(&c, "missing next state");
    return NULL;
  }
  if (!needs_copy_node(&c, root))
    return root;
  if (!fwd_init(&c) || !work_init(&c))
    return NULL;

  c.pass = 1;
  c.need_bytes = 0u;
  if (!run_pass(&c, root, &tmp))
    return NULL;
  pass1_need = c.need_bytes;
  if (pass1_need == 0u)
    return tmp;

  fwd_reset(&c.fwd);
  work_reset(&c.work);
  c.pass = 2;
  c.buf = r->state_buf;
  c.buf_cap = (size_t)r->state_cap;
  c.buf_used = 0u;
  if (!run_pass(&c, tmp, &final_root))
    return NULL;
  if (c.buf_used != pass1_need) {
    sc_fail_internal(&c, "state copy pass mismatch");
    return NULL;
  }
  return final_root;
}

typedef struct {
  uint32_t def_idx;
  const Value *tmp;
  const Value *final_val;
} FoldDefRoot;

static size_t fold_double_limit(size_t growth) {
  size_t base = growth > FOLD_GC_MIN ? growth : FOLD_GC_MIN;
  if (base > SIZE_MAX / 2u)
    return SIZE_MAX;
  return base * 2u;
}

static const PatLog *fold_clear_pat_log(const Machine *m, const ArenaMark *mark) {
  const PatLog *node = m->pat_log;
  while (node != NULL && arena_after_mark(m->arena, mark, node)) {
    if (node->pat != NULL && !arena_after_mark(m->arena, mark, node->pat))
      ((Value *)node->pat)->pat_prog = NULL;
    node = node->next;
  }
  return node;
}

const Value *run_fold_compact(Machine *m, FoldGc *g, const Value *acc) {
  Arena *arena;
  size_t growth;
  uint32_t def_roots = 0u;
  uint32_t i;
  uint32_t j;
  ArenaMark keep;
  StateCopy c;
  FoldDefRoot *roots = NULL;
  const Value *tmp_acc = NULL;
  const Value *final_acc = NULL;
  size_t pass1_need;
  size_t need_work;
  const PatLog *cut;
  ArenaHole hole;

  if (m == NULL || g == NULL || acc == NULL)
    return acc;
  arena = m->arena;
  if (arena == NULL || arena->reserve == NULL || g->mark.reserve == NULL) {
    g->limit = 0u;
    return acc;
  }
  if (m->glue_recs != NULL && arena_after_mark(arena, &g->mark, m->glue_recs)) {
    g->limit = 0u;
    return acc;
  }
  if (arena->used_bytes <= g->mark.used_bytes)
    return acc;
  growth = arena->used_bytes - g->mark.used_bytes;

  for (i = 0u; i < m->def_count; i++) {
    if (m->defs[i].value != NULL && arena_after_mark(arena, &g->mark, m->defs[i].value))
      def_roots++;
  }
  if (!arena_after_mark(arena, &g->mark, acc) && def_roots == 0u) {
    m->pat_log = fold_clear_pat_log(m, &g->mark);
    arena_rewind(arena, g->mark);
    g->limit = FOLD_GC_MIN;
    return acc;
  }

  keep = arena_mark(arena);
  memset(&c, 0, sizeof c);
  c.r = NULL;
  c.arena = arena;
  c.mark = &g->mark;

  if (def_roots > 0u) {
    if ((size_t)def_roots > SIZE_MAX / sizeof *roots) {
      g->limit = fold_double_limit(growth);
      return acc;
    }
    roots = arena_alloc(arena, (size_t)def_roots * sizeof *roots);
    if (roots == NULL) {
      arena_rewind(arena, keep);
      g->limit = fold_double_limit(growth);
      return acc;
    }
    j = 0u;
    for (i = 0u; i < m->def_count; i++) {
      if (m->defs[i].value != NULL && arena_after_mark(arena, &g->mark, m->defs[i].value)) {
        roots[j].def_idx = i;
        roots[j].tmp = NULL;
        roots[j].final_val = NULL;
        j++;
      }
    }
  }

  if (!fwd_init(&c) || !work_init(&c)) {
    arena_rewind(arena, keep);
    g->limit = fold_double_limit(growth);
    return acc;
  }

  c.pass = 1;
  c.need_bytes = 0u;
  if (!run_pass(&c, acc, &tmp_acc)) {
    arena_rewind(arena, keep);
    g->limit = fold_double_limit(growth);
    return acc;
  }
  for (j = 0u; j < def_roots; j++) {
    if (!run_pass(&c, m->defs[roots[j].def_idx].value, &roots[j].tmp)) {
      arena_rewind(arena, keep);
      g->limit = fold_double_limit(growth);
      return acc;
    }
  }

  pass1_need = c.need_bytes;
  if (pass1_need == 0u) {
    m->pat_log = fold_clear_pat_log(m, &g->mark);
    arena_rewind(arena, g->mark);
    g->limit = FOLD_GC_MIN;
    return acc;
  }

  if (c.fwd.count > (SIZE_MAX / sizeof(WorkItem) - 2u) / 2u) {
    arena_rewind(arena, keep);
    g->limit = fold_double_limit(growth);
    return acc;
  }
  need_work = c.fwd.count * 2u + 2u;
  if (c.work.cap < need_work) {
    WorkItem *items = arena_alloc(arena, need_work * sizeof *items);
    if (items == NULL) {
      arena_rewind(arena, keep);
      g->limit = fold_double_limit(growth);
      return acc;
    }
    c.work.items = items;
    c.work.cap = need_work;
  }

  cut = fold_clear_pat_log(m, &g->mark);
  if (!arena_hole_open(arena, &g->mark, &keep, pass1_need, &hole)) {
    arena_rewind(arena, keep);
    g->limit = fold_double_limit(growth);
    return acc;
  }

  m->pat_log = cut;
  fwd_reset(&c.fwd);
  work_reset(&c.work);
  c.pass = 2;
  c.buf = hole.block;
  c.buf_cap = pass1_need;
  c.buf_used = 0u;

  if (!run_pass(&c, tmp_acc, &final_acc)) {
    arena_hole_close(arena, &hole);
    diag_fail(m->diag, "INTERNAL", m->def, "the evaluator found a fold compaction pass 2 failure");
    return NULL;
  }
  for (j = 0u; j < def_roots; j++) {
    if (!run_pass(&c, roots[j].tmp, &roots[j].final_val)) {
      arena_hole_close(arena, &hole);
      diag_fail(m->diag, "INTERNAL", m->def, "the evaluator found a fold compaction pass 2 failure");
      return NULL;
    }
  }
  if (c.buf_used != pass1_need) {
    arena_hole_close(arena, &hole);
    diag_fail(m->diag, "INTERNAL", m->def, "the evaluator found a fold compaction pass mismatch");
    return NULL;
  }

  for (j = 0u; j < def_roots; j++)
    m->defs[roots[j].def_idx].value = roots[j].final_val;
  arena_hole_close(arena, &hole);

  {
    size_t live = arena->used_bytes > g->mark.used_bytes ? arena->used_bytes - g->mark.used_bytes : 0u;
    size_t bump = live > FOLD_GC_MIN ? live : FOLD_GC_MIN;
    g->limit = live > SIZE_MAX - bump ? SIZE_MAX : live + bump;
  }
  return final_acc;
}
