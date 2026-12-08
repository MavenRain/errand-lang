/* S4 B4 pattern compiler, Pike VM, and value pass (layers L, C, P, V; Q-S4-8 to Q-S4-22). */
#ifndef LANG_FRONT_PATTERN_H
#define LANG_FRONT_PATTERN_H

#include "front/core.h"

typedef struct PatProg PatProg;
typedef struct PatTrace PatTrace;

typedef struct {
  Machine *m;
  const PatProg *prog;
  const Value *pat;
  const Value *text;
  const uint32_t *cps;
  const size_t *byte_off;
  size_t cp_len;
  uint8_t **look_tables;
  uint32_t *seen;
  uint32_t gen;
  uint32_t *dfs_stack;
  int trace_on;
  const PatTrace **dfs_tr;
  const PatTrace *best_tr;
} PatCtx;

/* Checks whether a Pattern Value V is closed (0), contains a neutral term (1),
   or is invalid / hits a resource limit (-1, diagnostic set). */
int pat_check_neutral(Machine *m, const Value *v);

/* Compiles a closed Pattern Value V (caching on V->pat_prog), decodes TEXT into
   code points and byte offsets, and precomputes all lookaround tables once.
   Returns 1 on success, 0 after a diagnostic. */
int pat_ctx_init(PatCtx *ctx, Machine *m, const Value *pat, const Value *text);

/* Whole-text match at position 0 ending at cp_len. Returns 1 on success (sets
   *matched to 0 or 1), 0 after a diagnostic. */
int pat_run_whole(PatCtx *ctx, int *matched);

/* Prefix match at position 0 in layer P preference order. Returns 1 on success
   (sets *matched, and *end when matched), 0 after a diagnostic. */
int pat_run_prefix(PatCtx *ctx, int *matched, size_t *end);

/* First match at or after FROM_POS in (start ascending, layer P) order. Returns
   1 on success (sets *matched, and *start, *end when matched), 0 after a
   diagnostic. */
int pat_run_find_from(PatCtx *ctx, size_t from_pos, int *matched, size_t *start, size_t *end);

/* Builds the layer V match value for a match selected by phase 1 over
   [start, end) (WHOLE = 1 for patMatchWhole, 0 otherwise). Returns the value,
   or NULL with *stuck = 1 if a patMap callback produced a neutral result, or
   NULL with *stuck = 0 after a diagnostic. */
const Value *pat_match_value(PatCtx *ctx, int whole, size_t start, size_t end, int *stuck);

#endif
