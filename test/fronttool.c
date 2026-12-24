/* Domain declaration regressions use the same parser and checker as langc. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "front/check.h"
#include "front/core.h"
#include "front/gen_lower.h"
#include "front/lexer.h"
#include "front/parser.h"

/* checked parses TEXT with ORIGIN and checks it in MODE. A domain row is
   trusted text in kit mode; a guest row (orbit-lang S3) is program text in
   guest mode. */
static int checked_in(const char *domain_text, const char *text, Origin origin, CheckMode mode, const char *want) {
  Arena arena;
  Diag diag;
  TokenList tokens = {0};
  DeclList decls = {0};
  Machine machine;
  arena_init(&arena, (size_t)1 << 24);
  diag_init(&diag);
  int ok = domain_text == NULL
    || (lex_source(&arena, "test-prelude", domain_text, strlen(domain_text), &tokens, &diag)
        && parse_source(&arena, "test-prelude", ORIGIN_DOMAIN, &tokens, &decls, &diag));
  ok = ok && lex_source(&arena, "test-domain", text, strlen(text), &tokens, &diag)
    && parse_source(&arena, "test-domain", origin, &tokens, &decls, &diag)
    && check_program(&arena, &decls, &machine, &diag, mode);
  int passed = want == NULL ? ok : !ok && diag.code != NULL && strcmp(diag.code, want) == 0;
  if (passed && want == NULL && machine.has_state) {
    const CtorInfo *ci = &machine.ctors[machine.families[machine.state_family].first_ctor];
    for (uint32_t i = 0; i < ci->field_count; i++)
      passed &= eval_core(&machine, NULL, ci->fields[i].type) != NULL;
  }
  if (!passed) {
    fprintf(stderr, "FAIL %s: wanted %s, got %s: %s\n", mode == CHECK_KIT ? "domain" : "guest",
            want == NULL ? "ok" : want, ok ? "ok" : diag.code == NULL ? "no diagnostic" : diag.code, text);
  }
  arena_release(&arena);
  return passed;
}

static int checked(const char *text, Origin origin, CheckMode mode, const char *want) {
  return checked_in(NULL, text, origin, mode, want);
}

/* Fixture laws use refl to check both arithmetic results and erased proofs. */
static int checked_fixture(const char *path) {
  char source[8192];
  FILE *in = fopen(path, "rb");
  size_t len;
  int ok;
  if (in == NULL) {
    fprintf(stderr, "FAIL fixture: cannot read %s\n", path);
    return 0;
  }
  len = fread(source, 1, sizeof source - 1u, in);
  ok = !ferror(in) && fgetc(in) == EOF;
  ok = fclose(in) == 0 && ok;
  source[len] = '\0';
  if (!ok) {
    fprintf(stderr, "FAIL fixture: cannot read all of %s\n", path);
    return 0;
  }
  return checked(source, ORIGIN_PROGRAM, CHECK_KIT, NULL);
}

static int law_guest(const char *text, const char *want) {
  return checked_in(
    "family Size := sz0 | szS (szPred : Size)\n"
    "family Trunc1 (A : Type 0) := trunc1 (trunc1Of : A)\n"
    "  | squash1 (squash1X : Trunc1 A) (squash1Y : Trunc1 A) (i : I) [ ~i -> squash1X, i -> squash1Y ]\n"
    "sealed family Sl (A : Type 0) := slEta (slOf : A)\n"
    "law def slOut : (A : Type 0) -> Sl A -> A := fun A c => fold (fun a => a) c\n",
    text, ORIGIN_PROGRAM, CHECK_GUEST, want);
}

static int domain(const char *text, const char *want) {
  return checked(text, ORIGIN_DOMAIN, CHECK_KIT, want);
}

static int domain_hint(const char *text, const char *want, const char *hint) {
  Arena arena;
  Diag diag;
  TokenList tokens = {0};
  DeclList decls = {0};
  Machine machine;
  arena_init(&arena, (size_t)1 << 24);
  diag_init(&diag);
  int ok = lex_source(&arena, "test-domain", text, strlen(text), &tokens, &diag)
    && parse_source(&arena, "test-domain", ORIGIN_DOMAIN, &tokens, &decls, &diag)
    && check_program(&arena, &decls, &machine, &diag, CHECK_KIT);
  int passed = !ok && diag.code != NULL && strcmp(diag.code, want) == 0 && strstr(diag.msg, hint) != NULL;
  if (!passed) {
    fprintf(stderr, "FAIL domain_hint: wanted %s (%s), got %s (%s): %s\n",
            want, hint, ok ? "ok" : diag.code == NULL ? "no diagnostic" : diag.code, diag.msg, text);
  }
  arena_release(&arena);
  return passed;
}

static int guest(const char *text, const char *want) {
  return checked(text, ORIGIN_PROGRAM, CHECK_GUEST, want);
}

static int normal_roundtrip_in(const char *domain_text, const char *type, const char *body) {
  char source[4096];
  char normal[2048];
  Arena arena;
  Diag diag;
  TokenList tokens = {0};
  DeclList decls = {0};
  Machine machine;
  snprintf(source, sizeof source, "%s\ndef value : %s := %s", domain_text, type, body);
  arena_init(&arena, (size_t)1 << 24);
  diag_init(&diag);
  int ok = lex_source(&arena, "test-roundtrip", source, strlen(source), &tokens, &diag)
    && parse_source(&arena, "test-roundtrip", ORIGIN_DOMAIN, &tokens, &decls, &diag)
    && check_program(&arena, &decls, &machine, &diag, CHECK_KIT);
  if (ok)
    ok = value_print(&machine, NULL, 0, def_value(&machine, 0), normal, sizeof normal);
  if (!ok) {
    fputs("FAIL normal roundtrip: ", stderr);
    diag_print(&diag, stderr);
  }
  arena_release(&arena);
  if (!ok)
    return 0;
  snprintf(source, sizeof source, "%s\ndef value : %s := %s", domain_text, type, normal);
  return domain(source, NULL);
}

static int normal_roundtrip(const char *type, const char *body) {
  return normal_roundtrip_in("", type, body);
}

static int len_roundtrip(const char *type, const char *body) {
  return normal_roundtrip_in(
    "family FreeMon (A : Type 0) := fmEta (fmEtaOf : A) | fmUnit\n"
    "  | fmSquash (fmFrom : FreeMon A) (fmTo : FreeMon A)"
    " (fmPathL : Path (FreeMon A) fmFrom fmTo) (fmPathR : Path (FreeMon A) fmFrom fmTo) (i : I) (j : I)\n"
    "    [ ~i -> fmPathL @ j, i -> fmPathR @ j, ~j -> fmFrom, j -> fmTo ]\n",
    type, body);
}

static int internal_print_refused(const char *type, const char *body) {
  char source[512];
  Arena arena;
  Diag diag;
  TokenList tokens = {0};
  DeclList decls = {0};
  Machine machine;
  FILE *out = tmpfile();
  FILE *err = tmpfile();
  int ok;
  snprintf(source, sizeof source,
    "cofamily Strm (A : Type 0) := strmCorec (strmHead : A) (strmTail : Strm A)\n"
    "def value : %s := %s\n", type, body);
  if (out == NULL || err == NULL) {
    if (out != NULL) fclose(out);
    if (err != NULL) fclose(err);
    return 0;
  }
  arena_init(&arena, (size_t)1 << 24);
  diag_init(&diag);
  ok = lex_source(&arena, "test-internal-print", source, strlen(source), &tokens, &diag)
    && parse_source(&arena, "test-internal-print", ORIGIN_DOMAIN, &tokens, &decls, &diag)
    && check_program(&arena, &decls, &machine, &diag, CHECK_KIT);
  ok = ok && eval_command(&machine, "value", NULL, 0, out, err) == 1
    && diag.code != NULL && strcmp(diag.code, "EVAL_PRINT") == 0
    && ftell(out) == 0;
  if (!ok) fputs("FAIL generated cofamily names must not print as source\n", stderr);
  fclose(out);
  fclose(err);
  arena_release(&arena);
  return ok;
}

/* errand-lang S6 U4/U5: lambda 0 adds its two captured free variables to the
   argument; lambda 1 calls itself up to EVAL_DEPTH_LIMIT + 16u steps so a
   missing depth guard fails cleanly; RT_DEF_BIT | 0u returns the live depth. */
static const Value *test_native_module(Machine *m, uint32_t fn_id, const Value *const *env, uint32_t env_count, const Value *arg) {
  if (fn_id == (RT_DEF_BIT | 0u))
    return rt_nat(m, (uint64_t)m->depth);
  if (fn_id == 0u && env_count == 2u)
    return val_nat(m, env[0]->nat + env[1]->nat + arg->nat);
  if (arg == NULL || arg->kind != VAL_NAT)
    return NULL;
  if (arg->nat >= (uint64_t)EVAL_DEPTH_LIMIT + 16u)
    return val_nat(m, arg->nat);
  return rt_apply(m, rt_closure(m, 1u, env, env_count), val_nat(m, arg->nat + 1u));
}

/* errand-lang S6 U4/U5: a CLOS_NATIVE closure with captured free variables
   applies through apply_value; with no module it is INTERNAL; a native
   self call and a native def_value call stop at EVAL_DEPTH, and the depth
   comes back after a normal call. */
static int native_closure_applies(void) {
  const char *source = "def value : Nat := 0\n";
  Arena arena;
  Diag diag;
  TokenList tokens = {0};
  DeclList decls = {0};
  Machine machine;
  const Value *env[2];
  const Value *got;
  int ok;
  arena_init(&arena, (size_t)1 << 24);
  diag_init(&diag);
  ok = lex_source(&arena, "test-native", source, strlen(source), &tokens, &diag)
    && parse_source(&arena, "test-native", ORIGIN_DOMAIN, &tokens, &decls, &diag)
    && check_program(&arena, &decls, &machine, &diag, CHECK_KIT);
  if (ok) {
    uint32_t def_ids[1] = {0u};
    machine.fuel = EVAL_FUEL_STEPS;
    machine.depth = 0;
    env[0] = val_nat(&machine, 40u);
    env[1] = val_nat(&machine, 2u);
    got = apply_value(&machine, rt_closure(&machine, 0u, env, 2u), val_nat(&machine, 5u));
    ok = got == NULL && diag.code != NULL && strcmp(diag.code, "INTERNAL") == 0;
    diag_init(&diag);
    ok = ok && rt_install(&machine, test_native_module);
    got = apply_value(&machine, rt_closure(&machine, 0u, env, 2u), val_nat(&machine, 5u));
    ok = ok && got != NULL && got->kind == VAL_NAT && got->nat == 47u && machine.depth == 0u
      && machine.fuel == EVAL_FUEL_STEPS - 1u;
    got = apply_value(&machine, rt_closure(&machine, 1u, env, 2u), val_nat(&machine, 0u));
    ok = ok && got == NULL && diag.code != NULL && strcmp(diag.code, "EVAL_DEPTH") == 0 && machine.depth == 0u;
    diag_init(&diag);
    ok = ok && rt_install_meta(&machine, NULL, 0u, def_ids, 1u);
    machine.depth = EVAL_DEPTH_LIMIT;
    got = def_value(&machine, 0u);
    ok = ok && got == NULL && diag.code != NULL && strcmp(diag.code, "EVAL_DEPTH") == 0
      && machine.depth == EVAL_DEPTH_LIMIT;
    diag_init(&diag);
    machine.depth = 3u;
    got = def_value(&machine, 0u);
    ok = ok && got != NULL && got->kind == VAL_NAT && got->nat == 4u && machine.depth == 3u;
  }
  if (!ok) fputs("FAIL a CLOS_NATIVE closure must apply with depth and fuel guards\n", stderr);
  arena_release(&arena);
  return ok;
}

static uint32_t find_def_idx(const Machine *m, const char *name) {
  uint32_t i;
  for (i = 0u; i < m->def_count; i++) {
    if (m->defs[i].name != NULL && strcmp(m->defs[i].name, name) == 0)
      return i;
  }
  return UINT32_MAX;
}

static int check_kit_src(Arena *arena, Diag *diag, Machine *m, const char *src) {
  TokenList tokens = {0};
  DeclList decls = {0};
  diag_init(diag);
  return lex_source(arena, "test-gl", src, strlen(src), &tokens, diag)
      && parse_source(arena, "test-gl", ORIGIN_DOMAIN, &tokens, &decls, diag)
      && check_program(arena, &decls, m, diag, CHECK_KIT);
}

static int emit_to_buf(const GlModule *mod, char *buf, size_t cap) {
  FILE *f = tmpfile();
  size_t n;
  int ok;
  if (f == NULL)
    return 0;
  ok = gl_emit(mod, f, stderr);
  rewind(f);
  n = fread(buf, 1u, cap - 1u, f);
  ok = ok && !ferror(f) && fgetc(f) == EOF;
  fclose(f);
  buf[n] = '\0';
  return ok;
}

static int line_equals_trimmed(const char *p, const char *want, const char **next_out) {
  const char *eol = strchr(p, '\n');
  const char *end = eol != NULL ? eol : p + strlen(p);
  size_t want_len = strlen(want);
  const char *s = p;
  while (s < end && *s == ' ')
    s++;
  if (next_out != NULL)
    *next_out = eol != NULL ? eol + 1 : end;
  return (size_t)(end - s) == want_len && memcmp(s, want, want_len) == 0;
}

static int is_temp_copy_rhs(const char *rhs, size_t len) {
  size_t i;
  if (len < 3u || rhs[0] != 't' || rhs[len - 1u] != ';')
    return 0;
  for (i = 1u; i + 1u < len; i++) {
    if (rhs[i] < '0' || rhs[i] > '9')
      return 0;
  }
  return 1;
}

static int rhs_has_rt_ptr_call(const char *rhs, size_t len) {
  static const char *const CALLS[] = {
    "rt_apply(", "rt_op(", "rt_arg(", "rt_fold_node(", "rt_fold_fun(",
    "rt_nil(", "rt_list_build(", "rt_list_heads(", "rt_map_view(",
    "rt_slots(", "rt_words(", "rt_fold_step("
  };
  size_t i;
  for (i = 0u; i < sizeof CALLS / sizeof CALLS[0]; i++) {
    size_t clen = strlen(CALLS[i]);
    size_t pos;
    for (pos = 0u; pos + clen <= len; pos++) {
      if (memcmp(rhs + pos, CALLS[i], clen) == 0)
        return 1;
    }
  }
  return 0;
}

static int is_ident_char(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
      || (c >= '0' && c <= '9') || c == '_';
}

/* Each lowered value temporary and loop pointer temporary from an rt_* call
   must have its NULL guard (or rt_map_view branch) directly on the next line,
   except the OP_FIN_CASE placeholder and branch copy lines whose shared
   result is guarded after the fallback arm. */
static unsigned emitted_guards(const char *code) {
  static const char VAL_CONST_PP[] = "const struct Value *const *";
  static const char VAL_PP[] = "const struct Value **";
  static const char VAL_DECL[] = "const struct Value *";
  static const char U32_PTR[] = "uint32_t *";
  static const char U32_DECL[] = "uint32_t ";
  static const char EMPTY_SLOT[] = "gl_empty_vals[0u];";
  static const char RT_OP_CALL[] = "rt_op(";
  static const char RT_MAP_CALL[] = "rt_map_view(";
  static const char RT_UNFOLD_CALL[] = "rt_unfold_step(";
  size_t cpp_len = sizeof VAL_CONST_PP - 1u;
  size_t pp_len = sizeof VAL_PP - 1u;
  size_t decl_len = sizeof VAL_DECL - 1u;
  size_t u32p_len = sizeof U32_PTR - 1u;
  size_t u32_len = sizeof U32_DECL - 1u;
  size_t empty_len = sizeof EMPTY_SLOT - 1u;
  size_t rtop_len = sizeof RT_OP_CALL - 1u;
  size_t rtmap_len = sizeof RT_MAP_CALL - 1u;
  size_t rtunf_len = sizeof RT_UNFOLD_CALL - 1u;
  const char *p = code;
  unsigned checked = 0u;
  while (*p != '\0') {
    const char *eol = strchr(p, '\n');
    const char *end = eol != NULL ? eol : p + strlen(p);
    const char *next = eol != NULL ? eol + 1 : end;
    const char *s = p;
    int is_val_decl = 0;
    int is_ptr_decl = 0;
    int is_u32_decl = 0;
    while (s < end && *s == ' ')
      s++;
    if ((size_t)(end - s) >= cpp_len && memcmp(s, VAL_CONST_PP, cpp_len) == 0) {
      is_ptr_decl = 1;
      s += cpp_len;
    } else if ((size_t)(end - s) >= pp_len && memcmp(s, VAL_PP, pp_len) == 0) {
      is_ptr_decl = 1;
      s += pp_len;
    } else if ((size_t)(end - s) >= decl_len && memcmp(s, VAL_DECL, decl_len) == 0) {
      is_val_decl = 1;
      is_ptr_decl = 1;
      s += decl_len;
    } else if ((size_t)(end - s) >= u32p_len && memcmp(s, U32_PTR, u32p_len) == 0) {
      is_ptr_decl = 1;
      s += u32p_len;
    } else if ((size_t)(end - s) >= u32_len && memcmp(s, U32_DECL, u32_len) == 0) {
      is_u32_decl = 1;
      s += u32_len;
    }
    if (s < end && ((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || *s == '_')) {
      const char *id_start = s;
      const char *id_end = s;
      while (id_end < end && is_ident_char(*id_end))
        id_end++;
      if ((size_t)(end - id_end) >= 3u && memcmp(id_end, " = ", 3u) == 0) {
        size_t id_len = (size_t)(id_end - id_start);
        const char *rhs = id_end + 3;
        size_t rhs_len = (size_t)(end - rhs);
        char var[32];
        if (id_len < sizeof var) {
          memcpy(var, id_start, id_len);
          var[id_len] = '\0';
          if (var[0] == 't' && id_len >= 2u && var[1] >= '0' && var[1] <= '9') {
            char *after = NULL;
            unsigned long num = strtoul(var + 1, &after, 10);
            if (after != NULL && *after == '\0') {
              char guard[64];
              snprintf(guard, sizeof guard, "if (!t%lu) return t%lu;", num, num);
              if (is_val_decl && rhs_len == empty_len && memcmp(rhs, EMPTY_SLOT, empty_len) == 0) {
                /* Placeholder; guarded after assignment or fallback arm. */
              } else if (!is_val_decl && is_temp_copy_rhs(rhs, rhs_len)) {
                if (!line_equals_trimmed(next, "}", NULL))
                  return 0u;
              } else if (!is_val_decl && rhs_len >= rtop_len && memcmp(rhs, RT_OP_CALL, rtop_len) == 0) {
                const char *after_brace = NULL;
                if (line_equals_trimmed(next, guard, NULL)) {
                  checked++;
                } else if (line_equals_trimmed(next, "}", &after_brace)
                           && line_equals_trimmed(after_brace, guard, NULL)) {
                  checked++;
                } else {
                  return 0u;
                }
              } else {
                if (!line_equals_trimmed(next, guard, NULL))
                  return 0u;
                checked++;
              }
            }
          } else if (is_u32_decl && rhs_len >= rtunf_len && memcmp(rhs, RT_UNFOLD_CALL, rtunf_len) == 0) {
            char guard[64];
            snprintf(guard, sizeof guard, "if (%s == 2u) return rt_none(m);", var);
            if (!line_equals_trimmed(next, guard, NULL))
              return 0u;
            checked++;
          } else if ((is_ptr_decl || !is_u32_decl) && rhs_has_rt_ptr_call(rhs, rhs_len)) {
            if (rhs_len >= rtmap_len && memcmp(rhs, RT_MAP_CALL, rtmap_len) == 0) {
              char guard[64];
              snprintf(guard, sizeof guard, "if (%s) {", var);
              if (!line_equals_trimmed(next, guard, NULL))
                return 0u;
              checked++;
            } else {
              char g_ret[64];
              char g_none[64];
              char g_unw[128];
              const char *dig = var;
              int matched = 0;
              snprintf(g_ret, sizeof g_ret, "if (!%s) return %s;", var, var);
              snprintf(g_none, sizeof g_none, "if (!%s) return rt_none(m);", var);
              if (line_equals_trimmed(next, g_ret, NULL) || line_equals_trimmed(next, g_none, NULL))
                matched = 1;
              while (*dig != '\0' && (*dig < '0' || *dig > '9'))
                dig++;
              if (!matched && *dig != '\0') {
                snprintf(g_unw, sizeof g_unw,
                         "if (!%s) { while (sp%s > 0u) { rt_leave(m); sp%s--; } return rt_none(m); }",
                         var, dig, dig);
                if (line_equals_trimmed(next, g_unw, NULL))
                  matched = 1;
              }
              if (!matched)
                return 0u;
              checked++;
            }
          }
        }
      }
    }
    p = next;
  }
  return checked;
}

static int emitted_hygiene(const char *code) {
  return strstr(code, "rt_module_apply") != NULL
      && strstr(code, "(*") == NULL
      && strstr(code, "*)") == NULL
      && strstr(code, "goto ") == NULL
      && strstr(code, "goto;") == NULL
      && strstr(code, "malloc(") == NULL
      && emitted_guards(code) > 0u;
}

static int core_equal(const Core *a, const Core *b) {
  uint32_t i;
  if (a == NULL || b == NULL)
    return a == b;
  if (a->kind != b->kind)
    return 0;
  switch (a->kind) {
  case CORE_VAR:
  case CORE_GLOBAL:
    return a->index == b->index;
  case CORE_NAT:
  case CORE_UNIV:
    return a->nat == b->nat;
  case CORE_INT:
    return bigint_eq(&a->bigint, &b->bigint);
  case CORE_TEXT:
  case CORE_BYTES:
    return a->byte_len == b->byte_len
        && (a->byte_len == 0u || memcmp(a->bytes, b->bytes, a->byte_len) == 0);
  case CORE_LAM:
  case CORE_PLAM: {
    const char *na = a->name != NULL ? a->name : "x";
    const char *nb = b->name != NULL ? b->name : "x";
    return strcmp(na, nb) == 0 && core_equal(a->b, b->b);
  }
  case CORE_PI:
  case CORE_SIGMA: {
    const char *na = a->name != NULL ? a->name : "x";
    const char *nb = b->name != NULL ? b->name : "x";
    return strcmp(na, nb) == 0 && core_equal(a->a, b->a) && core_equal(a->b, b->b);
  }
  case CORE_APP:
  case CORE_IMEET:
  case CORE_IJOIN:
    return core_equal(a->a, b->a) && core_equal(a->b, b->b);
  case CORE_INEG:
    return core_equal(a->a, b->a);
  case CORE_IZERO:
  case CORE_IONE:
    return 1;
  case CORE_OP:
    if (a->op != b->op || a->inst != b->inst || a->field != b->field || a->argc != b->argc)
      return 0;
    for (i = 0u; i < a->argc; i++) {
      if (!core_equal(a->args[i], b->args[i]))
        return 0;
    }
    return 1;
  case CORE_PAPP:
  case CORE_PATHP:
    if (!core_equal(a->a, b->a) || !core_equal(a->b, b->b) || a->argc != b->argc)
      return 0;
    for (i = 0u; i < a->argc; i++) {
      if (!core_equal(a->args[i], b->args[i]))
        return 0;
    }
    return 1;
  }
  return 0;
}

/* errand-lang S6 U5: hand-built native apply module matching
   def pairFn : Nat -> Nat -> Prod Nat Nat := fun alpha => fun beta => pair alpha beta. */
static const Value *test_pair_native(Machine *m, uint32_t fn_id, const Value *const *env, uint32_t env_count, const Value *arg) {
  if (fn_id == (RT_DEF_BIT | 0u))
    return rt_closure(m, 0u, NULL, 0u);
  if (fn_id == 0u && env_count == 0u) {
    const Value *cap[1];
    cap[0] = arg;
    return rt_closure(m, 1u, cap, 1u);
  }
  if (fn_id == 1u && env_count == 1u) {
    const Value *args[2];
    args[0] = env[0];
    args[1] = arg;
    return rt_op(m, (uint32_t)OP_PAIR, 0u, 0u, args, 2u);
  }
  return rt_op(m, 0xffffffffu, 0u, 0u, NULL, 0u);
}

static int native_rt_abi_entries(void) {
  const char *source = "def zeroDef : Nat := 0\n";
  Arena arena;
  Diag diag;
  Machine m;
  int ok;
  arena_init(&arena, (size_t)1 << 24);
  ok = check_kit_src(&arena, &diag, &m, source);
  if (ok) {
    BigInt bi;
    uint32_t limbs_norm[2] = {5u, 0u};
    uint32_t limbs_big[2] = {0x12345678u, 0x9abcdef0u};
    uint32_t zero_word[1] = {0u};
    uint32_t hello_words[2] = {0x6c6c6568u, 0x0000006fu}; /* "hello" */
    uint32_t bad_utf8[1] = {0x000000ffu};
    const Value *v;
    const Value *op_args[2];
    uint32_t pick;
    m.fuel = EVAL_FUEL_STEPS;
    m.depth = 0u;
    ok = ok && bigint_from_limbs(&arena, 1, limbs_norm, 2u, &bi)
      && bi.neg == 1 && bi.len == 1u && bi.limbs[0] == 5u;
    ok = ok && bigint_from_limbs(&arena, 1, zero_word, 1u, &bi)
      && bi.neg == 0 && bi.len == 0u && bi.limbs == NULL;
    ok = ok && !bigint_from_limbs(&arena, 0, NULL, 1u, &bi);
    v = rt_nat(&m, 42u);
    ok = ok && v != NULL && v->kind == VAL_NAT && v->nat == 42u;
    v = rt_int_limbs(&m, 1u, limbs_big, 2u);
    ok = ok && v != NULL && v->kind == VAL_INT && v->bigint.neg == 1
      && v->bigint.len == 2u && v->bigint.limbs[0] == 0x12345678u && v->bigint.limbs[1] == 0x9abcdef0u;
    v = rt_text(&m, hello_words, 5u);
    ok = ok && v != NULL && v->kind == VAL_TEXT && v->byte_len == 5u
      && memcmp(v->bytes, "hello", 5u) == 0;
    v = rt_text(&m, zero_word, 0u);
    ok = ok && v != NULL && v->kind == VAL_TEXT && v->byte_len == 0u;
    v = rt_bytes(&m, bad_utf8, 1u);
    ok = ok && v != NULL && v->kind == VAL_BYTES && v->byte_len == 1u && v->bytes[0] == 0xffu;
    v = rt_univ(&m, 2u);
    ok = ok && v != NULL && v->kind == VAL_UNIV && v->nat == 2u;
    op_args[0] = rt_nat(&m, 9u);
    op_args[1] = rt_nat(&m, 4u);
    v = rt_op(&m, (uint32_t)OP_NAT_SUB, 0u, 0u, op_args, 2u);
    ok = ok && v != NULL && v->kind == VAL_NAT && v->nat == 5u;
    v = rt_global(&m, 0u);
    ok = ok && v != NULL && v->kind == VAL_NAT && v->nat == 0u;
    pick = rt_fin_pick(&m, rt_nat(&m, 1u), 3u);
    ok = ok && pick == 1u;
    pick = rt_fin_pick(&m, val_var(&m, 0u), 3u);
    ok = ok && pick == 3u;
    ok = ok && rt_nat(NULL, 1u) == NULL && rt_op(&m, (uint32_t)OP_NAT_SUB, 0u, 0u, NULL, 1u) == NULL;
    /* Invalid UTF-8 in rt_text raises INTERNAL. */
    v = rt_text(&m, bad_utf8, 1u);
    ok = ok && v == NULL && diag.code != NULL && strcmp(diag.code, "INTERNAL") == 0;
    /* Out-of-range op in rt_op raises INTERNAL. */
    diag_init(&diag);
    v = rt_op(&m, 0xffffffffu, 0u, 0u, NULL, 0u);
    ok = ok && v == NULL && diag.code != NULL && strcmp(diag.code, "INTERNAL") == 0;
    /* Out-of-range Nat in rt_fin_pick raises INTERNAL and returns ncases + 1u. */
    diag_init(&diag);
    pick = rt_fin_pick(&m, rt_nat(&m, 3u), 3u);
    ok = ok && pick == 4u && diag.code != NULL && strcmp(diag.code, "INTERNAL") == 0;
    /* S6 U6 ABI v3 entries. */
    diag_init(&diag);
    {
      uint64_t n_out = 99u;
      uint64_t cnt = 0u;
      const Value *base = NULL;
      const Value *const *heads;
      const Value *const *mview;
      const Value *items[2];
      const Value *xs;
      const Value *mp;
      const Value *nilv = rt_nil(&m);
      const Value **slots;
      uint32_t *words;
      const Value *item = NULL;
      const Value *next = NULL;
      const Value *tail = NULL;
      uint32_t st;
      ok = ok && RT_ABI_VERSION == 5u;
      ok = ok && rt_fold_begin(&m) == NULL;
      {
        const Value *five = rt_nat(&m, 5u);
        ok = ok && rt_fold_step(&m, NULL, five) == five;
      }
      ok = ok && rt_none(&m) == NULL;
      ok = ok && rt_spend(&m, 1u) == 1u;
      m.depth = 0u;
      ok = ok && rt_enter(&m) == 1u && m.depth == 1u;
      rt_leave(&m);
      ok = ok && m.depth == 0u;
      rt_leave(&m);
      ok = ok && m.depth == 0u;
      m.depth = EVAL_DEPTH_LIMIT;
      ok = ok && rt_enter(&m) == 0u && diag.code != NULL && strcmp(diag.code, "EVAL_DEPTH") == 0
        && m.depth == EVAL_DEPTH_LIMIT;
      m.depth = 0u;
      diag_init(&diag);
      ok = ok && rt_nat_get(&m, rt_nat(&m, 77u), &n_out) == 1u && n_out == 77u;
      ok = ok && rt_nat_get(&m, val_var(&m, 0u), &n_out) == 0u && !diag.set;
      items[0] = rt_nat(&m, 10u);
      items[1] = rt_nat(&m, 20u);
      xs = rt_list_build(&m, items, 2u, nilv);
      ok = ok && xs != NULL;
      heads = rt_list_heads(&m, val_var(&m, 0u), rt_nat(&m, 0u), xs, &cnt, &base);
      ok = ok && heads != NULL && cnt == 2u && base != NULL && base->kind == VAL_NAT && base->nat == 0u
        && heads[0]->nat == 10u && heads[1]->nat == 20u;
      mp = rt_op(&m, (uint32_t)OP_GMAP_OF, 0u, 0u, items, 2u);
      mview = rt_map_view(&m, mp, &cnt);
      ok = ok && mview != NULL && cnt == 1u && mview[0]->nat == 10u && mview[1]->nat == 20u;
      ok = ok && rt_map_view(&m, rt_nat(&m, 1u), &cnt) == NULL && !diag.set;
      {
        const Value *pair_v = rt_op(&m, (uint32_t)OP_PAIR, 0u, 0u, items, 2u);
        const Value *some_v = rt_op(&m, (uint32_t)OP_SOME, 0u, 0u, &pair_v, 1u);
        const Value *none_v = rt_op(&m, (uint32_t)OP_NONE, 0u, 0u, NULL, 0u);
        st = rt_unfold_step(&m, val_var(&m, 0u), 3u, rt_nat(&m, 1u), some_v, &item, &next, &tail);
        ok = ok && st == 0u && item != NULL && item->nat == 10u && next != NULL && next->nat == 20u;
        st = rt_unfold_step(&m, val_var(&m, 0u), 3u, rt_nat(&m, 1u), none_v, &item, &next, &tail);
        ok = ok && st == 1u && tail != NULL && tail->kind == VAL_OP && tail->op == OP_NIL;
        st = rt_unfold_step(&m, val_var(&m, 0u), 3u, rt_nat(&m, 1u), rt_nat(&m, 9u), &item, &next, &tail);
        ok = ok && st == 2u && diag.code != NULL && strcmp(diag.code, "INTERNAL") == 0;
        diag_init(&diag);
      }
      slots = rt_slots(&m, 4u);
      words = rt_words(&m, 4u);
      ok = ok && slots != NULL && slots[0] == NULL && slots[3] == NULL
        && words != NULL && words[0] == 0u && words[3] == 0u;
      ok = ok && rt_arg(&m, xs, 0u) != NULL && rt_arg(&m, xs, 0u)->nat == 10u;
      ok = ok && rt_arg(&m, xs, 99u) == NULL && diag.code != NULL && strcmp(diag.code, "INTERNAL") == 0;
    }
  }
  if (!ok) fputs("FAIL S6 U5/U6 runtime ABI host entries\n", stderr);
  arena_release(&arena);
  return ok;
}

static int native_quote_conv_parity(void) {
  const char *source =
    "def pairFn : Nat -> Nat -> Prod Nat Nat :=\n"
    "  fun (alpha : Nat) => fun (beta : Nat) => pair alpha beta\n";
  Arena arena;
  Diag diag;
  Machine m;
  int ok;
  arena_init(&arena, (size_t)1 << 24);
  ok = check_kit_src(&arena, &diag, &m, source);
  if (ok) {
    static const char *const NAMES[2] = {"alpha", "beta"};
    uint32_t def_ids[1] = {0u};
    const Value *v_core;
    const Value *v_native;
    const Core *q_core;
    const Core *q_native;
    char p_core[256];
    char p_native[256];
    m.fuel = EVAL_FUEL_STEPS;
    m.depth = 0u;
    v_core = def_value(&m, 0u);
    ok = ok && v_core != NULL && v_core->kind == VAL_LAM && v_core->tag == CLOS_CORE;
    ok = ok && rt_install(&m, test_pair_native)
      && rt_install_meta(&m, NAMES, 2u, def_ids, 1u);
    v_native = def_value(&m, 0u);
    ok = ok && v_native != NULL && v_native->kind == VAL_LAM && v_native->tag == CLOS_NATIVE
      && v_native->name != NULL && strcmp(v_native->name, "alpha") == 0;
    ok = ok && conv_values(&m, 0u, v_core, v_native) == 1;
    q_core = quote_value(&m, 0u, v_core);
    q_native = quote_value(&m, 0u, v_native);
    ok = ok && q_core != NULL && q_native != NULL && core_equal(q_core, q_native);
    ok = ok && value_print(&m, NULL, 0u, v_core, p_core, sizeof p_core)
      && value_print(&m, NULL, 0u, v_native, p_native, sizeof p_native)
      && strcmp(p_core, p_native) == 0
      && strcmp(p_native, "fun alpha => fun beta => pair alpha beta") == 0;
  }
  if (!ok) fputs("FAIL CLOS_NATIVE quote, conv and print parity\n", stderr);
  arena_release(&arena);
  return ok;
}

static int gl_nested_captures(void) {
  const char *source =
    "def f : Nat -> Nat -> Nat -> Prod Nat (Prod Nat Nat) :=\n"
    "  fun (a : Nat) => fun (b : Nat) => fun (c : Nat) => pair b (pair a c)\n";
  Arena arena;
  Diag diag;
  Machine m;
  GlModule mod;
  char code[16384];
  int ok;
  arena_init(&arena, (size_t)1 << 24);
  ok = check_kit_src(&arena, &diag, &m, source)
    && gl_convert(&m, 0u, &mod);
  if (ok) {
    const GlExpr *b1;
    const GlExpr *b2;
    ok = mod.def_count == 1u && mod.defs[0].def_index == 0u && mod.fn_count == 3u;
    ok = ok && mod.fns[0].id == 0u && strcmp(mod.fns[0].name, "a") == 0 && mod.fns[0].free_count == 0u;
    ok = ok && mod.fns[1].id == 1u && strcmp(mod.fns[1].name, "b") == 0
      && mod.fns[1].free_count == 1u && mod.fns[1].free_vars[0] == 0u;
    ok = ok && mod.fns[2].id == 2u && strcmp(mod.fns[2].name, "c") == 0
      && mod.fns[2].free_count == 2u && mod.fns[2].free_vars[0] == 0u && mod.fns[2].free_vars[1] == 1u;
    b1 = ok ? mod.fns[1].body : NULL;
    ok = ok && b1 != NULL && b1->kind == GL_CLOSURE && b1->index == 2u && b1->cap_count == 2u
      && b1->caps[0].is_env == 0 && b1->caps[1].is_env == 1 && b1->caps[1].slot == 0u;
    b2 = ok ? mod.fns[2].body : NULL;
    ok = ok && b2 != NULL && b2->kind == GL_OP && b2->op == OP_PAIR && b2->argc == 2u
      && b2->args[0]->kind == GL_ENV && b2->args[0]->index == 0u
      && b2->args[1]->kind == GL_OP && b2->args[1]->op == OP_PAIR && b2->args[1]->argc == 2u
      && b2->args[1]->args[0]->kind == GL_ENV && b2->args[1]->args[0]->index == 1u
      && b2->args[1]->args[1]->kind == GL_ARG;
    ok = ok && emit_to_buf(&mod, code, sizeof code)
      && emitted_hygiene(code)
      && strstr(code, "gl_fn0") != NULL
      && strstr(code, "gl_fn1") != NULL
      && strstr(code, "gl_fn2") != NULL
      && strstr(code, "gl_def0") != NULL
      && strstr(code, "env[0u]") != NULL
      && strstr(code, "env[1u]") != NULL
      && strstr(code, "case 0x80000000u:") != NULL;
  }
  if (!ok) fputs("FAIL gl_convert nested captures and C99 emission\n", stderr);
  arena_release(&arena);
  return ok;
}

static int gl_ho_and_numbering(void) {
  const char *source =
    "def unused : Nat := 99\n"
    "def apply : (Nat -> Nat) -> Nat -> Nat := fun (f : Nat -> Nat) => fun (x : Nat) => f x\n"
    "def entry : Nat := apply (fun (y : Nat) => natSub y 1) (apply (fun (z : Nat) => natSub z 0) 5)\n";
  Arena arena;
  Diag diag;
  Machine m;
  GlModule mod;
  char code[16384];
  int ok;
  arena_init(&arena, (size_t)1 << 24);
  ok = check_kit_src(&arena, &diag, &m, source);
  if (ok) {
    uint32_t d_apply = find_def_idx(&m, "apply");
    uint32_t d_entry = find_def_idx(&m, "entry");
    ok = d_apply != UINT32_MAX && d_entry != UINT32_MAX
      && gl_convert(&m, d_entry, &mod)
      && mod.def_count == 2u
      && mod.defs[0].def_index == d_apply
      && mod.defs[1].def_index == d_entry
      && mod.fn_count == 4u
      && strcmp(mod.fn_names[0], "f") == 0
      && strcmp(mod.fn_names[1], "x") == 0
      && mod.fns[1].free_count == 1u && mod.fns[1].free_vars[0] == 0u
      && strcmp(mod.fn_names[2], "y") == 0
      && strcmp(mod.fn_names[3], "z") == 0
      && emit_to_buf(&mod, code, sizeof code)
      && emitted_hygiene(code)
      && strstr(code, "rt_apply(") != NULL
      && strstr(code, "rt_global(") != NULL;
  }
  if (!ok) fputs("FAIL gl_convert higher-order call and pre-order numbering\n", stderr);
  arena_release(&arena);
  return ok;
}

static int gl_literals_and_fin_case(void) {
  const char *source =
    "family Tag : Fin 2 -> Type 0 := tag0 : Tag 0 | tag1 : Tag 1\n"
    "def pickTag : (k : Fin 2) -> Tag (finAdd 2 k k) := fun (k : Fin 2) => tag0\n"
    "def litInt : Int := -340282366920938463463374607431768211456\n"
    "def litText : Text := \"hi\"\n"
    "def litEmptyText : Text := \"\"\n"
    "def litBytes : Bytes := b\"\\x01\\x02\\x03\\x04\\x05\"\n"
    "def litEmptyBytes : Bytes := b\"\"\n"
    "def litUniv : Type 1 := Type 0\n"
    "def packAll : Prod (Tag 0) (Prod Int (Prod Text (Prod Text (Prod Bytes (Prod Bytes (Type 1)))))) :=\n"
    "  pair (pickTag 1) (pair litInt (pair litText (pair litEmptyText (pair litBytes (pair litEmptyBytes litUniv)))))\n";
  Arena arena;
  Diag diag;
  Machine m;
  GlModule mod;
  char code[32768];
  int ok;
  arena_init(&arena, (size_t)1 << 24);
  ok = check_kit_src(&arena, &diag, &m, source);
  if (ok) {
    uint32_t d = find_def_idx(&m, "packAll");
    ok = d != UINT32_MAX && gl_convert(&m, d, &mod)
      && emit_to_buf(&mod, code, sizeof code)
      && emitted_hygiene(code)
      && strstr(code, "rt_int_limbs(") != NULL
      && strstr(code, "rt_text(") != NULL
      && strstr(code, "rt_bytes(") != NULL
      && strstr(code, "rt_univ(") != NULL
      && strstr(code, "rt_fin_pick(") != NULL;
  }
  if (!ok) fputs("FAIL gl_convert literals and OP_FIN_CASE\n", stderr);
  arena_release(&arena);
  return ok;
}

static int gl_expect_refuse(const char *src, const char *entry_name, const char *want_code, const char *want_def) {
  Arena arena;
  Diag diag;
  Machine m;
  GlModule mod;
  uint32_t d;
  int ok;
  arena_init(&arena, (size_t)1 << 24);
  ok = check_kit_src(&arena, &diag, &m, src);
  d = ok ? find_def_idx(&m, entry_name) : UINT32_MAX;
  ok = ok && d != UINT32_MAX && !gl_convert(&m, d, &mod)
    && diag.code != NULL && strcmp(diag.code, want_code) == 0
    && strcmp(diag.def, want_def) == 0;
  if (!ok) {
    fprintf(stderr, "FAIL gl_refuse %s: want %s/%s, got %s/%s\n",
            entry_name, want_code, want_def,
            diag.code != NULL ? diag.code : "ok", diag.def);
  }
  arena_release(&arena);
  return ok;
}

static int check_guest_src(Arena *arena, Diag *diag, Machine *m, const char *src) {
  TokenList tokens = {0};
  DeclList decls = {0};
  diag_init(diag);
  return lex_source(arena, "test-gl", src, strlen(src), &tokens, diag)
      && parse_source(arena, "test-gl", ORIGIN_PROGRAM, &tokens, &decls, diag)
      && check_program(arena, &decls, m, diag, CHECK_GUEST);
}

static int gl_refusals(void) {
  int ok = 1;
  ok &= gl_expect_refuse("def badPi : Type 0 := Nat -> Nat\n", "badPi", "NATIVE_REFUSE_KAN", "badPi");
  ok &= gl_expect_refuse("def badSig : Type 0 := Sigma (x : Nat) Nat\n", "badSig", "NATIVE_REFUSE_KAN", "badSig");
  ok &= gl_expect_refuse("def badPath : Path Nat 0 0 := fun (i : I) => 0\n", "badPath", "NATIVE_REFUSE_KAN", "badPath");
  ok &= gl_expect_refuse("def badTransp : Nat := transp (fun (i : I) => Nat) i0 0\n", "badTransp", "NATIVE_REFUSE_KAN", "badTransp");
  ok &= gl_expect_refuse("def badBack : Nat := transpBack (fun (i : I) => Nat) i0 0\n", "badBack", "NATIVE_REFUSE_KAN", "badBack");
  ok &= gl_expect_refuse(
    "family Circ := cBase | cLoop (i : I) [ ~i -> cBase, i -> cBase ]\n"
    "def badHit : Circ := cLoop i0\n",
    "badHit", "NATIVE_REFUSE_KAN", "badHit");
  ok &= gl_expect_refuse(
    "def badHelper : Nat := transp (fun (i : I) => Nat) i0 0\n"
    "def caller : Nat := natSub badHelper 0\n",
    "caller", "NATIVE_REFUSE_KAN", "badHelper");
  return ok;
}

static int gl_strip_line_and_check_fail(const char *code, const char *needle) {
  const char *hit = strstr(code, needle);
  size_t len = strlen(code);
  const char *eol;
  char *copy;
  size_t pre;
  size_t post;
  int failed;
  if (hit == NULL)
    return 0;
  while (hit > code && hit[-1] != '\n')
    hit--;
  eol = strchr(hit, '\n');
  eol = eol != NULL ? eol + 1 : code + len;
  copy = malloc(len + 1u);
  if (copy == NULL)
    return 0;
  pre = (size_t)(hit - code);
  post = (size_t)((code + len) - eol);
  memcpy(copy, code, pre);
  memcpy(copy + pre, eol, post + 1u);
  failed = emitted_guards(copy) == 0u;
  free(copy);
  return failed;
}

static int gl_loops_and_tables(void) {
  int ok = 1;
  /* 1. Nat fold: loop + per-module externs (no rt_enter). */
  {
    const char *src = "def fNat : Nat := fold (fun (acc : Nat) => natSub acc 0) 0 3\n";
    Arena arena;
    Diag diag;
    Machine m;
    GlModule mod;
    char code[16384];
    int sub = 1;
    arena_init(&arena, (size_t)1 << 24);
    sub = check_kit_src(&arena, &diag, &m, src)
      && gl_convert(&m, 0u, &mod)
      && emit_to_buf(&mod, code, sizeof code)
      && emitted_hygiene(code)
      && strstr(code, "rt_nat_get(") != NULL
      && strstr(code, "rt_spend(") != NULL
      && strstr(code, "rt_none(") != NULL
      && strstr(code, "rt_fold_begin(") != NULL
      && strstr(code, "rt_fold_step(") != NULL
      && strstr(code, "extern uint32_t rt_enter(") == NULL
      && gl_strip_line_and_check_fail(code, "if (!t3) return t3;");
    if (!sub) fputs("FAIL gl_loops_and_tables case 1 (Nat fold)\n", stderr);
    ok &= sub;
    arena_release(&arena);
  }
  /* 2. List fold + unfold + mapFold (guest mode for Map/mapFold). */
  {
    const char *src =
      "def fList : List Nat -> Nat := fun (xs : List Nat) => fold (fun (_ : Nat) (acc : Nat) => acc) 0 xs\n"
      "def fUnf : List Nat := unfold (fun (_ : Nat) => none) 2 0\n"
      "def fMap : Map Nat Int -> Int := fun (mp : Map Nat Int) => mapFold (fun (_ : Nat) (v : Int) (acc : Int) => intAdd v acc) 0 mp\n"
      "def allLoops : Prod Nat Int := pair (fList fUnf) (fMap mapEmpty)\n";
    Arena arena;
    Diag diag;
    Machine m;
    GlModule mod;
    char code[32768];
    uint32_t d;
    int sub = 1;
    arena_init(&arena, (size_t)1 << 24);
    sub = check_guest_src(&arena, &diag, &m, src);
    d = sub ? find_def_idx(&m, "allLoops") : UINT32_MAX;
    sub = sub && d != UINT32_MAX && gl_convert(&m, d, &mod)
      && emit_to_buf(&mod, code, sizeof code)
      && emitted_hygiene(code)
      && strstr(code, "rt_list_heads(") != NULL
      && strstr(code, "rt_unfold_step(") != NULL
      && strstr(code, "rt_list_build(") != NULL
      && strstr(code, "rt_map_view(") != NULL
      && gl_strip_line_and_check_fail(code, "if (!u")
      && gl_strip_line_and_check_fail(code, "if (!w")
      && gl_strip_line_and_check_fail(code, "if (!r");
    if (!sub) fputs("FAIL gl_loops_and_tables case 2 (List/unfold/mapFold)\n", stderr);
    ok &= sub;
    arena_release(&arena);
  }
  /* 3. Family fold (tree, mutual block, W-type fun field) + Entry ctor/proj. */
  {
    const char *src =
      "family Tree := tLeaf (tVal : Nat) | tNode (tL : Tree) (tR : Tree)\n"
      "family EvenT := evZero | evSucc (evPrev : OddT) and OddT := odSucc (odPrev : EvenT)\n"
      "family WTree := wLeaf | wNode (wNext : Flag -> WTree)\n"
      "family Entry := entryOf (entryBudget : Nat)\n"
      "def foldT : Tree -> Nat := fun (t : Tree) => fold (fun (v : Nat) => v) (fun (a : Nat) (b : Nat) => natSub a 0) t\n"
      "def foldM : EvenT -> Nat := fun (e : EvenT) => fold Nat Nat 0 (fun (n : Nat) => n) (fun (n : Nat) => n) e\n"
      "def foldW : WTree -> Nat := fun (w : WTree) => fold 1 (fun (k : Flag -> Nat) => k flagYes) w\n"
      "def entryUse : Nat := entryBudget (entryOf 7)\n"
      "def bundle : Prod Nat (Prod Nat (Prod Nat Nat)) :=\n"
      "  pair (foldT (tNode (tLeaf 1) (tLeaf 2)))\n"
      "    (pair (foldM (evSucc (odSucc evZero)))\n"
      "      (pair (foldW (wNode (fun (b : Flag) => wLeaf))) entryUse))\n";
    Arena arena;
    Diag diag;
    Machine m;
    GlModule mod;
    char code[65536];
    uint32_t d;
    int sub = 1;
    arena_init(&arena, (size_t)1 << 24);
    sub = check_kit_src(&arena, &diag, &m, src);
    d = sub ? find_def_idx(&m, "bundle") : UINT32_MAX;
    sub = sub && d != UINT32_MAX && gl_convert(&m, d, &mod)
      && emit_to_buf(&mod, code, sizeof code)
      && emitted_hygiene(code)
      && strstr(code, "gl_fs") != NULL
      && strstr(code, "rt_ctor_plain(") != NULL
      && strstr(code, "rt_fold_node(") != NULL
      && strstr(code, "rt_fold_fun(") != NULL
      && strstr(code, "rt_slots(") != NULL
      && strstr(code, "rt_words(") != NULL
      && strstr(code, "rt_enter(") != NULL
      && strstr(code, "rt_leave(") != NULL
      && gl_strip_line_and_check_fail(code, "if (!pa")
      && gl_strip_line_and_check_fail(code, "if (!na");
    if (!sub) fputs("FAIL gl_loops_and_tables case 3 (Family/W/Entry)\n", stderr);
    ok &= sub;
    arena_release(&arena);
  }
  if (!ok) fputs("FAIL S6 U6 loop emitters and strict guards\n", stderr);
  return ok;
}

/* Executes the emitted post-order arena work stack for Tree (tLeaf, tNode)
   using the exact U6 rt_* host ABI entries so fronttool can check depth
   parity on deep trees and mid-fold failures without libtcc. */
static const Value *run_tree_work_stack(Machine *m, uint32_t family, uint32_t base, const Value *const *cases, uint32_t ncases, const Value *root) {
  static const uint32_t N[2] = {1u, 2u};
  static const uint32_t OFF[2] = {0u, 1u};
  static const uint32_t KIND[3] = {0u, 1u, 1u};
  uint32_t ri = 0u;
  const Value *out = NULL;
  if (!rt_ctor_plain(m, root, family, base, ncases, &ri))
    return rt_fold_node(m, family, cases, ncases, root);
  {
    uint32_t cap = 64u;
    uint32_t sp = 0u;
    const Value **fx = rt_slots(m, cap);
    const Value **fa = rt_slots(m, cap);
    uint32_t *fi = rt_words(m, cap);
    uint32_t *fs = rt_words(m, cap);
    if (!fx || !fa || !fi || !fs)
      return rt_none(m);
    if (!rt_enter(m))
      return rt_none(m);
    fx[0] = root;
    fa[0] = cases[ri - base];
    fi[0] = 0u;
    fs[0] = ri - base;
    sp = 1u;
    while (sp > 0u) {
      uint32_t top = sp - 1u;
      uint32_t s = fs[top];
      uint32_t idx = fi[top];
      if (idx == N[s]) {
        const Value *res = fa[top];
        rt_leave(m);
        sp--;
        if (sp == 0u) {
          out = res;
        } else {
          const Value *pa = rt_apply(m, fa[sp - 1u], res);
          if (!pa) { while (sp > 0u) { rt_leave(m); sp--; } return rt_none(m); }
          fa[sp - 1u] = pa;
          fi[sp - 1u]++;
        }
      } else {
        uint32_t off = OFF[s] + idx;
        const Value *kv = rt_arg(m, fx[top], idx);
        if (!kv) { while (sp > 0u) { rt_leave(m); sp--; } return rt_none(m); }
        if (KIND[off] == 0u) {
          const Value *na = rt_apply(m, fa[top], kv);
          if (!na) { while (sp > 0u) { rt_leave(m); sp--; } return rt_none(m); }
          fa[top] = na;
          fi[top]++;
        } else {
          uint32_t ci = 0u;
          if (!rt_ctor_plain(m, kv, family, base, ncases, &ci)) {
            const Value *cv = rt_fold_node(m, family, cases, ncases, kv);
            if (!cv) { while (sp > 0u) { rt_leave(m); sp--; } return rt_none(m); }
            {
              const Value *na = rt_apply(m, fa[top], cv);
              if (!na) { while (sp > 0u) { rt_leave(m); sp--; } return rt_none(m); }
              fa[top] = na;
              fi[top]++;
            }
          } else {
            if (sp == cap) {
              uint32_t nc = cap * 2u;
              const Value **nfx = rt_slots(m, nc);
              const Value **nfa = rt_slots(m, nc);
              uint32_t *nfi = rt_words(m, nc);
              uint32_t *nfs = rt_words(m, nc);
              uint32_t cp;
              if (!nfx || !nfa || !nfi || !nfs) { while (sp > 0u) { rt_leave(m); sp--; } return rt_none(m); }
              for (cp = 0u; cp < sp; cp++) {
                nfx[cp] = fx[cp];
                nfa[cp] = fa[cp];
                nfi[cp] = fi[cp];
                nfs[cp] = fs[cp];
              }
              fx = nfx;
              fa = nfa;
              fi = nfi;
              fs = nfs;
              cap = nc;
            }
            if (!rt_enter(m)) { while (sp > 0u) { rt_leave(m); sp--; } return rt_none(m); }
            fx[sp] = kv;
            fa[sp] = cases[ci - base];
            fi[sp] = 0u;
            fs[sp] = ci - base;
            sp++;
          }
        }
      }
    }
  }
  return out;
}

static const Value *make_left_tree(Machine *m, uint32_t leaf_ctor, uint32_t node_ctor, uint32_t depth) {
  const Value *zero = rt_nat(m, 0u);
  const Value *one = rt_nat(m, 1u);
  const Value *cur = val_ctor(m, leaf_ctor, &zero, 1u);
  const Value *leaf1 = val_ctor(m, leaf_ctor, &one, 1u);
  uint32_t i;
  for (i = 0u; i < depth && cur != NULL; i++) {
    const Value *args[2];
    args[0] = cur;
    args[1] = leaf1;
    cur = val_ctor(m, node_ctor, args, 2u);
  }
  return cur;
}

static int gl_family_fold_depth_parity(void) {
  const char *src =
    "family Tree := tLeaf (tVal : Nat) | tNode (tL : Tree) (tR : Tree)\n"
    "def cLeaf : Nat -> Nat := fun (v : Nat) => v\n"
    "def cNode : Nat -> Nat -> Nat := fun (a : Nat) (b : Nat) =>\n"
    "  option a (fun (s : Nat) => s) (bind (addFits a b) (fun (w : AddFits a b) => some (natAdd a b w)))\n"
    "def resT : Type 0 := Nat\n";
  Arena arena;
  Diag diag;
  Machine m;
  int ok;
  arena_init(&arena, (size_t)1 << 24);
  ok = check_kit_src(&arena, &diag, &m, src);
  if (ok) {
    uint32_t fam = 0u;
    uint32_t base = m.families[fam].first_ctor;
    uint32_t d_leaf = find_def_idx(&m, "cLeaf");
    uint32_t d_node = find_def_idx(&m, "cNode");
    uint32_t d_res = find_def_idx(&m, "resT");
    const Value *cases[3];
    const Value *tree80;
    const Value *treeDeep;
    const Value *v_ev;
    const Value *v_ws;
    uint32_t d_ev;
    uint32_t d_ws;
    uint64_t f_ev;
    uint64_t f_ws;
    const char *c_ev;
    const char *c_ws;
    m.fuel = EVAL_FUEL_STEPS;
    m.depth = 0u;
    cases[0] = def_value(&m, d_leaf);
    cases[1] = def_value(&m, d_node);
    cases[2] = def_value(&m, d_res);
    tree80 = make_left_tree(&m, base, base + 1u, 80u);
    treeDeep = make_left_tree(&m, base, base + 1u, EVAL_DEPTH_LIMIT + 5u);
    ok = ok && cases[0] != NULL && cases[1] != NULL && cases[2] != NULL
      && tree80 != NULL && treeDeep != NULL;
    /* 1. Deep tree (> initial stack cap 64): same value, fuel, and depth. */
    if (ok) {
      diag_init(&diag);
      m.fuel = EVAL_FUEL_STEPS;
      m.depth = 7u;
      v_ev = rt_fold_node(&m, fam, cases, 2u, tree80);
      d_ev = m.depth;
      f_ev = m.fuel;
      diag_init(&diag);
      m.fuel = EVAL_FUEL_STEPS;
      m.depth = 7u;
      v_ws = run_tree_work_stack(&m, fam, base, cases, 2u, tree80);
      d_ws = m.depth;
      f_ws = m.fuel;
      ok = ok && v_ev != NULL && v_ws != NULL && v_ev->kind == VAL_NAT && v_ws->kind == VAL_NAT
        && v_ev->nat == 80u && v_ws->nat == 80u && d_ev == 7u && d_ws == d_ev && f_ws == f_ev;
    }
    /* 2. Tree deeper than EVAL_DEPTH_LIMIT: both hit EVAL_DEPTH and restore depth. */
    if (ok) {
      diag_init(&diag);
      m.fuel = EVAL_FUEL_STEPS;
      m.depth = 7u;
      v_ev = rt_fold_node(&m, fam, cases, 2u, treeDeep);
      d_ev = m.depth;
      c_ev = diag.code;
      diag_init(&diag);
      m.fuel = EVAL_FUEL_STEPS;
      m.depth = 7u;
      v_ws = run_tree_work_stack(&m, fam, base, cases, 2u, treeDeep);
      d_ws = m.depth;
      c_ws = diag.code;
      ok = ok && v_ev == NULL && v_ws == NULL
        && c_ev != NULL && strcmp(c_ev, "EVAL_DEPTH") == 0
        && c_ws != NULL && strcmp(c_ws, "EVAL_DEPTH") == 0
        && d_ev == 7u && d_ws == d_ev;
    }
    /* 3. Mid-fold failure (EVAL_FUEL inside case closure with live frames): exact depth unwind. */
    if (ok) {
      diag_init(&diag);
      m.fuel = 40u;
      m.depth = 7u;
      v_ev = rt_fold_node(&m, fam, cases, 2u, tree80);
      d_ev = m.depth;
      c_ev = diag.code;
      diag_init(&diag);
      m.fuel = 40u;
      m.depth = 7u;
      v_ws = run_tree_work_stack(&m, fam, base, cases, 2u, tree80);
      d_ws = m.depth;
      c_ws = diag.code;
      ok = ok && v_ev == NULL && v_ws == NULL
        && c_ev != NULL && strcmp(c_ev, "EVAL_FUEL") == 0
        && c_ws != NULL && strcmp(c_ws, "EVAL_FUEL") == 0
        && d_ev == 7u && d_ws == d_ev;
    }
  }
  if (!ok) fputs("FAIL S6 U6 family fold depth parity on deep tree and mid-fold failure\n", stderr);
  arena_release(&arena);
  return ok;
}

/* errand-lang S6 U7: multi-root gl_convert_roots, gl_emit_standalone driver
   block, FieldInfo.has_sort with NULL field->type on a mutual family block
   (R4), and def_value NULL-body guard. */
static int gl_u7_standalone_and_has_sort(void) {
  int ok = 1;
  /* 1. gl_convert_roots reachability and gl_emit_standalone metadata tables. */
  {
    const char *src =
      "family EvenT := evZero | evSucc (evPrev : OddT) and OddT := odSucc (odPrev : EvenT)\n"
      "family WTree := wLeaf | wNode (wNext : Flag -> WTree)\n"
      "def helperA : Nat -> Nat := fun (x : Nat) => natSub x 1\n"
      "def rootA : Nat := helperA 2\n"
      "def helperB : Nat -> Nat := fun (x : Nat) => natSub x 2\n"
      "def rootB : Nat := helperB 3\n"
      "def unusedC : Nat := 99\n";
    Arena arena;
    Diag diag;
    Machine m;
    GlModule mod1;
    GlModule mod2;
    GlModule mod_dup;
    GlModule mod_bad;
    uint32_t dA;
    uint32_t dB;
    uint32_t dU;
    uint32_t roots2[2];
    uint32_t roots_dup[2];
    uint32_t root_bad[1];
    char buf[65536];
    FILE *f;
    size_t n = 0;
    int sub = 1;
    uint32_t i;
    int has_unused = 0;
    arena_init(&arena, (size_t)1 << 24);
    sub = check_kit_src(&arena, &diag, &m, src);
    dA = sub ? find_def_idx(&m, "rootA") : UINT32_MAX;
    dB = sub ? find_def_idx(&m, "rootB") : UINT32_MAX;
    dU = sub ? find_def_idx(&m, "unusedC") : UINT32_MAX;
    roots2[0] = dA;
    roots2[1] = dB;
    roots_dup[0] = dA;
    roots_dup[1] = dA;
    root_bad[0] = m.def_count;
    sub = sub && dA != UINT32_MAX && dB != UINT32_MAX && dU != UINT32_MAX
      && gl_convert(&m, dA, &mod1) && mod1.def_count == 2u
      && gl_convert_roots(&m, roots2, 2u, &mod2)
      && mod2.entry_def == dA && mod2.def_count == 4u
      && gl_convert_roots(&m, roots_dup, 2u, &mod_dup)
      && mod_dup.def_count == 2u
      && !gl_convert_roots(&m, root_bad, 1u, &mod_bad);
    if (sub) {
      for (i = 0u; i < mod2.def_count; i++) {
        if (mod2.def_indices[i] == dU)
          has_unused = 1;
      }
      sub = !has_unused;
    }
    if (sub) {
      f = tmpfile();
      sub = f != NULL && gl_emit_standalone(&m, &mod2, "rootA", 4096u, 8u, 0, 0u, 0u, f, stderr);
      if (f != NULL) {
        rewind(f);
        n = fread(buf, 1u, sizeof buf - 1u, f);
        sub = sub && !ferror(f) && fgetc(f) == EOF;
        fclose(f);
      }
      buf[n] = '\0';
      sub = sub
        && strstr(buf, "/* errand-c99-driver-begin */") != NULL
        && strstr(buf, "/* errand-c99-driver-end */") != NULL
        && strstr(buf, "static const uint64_t gl_meta[12u]") != NULL
        && strstr(buf, "4096ULL, 8ULL,") != NULL
        && strstr(buf, "5ULL,") != NULL
        && strstr(buf, "0ULL, 0ULL, 0ULL") != NULL
        && strstr(buf, "gl_fam_names") != NULL
        && strstr(buf, "gl_fam_u32") != NULL
        && strstr(buf, "gl_ctor_names") != NULL
        && strstr(buf, "gl_ctor_u32") != NULL
        && strstr(buf, "gl_field_u32") != NULL
        && strstr(buf, "gl_def_names") != NULL
        && strstr(buf, "gl_def_u32") != NULL
        && strstr(buf, "gl_fn_names") != NULL
        && strstr(buf, "extern int rt_run_standalone(") != NULL
        && strstr(buf, "int main(int argc, char **argv)") != NULL
        && strstr(buf, " int64_t") == NULL
        && strstr(buf, " uint8_t") == NULL
        && strstr(buf, " uint16_t") == NULL
        && strstr(buf, "#include \"") == NULL;
    }
    if (!sub) fputs("FAIL S6 U7 gl_convert_roots and gl_emit_standalone\n", stderr);
    ok &= sub;
    arena_release(&arena);
  }
  /* 2. FieldInfo.has_sort with NULL field->type on a mutual-block fold (R4)
        and def_value NULL-body guard. */
  {
    const char *src =
      "family EvenT := evZero | evSucc (evPrev : OddT) and OddT := odSucc (odPrev : EvenT)\n"
      "def foldEven : EvenT -> Nat :=\n"
      "  fun (e : EvenT) => fold Nat Nat 200 (fun (n : Nat) => natSub n 1) (fun (n : Nat) => natSub n 10) e\n"
      "def sampleEven : EvenT := evSucc (odSucc evZero)\n"
      "def noBodyDef : Nat := 7\n";
    Arena arena;
    Diag diag;
    Machine m;
    uint32_t d_fold;
    uint32_t d_sample;
    uint32_t d_nobody;
    uint32_t fam_even = UINT32_MAX;
    uint32_t fam_odd = UINT32_MAX;
    uint32_t i;
    const Value *fn_val;
    const Value *arg_val;
    const Value *res;
    const Value *bad;
    int sub = 1;
    arena_init(&arena, (size_t)1 << 24);
    sub = check_kit_src(&arena, &diag, &m, src);
    d_fold = sub ? find_def_idx(&m, "foldEven") : UINT32_MAX;
    d_sample = sub ? find_def_idx(&m, "sampleEven") : UINT32_MAX;
    d_nobody = sub ? find_def_idx(&m, "noBodyDef") : UINT32_MAX;
    if (sub) {
      for (i = 0u; i < m.family_count; i++) {
        if (strcmp(m.families[i].name, "EvenT") == 0) fam_even = i;
        if (strcmp(m.families[i].name, "OddT") == 0) fam_odd = i;
      }
      sub = fam_even != UINT32_MAX && fam_odd != UINT32_MAX
        && d_fold != UINT32_MAX && d_sample != UINT32_MAX && d_nobody != UINT32_MAX;
    }
    if (sub) {
      /* Replace ctor fields with standalone-style FieldInfo: type = NULL,
         has_sort = 1, sort = target family in the mutual block. */
      for (i = 0u; i < m.ctor_count; i++) {
        CtorInfo *c = &m.ctors[i];
        if (c->field_count > 0u) {
          FieldInfo *copy = arena_alloc(&arena, (size_t)c->field_count * sizeof *copy);
          uint32_t j;
          if (copy == NULL) {
            sub = 0;
            break;
          }
          for (j = 0u; j < c->field_count; j++) {
            copy[j] = c->fields[j];
            copy[j].type = NULL;
            copy[j].has_sort = 1;
            if (c->family == fam_even)
              copy[j].sort = fam_odd;
            else if (c->family == fam_odd)
              copy[j].sort = fam_even;
            else
              copy[j].sort = c->family;
          }
          c->fields = copy;
        }
      }
    }
    if (sub) {
      m.fuel = EVAL_FUEL_STEPS;
      fn_val = def_value(&m, d_fold);
      arg_val = def_value(&m, d_sample);
      res = (fn_val != NULL && arg_val != NULL) ? apply_value(&m, fn_val, arg_val) : NULL;
      sub = res != NULL && res->kind == VAL_NAT && res->nat == 189u;
    }
    if (sub) {
      diag_init(&diag);
      m.defs[d_nobody].body = NULL;
      m.defs[d_nobody].value = NULL;
      m.defs[d_nobody].native = 0;
      bad = def_value(&m, d_nobody);
      sub = bad == NULL && diag.set && diag.code != NULL && strcmp(diag.code, "INTERNAL") == 0;
    }
    if (!sub) fputs("FAIL S6 U7 FieldInfo.has_sort mutual-block fold and def_value guard\n", stderr);
    ok &= sub;
    arena_release(&arena);
  }
  return ok;
}

static int test_json_wide_object(void) {
  size_t cap = 160000u;
  char *buf = malloc(cap);
  size_t pos = 0u;
  int i;
  int n;
  int ok = 1;
  if (buf == NULL)
    return 0;
  n = snprintf(buf + pos, cap - pos, "def wideRaw : Text := \"\\{");
  if (n < 0 || (size_t)n >= cap - pos) {
    free(buf);
    return 0;
  }
  pos += (size_t)n;
  for (i = 6999; i >= 0; i--) {
    n = snprintf(buf + pos, cap - pos, "%s\\\"k%d\\\":%d",
                 i == 6999 ? "" : ",", i, i);
    if (n < 0 || (size_t)n >= cap - pos) {
      free(buf);
      return 0;
    }
    pos += (size_t)n;
  }
  n = snprintf(buf + pos, cap - pos,
    "}\"\n"
    "def readKey : Text -> Json -> Option Int := fun (k : Text) (j : Json) => bind (jsonField j k) jsonAsInt\n"
    "def lawWideOk : Path (Option (Prod (Option Int) (Prod (Option Int) (Option Int)))) "
    "(map (fun (j : Json) => pair (readKey \"k0\" j) (pair (readKey \"k3500\" j) (readKey \"k6999\" j))) (jsonDecode wideRaw)) "
    "(some (pair (some 0) (pair (some 3500) (some 6999)))) := refl\n");
  if (n < 0 || (size_t)n >= cap - pos) {
    free(buf);
    return 0;
  }
  ok &= guest(buf, NULL);
  pos = 0u;
  n = snprintf(buf + pos, cap - pos, "def wideDupRaw : Text := \"\\{");
  if (n < 0 || (size_t)n >= cap - pos) {
    free(buf);
    return 0;
  }
  pos += (size_t)n;
  for (i = 0; i < 7000; i++) {
    n = snprintf(buf + pos, cap - pos, "%s\\\"k%d\\\":%d",
                 i == 0 ? "" : ",", i, i);
    if (n < 0 || (size_t)n >= cap - pos) {
      free(buf);
      return 0;
    }
    pos += (size_t)n;
  }
  n = snprintf(buf + pos, cap - pos,
    ",\\\"k0\\\":1}\"\n"
    "def lawWideDup : Path (Option Json) (jsonDecode wideDupRaw) none := refl\n");
  if (n < 0 || (size_t)n >= cap - pos) {
    free(buf);
    return 0;
  }
  ok &= guest(buf, NULL);
  free(buf);
  return ok;
}

int main(void) {
  int ok = 1;
  ok &= native_closure_applies();
  ok &= native_rt_abi_entries();
  ok &= native_quote_conv_parity();
  ok &= gl_nested_captures();
  ok &= gl_ho_and_numbering();
  ok &= gl_literals_and_fin_case();
  ok &= gl_refusals();
  ok &= gl_loops_and_tables();
  ok &= gl_family_fold_depth_parity();
  ok &= gl_u7_standalone_and_has_sort();
  ok &= checked_fixture("test/ir/lazy.lang");
  ok &= checked_fixture("test/ir/proof-trap.lang");
  /* Diagnostics can print binders while constructor slots are still unnamed. */
  ok &= domain("state State := makeState (value : fun (x : Nat) => x)", "TYPE_MISMATCH");
  /* Time words are forbidden in local scopes as well as declarations. */
  ok &= domain("def bad : (now : Nat) -> Nat := fun x => x", "REFUSE_TIME");
  ok &= domain("def bad : Nat -> Nat := fun clock => clock", "REFUSE_TIME");
  ok &= domain("def bad : Nat -> Nat := fun time => 0", "REFUSE_TIME");
  ok &= domain("def bad : Path Nat 0 0 := fun (block : I) => 0", "REFUSE_TIME");
  ok &= domain("family Test (timestamp : Type 0) := makeTest (payload : timestamp)", "REFUSE_TIME");
  ok &= domain("def bad : Path Nat 0 0 := fun epoch => 0", "REFUSE_TIME");
  /* Counting an open higher cell must preserve its path boundaries. */
  ok &= len_roundtrip(
    "(r : FreeMon Unit) -> (p : Path (FreeMon Unit) (fmUnit Unit) r) -> Path Nat 0 (len Unit r)",
    "fun r p => fun (j : I) => len Unit (hcomp (FreeMon Unit) j (fun (i : I) => [ j -> p @ i ]) (fmUnit Unit))");
  ok &= len_roundtrip(
    "(r : FreeMon Unit) -> (p : Path (FreeMon Unit) (fmUnit Unit) r) -> Path Nat 0 (len Unit r)",
    "fun r p => fun j => len Unit (fmSquash Unit (fmUnit Unit) r p p j j)");
  ok &= len_roundtrip(
    "(p : Path (FreeMon Unit) (fmUnit Unit) (fmUnit Unit)) -> "
    "PathP (fun (j : I) => Path Nat (len Unit (p @ j)) (len Unit (p @ j))) refl refl",
    "fun p => fun j => fun i => len Unit (fmSquash Unit (fmUnit Unit) (fmUnit Unit) p p i j)");
  ok &= len_roundtrip(
    "Path Nat (len Unit (hcomp (FreeMon Unit) i0 (fun (i : I) => [ ]) (fmUnit Unit))) 0", "refl");
  ok &= internal_print_refused("Type 0", "Strm Unit");
  ok &= internal_print_refused("Strm Unit", "strmCorec Unit Unit (fun s => s) (fun s => s) unit");
  ok &= normal_roundtrip("Map Nat Nat -> Nat", "fun m => mapGet m 0");
  ok &= normal_roundtrip("Map Nat Nat -> Map Nat Nat", "fun m => mapSet m 0 1");
  /* Recursive occurrences under function domains remain forbidden in paths. */
  ok &= domain("family Bad := base | mkBad (x : Bad) "
               "(p : Path (Bad -> Bad) (fun (y : Bad) => x) (fun (y : Bad) => x))",
               "DOMAIN_FAMILY");
  /* The empty domain (sealed-lang S2, R21) lexes, parses and checks. */
  ok &= domain("", NULL);
  /* Elimination consumes its scrutinee before applying a functional result. */
  ok &= guest("def applyUnit : Unit -> Unit -> Unit := fun (u : Unit) (v : Unit) => "
              "elim (fun (w : Unit) => Unit -> Unit) (fun x => x) u v", NULL);
  ok &= guest("def applySum : Sum Unit Unit -> Unit -> Unit := fun (s : Sum Unit Unit) (v : Unit) => "
              "elim (fun (t : Sum Unit Unit) => Unit -> Unit) (fun a x => x) (fun b x => x) s v", NULL);
  ok &= guest("def choose : Sum Unit Unit -> Unit := "
              "elim (fun (s : Sum Unit Unit) => Unit) (fun u => u) (fun u => u)", NULL);
  ok &= normal_roundtrip("Unit -> Unit", "fun (u : Unit) => elim (fun (v : Unit) => Unit) unit u");
  ok &= normal_roundtrip("Sum Unit Unit -> Unit", "fun (s : Sum Unit Unit) => "
                         "elim (fun (t : Sum Unit Unit) => Unit) (fun u => u) (fun u => u) s");
  ok &= normal_roundtrip("(A : Type 0) -> (s : Sum A Unit) -> Path (Sum A Unit) s s", "fun (A : Type 0) (s : Sum A Unit) => "
                         "elim (fun (t : Sum A Unit) => Path (Sum A Unit) t t) (fun a => refl) (fun u => refl) s");
  ok &= guest("def s : Sum Unit Unit := inl unit\n"
              "def left : (v : Unit) -> Path Unit (elim (fun (t : Sum Unit Unit) => Unit -> Unit) "
              "(fun a x => x) (fun b x => unit) s v) v := fun v => refl\n"
              "def t : Sum Unit Unit := inr unit\n"
              "def right : (v : Unit) -> Path Unit (elim (fun (t : Sum Unit Unit) => Unit -> Unit) "
              "(fun a x => x) (fun b x => unit) t v) unit := fun v => refl\n"
              "def one : (v : Unit) -> Path Unit (elim (fun (u : Unit) => Unit -> Unit) "
              "(fun x => x) unit v) v := fun v => refl", NULL);
  ok &= guest("def bad : Unit -> Unit := fun (u : Unit) => elim (fun v => unit) unit u", "TYPE_MISMATCH");
  ok &= guest("def bad : Unit -> Unit := fun (u : Unit) => "
              "elim (fun (t : Sum Unit Unit) => Unit) (fun a => a) (fun b => b) u", "TYPE_MISMATCH");
  ok &= guest("def bad : Unit -> Unit := fun (u : Unit) => "
              "elim (fun (v : Unit) => Unit) unit (inl u)", "TYPE_INFER");
  /* Family eliminators can await their scrutinee. The arity comes from
     the final motive domain, including for named and indexed motives. */
  ok &= domain("family N := zero | succ (pred : N)\n"
               "def id : N -> N := elim (fun (n : N) => N) zero (fun n ih => succ ih)", NULL);
  ok &= domain("family N := zero | succ (pred : N)\n"
               "def P : N -> Type 0 := fun n => N\n"
               "def id : N -> N := elim P zero (fun n ih => succ ih)", NULL);
  ok &= normal_roundtrip_in("family N := zero | succ (pred : N)", "N -> N",
                            "elim (fun n => N) zero (fun n ih => succ ih)");
  ok &= domain("family N := zero | succ (pred : N)\n"
               "family V : N -> Type 0 := nilV : V zero | consV (vlen : N) (tailV : V vlen) : V (succ vlen)\n"
               "def id : (n : N) -> V n -> N := fun n => "
               "elim (fun (k : N) (v : V k) => N) zero (fun k t ih => succ ih)", NULL);
  ok &= domain("family N := zero | succ (pred : N)\n"
               "family V : N -> Type 0 := nilV : V zero | consV (vlen : N) (tailV : V vlen) : V (succ vlen) | altV (altLen : N) : V altLen\n"
               "def id : (n : N) -> V n -> N := fun n => "
               "elim (fun (k : N) (v : V k) => N) zero (fun k t ih => succ ih) (fun k => k)", NULL);
  /* A saturated eliminator with a functional result still consumes the
     scrutinee before the result arguments. */
  ok &= domain("family N := zero | succ (pred : N)\n"
               "def id : N -> N -> N := fun n => elim (fun (k : N) => N -> N) (fun x => x) (fun k ih x => succ (ih x)) n\n"
               "def reduction : Path N (id (succ zero) zero) (succ zero) := refl", NULL);
  /* Bare indexed motives accept and check annotations on later binders. */
  ok &= domain("family N := zero | succ (pred : N)\n"
               "family V : N -> Type 0 := nilV : V zero | consV (vlen : N) (tailV : V vlen) : V (succ vlen)\n"
               "def id : (n : N) -> V n -> N := fun n v => "
               "elim (fun k => fun (t : V k) => N) zero (fun k t ih => succ ih) v", NULL);
  ok &= domain("family N := zero | succ (pred : N)\n"
               "family V : N -> Type 0 := nilV : V zero | consV (vlen : N) (tailV : V vlen) : V (succ vlen)\n"
               "def bad : (n : N) -> V n -> N := fun n v => "
               "elim (fun k => fun (t : N) => N) zero (fun k t ih => succ ih) v", "TYPE_MISMATCH");
  ok &= domain("family F := makeF [ i1 -> missing ]", "DOMAIN_FAMILY");
  ok &= domain("family F := makeF [ ]", "DOMAIN_FAMILY");
  /* A path constructor's fields are not record projections: projection
     would discard its boundary at a neutral interval. */
  ok &= domain("family Only := arc (arcFrom : Only) (arcTo : Only) (i : I) "
               "[ ~i -> arcFrom, i -> arcTo ]\n"
               "def bad : (x : Only) -> (y : Only) -> Path Only (arcFrom x) (arcFrom y) := "
               "fun x y => fun (i : I) => arcFrom (arc x y i)", "NAME_UNKNOWN");
  ok &= domain("family T := pt (value : Nat) | arc (previous : T) (i : I) "
               "[ ~i -> pt (fold (fun n => n) 1 previous), i -> pt (fold (fun n => n) 1 previous) ]", "HIT_BOUNDARY");
  /* Indexed families and blocks (S6). hiit-wrong-index: an end of a path
     constructor is the family at another index. hiit-no-result: a
     constructor of an indexed family states no result. block-order: a
     header names a later sort of its block. index-prop: Prop is not a type
     in an index telescope (rule R4). block-ok: a field names a later sort. */
  ok &= domain("family Sz := zs | ss (szPrev : Sz)\n"
               "family V : Sz -> Type 0 := vnil : V zs | vcons (vSize : Sz) (vTail : V vSize) : V (ss vSize) "
               "| vbad (badSize : Sz) (badTail : V badSize) (i : I) : V (ss badSize) "
               "[ ~i -> vcons badSize badTail, i -> badTail ]", "HIT_INDEX");
  ok &= domain("family Sz := zs | ss (szPrev : Sz)\n"
               "family V : Sz -> Type 0 := vnil | vcons (vSize : Sz) (vTail : V vSize) : V (ss vSize)", "HIT_INDEX");
  ok &= domain("family P0 : Q0 -> Type 0 := p0 : P0 q0 and Q0 := q0", "BLOCK_ORDER");
  /* hiit-wrong-head: the result of a constructor is not its family. */
  ok &= domain("family Sz := zs | ss (szPrev : Sz)\n"
               "family V : Sz -> Type 0 := vnil : Sz | vcons (vSize : Sz) (vTail : V vSize) : V (ss vSize)", "HIT_INDEX");
  ok &= domain("family W : Prop -> Type 0 := w0", "NAME_UNKNOWN");
  ok &= domain("family Ch := gen | adopt (adoptOf : Ch) (adoptBy : Rt adoptOf) "
               "and Rt : Ch -> Type 0 := rat (ratOf : Ch) : Rt ratOf", NULL);
  /* Index arguments are not constructor parameters in point or path cases. */
  ok &= domain("family Sz := zs | ss (pred : Sz)\n"
               "family V (A : Type 0) : Sz -> Type 0 := vn : V A zs "
               "| vc (item : A) : V A (ss zs) "
               "| seg (i : I) : V A zs [ ~i -> vn A, i -> vn A ]\n"
               "def result : Path Nat (fold 0 (fun a => a) refl (vc Nat 7)) 7 := refl", NULL);
  /* An abstract line distinguishes the two endpoints and cannot be
     constant on the whole interval. */
  ok &= guest("def wrongSource : (A B : Type 0) -> (P : Path Type 0 A B) -> A -> A := "
              "fun (A B : Type 0) (P : Path Type 0 A B) (x : A) => transpBack (fun (i : I) => P @ i) i0 x", "TYPE_MISMATCH");
  ok &= guest("def wrongTarget : (A B : Type 0) -> (P : Path Type 0 A B) -> B -> B := "
              "fun (A B : Type 0) (P : Path Type 0 A B) (y : B) => transpBack (fun (i : I) => P @ i) i0 y", "TYPE_MISMATCH");
  ok &= guest("def wrongFace : (A B : Type 0) -> (P : Path Type 0 A B) -> B -> A := "
              "fun (A B : Type 0) (P : Path Type 0 A B) (y : B) => transpBack (fun (i : I) => P @ i) i1 y", "TRANSP_LINE");
  ok &= guest("def neutralBack : (A : Type 0) -> (x : A) -> Path A (transpBack (fun (_ : I) => A) i0 x) x := "
              "fun (A : Type 0) (x : A) => refl", "PATH_END");
  /* A transport's printed result must still inhabit the destination fibre. */
  ok &= normal_roundtrip_in("family Sz := zs | ss (pred : Sz)\n"
                            "family V (A : Type 0) : Sz -> Type 0 := vn : V A zs | vg (vgOf : A) : V A zs",
                            "V Nat zs", "transp (fun (i : I) => V Nat zs) i0 (vn Nat)");
  ok &= normal_roundtrip_in("family Sz := zs | ss (pred : Sz) "
                            "| edge (i : I) [ ~i -> zs, i -> ss zs ]\n"
                            "family V : Sz -> Type 0 := vn : V zs | vc : V (ss zs)",
                            "V (ss zs)", "transp (fun (i : I) => V (edge i)) i0 vn");
  ok &= normal_roundtrip_in("family Sz := zs | ss (pred : Sz) "
                            "| edge (i : I) [ ~i -> zs, i -> ss zs ]\n"
                            "family V : Sz -> Type 0 := vn : V zs | vc : V (ss zs)",
                            "V zs", "transpBack (fun (i : I) => V (edge i)) i0 vc");
  ok &= normal_roundtrip_in("family Even := ez | es (oddPrev : Odd) "
                            "and Odd := os (evenPrev : Even)",
                            "Even", "transp (fun (i : I) => Even) i0 (es (os ez))");
  ok &= domain("family Even := ez | es (oddPrev : Odd) and Odd := os (evenPrev : Even)\n"
               "def result : Nat := fold 0 (fun n => natAdd n 1) (es (os ez))", "TYPE_MISMATCH");
  /* Block folds print their targets before their constructor cases. */
  ok &= normal_roundtrip_in("family Even := ez | es (oddPrev : Odd) and Odd := os (evenPrev : Even)",
                            "Even -> Nat", "fun x => fold Nat Unit 0 (fun u => 1) (fun n => unit) x");
  ok &= normal_roundtrip_in("family Even := ez | es (oddPrev : Odd) and Odd := os (evenPrev : Even)",
                            "Odd -> Unit", "fun x => fold Nat Unit 0 (fun u => 1) (fun n => unit) x");
  ok &= domain("family Even := ez | es (oddPrev : Odd) and Odd := os (evenPrev : Even)\n"
               "def point : Path Nat (fold Nat Unit 0 (fun u => 1) (fun n => unit) (es (os ez))) 1 := refl\n"
               "def other : Path Unit (fold Nat Unit 0 (fun u => 1) (fun n => unit) (os ez)) unit := refl", NULL);
  /* A recursive field of a sibling sort is typed at the target of that
     sort, and it folds at that sort. */
  ok &= domain("family Even := ez | es (oddPrev : Odd) and Odd := os (evenPrev : Even)\n"
               "def one : Path Nat (fold Nat Unit 0 (fun (u : Unit) => 1) (fun (n : Nat) => unit) (es (os ez))) 1 := refl", NULL);
  ok &= domain("family Even := ez | es (oddPrev : Odd) and Odd := os (evenPrev : Even)\n"
               "def two : Path (Option Nat) (fold (Option Nat) (Option Nat) (some 0) (fun (u : Option Nat) => bind u (fun (a : Nat) => bind (addFits a 1) (fun (w : AddFits a 1) => some (natAdd a 1 w))))"
               " (fun (n : Option Nat) => bind n (fun (a : Nat) => bind (addFits a 1) (fun (w : AddFits a 1) => some (natAdd a 1 w)))) (es (os ez))) (some 2) := refl", NULL);
  /* block-fold-extra: a block fold with an extra argument before the
     value. Without the arity test the extra argument is never read. */
  ok &= domain("family Even := ez | es (oddPrev : Odd) and Odd := os (evenPrev : Even)\n"
               "def bad : Nat := fold (Even -> Nat) Unit (fun (e : Even) => 0) (fun (u : Unit) => fun (e : Even) => 1) "
               "(fun (g : Even -> Nat) => unit) unit ez", "TYPE_MISMATCH");
  /* A path field over a sibling sort folds at that sibling. */
  ok &= domain("family Box := box (boxLeft : Item) (boxRight : Item) (boxPath : Path Item boxLeft boxRight) "
               "and Item := item\n"
               "def result : Path Nat 7 7 := fun (i : I) => "
               "fold Nat Unit (fun x y p => elim (fun (u : Unit) => Nat) 7 (p @ i)) unit (box item item refl)", NULL);
  /* Every sort's cases must use the scrutinee's parameter telescope. */
  ok &= domain("family F (m : Flag) := makeF (fValue : Nat) and G (n : Nat) := makeG\n"
               "def result : Unit := fold Unit Unit (fun x => unit) unit (makeG 7)", "TYPE_MISMATCH");
  ok &= domain("family F (m : Nat) := makeF (fValue : Nat) and G := makeG\n"
               "def result : Unit := fold Unit Unit (fun x => unit) unit makeG", "TYPE_MISMATCH");
  ok &= domain("family L (n : Nat) (e : Path Nat n n) := leftL (lValue : Nat) "
               "and R (n : Nat) (e : Path Nat n n) := rightR (rLeft : L n e)\n"
               "def firstL : Path Nat (fold Nat Unit (fun v => v) (fun v => unit) (leftL 7 refl 8)) 8 := refl\n"
               "def secondR : Path Unit (fold Nat Unit (fun v => v) (fun v => unit) (rightR 7 refl (leftL 7 refl 8))) unit := refl", NULL);
  /* Header folds must not see the zeroed, reserved constructor signatures. */
  ok &= domain("family A := a (n : Nat) and B (x : A) (y : fold Unit x) := b\n"
               "def value : B (a 0) unit := b (a 0) unit", "HIT_BOUNDARY");
  /* A later sort's universe propagates backwards through the block. */
  ok &= domain("family Low := low (high : High) and High := highCtor (big : Type 0)\n"
               "def small : Type 0 := Low", "TYPE_MISMATCH");
  ok &= domain("family Low := low (high : High) and High := highCtor (big : Type 0)\n"
               "def large : Type 1 := Low", NULL);
  ok &= domain("family F : ((G : Type 0) -> G -> G) -> Type 0 := "
               "mk (x : (T : Type 0) -> T -> T) : F x and G := g", NULL);
  ok &= domain("family F (G : Nat) : Path Nat G G -> Type 0 := mk (x : Path Nat G G) : F G x and G := g", NULL);
  ok &= domain("state State : Nat -> Type 0 := st (counter : Nat) : State counter", "REFUSE_STATE");
  ok &= domain("family U := u\n"
               "family T := pt (value : Nat) | arc (i : I) "
               "[ ~i -> pt (fold 0 u), i -> pt (fold 0 u) ]", NULL);
  ok &= domain("family T (n : Nat) := leafT (v : Nat) | nodeT (l : T 0) (r : T n)", "DOMAIN_FAMILY");
  /* A type constructor is a cell signature (S3, rule R1): a cons list, a
     value parameter, a parameter in no constructor, an and block and two
     generators for one parameter (open point QA1) are refused. */
  ok &= domain("family Lst (A : Type 0) := lstNil | lstCons (lstHead : A) (lstTail : Lst A)", "REFUSE_CELL");
  ok &= domain("family Tagged (A : Type 0) (n : Nat) := tagged (taggedOf : A)", "REFUSE_CELL");
  ok &= domain("family Phantom (A : Type 0) := phantom", "REFUSE_CELL");
  ok &= domain("family Even (A : Type 0) := ez | es (oddPrev : Odd A) and Odd (A : Type 0) := os (evenPrev : Even A)", "REFUSE_CELL");
  ok &= domain("family Two (A : Type 0) := genL (genLOf : A) | genR (genROf : A)", "REFUSE_CELL");
  /* Aliases and indices must not hide type arguments from the cell check. */
  ok &= domain("def U : Type 1 := Type 0\n"
               "family AliasList (A : U) := aliasNil | aliasCons (aliasHead : A) (aliasTail : AliasList A)", "REFUSE_CELL");
  ok &= domain("def U : Type 1 := Type 0\n"
               "family AliasCell (A : U) := aliasEta (aliasValue : A)", NULL);
  ok &= domain("family IndexedList : Type 0 -> Type 0 := idxNil (idxA : Type 0) : IndexedList idxA "
               "| idxCons (idxB : Type 0) (idxHead : idxB) (idxTail : IndexedList idxB) : IndexedList idxB", "REFUSE_CELL");
  ok &= domain("def U : Type 1 := Type 0\n"
               "family IndexedAlias : U -> Type 0 := indexedAlias (indexedType : U) : IndexedAlias indexedType", "REFUSE_CELL");
  ok &= domain("family Hkt (F : Type 0 -> Type 0) := hktNil | hktNode (hktValue : F Nat) (hktTail : Hkt F)", "REFUSE_CELL");
  ok &= domain("def Kind : Type 1 := Type 0 -> Type 0\n"
               "family HktAlias (F : Kind) := hktAliasNil", "REFUSE_CELL");
  /* Fixed operation labels are closed base data in a cell signature. */
  ok &= domain("family Labelled (A : Type 0) := labelledEta (labelledValue : A) "
               "| labelledNode (labelledTag : Nat) (labelledTail : Labelled A)", NULL);
  ok &= domain("family ClosedFn (A : Type 0) := closedEta (closedValue : A) "
               "| closedNode (closedLabel : (n : Nat) -> Path Nat n n) (closedTail : ClosedFn A)", NULL);
  ok &= domain("family BadLabel (A : Type 0) := badEta (badValue : A) "
               "| badNode (badLabel : Unit -> A) (badTail : BadLabel A)", "REFUSE_CELL");
  ok &= domain("family Wrapped (A : Type 0) := wrappedEta (wrappedValue : A) "
               "| wrappedNode (wrappedTail : Option (Wrapped A))", "REFUSE_CELL");
  ok &= domain("family F := makeF (field : Nat) (field : Flag)", "REFUSE_NAME");
  ok &= domain("family F := makeF (makeF : Nat)", "REFUSE_NAME");
  ok &= domain("family F := makeF (firstField : Nat) (secondField : Flag)", NULL);
  ok &= domain("family F := a (field : Nat) | b (field : Nat)", "REFUSE_NAME");
  ok &= domain("def s : Sum Nat Nat := inl 7\ndef bad : Sum Flag Nat := bind s (fun x => inr x)", "TYPE_MISMATCH");
  ok &= domain("family Lot (n : Nat) := makeLot (amount : Nat)\n"
               "def s : Sum Nat Nat := inl 0\n"
               "def f : (n : Nat) -> Nat -> Lot n := fun n x => makeLot n x\n"
               "def bad : (n : Nat) -> Lot n := first (pair (either f f s) 0)", "TYPE_MISMATCH");
  ok &= domain("def bad : Type 1 := Nat", "TYPE_MISMATCH");
  ok &= domain("def bad : Type 2 := Type 1", "TYPE_UNIVERSE");
  ok &= domain("family U := makeU (decode : Type 0)\ndef bad : Type 0 := U", "TYPE_MISMATCH");
  ok &= domain("family U := makeU (decode : Type 0)\nfamily W := makeW (wrapped : U)\ndef bad : Type 0 := W", "TYPE_MISMATCH");
  ok &= domain("family Box (A : Type 1) := box (unbox : A)\ndef bad : Type 0 := Box (Type 0)", "TYPE_MISMATCH");
  ok &= domain("family U := makeU (decode : Type 0)\ndef good : Type 1 := U", NULL);
  ok &= domain("def bad : Type 0 := Path (Type 0) Nat Nat", "TYPE_MISMATCH");
  ok &= domain("def good : Type 1 := Path (Type 0) Nat Nat", NULL);
  ok &= domain("def ConstNat : Nat -> Type 0 := fun n => Nat\n"
               "state State := makeState (count : Nat) (other : ConstNat count)\n"
               "def init : State := makeState 3 7\n"
               "def value : Path Nat (other init) 7 := refl", NULL);
  ok &= domain("state State := makeState (count : Nat) (proof : Path Nat count count)", "REFUSE_STATE");
  ok &= domain("family U := makeU (decode : Type 0)\n"
               "def bad : Type 0 := Path U (makeU Nat) (makeU Nat)", "TYPE_MISMATCH");
  ok &= domain("family U := makeU (decode : Type 0)\n"
               "def good : Type 1 := Path U (makeU Nat) (makeU Nat)", NULL);
  ok &= domain("family U := makeU (decode : Type 0)\n"
               "family W := makeW (proof : Path U (makeU Nat) (makeU Nat))\n"
               "def bad : Type 0 := W", "TYPE_MISMATCH");
  ok &= domain("family U := makeU (decode : Type 0)\n"
               "family W := makeW (proof : Path U (makeU Nat) (makeU Nat))\n"
               "def good : Type 1 := W", NULL);
  ok &= domain("def eta : (p : Prod Nat Nat) -> Path (Prod Nat Nat) (pair (first p) (second p)) p := fun p => refl", NULL);
  ok &= domain("def eta : (p : Sigma (n : Nat) (Path Nat n n)) -> Path (Sigma (n : Nat) (Path Nat n n)) (pack (witness p) (payload p)) p := fun p => refl", NULL);
  /* A cofamily is a cocell signature (S4, rule R1): one type parameter, one
     clause, exactly one observation `A`, and cofields `D A` or `E -> D A`
     with E closed. */
  ok &= domain("family Size := sz0 | szS (szPrev : Size)\n"
               "cofamily Strm (A : Type 0) := strmCorec (strmHead : A) (strmTail : Strm A)", NULL);
  ok &= domain("cofamily Tree (A : Type 0) := treeCorec (treeLabel : A) (treeLeft : Tree A) (treeRight : Tree A)", NULL);
  ok &= domain("family Lab := l0 | l1\n"
               "cofamily Br (A : Type 0) := brCorec (brHere : A) (brNext : Lab -> Br A)", NULL);
  ok &= domain("cofamily Ident (A : Type 0) := identCorec (identOut : A)", NULL);
  /* Closed labels are judged after normalization. Erased references to
     the parameter, self and earlier observations need no local context. */
  ok &= domain("family Lab := l0 | l1\n"
               "cofamily Br (A : Type 0) := brCorec (brHere : A) "
               "(brNext : ((fun (x : A) => Lab) brHere) -> Br A)\n"
               "def branch : Br Lab := brCorec Lab Lab (fun (s : Lab) => s) (fun (s : Lab) (e : Lab) => e) l0\n"
               "def branchLaw : Path Lab (brHere Lab (brNext Lab branch l1)) l1 := refl", NULL);
  ok &= domain("family Lab := l0 | l1\n"
               "cofamily Br (A : Type 0) := brCorec (brHere : A) "
               "(brNext : ((fun (T : Type 0) => Lab) (Br A)) -> Br A)", NULL);
  ok &= domain("cofamily Hi (A : Type 1) := hiCorec (hiOut : A) "
               "(hiType : Type 0 -> Hi A) (hiNat : Nat -> Hi A)", NULL);
  ok &= domain("cofamily Dep (A : Type 0) := depCorec (depOut : A) "
               "(depNext : Path A depOut depOut -> Dep A)", "REFUSE_CELL");
  ok &= domain("def U : Type 1 := Type 0\n"
               "cofamily AliasCo (A : U) := aliasCoCorec (aliasCoOut : A) (aliasCoNext : AliasCo A)", NULL);
  ok &= domain("cofamily Np := npCorec (npOut : Nat)", "REFUSE_CELL");
  ok &= domain("family Lab := l0 | l1\n"
               "cofamily Vp (n : Lab) := vpCorec (vpOut : Lab)", "REFUSE_CELL");
  ok &= domain("cofamily Tp (A : Type 0) (B : Type 0) := tpCorec (tpOut : A)", "REFUSE_CELL");
  ok &= domain("family Lab := l0 | l1\n"
               "cofamily Ix (A : Type 0) : Lab -> Type 0 := ixCorec (ixOut : A) : Ix A l0", "REFUSE_CELL");
  ok &= domain("cofamily Ab (A : Type 0) := abCorec (abOut : A) and Other := other", "REFUSE_CELL");
  ok &= domain("cofamily No (A : Type 0) := noCorec (noNext : No A)", "REFUSE_CELL");
  ok &= domain("cofamily Two (A : Type 0) := twoCorec (twoA : A) (twoB : A)", "REFUSE_CELL");
  ok &= domain("family Lab := l0 | l1\n"
               "cofamily Tg (A : Type 0) := tgCorec (tgOut : A) (tgTag : Lab)", "REFUSE_CELL");
  ok &= domain("family Lab := l0 | l1\n"
               "cofamily Dl (A : Type 0) := dlCorec (dlOut : A) (dlNext : Dl Lab)", "REFUSE_CELL");
  ok &= domain("cofamily Dd (A : Type 0) := ddCorec (ddOut : A) (ddNext : Dd (Dd A))", "REFUSE_CELL");
  ok &= domain("cofamily Ad (A : Type 0) := adCorec (adOut : A) (adNext : A -> Ad A)", "REFUSE_CELL");
  ok &= domain("cofamily Pf (A : Type 0) := pfCorec (pfOut : A) (pfT : Pf A) (pfP : Path (Pf A) pfT pfT)", "REFUSE_CELL");
  ok &= domain("cofamily Cf (A : Type 0) := cfCorec (cfOut : A) (cfNext : Cf A -> List (Cf A))", "REFUSE_CELL");
  ok &= domain("cofamily Lu (A : Type 0) := luCorec (luOut : A) (luNext : Type 0 -> Lu A)", "REFUSE_CELL");
  /* `sealed family` and `law def` are domain-only modifiers (the law-only rule).
     A sealed family is a cell monad; a program cannot use either. */
  ok &= domain("sealed family Sl (A : Type 0) := slEta (slOf : A)", NULL);
  ok &= domain("sealed family Sl (A : Type 0) := slEta (slOf : A)\n"
               "law def slOut : (A : Type 0) -> Sl A -> A := fun A c => fold (fun a => a) c", NULL);
  ok &= domain("sealed family Sc := sc0 | sc1", "REFUSE_CELL");
  ok &= guest("sealed family Sl (A : Type 0) := slEta (slOf : A)", "REFUSE_DATA");
  ok &= guest("law def lawId : Type 1 := Type 0", "REFUSE_DATA");
  /* slOut is a law def (the law-only rule): a guest use outside a law type is
     refused, a use in a Trunc1 argument is not law-only, and a program
     def cannot take the name of the law def. */
  ok &= law_guest("def peek : Sl Size -> Size := fun c => slOut Size c", "REFUSE_LAW");
  ok &= law_guest("def settle : (c : Sl Size) -> Trunc1 (Path Size (slOut Size c) sz0) -> Size :=\n"
                  "  fun c p => sz0", NULL);
  ok &= law_guest("def slOut : Size := sz0", "REFUSE_NAME");
  /* The generated names are R4 names: a bisimulation name, a destructor
     name and a corecursor name that an earlier def holds are refused. */
  ok &= domain("def StrmBisim : Type 1 := Type 0\n"
               "cofamily Strm (A : Type 0) := strmCorec (strmHead : A) (strmTail : Strm A)", "REFUSE_NAME");
  ok &= domain("def strmTail : Type 1 := Type 0\n"
               "cofamily Strm (A : Type 0) := strmCorec (strmHead : A) (strmTail : Strm A)", "REFUSE_NAME");
  ok &= domain("def strmCorec : Type 1 := Type 0\n"
               "cofamily Strm (A : Type 0) := strmCorec (strmHead : A) (strmTail : Strm A)", "REFUSE_NAME");
  /* The elaborated destructors and corecursor compute by conversion: the
     head of the corecursor is the observation of the seed, and its tail is
     the corecursor at the next seed. */
  ok &= domain("family Size := sz0 | szS (szPrev : Size)\n"
               "cofamily Strm (A : Type 0) := strmCorec (strmHead : A) (strmTail : Strm A)\n"
               "def nats : Strm Size := strmCorec Size Size (fun (s : Size) => s) (fun (s : Size) => szS s) sz0\n"
               "def headLaw : Path Size (strmHead Size nats) sz0 := refl\n"
               "def tailLaw : Path (Strm Size) (strmTail Size nats) (strmCorec Size Size (fun (s : Size) => s) (fun (s : Size) => szS s) (szS sz0)) := refl", NULL);
  ok &= domain("family Lab := l0 | l1\n"
               "cofamily Br (A : Type 0) := brCorec (brHere : A) (brNext : Lab -> Br A)\n"
               "def brStep : Lab -> Lab -> Lab := fun (s : Lab) (e : Lab) => e\n"
               "def brAll : Br Lab := brCorec Lab Lab (fun (s : Lab) => s) brStep l0\n"
               "def brLaw : Path Lab (brHere Lab (brNext Lab brAll l1)) l1 := refl", NULL);
  ok &= normal_roundtrip("Nat -> (A : Type 0) -> A -> A",
    "fun (i0 : Nat) (A : Type 0) (a : A) => transp (fun (i : I) => A) (~i1) a");
  /* Guest mode (orbit-lang S3, errand-lang S4 U2 Q-S4-2 (a)): guest Nat and
     integer literals are guest-visible; Flag and nat* ops stay kit-only. */
  ok &= guest("def keep : Sum Unit Unit -> Sum Unit Unit := fun c => c", NULL);
  ok &= guest("def three : Nat := 3", NULL);
  ok &= guest("def yes : Flag := flagYes", "REFUSE_KIT");
  /* General W-types with strictly positive function fields (Q-S2-1). */
  /* Positive: Flag-branching tree, Ord, 2-ary dependent domain, earlier field
     and value parameter in domain, indexed family, mutual block, parameterized
     cell monad, type alias, and HIT over a function field. */
  ok &= domain("family BTree := bLeaf | bNode (bNext : Flag -> BTree)\n"
               "def addS : Nat -> Nat -> Nat := fun a b => option 0 (fun s => s) (bind (addFits a b) (fun w => some (natAdd a b w)))\n"
               "def sizeB : BTree -> Nat := fun t => fold 1 (fun (k : Flag -> Nat) => addS (k flagYes) (k flagNo)) t\n"
               "def sampleB : BTree := bNode (fun f => flagIf f bLeaf (bNode (fun g => bLeaf)))\n"
               "def sizeLaw : Path Nat (sizeB sampleB) 3 := refl\n"
               "def idB : BTree -> BTree := fun t => fold bLeaf bNode t\n"
               "def idLaw : (t : BTree) -> Path BTree (idB t) t := fun t => elim (fun w => Path BTree (idB w) w) refl (fun f ih => fun (i : I) => bNode (fun b => ih b @ i)) t", NULL);
  ok &= domain("family Ord := oZero | oSucc (oPrev : Ord) | oLim (oSeq : Nat -> Ord)\n"
               "def inc : Nat -> Nat := fun n => option n (fun s => s) (bind (addFits n 1) (fun w => some (natAdd n 1 w)))\n"
               "def evalO : Nat -> Ord -> Nat := fun k x => fold 0 inc (fun (f : Nat -> Nat) => f k) x\n"
               "def omega : Ord := oLim (fun n => fold oSucc oZero n)\n"
               "def evalLaw : Path Nat (evalO 4 (oSucc omega)) 5 := refl", NULL);
  ok &= domain("family DW := dLeaf (dVal : Nat) | dNode (dStep : (n : Nat) -> Fin n -> DW)\n"
               "def pickD : DW -> Nat := fun d => fold (fun v => v) (fun (f : (n : Nat) -> Fin n -> Nat) => f 3 2) d\n"
               "def pickLaw : Path Nat (pickD (dNode (fun (n : Nat) (k : Fin n) => dLeaf n))) 3 := refl\n"
               "def idD : DW -> DW := fun d => fold dLeaf dNode d\n"
               "def idDLaw : (d : DW) -> Path DW (idD d) d := fun d => elim (fun w => Path DW (idD w) w) (fun v => refl) (fun f ih => fun (i : I) => dNode (fun (n : Nat) (k : Fin n) => ih n k @ i)) d", NULL);
  ok &= domain("family DepK := dkLeaf (dkVal : Fin 3) | dkNode (dkStep : (n : Nat) -> (k : Fin n) -> (Fin n -> Fin 3) -> DepK)\n"
               "def dkSample : DepK := dkNode (fun (n : Nat) (k : Fin n) (g : Fin n -> Fin 3) => dkLeaf (g k))\n"
               "def dkRun1 : Path (Fin 3) (fold (fun v => v) (fun (f : (n : Nat) -> (k : Fin n) -> (Fin n -> Fin 3) -> Fin 3) => f 3 2 (fun (x : Fin 3) => finAdd 3 x 1)) dkSample) 0 := refl\n"
               "def dkRun2 : Path (Fin 3) (fold (fun v => v) (fun (f : (n : Nat) -> (k : Fin n) -> (Fin n -> Fin 3) -> Fin 3) => f 3 1 (fun (x : Fin 3) => finAdd 3 x 1)) dkSample) 2 := refl", NULL);
  ok &= domain("family StepW := swLeaf | swNode (swN : Nat) (swIx : Fin swN) (swCont : Fin swN -> StepW)\n"
               "def stepVal : Path Nat (fold 1 (fun (n : Nat) (ix : Fin n) (k : Fin n -> Nat) => k ix) (swNode 2 0 (fun (i : Fin 2) => swLeaf))) 1 := refl", NULL);
  ok &= domain("family ParamW (n : Nat) := pwLeaf | pwNode (pwCont : Fin n -> ParamW n)\n"
               "def pwVal : Path Nat (fold 1 (fun (k : Fin 2 -> Nat) => k 1) (pwNode 2 (fun (i : Fin 2) => pwLeaf 2))) 1 := refl", NULL);
  ok &= domain("family Sz := z0 | s0 (p0 : Sz)\n"
               "family IxW : Sz -> Type 0 := ixLeaf : IxW z0 | ixNode (ixK : Sz) (ixCont : Flag -> IxW ixK) : IxW (s0 ixK)\n"
               "def ixId : (n : Sz) -> IxW n -> IxW n := fun n x => elim (fun (k : Sz) (w : IxW k) => IxW k) ixLeaf (fun (k : Sz) (f : Flag -> IxW k) (ih : (b : Flag) -> IxW k) => ixNode k ih) x\n"
               "def ixIdLaw : (n : Sz) -> (x : IxW n) -> Path (IxW n) (ixId n x) x := fun n x => elim (fun (k : Sz) (w : IxW k) => Path (IxW k) (ixId k w) w) refl (fun (k : Sz) (f : Flag -> IxW k) (ih : (b : Flag) -> Path (IxW k) (ixId k (f b)) (f b)) => fun (i : I) => ixNode k (fun b => ih b @ i)) x\n"
               "def ixFoldLaw : Path Nat (fold 1 (fun (k : Sz) (f : Flag -> Nat) => f flagYes) (ixNode z0 (fun b => ixLeaf))) 1 := refl", NULL);
  ok &= domain("family EvenW := ewZero | ewStep (ewCont : Flag -> OddW) and OddW := owStep (owCont : Flag -> EvenW)\n"
               "def ewLaw : Path Nat (fold Nat Unit 0 (fun (f : Flag -> Unit) => 1) (fun (g : Flag -> Nat) => unit) (ewStep (fun b => owStep (fun c => ewZero)))) 1 := refl", NULL);
  ok &= domain("family Sc (A : Type 0) := scPure (scVal : A) | scAsk (scN : Nat) (scIx : Fin scN) (scNext : Fin scN -> Sc A)\n"
               "def scRun : Sc Nat -> Nat := fun s => fold (fun a => a) (fun (n : Nat) (ix : Fin n) (k : Fin n -> Nat) => k ix) s\n"
               "def scLaw : Path Nat (scRun (scAsk Nat 2 1 (fun i => scPure Nat 9))) 9 := refl", NULL);
  ok &= domain("def Branch : Type 0 -> Type 0 := fun X => Flag -> X\n"
               "family AliasedW := awLeaf | awNode (awNext : Branch AliasedW)\n"
               "def awLaw : Path Nat (fold 4 (fun (k : Flag -> Nat) => k flagYes) (awNode (fun b => awLeaf))) 4 := refl", NULL);
  ok &= domain("family WQuot := wqLeaf | wqNode (wqNext : Flag -> WQuot)\n"
               "  | wqLaw (wqFun : Flag -> WQuot) (i : I) [ ~i -> wqNode wqFun, i -> wqFun flagYes ]\n"
               "def wqFold : WQuot -> Nat := fun x => fold 7 (fun (k : Flag -> Nat) => k flagYes) (fun (k : Flag -> Nat) => refl) x\n"
               "def wqElim : (x : WQuot) -> Path Nat (wqFold x) 7 := fun x => elim (fun w => Path Nat (wqFold w) 7) refl (fun f ih => ih flagYes) (fun f ih => refl) x", NULL);
  ok &= normal_roundtrip_in("family BTree := bLeaf | bNode (bNext : Flag -> BTree)", "BTree -> Nat",
                            "fun t => fold 1 (fun (k : Flag -> Nat) => k flagYes) t");
  /* Negative N-1 to N-6 (Q-S2-1): all non-strict or forbidden shapes refuse
     with REFUSE_CELL and a concrete fix hint. */
  ok &= domain_hint("family Bad := b0 | b1 (f : (Bad -> Flag) -> Bad)", "REFUSE_CELL", "function domain");
  ok &= domain_hint("family Bad (A : Type 0) := bg (a : A) | b1 (f : (Bad A -> Flag) -> Bad A)", "REFUSE_CELL", "strictly positive");
  ok &= domain_hint("family Bad := b0 | b1 (f : (x : Bad) -> Bad)", "REFUSE_CELL", "function domain");
  ok &= domain_hint("def Neg : Type 0 -> Type 0 := fun X => (X -> Flag) -> X\n"
                    "family Bad := b0 | b1 (f : Neg Bad)", "REFUSE_CELL", "function domain");
  ok &= domain_hint("family Bad := b0 | b1 (f : Nat -> (Bad -> Flag) -> Bad)", "REFUSE_CELL", "function domain");
  ok &= domain_hint("family Bad := b0 | b1 (f : ((Bad -> Flag) -> Flag) -> Bad)", "REFUSE_CELL", "function domain");
  ok &= domain_hint("family Bad := b0 | b1 (xs : List Bad)", "REFUSE_CELL", "List, Option or Prod");
  ok &= domain_hint("family Bad := b0 | b1 (xs : Option (Flag -> Bad))", "REFUSE_CELL", "List, Option or Prod");
  ok &= domain_hint("family Bad := b0 | b1 (p : Prod Bad Bad)", "REFUSE_CELL", "List, Option or Prod");
  ok &= domain_hint("family Bad := b0 | b1 (f : Flag -> Option Bad)", "REFUSE_CELL", "List, Option or Prod");
  ok &= domain_hint("def Wrap : Type 0 -> Type 0 := fun X => Option X\n"
                    "family Bad := b0 | b1 (x : Wrap Bad)", "REFUSE_CELL", "List, Option or Prod");
  ok &= domain_hint("family Bad (A : Type 0) := bg (a : A) | b1 (f : Flag -> Bad Unit)", "REFUSE_CELL", "strictly positive");
  ok &= domain_hint("family Bad (A : Type 0) (B : Type 0) := ga (a : A) | gb (b : B) | b1 (f : Flag -> Bad B A)", "REFUSE_CELL", "strictly positive");
  ok &= domain_hint("family Bad (n : Nat) := b0 | b1 (f : Flag -> Bad 0)", "REFUSE_CELL", "own parameters");
  ok &= domain_hint("family A := a0 and B : A -> Type 0 := b0 : B a0 | b1 (f : Flag -> B a0) : B a0", "REFUSE_CELL", "no block family in its indices");
  ok &= domain_hint("family A := a0 and B : A -> Type 0 := b0 : B a0 | b1 (x : B a0) : B a0", "REFUSE_CELL", "inside an index");
  ok &= domain_hint("family Bad := b0 | mk (f : Flag -> Bad) (g : Flag -> Bad) (p : Path (Flag -> Bad) f g)", "REFUSE_CELL", "first-order recursive fields");
  ok &= domain_hint("family Bad := b0 | mk (f : Flag -> Bad) (p : Path Bad (f flagYes) (f flagNo))", "REFUSE_CELL", "first-order recursive fields");
  ok &= domain_hint("family Bad (A : Type 0) := bg (a : A) | mk (f : Flag -> Bad A) (p : Path (Bad A) (f flagYes) (f flagNo))", "REFUSE_CELL", "first-order recursive fields");
  ok &= domain_hint("family Bad := base | mk (x : Bad) (p : Path (Flag -> Bad) (fun (y : Flag) => x) (fun (y : Flag) => x))", "REFUSE_CELL", "first-order recursive fields");
  ok &= domain_hint("family Bad (A : Type 0) := bg (a : A) | mk (x : Bad A) (p : Path (Flag -> Bad A) (fun (y : Flag) => x) (fun (y : Flag) => x))", "REFUSE_CELL", "first-order recursive fields");
  ok &= domain_hint("state State := makeState (held : Nat) (next : Nat -> State)", "REFUSE_CELL", "first order");
  ok &= domain_hint("family A := a0 | a1 (f : B -> A) and B := b0 | b1 (x : A)", "REFUSE_CELL", "function domain");
  ok &= test_json_wide_object();
  /* Rule R9: interval positions must not forward an I hint into general
     elaboration or fall back to check_fin_all on INTERVAL_TYPE. */
  ok &= guest("def badPair : (p : Path Nat 0 0) -> Path Nat 0 0 :=\n"
              "  fun (p : Path Nat 0 0) (i : I) => p @ (second (pair 0 i))", "INTERVAL_TYPE");
  ok &= guest("def badLeak : (p : Path Nat 0 0) -> Path Nat 0 0 :=\n"
              "  fun (p : Path Nat 0 0) (i : I) =>\n"
              "    p @ (second (boolIf true (pair 0 i)\n"
              "      (fold (fun acc => first (pair acc (some acc))) (pair 1 i0) 0)))", "INTERVAL_TYPE");
  ok &= checked_in("family S1 := base | loop (i : I) [ ~i -> base, i -> base ]\n",
                   "def badS1 : (p : Path Nat 0 0) -> Path Nat 0 0 :=\n"
                   "  fun (p : Path Nat 0 0) (i : I) => p @ (fold i0 (fun (j : I) => j /\\ ~j) (loop i))\n",
                   ORIGIN_PROGRAM, CHECK_GUEST, "INTERVAL_TYPE");
  ok &= checked_in("family Tag := t0 | t1 (x : Nat)\n",
                   "def badTag : (p : Path Nat 0 0) -> Nat :=\n"
                   "  fun (p : Path Nat 0 0) => p @ (fold i0 (fun (x : Nat) => i1) (t1 0))\n",
                   ORIGIN_PROGRAM, CHECK_GUEST, "INTERVAL_TYPE");
  ok &= checked_in("family Chain := c0 | c1 (prev : Chain)\n",
                   "def badChain : (p : Path Nat 0 0) -> Nat :=\n"
                   "  fun (p : Path Nat 0 0) => p @ (fold i0 (fun prev => ~prev) (c1 c0))\n",
                   ORIGIN_PROGRAM, CHECK_GUEST, "INTERVAL_TYPE");
  ok &= guest("def badFunI : (p : Path Nat 0 0) -> Path Nat 0 0 :=\n"
              "  fun (p : Path Nat 0 0) (i : I) => p @ (fold (fun x => i) i0 0)", "INTERVAL_TYPE");
  ok &= guest("def badOpt : (p : Path Nat 0 0) -> Path Nat 0 0 :=\n"
              "  fun (p : Path Nat 0 0) (i : I) => p @ (option i (fun (_ : Nat) => i1) (intToNat -1))", "INTERVAL_TYPE");
  ok &= guest("def badIf : (p : Path Nat 0 0) -> Path Nat 0 0 :=\n"
              "  fun (p : Path Nat 0 0) (i : I) => p @ (boolIf true i i0)", "INTERVAL_TYPE");
  ok &= guest("def badSort : Nat := transp (fun (i : I) => Nat) 0 3", "TYPE_MISMATCH");
  ok &= domain("def keepBool : (x : Fin 2) -> Path (Fin 2) x 0 -> Bool :=\n"
               "  fun (x : Fin 2) (_ : Path (Fin 2) x 0) => true\n"
               "def stuckBool : (k : Fin 2) -> Bool :=\n"
               "  fun (k : Fin 2) => keepBool (finAdd 2 k k) refl\n"
               "def bad : (k : Fin 2) -> Nat :=\n"
               "  fun (k : Fin 2) => hcomp Nat (boolIf (stuckBool k) i0 i0) (fun (_ : I) => []) 0", "INTERVAL_TYPE");
  ok &= domain("def keepBool : (x : Fin 2) -> Path (Fin 2) x 0 -> Bool :=\n"
               "  fun (x : Fin 2) (_ : Path (Fin 2) x 0) => true\n"
               "def stuckBool : (k : Fin 2) -> Bool :=\n"
               "  fun (k : Fin 2) => keepBool (finAdd 2 k k) refl\n"
               "def bypass : (k : Fin 2) -> Prod (Path (Fin 2) (finAdd 2 k k) 0) Nat :=\n"
               "  fun (k : Fin 2) => pair refl (hcomp Nat (boolIf (stuckBool k) i0 i0) (fun (_ : I) => []) 0)", "INTERVAL_TYPE");
  if (ok) puts("domain regressions: passed");
  return ok ? 0 : 1;
}
