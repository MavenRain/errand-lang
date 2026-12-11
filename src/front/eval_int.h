#ifndef FRONT_EVAL_INT_H
#define FRONT_EVAL_INT_H

/* Private helpers shared by front/eval.c and front/ops.c (S6 U4).
   Every global symbol keeps the ev_ prefix so librt.a links cleanly (U7). */

#include "front/core.h"

typedef struct {
  const Value **items;
  uint32_t count;
  uint32_t cap;
} EvValBuf;

/* A list value: its cons cells, then the end (nil or a neutral). */
typedef struct {
  const Value *const *cells;
  uint32_t count;
  const Value *tail;
} EvSpine;

const Value *ev_oom(Machine *m);
const Value *ev_internal(Machine *m, const char *what);
int ev_spend(Machine *m, uint64_t steps);
int ev_spend_bytes(Machine *m, uint64_t len);
int ev_spend_square(Machine *m, uint64_t len);
int ev_enter(Machine *m);
Value *ev_new_value(Machine *m, ValKind kind);
const Value *ev_make(Machine *m, ValKind kind, Op op, uint32_t inst, uint32_t argc, const Value *a, const Value *b, const Value *c);
const Value *ev_constant(Machine *m, Op op);
const Value *ev_flag(Machine *m, int yes);
const Value *ev_bool_val(Machine *m, int yes);
const Value *ev_some_val(Machine *m, const Value *x);
int ev_blocked(Machine *m, const Value *s, Op op, uint32_t inst, uint32_t field, const Value *const *a, uint32_t n, const Value **out);
int ev_text_blocked(Machine *m, Op op, const Value *const *a, uint32_t n, const Value **out);
void ev_buf_init(EvValBuf *buf);
int ev_buf_push(Machine *m, EvValBuf *buf, const Value *v);
int ev_spine_of(Machine *m, const Value *xs, EvSpine *out);
const Value *ev_build_list(Machine *m, const Value *const *items, uint32_t count, const Value *tail);
int ev_list_closed(Machine *m, Op op, const Value *xs, const Value *const *a, uint32_t n, EvSpine *s, const Value **out);
unsigned char *ev_text_buf(Machine *m, size_t len);
void ev_bytes_copy(unsigned char *dst, const unsigned char *src, size_t len);
const unsigned char *ev_bytes_at(const Value *v, size_t pos);
int ev_gmap_cmp(const Value *a, const Value *b, int *out);
int ev_gmap_find(const Value *map, const Value *key, uint32_t *pos, int *found);
void ev_fold_begin(Machine *m, FoldGc *g);
const Value *ev_fold_step(Machine *m, FoldGc *g, const Value *acc);

#endif
