/* General lowering (errand-lang S6 U5/U6; Q-S6-0 (a), Q-S6-1 (a), Q-S6-6 (a),
   Q-S6-11 (a)). Closure conversion and Value-model C99 text emitter. */
#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

#include "front/gen_lower.h"

#define GL_DEPTH_MAX 2048u

typedef enum {
  GL_OP_RT,
  GL_OP_FIN_CASE,
  GL_OP_FOLD_NAT,
  GL_OP_FOLD_LIST,
  GL_OP_FOLD_FAMILY,
  GL_OP_UNFOLD,
  GL_OP_MAP_FOLD,
  GL_OP_KAN,
  GL_OP_BAD
} GlOpClass;

typedef struct {
  uint32_t *items;
  uint32_t count;
  uint32_t cap;
} FvBuf;

typedef struct {
  int in_lam;
  uint32_t depth;
  const uint32_t *free_vars;
  uint32_t free_count;
} ConvCtx;

typedef struct {
  Machine *m;
  GlModule *mod;
  uint32_t cur_def;
  uint32_t next_fn;
} ConvState;

typedef struct {
  FILE *out;
  FILE *err;
  uint32_t next_tmp;
  int in_lam;
} EmitState;

static int gl_oom(Machine *m) {
  return diag_fail(m->diag, "OOM", m->def, "out of memory");
}

static int gl_internal(Machine *m, const char *what) {
  return diag_fail(m->diag, "INTERNAL", m->def, "%s", what);
}

static int gl_refuse_kan(Machine *m, const char *what) {
  return diag_fail(m->diag, "NATIVE_REFUSE_KAN", m->def, "native lowering does not lower %s", what);
}

static int gl_block_ctors(const Machine *m, const FamilyInfo *f, uint32_t *base_out, uint32_t *bctors_out) {
  const FamilyInfo *first;
  const FamilyInfo *last;
  uint32_t base;
  uint32_t end;
  if (f->block_first >= m->family_count || f->block_count == 0u
      || f->block_first + f->block_count > m->family_count)
    return 0;
  first = &m->families[f->block_first];
  last = &m->families[f->block_first + f->block_count - 1u];
  base = first->first_ctor;
  end = f->block_count > 1u ? last->first_ctor + last->ctor_count : f->first_ctor + f->ctor_count;
  if (end < base || end > m->ctor_count)
    return 0;
  *base_out = base;
  *bctors_out = end - base;
  return 1;
}

static int gl_fold_arity_ok(const Machine *m, uint32_t inst, uint32_t argc) {
  const FamilyInfo *f;
  uint32_t base = 0u;
  uint32_t bctors = 0u;
  uint32_t extra;
  uint32_t s;
  if (inst >= m->family_count)
    return 0;
  f = &m->families[inst];
  if (!gl_block_ctors(m, f, &base, &bctors))
    return 0;
  for (s = 0u; s < bctors; s++) {
    if (m->ctors[base + s].family >= m->family_count)
      return 0;
  }
  extra = f->block_count > 1u ? f->block_count : 0u;
  return argc == bctors + extra + 2u;
}

static uint32_t gl_field_sort(const FieldInfo *field, uint32_t family) {
  const Core *t;
  if (field->has_sort)
    return field->sort;
  if (field->type == NULL)
    return family;
  t = field->path ? field->type->b : field->type;
  while (field->fun && t != NULL && t->kind == CORE_PI)
    t = t->b;
  return t != NULL && t->kind == CORE_OP && t->op == OP_FAMILY ? t->inst : family;
}

static const GlFoldInfo *build_fold_info(Machine *m, uint32_t family, uint32_t argc) {
  const FamilyInfo *f = &m->families[family];
  uint32_t base = 0u;
  uint32_t bctors = 0u;
  uint32_t total_fields = 0u;
  uint32_t cslots;
  uint32_t fslots;
  uint32_t s;
  uint32_t off = 0u;
  GlFoldInfo *info;
  uint32_t *ctor_n;
  uint32_t *ctor_off;
  uint32_t *ctor_par;
  uint32_t *ctor_fam;
  uint32_t *field_kind;
  uint32_t *field_sort;
  if (!gl_block_ctors(m, f, &base, &bctors)) {
    gl_internal(m, "a fold on an invalid family block");
    return NULL;
  }
  for (s = 0u; s < bctors; s++) {
    const CtorInfo *ctor = &m->ctors[base + s];
    if (ctor->family >= m->family_count || ctor->field_count > UINT32_MAX - total_fields) {
      gl_internal(m, "a fold constructor table out of range");
      return NULL;
    }
    total_fields += ctor->field_count;
  }
  cslots = bctors > 0u ? bctors : 1u;
  fslots = total_fields > 0u ? total_fields : 1u;
  info = arena_alloc(m->arena, sizeof *info);
  ctor_n = arena_alloc(m->arena, (size_t)cslots * sizeof *ctor_n);
  ctor_off = arena_alloc(m->arena, (size_t)cslots * sizeof *ctor_off);
  ctor_par = arena_alloc(m->arena, (size_t)cslots * sizeof *ctor_par);
  ctor_fam = arena_alloc(m->arena, (size_t)cslots * sizeof *ctor_fam);
  field_kind = arena_alloc(m->arena, (size_t)fslots * sizeof *field_kind);
  field_sort = arena_alloc(m->arena, (size_t)fslots * sizeof *field_sort);
  if (info == NULL || ctor_n == NULL || ctor_off == NULL || ctor_par == NULL
      || ctor_fam == NULL || field_kind == NULL || field_sort == NULL) {
    gl_oom(m);
    return NULL;
  }
  ctor_n[0] = 0u;
  ctor_off[0] = 0u;
  ctor_par[0] = 0u;
  ctor_fam[0] = 0u;
  field_kind[0] = 0u;
  field_sort[0] = 0u;
  for (s = 0u; s < bctors; s++) {
    const CtorInfo *ctor = &m->ctors[base + s];
    uint32_t j;
    ctor_n[s] = ctor->field_count;
    ctor_off[s] = off;
    ctor_par[s] = m->families[ctor->family].param_count;
    ctor_fam[s] = ctor->family;
    for (j = 0u; j < ctor->field_count; j++) {
      const FieldInfo *fi = &ctor->fields[j];
      uint32_t kind = fi->recursive ? 1u : fi->fun ? 2u : fi->path ? 3u : 0u;
      field_kind[off] = kind;
      field_sort[off] = kind == 1u ? gl_field_sort(fi, ctor->family) : 0u;
      off++;
    }
  }
  info->family = family;
  info->base = base;
  info->bctors = bctors;
  info->ncases = argc - 2u;
  info->total_fields = total_fields;
  info->ctor_n = ctor_n;
  info->ctor_off = ctor_off;
  info->ctor_par = ctor_par;
  info->ctor_fam = ctor_fam;
  info->field_kind = field_kind;
  info->field_sort = field_sort;
  return info;
}

static GlOpClass classify_op(const Machine *m, Op op, uint32_t inst) {
  switch (op) {
  case OP_INTERVAL:
  case OP_TRANSP:
  case OP_TRANSP_BACK:
  case OP_SYSTEM:
  case OP_HCOMP:
  case OP_GLUE:
  case OP_GLUE_ELEM:
  case OP_UNGLUE:
    return GL_OP_KAN;

  case OP_FOLD_NAT:
    return GL_OP_FOLD_NAT;
  case OP_FOLD_LIST:
    return GL_OP_FOLD_LIST;
  case OP_FOLD_FAMILY:
    return GL_OP_FOLD_FAMILY;
  case OP_UNFOLD:
    return GL_OP_UNFOLD;
  case OP_MAP_FOLD:
    return GL_OP_MAP_FOLD;
  case OP_FOLD_PIECE:
  case OP_SCRIPT_BIND:
    return GL_OP_RT;

  case OP_CTOR:
  case OP_PROJ: {
    const CtorInfo *ctor;
    if (inst >= m->ctor_count)
      return GL_OP_BAD;
    ctor = &m->ctors[inst];
    if (ctor->family >= m->family_count)
      return GL_OP_BAD;
    if (op == OP_CTOR && ctor->interval_count > 0u)
      return GL_OP_KAN;
    return GL_OP_RT;
  }

  case OP_FIN_CASE:
    return GL_OP_FIN_CASE;

  case OP_NAT:
  case OP_FLAG:
  case OP_UNIT:
  case OP_PROD:
  case OP_SUM:
  case OP_OPTION:
  case OP_LIST:
  case OP_FAMILY:
  case OP_UNIT_VAL:
  case OP_FLAG_YES:
  case OP_FLAG_NO:
  case OP_PAIR:
  case OP_INL:
  case OP_INR:
  case OP_NONE:
  case OP_SOME:
  case OP_NIL:
  case OP_CONS:
  case OP_PACK:
  case OP_FIRST:
  case OP_SECOND:
  case OP_EITHER:
  case OP_OPTION_ELIM:
  case OP_ELIM:
  case OP_PURE:
  case OP_MAP:
  case OP_BIND:
  case OP_FILTER:
  case OP_WITNESS:
  case OP_PAYLOAD:
  case OP_NAT_ADD:
  case OP_NAT_SUB:
  case OP_NAT_EQ:
  case OP_NAT_LE:
  case OP_FLAG_IF:
  case OP_NAT_DIV:
  case OP_NAT_MOD:
  case OP_FM_LEN:
  case OP_KMAP:
  case OP_KMAP_OF:
  case OP_KMAP_GET:
  case OP_KMAP_SET:
  case OP_FIN:
  case OP_FIN_ADD:
  case OP_FIN_NEG:
  case OP_NONZERO:
  case OP_NONZERO_OF:
  case OP_NONZERO_VALUE:
  case OP_ADD_FITS:
  case OP_MUL_FITS:
  case OP_FITS:
  case OP_ADD_FITS_OF:
  case OP_MUL_FITS_OF:
  case OP_NAT_MUL:
  case OP_BOOL:
  case OP_BOOL_TRUE:
  case OP_BOOL_FALSE:
  case OP_BOOL_AND:
  case OP_BOOL_OR:
  case OP_BOOL_NOT:
  case OP_BOOL_EQ:
  case OP_BOOL_IF:
  case OP_INT:
  case OP_TEXT:
  case OP_BYTES:
  case OP_INT_ADD:
  case OP_INT_SUB:
  case OP_INT_MUL:
  case OP_INT_NEG:
  case OP_INT_EQ:
  case OP_INT_LT:
  case OP_INT_LE:
  case OP_INT_DIVMOD:
  case OP_NAT_TO_INT:
  case OP_INT_TO_NAT:
  case OP_LIST_LEN:
  case OP_LIST_APPEND:
  case OP_LIST_GET:
  case OP_GMAP:
  case OP_GMAP_OF:
  case OP_MAP_INSERT:
  case OP_MAP_DELETE:
  case OP_MAP_LOOKUP:
  case OP_MAP_SIZE:
  case OP_BYTES_LEN:
  case OP_BYTES_SLICE:
  case OP_BYTES_CONCAT:
  case OP_BYTES_EQ:
  case OP_BYTES_LT:
  case OP_TEXT_TO_BYTES:
  case OP_BYTES_TO_TEXT:
  case OP_BYTES_UTF8_ERROR:
  case OP_TEXT_LEN:
  case OP_TEXT_BYTE_LEN:
  case OP_TEXT_CONCAT:
  case OP_TEXT_EQ:
  case OP_TEXT_LT:
  case OP_TEXT_SLICE:
  case OP_TEXT_SPLIT:
  case OP_TEXT_JOIN:
  case OP_TEXT_TRIM:
  case OP_TEXT_REPLACE:
  case OP_TEXT_FIND:
  case OP_TEXT_STARTS_WITH:
  case OP_TEXT_ENDS_WITH:
  case OP_TEXT_LINES:
  case OP_TEXT_UPPER:
  case OP_TEXT_LOWER:
  case OP_INT_TO_TEXT:
  case OP_TEXT_TO_INT:
  case OP_PATTERN:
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
  case OP_PAT_THEN:
  case OP_PAT_OR:
  case OP_PAT_ZERO_OR_MORE:
  case OP_PAT_ONE_OR_MORE:
  case OP_PAT_OPTIONAL:
  case OP_PAT_EXACTLY:
  case OP_PAT_AT_LEAST:
  case OP_PAT_BETWEEN:
  case OP_PAT_ZERO_OR_MORE_FEWEST:
  case OP_PAT_ONE_OR_MORE_FEWEST:
  case OP_PAT_OPTIONAL_FEWEST:
  case OP_PAT_AT_LEAST_FEWEST:
  case OP_PAT_BETWEEN_FEWEST:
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
  case OP_PAT_IGNORE_CASE:
  case OP_PAT_THEN_SKIP:
  case OP_PAT_SKIP_THEN:
  case OP_PAT_PURE:
  case OP_PAT_MAP:
  case OP_PAT_MATCHED:
  case OP_PAT_SPAN:
  case OP_PAT_MATCH_WHOLE:
  case OP_PAT_MATCH_PREFIX:
  case OP_PAT_FIND:
  case OP_PAT_CONTAINS:
  case OP_PAT_SCAN:
  case OP_PAT_FIND_ALL:
  case OP_PAT_REPLACE_ALL:
  case OP_PAT_REPLACE_FIRST:
  case OP_PAT_SPLIT:
  case OP_PAT_COUNT:
  case OP_FOUND:
  case OP_FOUND_OF:
  case OP_FOUND_START:
  case OP_FOUND_END:
  case OP_FOUND_VALUE:
  case OP_PIECE:
  case OP_PIECE_GAP:
  case OP_PIECE_HIT:
  case OP_SHA256_DIGEST:
  case OP_SHA256_OF:
  case OP_SHA256:
  case OP_SHA256_TO_BYTES:
  case OP_HEX_ENCODE:
  case OP_HEX_DECODE:
  case OP_BASE64_ENCODE:
  case OP_BASE64_DECODE:
  case OP_JSON:
  case OP_JSON_DEC_OF:
  case OP_JSON_NULL:
  case OP_JSON_BOOL:
  case OP_JSON_INT:
  case OP_JSON_DECIMAL:
  case OP_JSON_TEXT:
  case OP_JSON_ARRAY:
  case OP_JSON_OBJECT:
  case OP_JSON_IS_NULL:
  case OP_JSON_AS_BOOL:
  case OP_JSON_AS_INT:
  case OP_JSON_AS_DECIMAL:
  case OP_JSON_AS_TEXT:
  case OP_JSON_AS_ARRAY:
  case OP_JSON_AS_OBJECT:
  case OP_JSON_FIELD:
  case OP_JSON_INDEX:
  case OP_JSON_DECODE:
  case OP_JSON_ERROR:
  case OP_JSON_PRINT:
  case OP_FS_PATH:
  case OP_FS_PATH_OF:
  case OP_FS_PATH_MAKE:
  case OP_FS_PATH_BYTES:
  case OP_UTC_TIME:
  case OP_UTC_TIME_OF:
  case OP_UTC_TIME_MICROS:
  case OP_UTC_TIME_OF_MICROS:
  case OP_FORMAT_ISO8601:
  case OP_ISO8601_PARSE:
  case OP_INSTANT:
  case OP_INSTANT_OF:
  case OP_INSTANT_SINCE:
  case OP_DURATION:
  case OP_DURATION_OF:
  case OP_DURATION_OF_NANOS:
  case OP_DURATION_NANOS:
  case OP_EXIT_CODE:
  case OP_EXIT_CODE_OF:
  case OP_EXIT_CODE_CLAMP:
  case OP_EXIT_CODE_NAT:
  case OP_FS_PATH_JOIN:
  case OP_FS_PATH_PARENT:
  case OP_FS_PATH_NAME:
  case OP_FS_PATH_EXT:
  case OP_FS_GLOB_MATCH:
  case OP_FS_STAT:
  case OP_FS_STAT_OF:
  case OP_FS_STAT_KIND_CODE:
  case OP_FS_STAT_SIZE:
  case OP_FS_STAT_MODIFIED:
  case OP_FS_STAT_MODE:
  case OP_CMD_SPEC:
  case OP_CMD_SPEC_OF:
  case OP_CMD_SPEC_MAKE:
  case OP_CMD_WITH_CWD:
  case OP_CMD_WITH_ENV:
  case OP_CMD_CLEAR_ENV:
  case OP_HTTP_REQ:
  case OP_HTTP_REQ_OF:
  case OP_HTTP_REQ_MAKE:
  case OP_HTTP_WITH_HEADER:
  case OP_HTTP_RESP:
  case OP_HTTP_RESP_OF:
  case OP_HTTP_RESP_STATUS:
  case OP_HTTP_RESP_HEADER:
  case OP_HTTP_RESP_BODY:
  case OP_TRUST_ANCHORS:
  case OP_TRUST_ANCHORS_OF:
  case OP_TRUST_PEM_PARSE:
  case OP_TRUST_ANCHORS_COUNT:
  case OP_BYTES_DOT_I16:
    return GL_OP_RT;
  }
  return GL_OP_BAD;
}

static int walk_reach(Machine *m, const Core *c, unsigned char *seen, uint32_t *queue, uint32_t *qtail, uint32_t depth) {
  uint32_t i;
  if (c == NULL)
    return gl_internal(m, "a missing core term");
  if (depth > GL_DEPTH_MAX)
    return gl_internal(m, "core term nesting exceeds native lowering limit");
  switch (c->kind) {
  case CORE_VAR:
  case CORE_NAT:
  case CORE_INT:
  case CORE_TEXT:
  case CORE_BYTES:
  case CORE_UNIV:
    return 1;
  case CORE_GLOBAL:
    if (c->index >= m->def_count)
      return gl_internal(m, "an unknown definition");
    if (!seen[c->index]) {
      seen[c->index] = 1u;
      queue[(*qtail)++] = c->index;
    }
    return 1;
  case CORE_LAM:
    /* Skip c->a (explicit type annotation), matching eval_inner. */
    return walk_reach(m, c->b, seen, queue, qtail, depth + 1u);
  case CORE_APP:
    return walk_reach(m, c->a, seen, queue, qtail, depth + 1u)
        && walk_reach(m, c->b, seen, queue, qtail, depth + 1u);
  case CORE_OP: {
    GlOpClass cls = classify_op(m, c->op, c->inst);
    if (cls == GL_OP_KAN || cls == GL_OP_BAD)
      return 1;
    for (i = 0u; i < c->argc; i++) {
      if (!walk_reach(m, c->args[i], seen, queue, qtail, depth + 1u))
        return 0;
    }
    return 1;
  }
  case CORE_PI:
  case CORE_SIGMA:
  case CORE_PLAM:
  case CORE_PATHP:
  case CORE_PAPP:
  case CORE_IZERO:
  case CORE_IONE:
  case CORE_INEG:
  case CORE_IMEET:
  case CORE_IJOIN:
    return 1;
  }
  return gl_internal(m, "an unknown core term");
}

static int count_lams(Machine *m, const Core *c, uint32_t *lam_count, uint32_t depth) {
  uint32_t i;
  if (c == NULL)
    return gl_internal(m, "a missing core term");
  if (depth > GL_DEPTH_MAX)
    return gl_internal(m, "core term nesting exceeds native lowering limit");
  switch (c->kind) {
  case CORE_VAR:
  case CORE_GLOBAL:
  case CORE_NAT:
  case CORE_INT:
  case CORE_UNIV:
    return 1;
  case CORE_TEXT:
  case CORE_BYTES:
    if (c->byte_len > (size_t)(UINT32_MAX - 3u))
      return gl_internal(m, "a literal is too large for native lowering");
    return 1;
  case CORE_LAM:
    if (*lam_count >= RT_DEF_BIT - 1u)
      return gl_internal(m, "too many lambdas for the native ABI");
    (*lam_count)++;
    return count_lams(m, c->b, lam_count, depth + 1u);
  case CORE_APP:
    return count_lams(m, c->a, lam_count, depth + 1u)
        && count_lams(m, c->b, lam_count, depth + 1u);
  case CORE_OP: {
    GlOpClass cls = classify_op(m, c->op, c->inst);
    switch (cls) {
    case GL_OP_KAN:
      return gl_refuse_kan(m, "a cubical or Kan operation");
    case GL_OP_BAD:
      return gl_internal(m, "an unknown operation");
    case GL_OP_FIN_CASE:
      if (c->argc < 2u)
        return gl_internal(m, "a Fin case with too few arguments");
      break;
    case GL_OP_FOLD_NAT:
    case GL_OP_FOLD_LIST:
    case GL_OP_UNFOLD:
    case GL_OP_MAP_FOLD:
      if (c->argc != 3u)
        return gl_internal(m, "a fold or unfold with wrong arity");
      break;
    case GL_OP_FOLD_FAMILY:
      if (!gl_fold_arity_ok(m, c->inst, c->argc))
        return gl_internal(m, "a family fold with invalid arity");
      break;
    case GL_OP_RT:
      break;
    }
    for (i = 0u; i < c->argc; i++) {
      if (!count_lams(m, c->args[i], lam_count, depth + 1u))
        return 0;
    }
    return 1;
  }
  case CORE_PI:
  case CORE_SIGMA:
    return gl_refuse_kan(m, "a Pi or Sigma type value");
  case CORE_PLAM:
  case CORE_PATHP:
  case CORE_PAPP:
  case CORE_IZERO:
  case CORE_IONE:
  case CORE_INEG:
  case CORE_IMEET:
  case CORE_IJOIN:
    return gl_refuse_kan(m, "a cubical or path term");
  }
  return gl_internal(m, "an unknown core term");
}

static int fv_insert(Machine *m, FvBuf *buf, uint32_t idx) {
  uint32_t pos = 0u;
  uint32_t i;
  while (pos < buf->count && buf->items[pos] < idx)
    pos++;
  if (pos < buf->count && buf->items[pos] == idx)
    return 1;
  if (buf->count == buf->cap) {
    uint32_t ncap = buf->cap == 0u ? 8u : buf->cap * 2u;
    uint32_t *next;
    if (ncap <= buf->cap)
      return gl_oom(m);
    next = arena_alloc(m->arena, (size_t)ncap * sizeof *next);
    if (next == NULL)
      return gl_oom(m);
    if (buf->count > 0u)
      memcpy(next, buf->items, (size_t)buf->count * sizeof *next);
    buf->items = next;
    buf->cap = ncap;
  }
  for (i = buf->count; i > pos; i--)
    buf->items[i] = buf->items[i - 1u];
  buf->items[pos] = idx;
  buf->count++;
  return 1;
}

static int collect_free(Machine *m, const Core *c, uint32_t lam_depth, FvBuf *out, uint32_t depth) {
  uint32_t i;
  if (c == NULL)
    return gl_internal(m, "a missing core term");
  if (depth > GL_DEPTH_MAX)
    return gl_internal(m, "core term nesting exceeds native lowering limit");
  switch (c->kind) {
  case CORE_VAR:
    if (c->index >= lam_depth)
      return fv_insert(m, out, c->index - lam_depth);
    return 1;
  case CORE_GLOBAL:
  case CORE_NAT:
  case CORE_INT:
  case CORE_TEXT:
  case CORE_BYTES:
  case CORE_UNIV:
    return 1;
  case CORE_LAM:
    return collect_free(m, c->b, lam_depth + 1u, out, depth + 1u);
  case CORE_APP:
    return collect_free(m, c->a, lam_depth, out, depth + 1u)
        && collect_free(m, c->b, lam_depth, out, depth + 1u);
  case CORE_OP:
    for (i = 0u; i < c->argc; i++) {
      if (!collect_free(m, c->args[i], lam_depth, out, depth + 1u))
        return 0;
    }
    return 1;
  case CORE_PI:
  case CORE_SIGMA:
  case CORE_PLAM:
  case CORE_PATHP:
  case CORE_PAPP:
  case CORE_IZERO:
  case CORE_IONE:
  case CORE_INEG:
  case CORE_IMEET:
  case CORE_IJOIN:
    return gl_refuse_kan(m, "a cubical or Kan term");
  }
  return gl_internal(m, "an unknown core term");
}

static int find_slot(const uint32_t *free_vars, uint32_t free_count, uint32_t idx, uint32_t *slot_out) {
  uint32_t lo = 0u;
  uint32_t hi = free_count;
  while (lo < hi) {
    uint32_t mid = lo + (hi - lo) / 2u;
    if (free_vars[mid] == idx) {
      *slot_out = mid;
      return 1;
    }
    if (free_vars[mid] < idx)
      lo = mid + 1u;
    else
      hi = mid;
  }
  return 0;
}

static GlExpr *new_expr(Machine *m, GlExprKind kind) {
  GlExpr *e = arena_alloc(m->arena, sizeof *e);
  if (e == NULL) {
    gl_oom(m);
    return NULL;
  }
  e->kind = kind;
  return e;
}

static const GlExpr *convert_expr(ConvState *st, const Core *c, const ConvCtx *ctx, uint32_t depth) {
  GlExpr *e;
  uint32_t i;
  if (c == NULL) {
    gl_internal(st->m, "a missing core term");
    return NULL;
  }
  if (depth > GL_DEPTH_MAX) {
    gl_internal(st->m, "core term nesting exceeds native lowering limit");
    return NULL;
  }
  switch (c->kind) {
  case CORE_VAR: {
    uint32_t slot = 0u;
    if (!ctx->in_lam) {
      gl_internal(st->m, "a variable outside its scope");
      return NULL;
    }
    if (c->index == 0u)
      return new_expr(st->m, GL_ARG);
    if (!find_slot(ctx->free_vars, ctx->free_count, c->index - 1u, &slot)) {
      gl_internal(st->m, "a free variable missing from its closure environment");
      return NULL;
    }
    e = new_expr(st->m, GL_ENV);
    if (e != NULL)
      e->index = slot;
    return e;
  }
  case CORE_GLOBAL:
    if (c->index >= st->m->def_count) {
      gl_internal(st->m, "an unknown definition");
      return NULL;
    }
    e = new_expr(st->m, GL_GLOBAL);
    if (e != NULL)
      e->index = c->index;
    return e;
  case CORE_NAT:
    e = new_expr(st->m, GL_NAT);
    if (e != NULL)
      e->nat = c->nat;
    return e;
  case CORE_INT:
    e = new_expr(st->m, GL_INT);
    if (e != NULL)
      e->bigint = c->bigint;
    return e;
  case CORE_TEXT:
    e = new_expr(st->m, GL_TEXT);
    if (e != NULL) {
      e->bytes = c->bytes;
      e->byte_len = (uint32_t)c->byte_len;
    }
    return e;
  case CORE_BYTES:
    e = new_expr(st->m, GL_BYTES);
    if (e != NULL) {
      e->bytes = c->bytes;
      e->byte_len = (uint32_t)c->byte_len;
    }
    return e;
  case CORE_UNIV:
    e = new_expr(st->m, GL_UNIV);
    if (e != NULL)
      e->nat = c->nat;
    return e;
  case CORE_LAM: {
    uint32_t fn_id = st->next_fn++;
    FvBuf fvs = {NULL, 0u, 0u};
    GlCap *caps = NULL;
    ConvCtx child;
    const GlExpr *body;
    const char *name = c->name != NULL ? c->name : "x";
    if (fn_id >= st->mod->fn_count) {
      gl_internal(st->m, "lambda count mismatch during conversion");
      return NULL;
    }
    if (!collect_free(st->m, c->b, 1u, &fvs, depth + 1u))
      return NULL;
    if (fvs.count > 0u) {
      if (!ctx->in_lam) {
        gl_internal(st->m, "a free variable in a top-level definition");
        return NULL;
      }
      caps = arena_alloc(st->m->arena, (size_t)fvs.count * sizeof *caps);
      if (caps == NULL) {
        gl_oom(st->m);
        return NULL;
      }
      for (i = 0u; i < fvs.count; i++) {
        uint32_t idx = fvs.items[i];
        if (idx >= ctx->depth) {
          gl_internal(st->m, "a variable outside its scope");
          return NULL;
        }
        if (idx == 0u) {
          caps[i].is_env = 0;
          caps[i].slot = 0u;
        } else {
          uint32_t slot = 0u;
          if (!find_slot(ctx->free_vars, ctx->free_count, idx - 1u, &slot)) {
            gl_internal(st->m, "a captured variable missing from its enclosing environment");
            return NULL;
          }
          caps[i].is_env = 1;
          caps[i].slot = slot;
        }
      }
    }
    child.in_lam = 1;
    child.depth = ctx->depth + 1u;
    child.free_vars = fvs.items;
    child.free_count = fvs.count;
    st->mod->fns[fn_id].id = fn_id;
    st->mod->fns[fn_id].name = name;
    st->mod->fns[fn_id].def_index = st->cur_def;
    st->mod->fns[fn_id].free_vars = fvs.items;
    st->mod->fns[fn_id].free_count = fvs.count;
    st->mod->fn_names[fn_id] = name;
    body = convert_expr(st, c->b, &child, depth + 1u);
    if (body == NULL)
      return NULL;
    st->mod->fns[fn_id].body = body;
    e = new_expr(st->m, GL_CLOSURE);
    if (e != NULL) {
      e->index = fn_id;
      e->caps = caps;
      e->cap_count = fvs.count;
    }
    return e;
  }
  case CORE_APP: {
    const GlExpr *a = convert_expr(st, c->a, ctx, depth + 1u);
    const GlExpr *b;
    if (a == NULL)
      return NULL;
    b = convert_expr(st, c->b, ctx, depth + 1u);
    if (b == NULL)
      return NULL;
    e = new_expr(st->m, GL_APP);
    if (e != NULL) {
      e->a = a;
      e->b = b;
    }
    return e;
  }
  case CORE_OP: {
    GlOpClass cls = classify_op(st->m, c->op, c->inst);
    const GlExpr **args = NULL;
    const GlFoldInfo *fold = NULL;
    GlExprKind kind = GL_OP;
    switch (cls) {
    case GL_OP_KAN:
      gl_refuse_kan(st->m, "a cubical or Kan operation");
      return NULL;
    case GL_OP_BAD:
      gl_internal(st->m, "an unknown operation");
      return NULL;
    case GL_OP_FIN_CASE:
      if (c->argc < 2u) {
        gl_internal(st->m, "a Fin case with too few arguments");
        return NULL;
      }
      kind = GL_FIN_CASE;
      break;
    case GL_OP_FOLD_NAT:
      if (c->argc != 3u) {
        gl_internal(st->m, "a Nat fold with wrong arity");
        return NULL;
      }
      kind = GL_FOLD_NAT;
      break;
    case GL_OP_FOLD_LIST:
      if (c->argc != 3u) {
        gl_internal(st->m, "a List fold with wrong arity");
        return NULL;
      }
      kind = GL_FOLD_LIST;
      break;
    case GL_OP_FOLD_FAMILY:
      if (!gl_fold_arity_ok(st->m, c->inst, c->argc)) {
        gl_internal(st->m, "a family fold with invalid arity");
        return NULL;
      }
      fold = build_fold_info(st->m, c->inst, c->argc);
      if (fold == NULL)
        return NULL;
      kind = GL_FOLD_FAMILY;
      break;
    case GL_OP_UNFOLD:
      if (c->argc != 3u) {
        gl_internal(st->m, "an unfold with wrong arity");
        return NULL;
      }
      kind = GL_UNFOLD;
      break;
    case GL_OP_MAP_FOLD:
      if (c->argc != 3u) {
        gl_internal(st->m, "a mapFold with wrong arity");
        return NULL;
      }
      kind = GL_MAP_FOLD;
      break;
    case GL_OP_RT:
      kind = GL_OP;
      break;
    }
    if (c->argc > 0u) {
      args = arena_alloc(st->m->arena, (size_t)c->argc * sizeof *args);
      if (args == NULL) {
        gl_oom(st->m);
        return NULL;
      }
      for (i = 0u; i < c->argc; i++) {
        args[i] = convert_expr(st, c->args[i], ctx, depth + 1u);
        if (args[i] == NULL)
          return NULL;
      }
    }
    e = new_expr(st->m, kind);
    if (e != NULL) {
      e->op = c->op;
      e->inst = c->inst;
      e->field = c->field;
      e->args = args;
      e->argc = c->argc;
      e->fold = fold;
    }
    return e;
  }
  case CORE_PI:
  case CORE_SIGMA:
    gl_refuse_kan(st->m, "a Pi or Sigma type value");
    return NULL;
  case CORE_PLAM:
  case CORE_PATHP:
  case CORE_PAPP:
  case CORE_IZERO:
  case CORE_IONE:
  case CORE_INEG:
  case CORE_IMEET:
  case CORE_IJOIN:
    gl_refuse_kan(st->m, "a cubical or path term");
    return NULL;
  }
  gl_internal(st->m, "an unknown core term");
  return NULL;
}

int gl_convert_roots(Machine *m, const uint32_t *roots, uint32_t root_count, GlModule *out) {
  unsigned char *seen;
  uint32_t *queue;
  uint32_t qhead = 0u;
  uint32_t qtail = 0u;
  uint32_t reach_count = 0u;
  uint32_t lam_count = 0u;
  uint32_t i;
  uint32_t d;
  uint32_t slot = 0u;
  const char *saved_def;
  ConvState st;
  if (m == NULL || out == NULL)
    return 0;
  memset(out, 0, sizeof *out);
  saved_def = m->def;
  if (m->def_count >= RT_DEF_BIT) {
    gl_internal(m, "too many definitions for the native ABI");
    return 0;
  }
  if (root_count == 0u || roots == NULL) {
    gl_internal(m, "no roots for native lowering");
    return 0;
  }
  for (i = 0u; i < root_count; i++) {
    if (roots[i] >= m->def_count) {
      gl_internal(m, "an unknown entry definition");
      return 0;
    }
  }
  seen = arena_alloc(m->arena, (size_t)m->def_count + 1u);
  queue = arena_alloc(m->arena, ((size_t)m->def_count + 1u) * sizeof *queue);
  if (seen == NULL || queue == NULL)
    return gl_oom(m);
  for (i = 0u; i < root_count; i++) {
    uint32_t r = roots[i];
    if (!seen[r]) {
      seen[r] = 1u;
      queue[qtail++] = r;
    }
  }
  while (qhead < qtail) {
    uint32_t cur = queue[qhead++];
    m->def = m->defs[cur].name;
    if (m->defs[cur].body == NULL) {
      gl_internal(m, "a definition has no body");
      m->def = saved_def;
      return 0;
    }
    if (!walk_reach(m, m->defs[cur].body, seen, queue, &qtail, 0u)) {
      m->def = saved_def;
      return 0;
    }
  }
  for (d = 0u; d < m->def_count; d++) {
    if (!seen[d])
      continue;
    reach_count++;
    m->def = m->defs[d].name;
    if (!count_lams(m, m->defs[d].body, &lam_count, 0u)) {
      m->def = saved_def;
      return 0;
    }
  }
  out->entry_def = roots[0];
  out->def_count = reach_count;
  out->fn_count = lam_count;
  out->defs = arena_alloc(m->arena, ((size_t)reach_count + 1u) * sizeof *out->defs);
  out->def_indices = arena_alloc(m->arena, ((size_t)reach_count + 1u) * sizeof *out->def_indices);
  out->fns = arena_alloc(m->arena, ((size_t)lam_count + 1u) * sizeof *out->fns);
  out->fn_names = arena_alloc(m->arena, ((size_t)lam_count + 1u) * sizeof *out->fn_names);
  if (out->defs == NULL || out->def_indices == NULL || out->fns == NULL || out->fn_names == NULL) {
    gl_oom(m);
    m->def = saved_def;
    return 0;
  }
  st.m = m;
  st.mod = out;
  st.cur_def = 0u;
  st.next_fn = 0u;
  for (d = 0u; d < m->def_count; d++) {
    ConvCtx top = {0, 0u, NULL, 0u};
    const GlExpr *body;
    if (!seen[d])
      continue;
    m->def = m->defs[d].name;
    st.cur_def = d;
    body = convert_expr(&st, m->defs[d].body, &top, 0u);
    if (body == NULL) {
      m->def = saved_def;
      return 0;
    }
    out->defs[slot].def_index = d;
    out->defs[slot].body = body;
    out->def_indices[slot] = d;
    slot++;
  }
  m->def = saved_def;
  return 1;
}

int gl_convert(Machine *m, uint32_t entry_def, GlModule *out) {
  return gl_convert_roots(m, &entry_def, 1u, out);
}

/* Value-model C99 emitter. Output satisfies test/ubtool.c (no signed types, no
   narrow unsigned types, no bare integer literals, no function pointers, all
   pointer parameters named). */

static int emit_put(EmitState *e, const char *text) {
  return fputs(text, e->out) != EOF;
}

static int emit_indent(EmitState *e, unsigned level) {
  unsigned k;
  for (k = 0u; k < level; k++) {
    if (!emit_put(e, "  "))
      return 0;
  }
  return 1;
}

static int emit_fail(EmitState *e, const char *code, const char *msg) {
  if (e->err != NULL)
    fprintf(e->err, "langc: %s: -: %s\n", code, msg);
  return 0;
}

static int emit_u32_array(EmitState *e, unsigned ind, uint32_t lit_id, const uint32_t *words, uint32_t count) {
  uint32_t i;
  if (!emit_indent(e, ind))
    return 0;
  if (count == 0u)
    return fprintf(e->out, "static const uint32_t gl_lit%" PRIu32 "[1u] = { 0u };\n", lit_id) > 0;
  if (fprintf(e->out, "static const uint32_t gl_lit%" PRIu32 "[%" PRIu32 "u] = {", lit_id, count) <= 0)
    return 0;
  for (i = 0u; i < count; i++) {
    if (i > 0u && !emit_put(e, ","))
      return 0;
    if (i % 8u == 0u) {
      if (!emit_put(e, "\n") || !emit_indent(e, ind + 1u))
        return 0;
    } else if (!emit_put(e, " ")) {
      return 0;
    }
    if (fprintf(e->out, "0x%" PRIx32 "u", words[i]) <= 0)
      return 0;
  }
  if (!emit_put(e, "\n") || !emit_indent(e, ind) || !emit_put(e, "};\n"))
    return 0;
  return 1;
}

static int emit_packed_bytes(EmitState *e, unsigned ind, uint32_t lit_id, const unsigned char *bytes, uint32_t byte_len) {
  uint32_t wcount;
  uint32_t w;
  if (byte_len == 0u)
    return emit_u32_array(e, ind, lit_id, NULL, 0u);
  wcount = (byte_len + 3u) / 4u;
  if (!emit_indent(e, ind))
    return 0;
  if (fprintf(e->out, "static const uint32_t gl_lit%" PRIu32 "[%" PRIu32 "u] = {", lit_id, wcount) <= 0)
    return 0;
  for (w = 0u; w < wcount; w++) {
    uint32_t word = 0u;
    uint32_t base = w * 4u;
    if (base < byte_len)
      word |= (uint32_t)bytes[base];
    if (base + 1u < byte_len)
      word |= ((uint32_t)bytes[base + 1u]) << 8u;
    if (base + 2u < byte_len)
      word |= ((uint32_t)bytes[base + 2u]) << 16u;
    if (base + 3u < byte_len)
      word |= ((uint32_t)bytes[base + 3u]) << 24u;
    if (w > 0u && !emit_put(e, ","))
      return 0;
    if (w % 8u == 0u) {
      if (!emit_put(e, "\n") || !emit_indent(e, ind + 1u))
        return 0;
    } else if (!emit_put(e, " ")) {
      return 0;
    }
    if (fprintf(e->out, "0x%" PRIx32 "u", word) <= 0)
      return 0;
  }
  if (!emit_put(e, "\n") || !emit_indent(e, ind) || !emit_put(e, "};\n"))
    return 0;
  return 1;
}

static int emit_val_guard(EmitState *e, unsigned ind, uint32_t tmp) {
  return emit_indent(e, ind)
      && fprintf(e->out, "if (!t%" PRIu32 ") return t%" PRIu32 ";\n", tmp, tmp) > 0;
}

static int emit_fold_table(EmitState *e, unsigned ind, uint32_t id, const char *suffix, const uint32_t *vals, uint32_t count) {
  uint32_t i;
  if (!emit_indent(e, ind))
    return 0;
  if (count == 0u)
    return fprintf(e->out, "static const uint32_t gl_fs%" PRIu32 "_%s[1u] = { 0u };\n", id, suffix) > 0;
  if (fprintf(e->out, "static const uint32_t gl_fs%" PRIu32 "_%s[%" PRIu32 "u] = {", id, suffix, count) <= 0)
    return 0;
  for (i = 0u; i < count; i++) {
    if (i > 0u && !emit_put(e, ","))
      return 0;
    if (i % 12u == 0u) {
      if (!emit_put(e, "\n") || !emit_indent(e, ind + 1u))
        return 0;
    } else if (!emit_put(e, " ")) {
      return 0;
    }
    if (fprintf(e->out, "%" PRIu32 "u", vals[i]) <= 0)
      return 0;
  }
  return emit_put(e, "\n") && emit_indent(e, ind) && emit_put(e, "};\n");
}

static int emit_unwind_guard(EmitState *e, unsigned ind, const char *prefix, uint32_t id) {
  return emit_indent(e, ind)
      && fprintf(e->out, "if (!%s%" PRIu32 ") { while (sp%" PRIu32 " > 0u) { rt_leave(m); sp%" PRIu32 "--; } return rt_none(m); }\n",
                 prefix, id, id, id) > 0;
}

static int emit_fold_family_loop(EmitState *e, const GlExpr *x, const uint32_t *arg_tmps, unsigned ind, uint32_t tmp) {
  const GlFoldInfo *f = x->fold;
  uint32_t root_idx = x->argc - 1u;
  uint32_t i;
  if (f == NULL)
    return emit_fail(e, "INTERNAL", "missing family fold metadata");
  if (!emit_fold_table(e, ind, tmp, "n", f->ctor_n, f->bctors)
      || !emit_fold_table(e, ind, tmp, "off", f->ctor_off, f->bctors)
      || !emit_fold_table(e, ind, tmp, "par", f->ctor_par, f->bctors)
      || !emit_fold_table(e, ind, tmp, "fam", f->ctor_fam, f->bctors)
      || !emit_fold_table(e, ind, tmp, "kind", f->field_kind, f->total_fields)
      || !emit_fold_table(e, ind, tmp, "sort", f->field_sort, f->total_fields))
    return 0;
  if (!emit_indent(e, ind)
      || fprintf(e->out, "const struct Value *a%" PRIu32 "[%" PRIu32 "u] = {", tmp, x->argc) <= 0)
    return 0;
  for (i = 0u; i < x->argc; i++) {
    if (i > 0u && !emit_put(e, ", "))
      return 0;
    if (fprintf(e->out, "t%" PRIu32, arg_tmps[i]) <= 0)
      return 0;
  }
  if (!emit_put(e, "};\n")
      || !emit_indent(e, ind)
      || fprintf(e->out, "const struct Value *t%" PRIu32 " = gl_empty_vals[0u];\n", tmp) <= 0
      || !emit_indent(e, ind) || !emit_put(e, "{\n")
      || !emit_indent(e, ind + 1u)
      || fprintf(e->out, "uint32_t ri%" PRIu32 " = 0u;\n", tmp) <= 0
      || !emit_indent(e, ind + 1u)
      || fprintf(e->out, "if (!rt_ctor_plain(m, a%" PRIu32 "[%" PRIu32 "u], %" PRIu32 "u, %" PRIu32 "u, %" PRIu32 "u, &ri%" PRIu32 ")) {\n",
                 tmp, root_idx, f->family, f->base, f->ncases, tmp) <= 0
      || !emit_indent(e, ind + 2u)
      || fprintf(e->out, "t%" PRIu32 " = rt_fold_node(m, %" PRIu32 "u, a%" PRIu32 ", %" PRIu32 "u, a%" PRIu32 "[%" PRIu32 "u]);\n",
                 tmp, f->family, tmp, f->ncases, tmp, root_idx) <= 0
      || !emit_val_guard(e, ind + 2u, tmp)
      || !emit_indent(e, ind + 1u) || !emit_put(e, "} else {\n")
      || !emit_indent(e, ind + 2u)
      || fprintf(e->out, "uint32_t cap%" PRIu32 " = 64u;\n", tmp) <= 0
      || !emit_indent(e, ind + 2u)
      || fprintf(e->out, "uint32_t sp%" PRIu32 " = 0u;\n", tmp) <= 0
      || !emit_indent(e, ind + 2u)
      || fprintf(e->out, "const struct Value **fx%" PRIu32 " = rt_slots(m, cap%" PRIu32 ");\n", tmp, tmp) <= 0
      || !emit_indent(e, ind + 2u)
      || fprintf(e->out, "if (!fx%" PRIu32 ") return rt_none(m);\n", tmp) <= 0
      || !emit_indent(e, ind + 2u) || !emit_put(e, "{\n")
      || !emit_indent(e, ind + 3u)
      || fprintf(e->out, "const struct Value **fa%" PRIu32 " = rt_slots(m, cap%" PRIu32 ");\n", tmp, tmp) <= 0
      || !emit_indent(e, ind + 3u)
      || fprintf(e->out, "if (!fa%" PRIu32 ") return rt_none(m);\n", tmp) <= 0
      || !emit_indent(e, ind + 3u) || !emit_put(e, "{\n")
      || !emit_indent(e, ind + 4u)
      || fprintf(e->out, "uint32_t *fi%" PRIu32 " = rt_words(m, cap%" PRIu32 ");\n", tmp, tmp) <= 0
      || !emit_indent(e, ind + 4u)
      || fprintf(e->out, "if (!fi%" PRIu32 ") return rt_none(m);\n", tmp) <= 0
      || !emit_indent(e, ind + 4u) || !emit_put(e, "{\n")
      || !emit_indent(e, ind + 5u)
      || fprintf(e->out, "uint32_t *fs%" PRIu32 " = rt_words(m, cap%" PRIu32 ");\n", tmp, tmp) <= 0
      || !emit_indent(e, ind + 5u)
      || fprintf(e->out, "if (!fs%" PRIu32 ") return rt_none(m);\n", tmp) <= 0
      || !emit_indent(e, ind + 5u)
      || !emit_put(e, "if (!rt_enter(m)) return rt_none(m);\n")
      || !emit_indent(e, ind + 5u) || !emit_put(e, "{\n")
      || !emit_indent(e, ind + 6u)
      || fprintf(e->out, "uint32_t rs%" PRIu32 " = ri%" PRIu32 " - %" PRIu32 "u;\n", tmp, tmp, f->base) <= 0
      || !emit_indent(e, ind + 6u)
      || fprintf(e->out, "fx%" PRIu32 "[0u] = a%" PRIu32 "[%" PRIu32 "u];\n", tmp, tmp, root_idx) <= 0
      || !emit_indent(e, ind + 6u)
      || fprintf(e->out, "fa%" PRIu32 "[0u] = a%" PRIu32 "[rs%" PRIu32 "];\n", tmp, tmp, tmp) <= 0
      || !emit_indent(e, ind + 6u)
      || fprintf(e->out, "fi%" PRIu32 "[0u] = 0u;\n", tmp) <= 0
      || !emit_indent(e, ind + 6u)
      || fprintf(e->out, "fs%" PRIu32 "[0u] = rs%" PRIu32 ";\n", tmp, tmp) <= 0
      || !emit_indent(e, ind + 6u)
      || fprintf(e->out, "sp%" PRIu32 " = 1u;\n", tmp) <= 0
      || !emit_indent(e, ind + 5u) || !emit_put(e, "}\n")
      || !emit_indent(e, ind + 5u)
      || fprintf(e->out, "while (sp%" PRIu32 " > 0u) {\n", tmp) <= 0
      || !emit_indent(e, ind + 6u)
      || fprintf(e->out, "uint32_t top%" PRIu32 " = sp%" PRIu32 " - 1u;\n", tmp, tmp) <= 0
      || !emit_indent(e, ind + 6u)
      || fprintf(e->out, "uint32_t s%" PRIu32 " = fs%" PRIu32 "[top%" PRIu32 "];\n", tmp, tmp, tmp) <= 0
      || !emit_indent(e, ind + 6u)
      || fprintf(e->out, "uint32_t idx%" PRIu32 " = fi%" PRIu32 "[top%" PRIu32 "];\n", tmp, tmp, tmp) <= 0
      || !emit_indent(e, ind + 6u)
      || fprintf(e->out, "if (idx%" PRIu32 " == gl_fs%" PRIu32 "_n[s%" PRIu32 "]) {\n", tmp, tmp, tmp) <= 0
      || !emit_indent(e, ind + 7u)
      || fprintf(e->out, "const struct Value *res%" PRIu32 " = fa%" PRIu32 "[top%" PRIu32 "];\n", tmp, tmp, tmp) <= 0
      || !emit_indent(e, ind + 7u) || !emit_put(e, "rt_leave(m);\n")
      || !emit_indent(e, ind + 7u)
      || fprintf(e->out, "sp%" PRIu32 "--;\n", tmp) <= 0
      || !emit_indent(e, ind + 7u)
      || fprintf(e->out, "if (sp%" PRIu32 " == 0u) {\n", tmp) <= 0
      || !emit_indent(e, ind + 8u)
      || fprintf(e->out, "t%" PRIu32 " = res%" PRIu32 ";\n", tmp, tmp) <= 0
      || !emit_val_guard(e, ind + 8u, tmp)
      || !emit_indent(e, ind + 7u) || !emit_put(e, "} else {\n")
      || !emit_indent(e, ind + 8u)
      || fprintf(e->out, "const struct Value *pa%" PRIu32 " = rt_apply(m, fa%" PRIu32 "[sp%" PRIu32 " - 1u], res%" PRIu32 ");\n",
                 tmp, tmp, tmp, tmp) <= 0
      || !emit_unwind_guard(e, ind + 8u, "pa", tmp)
      || !emit_indent(e, ind + 8u)
      || fprintf(e->out, "fa%" PRIu32 "[sp%" PRIu32 " - 1u] = pa%" PRIu32 ";\n", tmp, tmp, tmp) <= 0
      || !emit_indent(e, ind + 8u)
      || fprintf(e->out, "fi%" PRIu32 "[sp%" PRIu32 " - 1u]++;\n", tmp, tmp) <= 0
      || !emit_indent(e, ind + 7u) || !emit_put(e, "}\n")
      || !emit_indent(e, ind + 6u) || !emit_put(e, "} else {\n")
      || !emit_indent(e, ind + 7u)
      || fprintf(e->out, "uint32_t off%" PRIu32 " = gl_fs%" PRIu32 "_off[s%" PRIu32 "] + idx%" PRIu32 ";\n",
                 tmp, tmp, tmp, tmp) <= 0
      || !emit_indent(e, ind + 7u)
      || fprintf(e->out, "uint32_t kd%" PRIu32 " = gl_fs%" PRIu32 "_kind[off%" PRIu32 "];\n", tmp, tmp, tmp) <= 0
      || !emit_indent(e, ind + 7u)
      || fprintf(e->out, "const struct Value *kv%" PRIu32 " = rt_arg(m, fx%" PRIu32 "[top%" PRIu32 "], gl_fs%" PRIu32 "_par[s%" PRIu32 "] + idx%" PRIu32 ");\n",
                 tmp, tmp, tmp, tmp, tmp, tmp) <= 0
      || !emit_unwind_guard(e, ind + 7u, "kv", tmp)
      || !emit_indent(e, ind + 7u)
      || fprintf(e->out, "if (kd%" PRIu32 " == 0u) {\n", tmp) <= 0
      || !emit_indent(e, ind + 8u)
      || fprintf(e->out, "const struct Value *na%" PRIu32 " = rt_apply(m, fa%" PRIu32 "[top%" PRIu32 "], kv%" PRIu32 ");\n",
                 tmp, tmp, tmp, tmp) <= 0
      || !emit_unwind_guard(e, ind + 8u, "na", tmp)
      || !emit_indent(e, ind + 8u)
      || fprintf(e->out, "fa%" PRIu32 "[top%" PRIu32 "] = na%" PRIu32 ";\n", tmp, tmp, tmp) <= 0
      || !emit_indent(e, ind + 8u)
      || fprintf(e->out, "fi%" PRIu32 "[top%" PRIu32 "]++;\n", tmp, tmp) <= 0
      || !emit_indent(e, ind + 7u)
      || fprintf(e->out, "} else if (kd%" PRIu32 " == 2u) {\n", tmp) <= 0
      || !emit_indent(e, ind + 8u)
      || fprintf(e->out, "const struct Value *fv%" PRIu32 " = rt_fold_fun(m, gl_fs%" PRIu32 "_fam[s%" PRIu32 "], a%" PRIu32 ", %" PRIu32 "u, %" PRIu32 "u + s%" PRIu32 ", idx%" PRIu32 ", kv%" PRIu32 ");\n",
                 tmp, tmp, tmp, tmp, f->ncases, f->base, tmp, tmp, tmp) <= 0
      || !emit_unwind_guard(e, ind + 8u, "fv", tmp)
      || !emit_indent(e, ind + 8u) || !emit_put(e, "{\n")
      || !emit_indent(e, ind + 9u)
      || fprintf(e->out, "const struct Value *na%" PRIu32 " = rt_apply(m, fa%" PRIu32 "[top%" PRIu32 "], fv%" PRIu32 ");\n",
                 tmp, tmp, tmp, tmp) <= 0
      || !emit_unwind_guard(e, ind + 9u, "na", tmp)
      || !emit_indent(e, ind + 9u)
      || fprintf(e->out, "fa%" PRIu32 "[top%" PRIu32 "] = na%" PRIu32 ";\n", tmp, tmp, tmp) <= 0
      || !emit_indent(e, ind + 9u)
      || fprintf(e->out, "fi%" PRIu32 "[top%" PRIu32 "]++;\n", tmp, tmp) <= 0
      || !emit_indent(e, ind + 8u) || !emit_put(e, "}\n")
      || !emit_indent(e, ind + 7u) || !emit_put(e, "} else {\n")
      || !emit_indent(e, ind + 8u)
      || fprintf(e->out, "uint32_t cf%" PRIu32 " = gl_fs%" PRIu32 "_sort[off%" PRIu32 "];\n", tmp, tmp, tmp) <= 0
      || !emit_indent(e, ind + 8u)
      || fprintf(e->out, "uint32_t ci%" PRIu32 " = 0u;\n", tmp) <= 0
      || !emit_indent(e, ind + 8u)
      || fprintf(e->out, "if (!rt_ctor_plain(m, kv%" PRIu32 ", cf%" PRIu32 ", %" PRIu32 "u, %" PRIu32 "u, &ci%" PRIu32 ")) {\n",
                 tmp, tmp, f->base, f->ncases, tmp) <= 0
      || !emit_indent(e, ind + 9u)
      || fprintf(e->out, "const struct Value *cv%" PRIu32 " = rt_fold_node(m, cf%" PRIu32 ", a%" PRIu32 ", %" PRIu32 "u, kv%" PRIu32 ");\n",
                 tmp, tmp, tmp, f->ncases, tmp) <= 0
      || !emit_unwind_guard(e, ind + 9u, "cv", tmp)
      || !emit_indent(e, ind + 9u) || !emit_put(e, "{\n")
      || !emit_indent(e, ind + 10u)
      || fprintf(e->out, "const struct Value *na%" PRIu32 " = rt_apply(m, fa%" PRIu32 "[top%" PRIu32 "], cv%" PRIu32 ");\n",
                 tmp, tmp, tmp, tmp) <= 0
      || !emit_unwind_guard(e, ind + 10u, "na", tmp)
      || !emit_indent(e, ind + 10u)
      || fprintf(e->out, "fa%" PRIu32 "[top%" PRIu32 "] = na%" PRIu32 ";\n", tmp, tmp, tmp) <= 0
      || !emit_indent(e, ind + 10u)
      || fprintf(e->out, "fi%" PRIu32 "[top%" PRIu32 "]++;\n", tmp, tmp) <= 0
      || !emit_indent(e, ind + 9u) || !emit_put(e, "}\n")
      || !emit_indent(e, ind + 8u) || !emit_put(e, "} else {\n")
      || !emit_indent(e, ind + 9u)
      || fprintf(e->out, "if (sp%" PRIu32 " == cap%" PRIu32 ") {\n", tmp, tmp) <= 0
      || !emit_indent(e, ind + 10u)
      || fprintf(e->out, "uint32_t nc%" PRIu32 " = cap%" PRIu32 " <= 0x7fffffffu ? cap%" PRIu32 " * 2u : 0xffffffffu;\n",
                 tmp, tmp, tmp) <= 0
      || !emit_indent(e, ind + 10u)
      || fprintf(e->out, "const struct Value **nfx%" PRIu32 " = rt_slots(m, nc%" PRIu32 ");\n", tmp, tmp) <= 0
      || !emit_unwind_guard(e, ind + 10u, "nfx", tmp)
      || !emit_indent(e, ind + 10u) || !emit_put(e, "{\n")
      || !emit_indent(e, ind + 11u)
      || fprintf(e->out, "const struct Value **nfa%" PRIu32 " = rt_slots(m, nc%" PRIu32 ");\n", tmp, tmp) <= 0
      || !emit_unwind_guard(e, ind + 11u, "nfa", tmp)
      || !emit_indent(e, ind + 11u) || !emit_put(e, "{\n")
      || !emit_indent(e, ind + 12u)
      || fprintf(e->out, "uint32_t *nfi%" PRIu32 " = rt_words(m, nc%" PRIu32 ");\n", tmp, tmp) <= 0
      || !emit_unwind_guard(e, ind + 12u, "nfi", tmp)
      || !emit_indent(e, ind + 12u) || !emit_put(e, "{\n")
      || !emit_indent(e, ind + 13u)
      || fprintf(e->out, "uint32_t *nfs%" PRIu32 " = rt_words(m, nc%" PRIu32 ");\n", tmp, tmp) <= 0
      || !emit_unwind_guard(e, ind + 13u, "nfs", tmp)
      || !emit_indent(e, ind + 13u) || !emit_put(e, "{\n")
      || !emit_indent(e, ind + 14u)
      || fprintf(e->out, "uint32_t cp%" PRIu32 ";\n", tmp) <= 0
      || !emit_indent(e, ind + 14u)
      || fprintf(e->out, "for (cp%" PRIu32 " = 0u; cp%" PRIu32 " < sp%" PRIu32 "; cp%" PRIu32 "++) {\n",
                 tmp, tmp, tmp, tmp) <= 0
      || !emit_indent(e, ind + 15u)
      || fprintf(e->out, "nfx%" PRIu32 "[cp%" PRIu32 "] = fx%" PRIu32 "[cp%" PRIu32 "];\n", tmp, tmp, tmp, tmp) <= 0
      || !emit_indent(e, ind + 15u)
      || fprintf(e->out, "nfa%" PRIu32 "[cp%" PRIu32 "] = fa%" PRIu32 "[cp%" PRIu32 "];\n", tmp, tmp, tmp, tmp) <= 0
      || !emit_indent(e, ind + 15u)
      || fprintf(e->out, "nfi%" PRIu32 "[cp%" PRIu32 "] = fi%" PRIu32 "[cp%" PRIu32 "];\n", tmp, tmp, tmp, tmp) <= 0
      || !emit_indent(e, ind + 15u)
      || fprintf(e->out, "nfs%" PRIu32 "[cp%" PRIu32 "] = fs%" PRIu32 "[cp%" PRIu32 "];\n", tmp, tmp, tmp, tmp) <= 0
      || !emit_indent(e, ind + 14u) || !emit_put(e, "}\n")
      || !emit_indent(e, ind + 13u) || !emit_put(e, "}\n")
      || !emit_indent(e, ind + 13u)
      || fprintf(e->out, "fx%" PRIu32 " = nfx%" PRIu32 ";\n", tmp, tmp) <= 0
      || !emit_indent(e, ind + 13u)
      || fprintf(e->out, "fa%" PRIu32 " = nfa%" PRIu32 ";\n", tmp, tmp) <= 0
      || !emit_indent(e, ind + 13u)
      || fprintf(e->out, "fi%" PRIu32 " = nfi%" PRIu32 ";\n", tmp, tmp) <= 0
      || !emit_indent(e, ind + 13u)
      || fprintf(e->out, "fs%" PRIu32 " = nfs%" PRIu32 ";\n", tmp, tmp) <= 0
      || !emit_indent(e, ind + 13u)
      || fprintf(e->out, "cap%" PRIu32 " = nc%" PRIu32 ";\n", tmp, tmp) <= 0
      || !emit_indent(e, ind + 12u) || !emit_put(e, "}\n")
      || !emit_indent(e, ind + 11u) || !emit_put(e, "}\n")
      || !emit_indent(e, ind + 10u) || !emit_put(e, "}\n")
      || !emit_indent(e, ind + 9u) || !emit_put(e, "}\n")
      || !emit_indent(e, ind + 9u)
      || fprintf(e->out, "if (!rt_enter(m)) { while (sp%" PRIu32 " > 0u) { rt_leave(m); sp%" PRIu32 "--; } return rt_none(m); }\n",
                 tmp, tmp) <= 0
      || !emit_indent(e, ind + 9u) || !emit_put(e, "{\n")
      || !emit_indent(e, ind + 10u)
      || fprintf(e->out, "uint32_t cs%" PRIu32 " = ci%" PRIu32 " - %" PRIu32 "u;\n", tmp, tmp, f->base) <= 0
      || !emit_indent(e, ind + 10u)
      || fprintf(e->out, "fx%" PRIu32 "[sp%" PRIu32 "] = kv%" PRIu32 ";\n", tmp, tmp, tmp) <= 0
      || !emit_indent(e, ind + 10u)
      || fprintf(e->out, "fa%" PRIu32 "[sp%" PRIu32 "] = a%" PRIu32 "[cs%" PRIu32 "];\n", tmp, tmp, tmp, tmp) <= 0
      || !emit_indent(e, ind + 10u)
      || fprintf(e->out, "fi%" PRIu32 "[sp%" PRIu32 "] = 0u;\n", tmp, tmp) <= 0
      || !emit_indent(e, ind + 10u)
      || fprintf(e->out, "fs%" PRIu32 "[sp%" PRIu32 "] = cs%" PRIu32 ";\n", tmp, tmp, tmp) <= 0
      || !emit_indent(e, ind + 10u)
      || fprintf(e->out, "sp%" PRIu32 "++;\n", tmp) <= 0
      || !emit_indent(e, ind + 9u) || !emit_put(e, "}\n")
      || !emit_indent(e, ind + 8u) || !emit_put(e, "}\n")
      || !emit_indent(e, ind + 7u) || !emit_put(e, "}\n")
      || !emit_indent(e, ind + 6u) || !emit_put(e, "}\n")
      || !emit_indent(e, ind + 5u) || !emit_put(e, "}\n")
      || !emit_indent(e, ind + 4u) || !emit_put(e, "}\n")
      || !emit_indent(e, ind + 3u) || !emit_put(e, "}\n")
      || !emit_indent(e, ind + 2u) || !emit_put(e, "}\n")
      || !emit_val_guard(e, ind + 2u, tmp)
      || !emit_indent(e, ind + 1u) || !emit_put(e, "}\n")
      || !emit_indent(e, ind) || !emit_put(e, "}\n"))
    return 0;
  return 1;
}

static int emit_expr(EmitState *e, const GlExpr *x, unsigned ind, uint32_t depth, uint32_t *tmp_out) {
  uint32_t tmp;
  uint32_t i;
  if (x == NULL)
    return emit_fail(e, "INTERNAL", "missing lowered expression");
  if (depth > GL_DEPTH_MAX)
    return emit_fail(e, "C99_DEPTH", "native expression nests too deep");
  switch (x->kind) {
  case GL_ARG:
    tmp = e->next_tmp++;
    *tmp_out = tmp;
    return emit_indent(e, ind)
        && fprintf(e->out, "const struct Value *t%" PRIu32 " = arg;\n", tmp) > 0
        && emit_val_guard(e, ind, tmp);
  case GL_ENV:
    tmp = e->next_tmp++;
    *tmp_out = tmp;
    return emit_indent(e, ind)
        && fprintf(e->out, "const struct Value *t%" PRIu32 " = env[%" PRIu32 "u];\n", tmp, x->index) > 0
        && emit_val_guard(e, ind, tmp);
  case GL_GLOBAL:
    tmp = e->next_tmp++;
    *tmp_out = tmp;
    return emit_indent(e, ind)
        && fprintf(e->out, "const struct Value *t%" PRIu32 " = rt_global(m, %" PRIu32 "u);\n", tmp, x->index) > 0
        && emit_val_guard(e, ind, tmp);
  case GL_NAT:
    tmp = e->next_tmp++;
    *tmp_out = tmp;
    return emit_indent(e, ind)
        && fprintf(e->out, "const struct Value *t%" PRIu32 " = rt_nat(m, %" PRIu64 "ull);\n", tmp, x->nat) > 0
        && emit_val_guard(e, ind, tmp);
  case GL_INT:
    tmp = e->next_tmp++;
    *tmp_out = tmp;
    if (!emit_u32_array(e, ind, tmp, x->bigint.limbs, x->bigint.len))
      return 0;
    return emit_indent(e, ind)
        && fprintf(e->out, "const struct Value *t%" PRIu32 " = rt_int_limbs(m, %" PRIu32 "u, gl_lit%" PRIu32 ", %" PRIu32 "u);\n",
                   tmp, x->bigint.neg ? 1u : 0u, tmp, x->bigint.len) > 0
        && emit_val_guard(e, ind, tmp);
  case GL_TEXT:
  case GL_BYTES: {
    const char *callee = x->kind == GL_TEXT ? "rt_text" : "rt_bytes";
    tmp = e->next_tmp++;
    *tmp_out = tmp;
    if (!emit_packed_bytes(e, ind, tmp, x->bytes, x->byte_len))
      return 0;
    return emit_indent(e, ind)
        && fprintf(e->out, "const struct Value *t%" PRIu32 " = %s(m, gl_lit%" PRIu32 ", %" PRIu32 "u);\n",
                   tmp, callee, tmp, x->byte_len) > 0
        && emit_val_guard(e, ind, tmp);
  }
  case GL_UNIV:
    tmp = e->next_tmp++;
    *tmp_out = tmp;
    return emit_indent(e, ind)
        && fprintf(e->out, "const struct Value *t%" PRIu32 " = rt_univ(m, %" PRIu64 "ull);\n", tmp, x->nat) > 0
        && emit_val_guard(e, ind, tmp);
  case GL_CLOSURE:
    tmp = e->next_tmp++;
    *tmp_out = tmp;
    if (x->cap_count == 0u) {
      const char *empty_env = e->in_lam ? "env" : "gl_empty_vals";
      return emit_indent(e, ind)
          && fprintf(e->out, "const struct Value *t%" PRIu32 " = rt_closure(m, %" PRIu32 "u, %s, 0u);\n",
                     tmp, x->index, empty_env) > 0
          && emit_val_guard(e, ind, tmp);
    }
    if (!emit_indent(e, ind))
      return 0;
    if (fprintf(e->out, "const struct Value *e%" PRIu32 "[%" PRIu32 "u] = {", tmp, x->cap_count) <= 0)
      return 0;
    for (i = 0u; i < x->cap_count; i++) {
      if (i > 0u && !emit_put(e, ", "))
        return 0;
      if (x->caps[i].is_env) {
        if (fprintf(e->out, "env[%" PRIu32 "u]", x->caps[i].slot) <= 0)
          return 0;
      } else if (!emit_put(e, "arg")) {
        return 0;
      }
    }
    if (!emit_put(e, "};\n"))
      return 0;
    return emit_indent(e, ind)
        && fprintf(e->out, "const struct Value *t%" PRIu32 " = rt_closure(m, %" PRIu32 "u, e%" PRIu32 ", %" PRIu32 "u);\n",
                   tmp, x->index, tmp, x->cap_count) > 0
        && emit_val_guard(e, ind, tmp);
  case GL_APP: {
    uint32_t fn_tmp = 0u;
    uint32_t arg_tmp = 0u;
    if (!emit_expr(e, x->a, ind, depth + 1u, &fn_tmp))
      return 0;
    if (!emit_expr(e, x->b, ind, depth + 1u, &arg_tmp))
      return 0;
    tmp = e->next_tmp++;
    *tmp_out = tmp;
    return emit_indent(e, ind)
        && fprintf(e->out, "const struct Value *t%" PRIu32 " = rt_apply(m, t%" PRIu32 ", t%" PRIu32 ");\n",
                   tmp, fn_tmp, arg_tmp) > 0
        && emit_val_guard(e, ind, tmp);
  }
  case GL_OP: {
    uint32_t small[32];
    uint32_t *arg_tmps = small;
    int heap_args = 0;
    int ok = 1;
    if (x->argc > 32u) {
      arg_tmps = malloc((size_t)x->argc * sizeof *arg_tmps);
      if (arg_tmps == NULL)
        return emit_fail(e, "OOM", "out of memory");
      heap_args = 1;
    }
    for (i = 0u; i < x->argc && ok; i++)
      ok = emit_expr(e, x->args[i], ind, depth + 1u, &arg_tmps[i]);
    tmp = e->next_tmp++;
    *tmp_out = tmp;
    if (ok && x->argc == 0u) {
      ok = emit_indent(e, ind)
        && fprintf(e->out, "const struct Value *t%" PRIu32 " = rt_op(m, %" PRIu32 "u, %" PRIu32 "u, %" PRIu32 "u, gl_empty_vals, 0u);\n",
                   tmp, (uint32_t)x->op, x->inst, x->field) > 0
        && emit_val_guard(e, ind, tmp);
    } else if (ok) {
      ok = emit_indent(e, ind)
        && fprintf(e->out, "const struct Value *a%" PRIu32 "[%" PRIu32 "u] = {", tmp, x->argc) > 0;
      for (i = 0u; i < x->argc && ok; i++) {
        if (i > 0u)
          ok = emit_put(e, ", ");
        if (ok)
          ok = fprintf(e->out, "t%" PRIu32, arg_tmps[i]) > 0;
      }
      if (ok)
        ok = emit_put(e, "};\n")
          && emit_indent(e, ind)
          && fprintf(e->out, "const struct Value *t%" PRIu32 " = rt_op(m, %" PRIu32 "u, %" PRIu32 "u, %" PRIu32 "u, a%" PRIu32 ", %" PRIu32 "u);\n",
                     tmp, (uint32_t)x->op, x->inst, x->field, tmp, x->argc) > 0
          && emit_val_guard(e, ind, tmp);
    }
    if (heap_args)
      free(arg_tmps);
    return ok;
  }
  case GL_FIN_CASE: {
    uint32_t scrut_tmp = 0u;
    uint32_t ncases = x->argc - 1u;
    uint32_t small[32];
    uint32_t *case_tmps = small;
    int heap_cases = 0;
    int ok = 1;
    if (!emit_expr(e, x->args[0], ind, depth + 1u, &scrut_tmp))
      return 0;
    tmp = e->next_tmp++;
    *tmp_out = tmp;
    ok = emit_indent(e, ind)
      && fprintf(e->out, "uint32_t p%" PRIu32 " = rt_fin_pick(m, t%" PRIu32 ", %" PRIu32 "u);\n", tmp, scrut_tmp, ncases) > 0
      && emit_indent(e, ind)
      && fprintf(e->out, "const struct Value *t%" PRIu32 " = gl_empty_vals[0u];\n", tmp) > 0;
    for (i = 0u; i < ncases && ok; i++) {
      uint32_t br_tmp = 0u;
      ok = emit_indent(e, ind)
        && fprintf(e->out, "if (p%" PRIu32 " == %" PRIu32 "u) {\n", tmp, i) > 0
        && emit_expr(e, x->args[i + 1u], ind + 1u, depth + 1u, &br_tmp)
        && emit_indent(e, ind + 1u)
        && fprintf(e->out, "t%" PRIu32 " = t%" PRIu32 ";\n", tmp, br_tmp) > 0
        && emit_indent(e, ind)
        && emit_put(e, "}\n");
    }
    if (ok && ncases > 32u) {
      case_tmps = malloc((size_t)ncases * sizeof *case_tmps);
      if (case_tmps == NULL)
        return emit_fail(e, "OOM", "out of memory");
      heap_cases = 1;
    }
    if (ok) {
      ok = emit_indent(e, ind)
        && fprintf(e->out, "if (p%" PRIu32 " == %" PRIu32 "u) {\n", tmp, ncases) > 0;
      for (i = 0u; i < ncases && ok; i++)
        ok = emit_expr(e, x->args[i + 1u], ind + 1u, depth + 1u, &case_tmps[i]);
      if (ok) {
        ok = emit_indent(e, ind + 1u)
          && fprintf(e->out, "const struct Value *a%" PRIu32 "[%" PRIu32 "u] = {t%" PRIu32, tmp, x->argc, scrut_tmp) > 0;
        for (i = 0u; i < ncases && ok; i++)
          ok = fprintf(e->out, ", t%" PRIu32, case_tmps[i]) > 0;
        if (ok)
          ok = emit_put(e, "};\n")
            && emit_indent(e, ind + 1u)
            && fprintf(e->out, "t%" PRIu32 " = rt_op(m, %" PRIu32 "u, %" PRIu32 "u, %" PRIu32 "u, a%" PRIu32 ", %" PRIu32 "u);\n",
                       tmp, (uint32_t)x->op, x->inst, x->field, tmp, x->argc) > 0
            && emit_indent(e, ind)
            && emit_put(e, "}\n")
            && emit_val_guard(e, ind, tmp);
      }
    }
    if (heap_cases)
      free(case_tmps);
    return ok;
  }
  case GL_FOLD_NAT: {
    uint32_t f_tmp = 0u;
    uint32_t z_tmp = 0u;
    uint32_t s_tmp = 0u;
    if (x->argc != 3u)
      return emit_fail(e, "INTERNAL", "Nat fold with wrong arity");
    if (!emit_expr(e, x->args[0], ind, depth + 1u, &f_tmp)
        || !emit_expr(e, x->args[1], ind, depth + 1u, &z_tmp)
        || !emit_expr(e, x->args[2], ind, depth + 1u, &s_tmp))
      return 0;
    tmp = e->next_tmp++;
    *tmp_out = tmp;
    return emit_indent(e, ind)
        && fprintf(e->out, "uint64_t n%" PRIu32 " = 0u;\n", tmp) > 0
        && emit_indent(e, ind)
        && fprintf(e->out, "const struct Value *t%" PRIu32 " = t%" PRIu32 ";\n", tmp, z_tmp) > 0
        && emit_val_guard(e, ind, tmp)
        && emit_indent(e, ind)
        && fprintf(e->out, "if (rt_nat_get(m, t%" PRIu32 ", &n%" PRIu32 ")) {\n", s_tmp, tmp) > 0
        && emit_indent(e, ind + 1u)
        && fprintf(e->out, "uint64_t i%" PRIu32 ";\n", tmp) > 0
        && emit_indent(e, ind + 1u)
        && fprintf(e->out, "struct FoldGc *g%" PRIu32 " = rt_fold_begin(m);\n", tmp) > 0
        && emit_indent(e, ind + 1u)
        && fprintf(e->out, "for (i%" PRIu32 " = 0u; i%" PRIu32 " < n%" PRIu32 "; i%" PRIu32 "++) {\n",
                   tmp, tmp, tmp, tmp) > 0
        && emit_indent(e, ind + 2u)
        && fprintf(e->out, "t%" PRIu32 " = rt_spend(m, 1u) ? rt_apply(m, t%" PRIu32 ", t%" PRIu32 ") : rt_none(m);\n",
                   tmp, f_tmp, tmp) > 0
        && emit_indent(e, ind + 2u)
        && fprintf(e->out, "if (!t%" PRIu32 ") return t%" PRIu32 ";\n", tmp, tmp) > 0
        && emit_indent(e, ind + 2u)
        && fprintf(e->out, "t%" PRIu32 " = rt_fold_step(m, g%" PRIu32 ", t%" PRIu32 ");\n", tmp, tmp, tmp) > 0
        && emit_val_guard(e, ind + 2u, tmp)
        && emit_indent(e, ind + 1u) && emit_put(e, "}\n")
        && emit_indent(e, ind) && emit_put(e, "} else {\n")
        && emit_indent(e, ind + 1u)
        && fprintf(e->out, "const struct Value *a%" PRIu32 "[3u] = {t%" PRIu32 ", t%" PRIu32 ", t%" PRIu32 "};\n",
                   tmp, f_tmp, z_tmp, s_tmp) > 0
        && emit_indent(e, ind + 1u)
        && fprintf(e->out, "t%" PRIu32 " = rt_op(m, %" PRIu32 "u, %" PRIu32 "u, %" PRIu32 "u, a%" PRIu32 ", 3u);\n",
                   tmp, (uint32_t)x->op, x->inst, x->field, tmp) > 0
        && emit_val_guard(e, ind + 1u, tmp)
        && emit_indent(e, ind) && emit_put(e, "}\n");
  }
  case GL_FOLD_LIST: {
    uint32_t f_tmp = 0u;
    uint32_t z_tmp = 0u;
    uint32_t xs_tmp = 0u;
    if (x->argc != 3u)
      return emit_fail(e, "INTERNAL", "List fold with wrong arity");
    if (!emit_expr(e, x->args[0], ind, depth + 1u, &f_tmp)
        || !emit_expr(e, x->args[1], ind, depth + 1u, &z_tmp)
        || !emit_expr(e, x->args[2], ind, depth + 1u, &xs_tmp))
      return 0;
    tmp = e->next_tmp++;
    *tmp_out = tmp;
    return emit_indent(e, ind)
        && fprintf(e->out, "uint64_t c%" PRIu32 " = 0u;\n", tmp) > 0
        && emit_indent(e, ind)
        && fprintf(e->out, "const struct Value *t%" PRIu32 " = gl_empty_vals[0u];\n", tmp) > 0
        && emit_indent(e, ind)
        && fprintf(e->out, "const struct Value *const *h%" PRIu32 " = rt_list_heads(m, t%" PRIu32 ", t%" PRIu32 ", t%" PRIu32 ", &c%" PRIu32 ", &t%" PRIu32 ");\n",
                   tmp, f_tmp, z_tmp, xs_tmp, tmp, tmp) > 0
        && emit_indent(e, ind)
        && fprintf(e->out, "if (!h%" PRIu32 ") return rt_none(m);\n", tmp) > 0
        && emit_val_guard(e, ind, tmp)
        && emit_indent(e, ind) && emit_put(e, "{\n")
        && emit_indent(e, ind + 1u)
        && fprintf(e->out, "uint64_t j%" PRIu32 ";\n", tmp) > 0
        && emit_indent(e, ind + 1u)
        && fprintf(e->out, "struct FoldGc *g%" PRIu32 " = rt_fold_begin(m);\n", tmp) > 0
        && emit_indent(e, ind + 1u)
        && fprintf(e->out, "for (j%" PRIu32 " = c%" PRIu32 "; j%" PRIu32 " > 0u; j%" PRIu32 "--) {\n",
                   tmp, tmp, tmp, tmp) > 0
        && emit_indent(e, ind + 2u)
        && fprintf(e->out, "const struct Value *u%" PRIu32 " = rt_apply(m, t%" PRIu32 ", h%" PRIu32 "[j%" PRIu32 " - 1u]);\n",
                   tmp, f_tmp, tmp, tmp) > 0
        && emit_indent(e, ind + 2u)
        && fprintf(e->out, "if (!u%" PRIu32 ") return u%" PRIu32 ";\n", tmp, tmp) > 0
        && emit_indent(e, ind + 2u)
        && fprintf(e->out, "t%" PRIu32 " = rt_apply(m, u%" PRIu32 ", t%" PRIu32 ");\n", tmp, tmp, tmp) > 0
        && emit_val_guard(e, ind + 2u, tmp)
        && emit_indent(e, ind + 2u)
        && fprintf(e->out, "t%" PRIu32 " = rt_fold_step(m, g%" PRIu32 ", t%" PRIu32 ");\n", tmp, tmp, tmp) > 0
        && emit_val_guard(e, ind + 2u, tmp)
        && emit_indent(e, ind + 1u) && emit_put(e, "}\n")
        && emit_indent(e, ind) && emit_put(e, "}\n");
  }
  case GL_FOLD_FAMILY: {
    uint32_t small[32];
    uint32_t *arg_tmps = small;
    int heap_args = 0;
    int ok = 1;
    if (x->argc < 2u)
      return emit_fail(e, "INTERNAL", "family fold with too few arguments");
    if (x->argc > 32u) {
      arg_tmps = malloc((size_t)x->argc * sizeof *arg_tmps);
      if (arg_tmps == NULL)
        return emit_fail(e, "OOM", "out of memory");
      heap_args = 1;
    }
    for (i = 0u; i < x->argc && ok; i++)
      ok = emit_expr(e, x->args[i], ind, depth + 1u, &arg_tmps[i]);
    tmp = e->next_tmp++;
    *tmp_out = tmp;
    if (ok)
      ok = emit_fold_family_loop(e, x, arg_tmps, ind, tmp);
    if (heap_args)
      free(arg_tmps);
    return ok;
  }
  case GL_UNFOLD: {
    uint32_t g_tmp = 0u;
    uint32_t l_tmp = 0u;
    uint32_t s_tmp = 0u;
    if (x->argc != 3u)
      return emit_fail(e, "INTERNAL", "unfold with wrong arity");
    if (!emit_expr(e, x->args[0], ind, depth + 1u, &g_tmp)
        || !emit_expr(e, x->args[1], ind, depth + 1u, &l_tmp)
        || !emit_expr(e, x->args[2], ind, depth + 1u, &s_tmp))
      return 0;
    tmp = e->next_tmp++;
    *tmp_out = tmp;
    return emit_indent(e, ind)
        && fprintf(e->out, "uint64_t n%" PRIu32 " = 0u;\n", tmp) > 0
        && emit_indent(e, ind)
        && fprintf(e->out, "const struct Value *t%" PRIu32 " = gl_empty_vals[0u];\n", tmp) > 0
        && emit_indent(e, ind)
        && fprintf(e->out, "if (rt_nat_get(m, t%" PRIu32 ", &n%" PRIu32 ")) {\n", l_tmp, tmp) > 0
        && emit_indent(e, ind + 1u)
        && fprintf(e->out, "if (n%" PRIu32 " == 0u) {\n", tmp) > 0
        && emit_indent(e, ind + 2u)
        && fprintf(e->out, "t%" PRIu32 " = rt_nil(m);\n", tmp) > 0
        && emit_val_guard(e, ind + 2u, tmp)
        && emit_indent(e, ind + 1u) && emit_put(e, "} else {\n")
        && emit_indent(e, ind + 2u)
        && fprintf(e->out, "uint32_t cap%" PRIu32 " = 16u;\n", tmp) > 0
        && emit_indent(e, ind + 2u)
        && fprintf(e->out, "uint32_t cnt%" PRIu32 " = 0u;\n", tmp) > 0
        && emit_indent(e, ind + 2u)
        && fprintf(e->out, "const struct Value **it%" PRIu32 " = rt_slots(m, cap%" PRIu32 ");\n", tmp, tmp) > 0
        && emit_indent(e, ind + 2u)
        && fprintf(e->out, "if (!it%" PRIu32 ") return rt_none(m);\n", tmp) > 0
        && emit_indent(e, ind + 2u) && emit_put(e, "{\n")
        && emit_indent(e, ind + 3u)
        && fprintf(e->out, "const struct Value *sd%" PRIu32 " = t%" PRIu32 ";\n", tmp, s_tmp) > 0
        && emit_indent(e, ind + 3u)
        && fprintf(e->out, "const struct Value *tl%" PRIu32 " = gl_empty_vals[0u];\n", tmp) > 0
        && emit_indent(e, ind + 3u)
        && fprintf(e->out, "uint32_t done%" PRIu32 " = 0u;\n", tmp) > 0
        && emit_indent(e, ind + 3u)
        && fprintf(e->out, "uint64_t i%" PRIu32 ";\n", tmp) > 0
        && emit_indent(e, ind + 3u)
        && fprintf(e->out, "for (i%" PRIu32 " = 0u; i%" PRIu32 " < n%" PRIu32 " && done%" PRIu32 " == 0u; i%" PRIu32 "++) {\n",
                   tmp, tmp, tmp, tmp, tmp) > 0
        && emit_indent(e, ind + 4u)
        && fprintf(e->out, "const struct Value *r%" PRIu32 " = rt_spend(m, 1u) ? rt_apply(m, t%" PRIu32 ", sd%" PRIu32 ") : rt_none(m);\n",
                   tmp, g_tmp, tmp) > 0
        && emit_indent(e, ind + 4u)
        && fprintf(e->out, "if (!r%" PRIu32 ") return r%" PRIu32 ";\n", tmp, tmp) > 0
        && emit_indent(e, ind + 4u) && emit_put(e, "{\n")
        && emit_indent(e, ind + 5u)
        && fprintf(e->out, "const struct Value *el%" PRIu32 " = gl_empty_vals[0u];\n", tmp) > 0
        && emit_indent(e, ind + 5u)
        && fprintf(e->out, "const struct Value *nx%" PRIu32 " = gl_empty_vals[0u];\n", tmp) > 0
        && emit_indent(e, ind + 5u)
        && fprintf(e->out, "uint32_t st%" PRIu32 " = rt_unfold_step(m, t%" PRIu32 ", n%" PRIu32 " - i%" PRIu32 ", sd%" PRIu32 ", r%" PRIu32 ", &el%" PRIu32 ", &nx%" PRIu32 ", &tl%" PRIu32 ");\n",
                   tmp, g_tmp, tmp, tmp, tmp, tmp, tmp, tmp, tmp) > 0
        && emit_indent(e, ind + 5u)
        && fprintf(e->out, "if (st%" PRIu32 " == 2u) return rt_none(m);\n", tmp) > 0
        && emit_indent(e, ind + 5u)
        && fprintf(e->out, "if (st%" PRIu32 " == 1u) {\n", tmp) > 0
        && emit_indent(e, ind + 6u)
        && fprintf(e->out, "done%" PRIu32 " = 1u;\n", tmp) > 0
        && emit_indent(e, ind + 5u) && emit_put(e, "} else {\n")
        && emit_indent(e, ind + 6u)
        && fprintf(e->out, "if (cnt%" PRIu32 " == cap%" PRIu32 ") {\n", tmp, tmp) > 0
        && emit_indent(e, ind + 7u)
        && fprintf(e->out, "uint32_t nc%" PRIu32 " = cap%" PRIu32 " <= 0x7fffffffu ? cap%" PRIu32 " * 2u : 0xffffffffu;\n",
                   tmp, tmp, tmp) > 0
        && emit_indent(e, ind + 7u)
        && fprintf(e->out, "const struct Value **ni%" PRIu32 " = rt_slots(m, nc%" PRIu32 ");\n", tmp, tmp) > 0
        && emit_indent(e, ind + 7u)
        && fprintf(e->out, "if (!ni%" PRIu32 ") return rt_none(m);\n", tmp) > 0
        && emit_indent(e, ind + 7u) && emit_put(e, "{\n")
        && emit_indent(e, ind + 8u)
        && fprintf(e->out, "uint32_t cp%" PRIu32 ";\n", tmp) > 0
        && emit_indent(e, ind + 8u)
        && fprintf(e->out, "for (cp%" PRIu32 " = 0u; cp%" PRIu32 " < cnt%" PRIu32 "; cp%" PRIu32 "++) ni%" PRIu32 "[cp%" PRIu32 "] = it%" PRIu32 "[cp%" PRIu32 "];\n",
                   tmp, tmp, tmp, tmp, tmp, tmp, tmp, tmp) > 0
        && emit_indent(e, ind + 7u) && emit_put(e, "}\n")
        && emit_indent(e, ind + 7u)
        && fprintf(e->out, "it%" PRIu32 " = ni%" PRIu32 ";\n", tmp, tmp) > 0
        && emit_indent(e, ind + 7u)
        && fprintf(e->out, "cap%" PRIu32 " = nc%" PRIu32 ";\n", tmp, tmp) > 0
        && emit_indent(e, ind + 6u) && emit_put(e, "}\n")
        && emit_indent(e, ind + 6u)
        && fprintf(e->out, "it%" PRIu32 "[cnt%" PRIu32 "] = el%" PRIu32 ";\n", tmp, tmp, tmp) > 0
        && emit_indent(e, ind + 6u)
        && fprintf(e->out, "cnt%" PRIu32 "++;\n", tmp) > 0
        && emit_indent(e, ind + 6u)
        && fprintf(e->out, "sd%" PRIu32 " = nx%" PRIu32 ";\n", tmp, tmp) > 0
        && emit_indent(e, ind + 5u) && emit_put(e, "}\n")
        && emit_indent(e, ind + 4u) && emit_put(e, "}\n")
        && emit_indent(e, ind + 3u) && emit_put(e, "}\n")
        && emit_indent(e, ind + 3u)
        && fprintf(e->out, "if (done%" PRIu32 " == 0u) {\n", tmp) > 0
        && emit_indent(e, ind + 4u)
        && fprintf(e->out, "tl%" PRIu32 " = rt_nil(m);\n", tmp) > 0
        && emit_indent(e, ind + 4u)
        && fprintf(e->out, "if (!tl%" PRIu32 ") return tl%" PRIu32 ";\n", tmp, tmp) > 0
        && emit_indent(e, ind + 3u) && emit_put(e, "}\n")
        && emit_indent(e, ind + 3u)
        && fprintf(e->out, "t%" PRIu32 " = rt_list_build(m, it%" PRIu32 ", cnt%" PRIu32 ", tl%" PRIu32 ");\n",
                   tmp, tmp, tmp, tmp) > 0
        && emit_val_guard(e, ind + 3u, tmp)
        && emit_indent(e, ind + 2u) && emit_put(e, "}\n")
        && emit_indent(e, ind + 1u) && emit_put(e, "}\n")
        && emit_indent(e, ind) && emit_put(e, "} else {\n")
        && emit_indent(e, ind + 1u)
        && fprintf(e->out, "const struct Value *a%" PRIu32 "[3u] = {t%" PRIu32 ", t%" PRIu32 ", t%" PRIu32 "};\n",
                   tmp, g_tmp, l_tmp, s_tmp) > 0
        && emit_indent(e, ind + 1u)
        && fprintf(e->out, "t%" PRIu32 " = rt_op(m, %" PRIu32 "u, %" PRIu32 "u, %" PRIu32 "u, a%" PRIu32 ", 3u);\n",
                   tmp, (uint32_t)x->op, x->inst, x->field, tmp) > 0
        && emit_val_guard(e, ind + 1u, tmp)
        && emit_indent(e, ind) && emit_put(e, "}\n");
  }
  case GL_MAP_FOLD: {
    uint32_t f_tmp = 0u;
    uint32_t z_tmp = 0u;
    uint32_t m_tmp = 0u;
    if (x->argc != 3u)
      return emit_fail(e, "INTERNAL", "mapFold with wrong arity");
    if (!emit_expr(e, x->args[0], ind, depth + 1u, &f_tmp)
        || !emit_expr(e, x->args[1], ind, depth + 1u, &z_tmp)
        || !emit_expr(e, x->args[2], ind, depth + 1u, &m_tmp))
      return 0;
    tmp = e->next_tmp++;
    *tmp_out = tmp;
    return emit_indent(e, ind)
        && fprintf(e->out, "uint64_t c%" PRIu32 " = 0u;\n", tmp) > 0
        && emit_indent(e, ind)
        && fprintf(e->out, "const struct Value *t%" PRIu32 " = t%" PRIu32 ";\n", tmp, z_tmp) > 0
        && emit_val_guard(e, ind, tmp)
        && emit_indent(e, ind) && emit_put(e, "{\n")
        && emit_indent(e, ind + 1u)
        && fprintf(e->out, "const struct Value *const *v%" PRIu32 " = rt_map_view(m, t%" PRIu32 ", &c%" PRIu32 ");\n",
                   tmp, m_tmp, tmp) > 0
        && emit_indent(e, ind + 1u)
        && fprintf(e->out, "if (v%" PRIu32 ") {\n", tmp) > 0
        && emit_indent(e, ind + 2u)
        && fprintf(e->out, "uint64_t j%" PRIu32 ";\n", tmp) > 0
        && emit_indent(e, ind + 2u)
        && fprintf(e->out, "struct FoldGc *g%" PRIu32 " = rt_fold_begin(m);\n", tmp) > 0
        && emit_indent(e, ind + 2u)
        && fprintf(e->out, "for (j%" PRIu32 " = c%" PRIu32 "; j%" PRIu32 " > 0u; j%" PRIu32 "--) {\n",
                   tmp, tmp, tmp, tmp) > 0
        && emit_indent(e, ind + 3u)
        && fprintf(e->out, "const struct Value *u%" PRIu32 " = rt_spend(m, 1u) ? rt_apply(m, t%" PRIu32 ", v%" PRIu32 "[(j%" PRIu32 " - 1u) * 2u]) : rt_none(m);\n",
                   tmp, f_tmp, tmp, tmp) > 0
        && emit_indent(e, ind + 3u)
        && fprintf(e->out, "if (!u%" PRIu32 ") return u%" PRIu32 ";\n", tmp, tmp) > 0
        && emit_indent(e, ind + 3u) && emit_put(e, "{\n")
        && emit_indent(e, ind + 4u)
        && fprintf(e->out, "const struct Value *w%" PRIu32 " = rt_apply(m, u%" PRIu32 ", v%" PRIu32 "[(j%" PRIu32 " - 1u) * 2u + 1u]);\n",
                   tmp, tmp, tmp, tmp) > 0
        && emit_indent(e, ind + 4u)
        && fprintf(e->out, "if (!w%" PRIu32 ") return w%" PRIu32 ";\n", tmp, tmp) > 0
        && emit_indent(e, ind + 4u)
        && fprintf(e->out, "t%" PRIu32 " = rt_apply(m, w%" PRIu32 ", t%" PRIu32 ");\n", tmp, tmp, tmp) > 0
        && emit_val_guard(e, ind + 4u, tmp)
        && emit_indent(e, ind + 4u)
        && fprintf(e->out, "t%" PRIu32 " = rt_fold_step(m, g%" PRIu32 ", t%" PRIu32 ");\n", tmp, tmp, tmp) > 0
        && emit_val_guard(e, ind + 4u, tmp)
        && emit_indent(e, ind + 3u) && emit_put(e, "}\n")
        && emit_indent(e, ind + 2u) && emit_put(e, "}\n")
        && emit_indent(e, ind + 1u) && emit_put(e, "} else {\n")
        && emit_indent(e, ind + 2u)
        && fprintf(e->out, "const struct Value *a%" PRIu32 "[3u] = {t%" PRIu32 ", t%" PRIu32 ", t%" PRIu32 "};\n",
                   tmp, f_tmp, z_tmp, m_tmp) > 0
        && emit_indent(e, ind + 2u)
        && fprintf(e->out, "t%" PRIu32 " = rt_op(m, %" PRIu32 "u, %" PRIu32 "u, %" PRIu32 "u, a%" PRIu32 ", 3u);\n",
                   tmp, (uint32_t)x->op, x->inst, x->field, tmp) > 0
        && emit_val_guard(e, ind + 2u, tmp)
        && emit_indent(e, ind + 1u) && emit_put(e, "}\n")
        && emit_indent(e, ind) && emit_put(e, "}\n");
  }
  }
  return emit_fail(e, "INTERNAL", "unknown lowered expression kind");
}

enum {
  RT_USE_GLOBAL      = 1u << 0u,
  RT_USE_NAT         = 1u << 1u,
  RT_USE_NAT_GET     = 1u << 2u,
  RT_USE_INT_LIMBS   = 1u << 3u,
  RT_USE_TEXT        = 1u << 4u,
  RT_USE_BYTES       = 1u << 5u,
  RT_USE_UNIV        = 1u << 6u,
  RT_USE_CLOSURE     = 1u << 7u,
  RT_USE_APPLY       = 1u << 8u,
  RT_USE_OP          = 1u << 9u,
  RT_USE_FIN_PICK    = 1u << 10u,
  RT_USE_SPEND       = 1u << 11u,
  RT_USE_ENTER       = 1u << 12u,
  RT_USE_LEAVE       = 1u << 13u,
  RT_USE_NONE        = 1u << 14u,
  RT_USE_LIST_HEADS  = 1u << 15u,
  RT_USE_MAP_VIEW    = 1u << 16u,
  RT_USE_UNFOLD_STEP = 1u << 17u,
  RT_USE_LIST_BUILD  = 1u << 18u,
  RT_USE_NIL         = 1u << 19u,
  RT_USE_CTOR_PLAIN  = 1u << 20u,
  RT_USE_ARG         = 1u << 21u,
  RT_USE_FOLD_NODE   = 1u << 22u,
  RT_USE_FOLD_FUN    = 1u << 23u,
  RT_USE_SLOTS       = 1u << 24u,
  RT_USE_WORDS       = 1u << 25u,
  RT_USE_FOLD        = 1u << 26u
};

static void scan_rt_uses(const GlExpr *x, uint32_t depth, uint32_t *mask) {
  uint32_t i;
  if (x == NULL || depth > GL_DEPTH_MAX)
    return;
  switch (x->kind) {
  case GL_ARG:
  case GL_ENV:
    return;
  case GL_GLOBAL:
    *mask |= RT_USE_GLOBAL;
    return;
  case GL_NAT:
    *mask |= RT_USE_NAT;
    return;
  case GL_INT:
    *mask |= RT_USE_INT_LIMBS;
    return;
  case GL_TEXT:
    *mask |= RT_USE_TEXT;
    return;
  case GL_BYTES:
    *mask |= RT_USE_BYTES;
    return;
  case GL_UNIV:
    *mask |= RT_USE_UNIV;
    return;
  case GL_CLOSURE:
    *mask |= RT_USE_CLOSURE;
    return;
  case GL_APP:
    *mask |= RT_USE_APPLY;
    scan_rt_uses(x->a, depth + 1u, mask);
    scan_rt_uses(x->b, depth + 1u, mask);
    return;
  case GL_OP:
    *mask |= RT_USE_OP;
    for (i = 0u; i < x->argc; i++)
      scan_rt_uses(x->args[i], depth + 1u, mask);
    return;
  case GL_FIN_CASE:
    *mask |= RT_USE_FIN_PICK | RT_USE_OP;
    for (i = 0u; i < x->argc; i++)
      scan_rt_uses(x->args[i], depth + 1u, mask);
    return;
  case GL_FOLD_NAT:
    *mask |= RT_USE_NAT_GET | RT_USE_SPEND | RT_USE_APPLY | RT_USE_NONE | RT_USE_OP | RT_USE_FOLD;
    for (i = 0u; i < x->argc; i++)
      scan_rt_uses(x->args[i], depth + 1u, mask);
    return;
  case GL_FOLD_LIST:
    *mask |= RT_USE_LIST_HEADS | RT_USE_NONE | RT_USE_APPLY | RT_USE_FOLD;
    for (i = 0u; i < x->argc; i++)
      scan_rt_uses(x->args[i], depth + 1u, mask);
    return;
  case GL_FOLD_FAMILY:
    *mask |= RT_USE_CTOR_PLAIN | RT_USE_FOLD_NODE | RT_USE_SLOTS | RT_USE_WORDS
           | RT_USE_ENTER | RT_USE_LEAVE | RT_USE_NONE | RT_USE_APPLY
           | RT_USE_ARG | RT_USE_FOLD_FUN;
    for (i = 0u; i < x->argc; i++)
      scan_rt_uses(x->args[i], depth + 1u, mask);
    return;
  case GL_UNFOLD:
    *mask |= RT_USE_NAT_GET | RT_USE_NIL | RT_USE_SLOTS | RT_USE_NONE
           | RT_USE_SPEND | RT_USE_APPLY | RT_USE_UNFOLD_STEP
           | RT_USE_LIST_BUILD | RT_USE_OP;
    for (i = 0u; i < x->argc; i++)
      scan_rt_uses(x->args[i], depth + 1u, mask);
    return;
  case GL_MAP_FOLD:
    *mask |= RT_USE_MAP_VIEW | RT_USE_SPEND | RT_USE_APPLY | RT_USE_NONE | RT_USE_OP | RT_USE_FOLD;
    for (i = 0u; i < x->argc; i++)
      scan_rt_uses(x->args[i], depth + 1u, mask);
    return;
  }
}

static int emit_preamble(EmitState *e, uint32_t used) {
  static const struct {
    uint32_t bit;
    const char *proto;
  } PROTOS[] = {
    {RT_USE_GLOBAL,      "extern const struct Value *rt_global(struct Machine *m, uint32_t def);\n"},
    {RT_USE_NAT,         "extern const struct Value *rt_nat(struct Machine *m, uint64_t n);\n"},
    {RT_USE_NAT_GET,     "extern uint32_t rt_nat_get(struct Machine *m, const struct Value *v, uint64_t *out);\n"},
    {RT_USE_INT_LIMBS,   "extern const struct Value *rt_int_limbs(struct Machine *m, uint32_t neg, const uint32_t *limbs, uint32_t len);\n"},
    {RT_USE_TEXT,        "extern const struct Value *rt_text(struct Machine *m, const uint32_t *words, uint32_t byte_len);\n"},
    {RT_USE_BYTES,       "extern const struct Value *rt_bytes(struct Machine *m, const uint32_t *words, uint32_t byte_len);\n"},
    {RT_USE_UNIV,        "extern const struct Value *rt_univ(struct Machine *m, uint64_t level);\n"},
    {RT_USE_CLOSURE,     "extern const struct Value *rt_closure(struct Machine *m, uint32_t fn_id, const struct Value *const *env, uint32_t env_count);\n"},
    {RT_USE_APPLY,       "extern const struct Value *rt_apply(struct Machine *m, const struct Value *fn, const struct Value *arg);\n"},
    {RT_USE_OP,          "extern const struct Value *rt_op(struct Machine *m, uint32_t op, uint32_t inst, uint32_t field, const struct Value *const *args, uint32_t argc);\n"},
    {RT_USE_FIN_PICK,    "extern uint32_t rt_fin_pick(struct Machine *m, const struct Value *scrutinee, uint32_t ncases);\n"},
    {RT_USE_SPEND,       "extern uint32_t rt_spend(struct Machine *m, uint64_t steps);\n"},
    {RT_USE_ENTER,       "extern uint32_t rt_enter(struct Machine *m);\n"},
    {RT_USE_LEAVE,       "extern void rt_leave(struct Machine *m);\n"},
    {RT_USE_NONE,        "extern const struct Value *rt_none(struct Machine *m);\n"},
    {RT_USE_LIST_HEADS,  "extern const struct Value *const *rt_list_heads(struct Machine *m, const struct Value *f, const struct Value *z, const struct Value *xs, uint64_t *count, const struct Value **base);\n"},
    {RT_USE_MAP_VIEW,    "extern const struct Value *const *rt_map_view(struct Machine *m, const struct Value *mp, uint64_t *count);\n"},
    {RT_USE_UNFOLD_STEP, "extern uint32_t rt_unfold_step(struct Machine *m, const struct Value *g, uint64_t left, const struct Value *seed, const struct Value *r, const struct Value **item, const struct Value **next, const struct Value **tail);\n"},
    {RT_USE_LIST_BUILD,  "extern const struct Value *rt_list_build(struct Machine *m, const struct Value *const *items, uint64_t count, const struct Value *tail);\n"},
    {RT_USE_NIL,         "extern const struct Value *rt_nil(struct Machine *m);\n"},
    {RT_USE_CTOR_PLAIN,  "extern uint32_t rt_ctor_plain(struct Machine *m, const struct Value *x, uint32_t family, uint32_t base, uint32_t ncases, uint32_t *inst);\n"},
    {RT_USE_ARG,         "extern const struct Value *rt_arg(struct Machine *m, const struct Value *x, uint32_t k);\n"},
    {RT_USE_FOLD_NODE,   "extern const struct Value *rt_fold_node(struct Machine *m, uint32_t family, const struct Value *const *cases, uint32_t ncases, const struct Value *x);\n"},
    {RT_USE_FOLD_FUN,    "extern const struct Value *rt_fold_fun(struct Machine *m, uint32_t family, const struct Value *const *cases, uint32_t ncases, uint32_t inst, uint32_t field, const struct Value *k);\n"},
    {RT_USE_SLOTS,       "extern const struct Value **rt_slots(struct Machine *m, uint32_t n);\n"},
    {RT_USE_WORDS,       "extern uint32_t *rt_words(struct Machine *m, uint32_t n);\n"},
    {RT_USE_FOLD,        "struct FoldGc;\nextern struct FoldGc *rt_fold_begin(struct Machine *m);\nextern const struct Value *rt_fold_step(struct Machine *m, struct FoldGc *g, const struct Value *acc);\n"}
  };
  size_t k;
  if (!emit_put(e, "#include <stdint.h>\n\nstruct Machine;\nstruct Value;\n\n"))
    return 0;
  for (k = 0u; k < sizeof PROTOS / sizeof PROTOS[0]; k++) {
    if ((used & PROTOS[k].bit) != 0u && !emit_put(e, PROTOS[k].proto))
      return 0;
  }
  return emit_put(e,
    "\n"
    "const struct Value *rt_module_apply(struct Machine *m, uint32_t fn_id, const struct Value *const *env, uint32_t env_count, const struct Value *arg);\n"
    "\n"
    "static const struct Value *const gl_empty_vals[1u] = { 0u };\n"
    "\n");
}

int gl_emit(const GlModule *mod, FILE *out, FILE *err) {
  EmitState e;
  uint32_t used = RT_USE_OP;
  uint32_t i;
  if (mod == NULL || out == NULL)
    return 0;
  e.out = out;
  e.err = err;
  e.next_tmp = 0u;
  e.in_lam = 0;
  for (i = 0u; i < mod->fn_count; i++)
    scan_rt_uses(mod->fns[i].body, 0u, &used);
  for (i = 0u; i < mod->def_count; i++)
    scan_rt_uses(mod->defs[i].body, 0u, &used);
  if (!emit_preamble(&e, used))
    return emit_fail(&e, "IO", "failed to write native C99 preamble");
  for (i = 0u; i < mod->fn_count; i++) {
    uint32_t res_tmp = 0u;
    e.next_tmp = 0u;
    e.in_lam = 1;
    if (fprintf(out, "static const struct Value *gl_fn%" PRIu32 "(struct Machine *m, const struct Value *const *env, uint32_t env_count, const struct Value *arg) {\n",
                mod->fns[i].id) <= 0)
      return emit_fail(&e, "IO", "failed to write native function header");
    if (!emit_put(&e, "  (void)m;\n  (void)env;\n  (void)env_count;\n  (void)arg;\n"))
      return emit_fail(&e, "IO", "failed to write native function body");
    if (mod->fns[i].free_count > 0u) {
      if (fprintf(out, "  if (env_count != %" PRIu32 "u || !env) return rt_op(m, 0xffffffffu, 0u, 0u, gl_empty_vals, 0u);\n",
                  mod->fns[i].free_count) <= 0)
        return emit_fail(&e, "IO", "failed to write native environment guard");
    }
    if (!emit_expr(&e, mod->fns[i].body, 1u, 0u, &res_tmp))
      return 0;
    if (fprintf(out, "  return t%" PRIu32 ";\n}\n\n", res_tmp) <= 0)
      return emit_fail(&e, "IO", "failed to write native function return");
  }
  for (i = 0u; i < mod->def_count; i++) {
    uint32_t res_tmp = 0u;
    e.next_tmp = 0u;
    e.in_lam = 0;
    if (fprintf(out, "static const struct Value *gl_def%" PRIu32 "(struct Machine *m) {\n",
                mod->defs[i].def_index) <= 0)
      return emit_fail(&e, "IO", "failed to write native definition header");
    if (!emit_put(&e, "  (void)m;\n"))
      return emit_fail(&e, "IO", "failed to write native definition body");
    if (!emit_expr(&e, mod->defs[i].body, 1u, 0u, &res_tmp))
      return 0;
    if (fprintf(out, "  return t%" PRIu32 ";\n}\n\n", res_tmp) <= 0)
      return emit_fail(&e, "IO", "failed to write native definition return");
  }
  if (!emit_put(&e, "const struct Value *rt_module_apply(struct Machine *m, uint32_t fn_id, const struct Value *const *env, uint32_t env_count, const struct Value *arg) {\n"
                    "  (void)env;\n"
                    "  (void)env_count;\n"
                    "  (void)arg;\n"
                    "  switch (fn_id) {\n"))
    return emit_fail(&e, "IO", "failed to write rt_module_apply");
  for (i = 0u; i < mod->fn_count; i++) {
    if (fprintf(out, "  case %" PRIu32 "u:\n    return gl_fn%" PRIu32 "(m, env, env_count, arg);\n",
                mod->fns[i].id, mod->fns[i].id) <= 0)
      return emit_fail(&e, "IO", "failed to write lambda switch arm");
  }
  for (i = 0u; i < mod->def_count; i++) {
    uint32_t def_id = mod->defs[i].def_index;
    uint32_t code = RT_DEF_BIT | def_id;
    if (fprintf(out, "  case 0x%" PRIx32 "u:\n    return gl_def%" PRIu32 "(m);\n", code, def_id) <= 0)
      return emit_fail(&e, "IO", "failed to write definition switch arm");
  }
  if (!emit_put(&e, "  default:\n    return rt_op(m, 0xffffffffu, 0u, 0u, gl_empty_vals, 0u);\n  }\n}\n"))
    return emit_fail(&e, "IO", "failed to write rt_module_apply tail");
  if (ferror(out))
    return emit_fail(&e, "IO", "write error on native C99 output");
  return 1;
}

/* Writes TEXT as a C string literal with octal escapes for non-printable
   ASCII bytes, quote, backslash, and question mark (no trigraph). */
static int emit_cstring(EmitState *e, const char *text) {
  const char *s = text != NULL ? text : "";
  if (!emit_put(e, "\""))
    return 0;
  for (; *s != '\0'; s++) {
    unsigned c = (unsigned char)*s;
    if (c >= 0x20u && c < 0x7Fu && c != '"' && c != '\\' && c != '?') {
      if (fputc((int)c, e->out) == EOF)
        return 0;
    } else if (fprintf(e->out, "\\%03o", c) <= 0) {
      return 0;
    }
  }
  return emit_put(e, "\"");
}

static int emit_name_array(EmitState *e, const char *sym, uint32_t count,
                           const char *const *names, uint32_t stride_kind,
                           const Machine *m) {
  uint32_t i;
  if (count == 0u)
    return fprintf(e->out, "static const char *const %s[1u] = { \"\" };\n", sym) > 0;
  if (fprintf(e->out, "static const char *const %s[%" PRIu32 "u] = {\n", sym, count) <= 0)
    return 0;
  for (i = 0u; i < count; i++) {
    const char *s = "";
    if (stride_kind == 0u)
      s = m->families[i].name;
    else if (stride_kind == 1u)
      s = m->ctors[i].name;
    else if (stride_kind == 2u)
      s = m->defs[i].name;
    else if (names != NULL && names[i] != NULL)
      s = names[i];
    if (!emit_put(e, "  ") || !emit_cstring(e, s))
      return 0;
    if (!emit_put(e, i + 1u < count ? ",\n" : "\n"))
      return 0;
  }
  return emit_put(e, "};\n");
}

int gl_emit_standalone(const Machine *m, const GlModule *mod, const char *entry_name,
                       uint64_t budget, uint64_t cleanup, int serve,
                       uint64_t frame_cap, uint64_t state_cap, FILE *out, FILE *err) {
  EmitState e;
  uint32_t field_total = 0u;
  uint32_t first_field = 0u;
  uint32_t i;
  uint32_t j;
  unsigned char *is_native = NULL;
  int ok = 1;

  if (m == NULL || mod == NULL || entry_name == NULL || out == NULL)
    return 0;
  if (!gl_emit(mod, out, err))
    return 0;

  e.out = out;
  e.err = err;
  e.next_tmp = 0u;
  e.in_lam = 0;

  if (m->family_count > UINT32_MAX / 5u ||
      m->ctor_count > UINT32_MAX / 4u ||
      m->def_count > UINT32_MAX / 2u)
    return emit_fail(&e, "INTERNAL", "metadata table count overflow");

  for (i = 0u; i < m->ctor_count; i++) {
    if (m->ctors[i].field_count > UINT32_MAX - field_total)
      return emit_fail(&e, "INTERNAL", "too many constructor fields for standalone metadata");
    field_total += m->ctors[i].field_count;
  }
  if (field_total > UINT32_MAX / 5u)
    return emit_fail(&e, "INTERNAL", "field table count overflow");

  is_native = calloc((size_t)m->def_count + 1u, 1u);
  if (is_native == NULL)
    return emit_fail(&e, "OOM", "out of memory");
  for (i = 0u; i < mod->def_count; i++) {
    if (mod->def_indices[i] < m->def_count)
      is_native[mod->def_indices[i]] = 1u;
  }

  ok = emit_put(&e, "\n/* errand-c99-driver-begin */\n");
  ok = ok && fprintf(out,
      "static const uint64_t gl_meta[12u] = {\n"
      "  %" PRIu64 "ULL, %" PRIu64 "ULL, %" PRIu64 "ULL,\n"
      "  %" PRIu64 "ULL, %" PRIu64 "ULL, %" PRIu64 "ULL,\n"
      "  %" PRIu64 "ULL, %" PRIu64 "ULL, %" PRIu64 "ULL,\n"
      "  %" PRIu64 "ULL, %" PRIu64 "ULL, %" PRIu64 "ULL\n"
      "};\n",
      (uint64_t)mod->entry_def, budget, cleanup,
      (uint64_t)m->family_count, (uint64_t)m->ctor_count, (uint64_t)field_total,
      (uint64_t)m->def_count, (uint64_t)mod->fn_count, (uint64_t)RT_ABI_VERSION,
      serve ? (uint64_t)1u : (uint64_t)0u, frame_cap, state_cap) > 0;

  ok = ok && emit_name_array(&e, "gl_fam_names", m->family_count, NULL, 0u, m);
  if (ok) {
    if (m->family_count == 0u) {
      ok = emit_put(&e, "static const uint32_t gl_fam_u32[1u] = { 0u };\n");
    } else {
      ok = fprintf(out, "static const uint32_t gl_fam_u32[%" PRIu32 "u] = {\n",
                   m->family_count * 5u) > 0;
      for (i = 0u; i < m->family_count && ok; i++) {
        const FamilyInfo *f = &m->families[i];
        ok = fprintf(out, "  %" PRIu32 "u, %" PRIu32 "u, %" PRIu32 "u, %" PRIu32 "u, %" PRIu32 "u%s",
                     f->param_count, f->first_ctor, f->ctor_count,
                     f->block_first, f->block_count,
                     i + 1u < m->family_count ? ",\n" : "\n") > 0;
      }
      ok = ok && emit_put(&e, "};\n");
    }
  }

  ok = ok && emit_name_array(&e, "gl_ctor_names", m->ctor_count, NULL, 1u, m);
  if (ok) {
    if (m->ctor_count == 0u) {
      ok = emit_put(&e, "static const uint32_t gl_ctor_u32[1u] = { 0u };\n");
    } else {
      ok = fprintf(out, "static const uint32_t gl_ctor_u32[%" PRIu32 "u] = {\n",
                   m->ctor_count * 4u) > 0;
      first_field = 0u;
      for (i = 0u; i < m->ctor_count && ok; i++) {
        const CtorInfo *c = &m->ctors[i];
        ok = fprintf(out, "  %" PRIu32 "u, %" PRIu32 "u, %" PRIu32 "u, %" PRIu32 "u%s",
                     c->family, first_field, c->field_count, c->interval_count,
                     i + 1u < m->ctor_count ? ",\n" : "\n") > 0;
        first_field += c->field_count;
      }
      ok = ok && emit_put(&e, "};\n");
    }
  }

  if (ok) {
    if (field_total == 0u) {
      ok = emit_put(&e, "static const uint32_t gl_field_u32[1u] = { 0u };\n");
    } else {
      uint32_t emitted = 0u;
      ok = fprintf(out, "static const uint32_t gl_field_u32[%" PRIu32 "u] = {\n",
                   field_total * 5u) > 0;
      for (i = 0u; i < m->ctor_count && ok; i++) {
        const CtorInfo *c = &m->ctors[i];
        for (j = 0u; j < c->field_count && ok; j++) {
          const FieldInfo *fi = &c->fields[j];
          uint32_t flags = (fi->recursive ? 1u : 0u) |
                           (fi->fun ? 2u : 0u) |
                           (fi->dependent ? 4u : 0u) |
                           (fi->over_recursive ? 8u : 0u) |
                           (fi->path ? 16u : 0u);
          uint32_t sort = gl_field_sort(fi, c->family);
          emitted++;
          ok = fprintf(out, "  %" PRIu32 "u, %" PRIu32 "u, %" PRIu32 "u, %" PRIu32 "u, %" PRIu32 "u%s",
                       flags, fi->fun_arity, fi->ends[0], fi->ends[1], sort,
                       emitted < field_total ? ",\n" : "\n") > 0;
        }
      }
      ok = ok && emit_put(&e, "};\n");
    }
  }

  ok = ok && emit_name_array(&e, "gl_def_names", m->def_count, NULL, 2u, m);
  if (ok) {
    if (m->def_count == 0u) {
      ok = emit_put(&e, "static const uint32_t gl_def_u32[1u] = { 0u };\n");
    } else {
      ok = fprintf(out, "static const uint32_t gl_def_u32[%" PRIu32 "u] = {\n",
                   m->def_count * 2u) > 0;
      for (i = 0u; i < m->def_count && ok; i++) {
        uint32_t orig = m->defs[i].origin == ORIGIN_PROGRAM ? 1u : 0u;
        uint32_t nat = is_native[i] ? 1u : 0u;
        ok = fprintf(out, "  %" PRIu32 "u, %" PRIu32 "u%s",
                     orig, nat, i + 1u < m->def_count ? ",\n" : "\n") > 0;
      }
      ok = ok && emit_put(&e, "};\n");
    }
  }

  ok = ok && emit_name_array(&e, "gl_fn_names", mod->fn_count,
                             (const char *const *)mod->fn_names, 3u, m);

  ok = ok && emit_put(&e,
      "extern int rt_run_standalone(const char *entry_name, const uint64_t *meta, "
      "const char *const *fam_names, const uint32_t *fam_u32, "
      "const char *const *ctor_names, const uint32_t *ctor_u32, "
      "const uint32_t *field_u32, const char *const *def_names, "
      "const uint32_t *def_u32, const char *const *fn_names, "
      "int argc, char **argv);\n"
      "int main(int argc, char **argv) {\n"
      "  return rt_run_standalone(");
  ok = ok && emit_cstring(&e, entry_name);
  ok = ok && emit_put(&e,
      ", gl_meta, gl_fam_names, gl_fam_u32, gl_ctor_names, gl_ctor_u32, "
      "gl_field_u32, gl_def_names, gl_def_u32, gl_fn_names, argc, argv);\n"
      "}\n"
      "/* errand-c99-driver-end */\n");

  free(is_native);
  if (!ok || ferror(out))
    return emit_fail(&e, "IO", "failed to write standalone driver block");
  return 1;
}
