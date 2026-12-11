#ifndef FRONT_RT_ABI_H
#define FRONT_RT_ABI_H

/* The native runtime ABI (errand-lang S6 U4; Q-S6-0 (a), Q-S6-5 (a)).

   This header does not include core.h. The emitted C module and the host
   both include it, so it uses only struct tags and fixed width integers.

   A native module defines one entry, RT_APPLY_SYMBOL, of type RtApplyFn. It
   is the defunctionalized apply switch of the module: FN_ID selects the
   lambda, ENV holds the ENV_COUNT captured free variables and ARG is the
   argument. The emitted code has no C function pointers. Only the host
   keeps a pointer to the entry: in memory, langc gets it with
   tcc_get_symbol; in a built executable, the driver gives it to rt_install.

   The host entries below are the runtime callbacks. In memory, langc gives
   each one to libtcc with tcc_add_symbol. langc build links the same
   entries from build/rt/librt.a (S6 U7). Each entry returns NULL (or 0)
   after a diagnostic, and a NULL input gives a NULL result. */

#include <stdint.h>

#define RT_ABI_VERSION 5u
#define RT_APPLY_SYMBOL "rt_module_apply"
#define RT_DEF_BIT 0x80000000u

struct Machine;
struct Value;
struct FoldGc;

typedef const struct Value *(*RtApplyFn)(struct Machine *m, uint32_t fn_id, const struct Value *const *env, uint32_t env_count, const struct Value *arg);

/* Sets the apply entry of the native module of M. Returns 0 when APPLY is
   NULL. */
int rt_install(struct Machine *m, RtApplyFn apply);
/* The native closure of the lambda FN_ID with a copy of the ENV_COUNT
   captured free variables in ENV: a LAM value with the tag CLOS_NATIVE. */
const struct Value *rt_closure(struct Machine *m, uint32_t fn_id, const struct Value *const *env, uint32_t env_count);
/* FN at ARG through apply_value. A CLOS_NATIVE closure costs one level of
   EVAL_DEPTH and one step of EVAL_FUEL. */
const struct Value *rt_apply(struct Machine *m, const struct Value *fn, const struct Value *arg);
/* Charges STEPS of EVAL_FUEL. Returns 1u on success, or 0u after the
   EVAL_FUEL diagnostic. */
uint32_t rt_spend(struct Machine *m, uint64_t steps);
/* Enters one level of EVAL_DEPTH. Returns 1u on success, or 0u after the
   EVAL_DEPTH diagnostic. */
uint32_t rt_enter(struct Machine *m);
/* Leaves one level of EVAL_DEPTH without underflow below 0. */
void rt_leave(struct Machine *m);
/* Returns NULL. Lets emitted loop code yield a NULL value without a bare 0. */
const struct Value *rt_none(struct Machine *m);
/* Evaluates and caches definition DEF through def_value. */
const struct Value *rt_global(struct Machine *m, uint32_t def);
/* The Nat value N. */
const struct Value *rt_nat(struct Machine *m, uint64_t n);
/* Reads a VAL_NAT value into *OUT and returns 1u, or returns 0u with no
   diagnostic for any other value. */
uint32_t rt_nat_get(struct Machine *m, const struct Value *v, uint64_t *out);
/* The Int value with sign NEG (nonzero for negative) and LEN little-endian
   u32 LIMBS, copied into the arena and normalized. */
const struct Value *rt_int_limbs(struct Machine *m, uint32_t neg, const uint32_t *limbs, uint32_t len);
/* The Text value of BYTE_LEN UTF-8 bytes packed little-endian 4 per u32 in
   WORDS. Invalid UTF-8 raises INTERNAL. */
const struct Value *rt_text(struct Machine *m, const uint32_t *words, uint32_t byte_len);
/* The Bytes value of BYTE_LEN bytes packed little-endian 4 per u32 in WORDS. */
const struct Value *rt_bytes(struct Machine *m, const uint32_t *words, uint32_t byte_len);
/* The universe value Type LEVEL. */
const struct Value *rt_univ(struct Machine *m, uint64_t level);
/* Runs operation OP with instance INST, field FIELD, and ARGC arguments ARGS
   through reduce_op. Out-of-range OP raises INTERNAL. */
const struct Value *rt_op(struct Machine *m, uint32_t op, uint32_t inst, uint32_t field, const struct Value *const *args, uint32_t argc);
/* Selects the Fin case index for SCRUTINEE among NCASES cases. Returns the
   case index below NCASES for an in-range Nat, NCASES for a non-Nat value,
   and NCASES + 1u after INTERNAL for an out-of-range Nat or NULL input. */
uint32_t rt_fin_pick(struct Machine *m, const struct Value *scrutinee, uint32_t ncases);
/* Walks the cons spine of XS once (charging one fuel step per cons cell),
   returns a non-NULL arena array of *COUNT heads from front to back, and
   sets *BASE to Z for a nil tail or STUCK OP_FOLD_LIST for a neutral tail.
   Returns NULL after a diagnostic on failure or a non-nil tail. */
const struct Value *const *rt_list_heads(struct Machine *m, const struct Value *f, const struct Value *z, const struct Value *xs, uint64_t *count, const struct Value **base);
/* Views the 2 * *COUNT (key, value) slots of map MP in ascending key order.
   Returns NULL with no charge and no diagnostic for a neutral or non-map
   value. */
const struct Value *const *rt_map_view(struct Machine *m, const struct Value *mp, uint64_t *count);
/* Classifies one unfold step result R: 0u sets *ITEM and *NEXT to continue;
   1u sets *TAIL to nil or STUCK OP_UNFOLD to end; 2u reports an error after
   a diagnostic. */
uint32_t rt_unfold_step(struct Machine *m, const struct Value *g, uint64_t left, const struct Value *seed, const struct Value *r, const struct Value **item, const struct Value **next, const struct Value **tail);
/* Builds a cons list of COUNT elements from ITEMS ending in TAIL. */
const struct Value *rt_list_build(struct Machine *m, const struct Value *const *items, uint64_t count, const struct Value *tail);
/* Returns the empty list value nil. */
const struct Value *rt_nil(struct Machine *m);
/* Returns 1u and writes *INST when X is a plain point constructor of FAMILY
   in [BASE, BASE + NCASES) with no interval or path fields and matching arity,
   else returns 0u with no diagnostic. */
uint32_t rt_ctor_plain(struct Machine *m, const struct Value *x, uint32_t family, uint32_t base, uint32_t ncases, uint32_t *inst);
/* Returns argument K of value X, or NULL after INTERNAL if out of range. */
const struct Value *rt_arg(struct Machine *m, const struct Value *x, uint32_t k);
/* Runs host fold_family on node X (used for neutral, Kan, path-field, or
   invalid nodes rejected by rt_ctor_plain). CASES holds NCASES + 1 slots
   including the result type at CASES[NCASES]. */
const struct Value *rt_fold_node(struct Machine *m, uint32_t family, const struct Value *const *cases, uint32_t ncases, const struct Value *x);
/* Wraps function field K of constructor INST, field FIELD of FAMILY through
   host fold_fun_field. CASES holds NCASES + 1 slots. */
const struct Value *rt_fold_fun(struct Machine *m, uint32_t family, const struct Value *const *cases, uint32_t ncases, uint32_t inst, uint32_t field, const struct Value *k);
/* Allocates a zeroed arena array of N value pointers (at least 1). */
const struct Value **rt_slots(struct Machine *m, uint32_t n);
/* Allocates a zeroed arena array of N u32 words (at least 1). */
uint32_t *rt_words(struct Machine *m, uint32_t n);
/* Starts fold arena reclamation after fold set-up, returning an arena handle
   allocated before the mark, or NULL when fold reclamation is off (S9 U3). */
struct FoldGc *rt_fold_begin(struct Machine *m);
/* Checks the fold reclamation threshold at a step boundary and returns the
   accumulator (relocated on compaction), or NULL on a hard internal error. */
const struct Value *rt_fold_step(struct Machine *m, struct FoldGc *g, const struct Value *acc);

#endif
