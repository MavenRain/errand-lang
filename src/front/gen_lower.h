/* General lowering (errand-lang S6 U5/U6; Q-S6-0 (a), Q-S6-1 (a), Q-S6-6 (a),
   Q-S6-11 (a)).

   Closure conversion walks the definitions reachable from an entry definition,
   hoists every CORE_LAM in pre-order to fn_id 0..fn_count-1, computes sorted
   free-variable lists and environment slots, lowers folds and unfold to loop
   nodes, and refuses Kan operations with NATIVE_REFUSE_KAN.

   The Value-model C99 emitter writes one defunctionalized module with
   rt_module_apply and direct calls only (zero function pointers). */
#ifndef LANG_FRONT_GEN_LOWER_H
#define LANG_FRONT_GEN_LOWER_H

#include <stdio.h>

#include "front/core.h"

typedef enum {
  GL_ARG,
  GL_ENV,
  GL_GLOBAL,
  GL_NAT,
  GL_INT,
  GL_TEXT,
  GL_BYTES,
  GL_UNIV,
  GL_CLOSURE,
  GL_APP,
  GL_OP,
  GL_FIN_CASE,
  GL_FOLD_NAT,
  GL_FOLD_LIST,
  GL_FOLD_FAMILY,
  GL_UNFOLD,
  GL_MAP_FOLD
} GlExprKind;

typedef struct {
  int is_env;
  uint32_t slot;
} GlCap;

typedef struct {
  uint32_t family;
  uint32_t base;
  uint32_t bctors;
  uint32_t ncases;
  uint32_t total_fields;
  const uint32_t *ctor_n;
  const uint32_t *ctor_off;
  const uint32_t *ctor_par;
  const uint32_t *ctor_fam;
  const uint32_t *field_kind;
  const uint32_t *field_sort;
} GlFoldInfo;

typedef struct GlExpr GlExpr;
struct GlExpr {
  GlExprKind kind;
  uint32_t index; /* GL_ENV: slot; GL_GLOBAL: def index; GL_CLOSURE: fn_id */
  uint64_t nat;   /* GL_NAT, GL_UNIV */
  BigInt bigint;  /* GL_INT */
  const unsigned char *bytes;
  uint32_t byte_len;
  Op op;
  uint32_t inst;
  uint32_t field;
  const GlExpr *a;
  const GlExpr *b;
  const GlExpr *const *args;
  uint32_t argc;
  const GlCap *caps;
  uint32_t cap_count;
  const GlFoldInfo *fold;
};

typedef struct {
  uint32_t id;
  const char *name;
  uint32_t def_index;
  const uint32_t *free_vars; /* sorted ascending enclosing de Bruijn indices */
  uint32_t free_count;
  const GlExpr *body;
} GlFn;

typedef struct {
  uint32_t def_index;
  const GlExpr *body;
} GlDef;

typedef struct {
  GlFn *fns;
  uint32_t fn_count;
  const char **fn_names; /* parallel to fns[0..fn_count-1], for rt_install_meta */
  GlDef *defs;
  uint32_t def_count;
  uint32_t *def_indices; /* parallel to defs[0..def_count-1], for rt_install_meta */
  uint32_t entry_def;
} GlModule;

/* Converts ROOTS[0..ROOT_COUNT) and every definition reachable from them into
   OUT inside M->arena. Sets OUT->entry_def to ROOTS[0]. Returns 1, or 0 after
   a diagnostic (NATIVE_REFUSE_KAN, OOM, or INTERNAL). */
int gl_convert_roots(Machine *m, const uint32_t *roots, uint32_t root_count, GlModule *out);

/* Converts ENTRY_DEF and every definition reachable from it into OUT inside
   M->arena. Returns 1, or 0 after a diagnostic (NATIVE_REFUSE_KAN, OOM, or
   INTERNAL). */
int gl_convert(Machine *m, uint32_t entry_def, GlModule *out);

/* Writes the Value-model C99 source of MOD to OUT. Returns 1, or 0 after a
   message on ERR (when ERR is not NULL). */
int gl_emit(const GlModule *mod, FILE *out, FILE *err);

/* Writes the Value-model C99 source of MOD followed by the standalone driver
   block for ENTRY_NAME with BUDGET, CLEANUP, SERVE flag (0 Entry, 1 Serve),
   FRAME_CAP, and STATE_CAP to OUT. Returns 1, or 0 after a message on ERR
   (when ERR is not NULL). */
int gl_emit_standalone(const Machine *m, const GlModule *mod, const char *entry_name,
                       uint64_t budget, uint64_t cleanup, int serve,
                       uint64_t frame_cap, uint64_t state_cap, FILE *out, FILE *err);

#endif
