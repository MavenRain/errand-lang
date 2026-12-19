#include <string.h>

#include "front/front.h"
#include "front/imports.h"

static int load_one(Arena *arena, const char *source, Origin origin, const char *text, size_t len, DeclList *out, Diag *diag) {
  TokenList toks;
  if (!lex_source(arena, source, text, len, &toks, diag)) return 0;
  return parse_source(arena, source, origin, &toks, out, diag);
}

/* Orbit as a kernel family (orbit-lang S4; intent-lang S3):
   the set quotient of the voter assignments by act, with no
   parameter. orbitEq is a path from orbitProj a to orbitProj b for each g
   with act g b = a, and orbitSquash has the squash0 shape, so the
   orbitSquash fold case has the type isSet RES. */
#define ORBIT_SOURCE_NAME "kernel/orbit.lang"

static const char orbit_source[] =
  "family Orbit := orbitProj (orbitOf : Member -> Choice)\n"
  "  | orbitEq (orbitA : Member -> Choice) (orbitB : Member -> Choice) (orbitR : Sigma (g : Group) (Path (Member -> Choice) (act g orbitB) orbitA)) (i : I)\n"
  "    [ ~i -> orbitProj orbitA, i -> orbitProj orbitB ]\n"
  "  | orbitSquash (orbitFrom : Orbit) (orbitTo : Orbit) (orbitLeft : Path Orbit orbitFrom orbitTo) (orbitRight : Path Orbit orbitFrom orbitTo) (i : I) (j : I)\n"
  "    [ ~i -> orbitLeft @ j, i -> orbitRight @ j, ~j -> orbitFrom, j -> orbitTo ]\n";

/* The DAO prelude as kernel declarations (orbit-lang S7):
   the defined names of the design signature after Orbit. aggregate is the
   Orbit fold of the rule of a constitution, with the outcomeSet slot as its
   orbitSquash case, so the prelude needs the slot. */
#define DAO_SOURCE_NAME "kernel/dao.lang"

static const char dao_source[] =
  "def Config : Type 0 := Member -> Choice\n"
  "def Constitution : Type 0 := Sigma (F : Config -> Outcome) ((g : Group) -> (c : Config) -> Path Outcome (F (act g c)) (F c))\n"
  "def Aggregation : Type 0 := Orbit -> Outcome\n"
  "def Tally : Type 0 := Orbit\n"
  "def aggregate : Constitution -> Aggregation := fun (F : Constitution) (z : Orbit) => fold (witness F)\n"
  "  (fun (a : Config) (b : Config) (r : Sigma (g : Group) (Path Config (act g b) a)) =>\n"
  "    trans Outcome (witness F a) (witness F (act (witness r) b)) (witness F b) (sym (cong (witness F) (payload r))) (payload F (witness r) b))\n"
  "  outcomeSet z\n"
  "def gov : Aggregation -> Constitution := fun (L : Aggregation) => pack (fun (c : Config) => L (orbitProj c))\n"
  "  (fun (g : Group) (c : Config) => fun (i : I) => L (orbitEq (act g c) c (pack g refl) i))\n"
  "def amend : Aggregation -> Aggregation := fun (L : Aggregation) => aggregate (gov L)\n";

static uint64_t scopes(const Decl *d) {
  return d->visible_to == 0 ? 1u : d->visible_to;
}

/* Find the first matching slot visible in any of the requested scopes. */
static size_t def_at(const DeclList *out, size_t first, const char *name, uint64_t mask) {
  for (size_t i = first; i < out->count; i++) {
    const Decl *d = &out->items[i];
    if ((d->kind == DECL_DEF || d->kind == DECL_FAMILY) && (scopes(d) & mask) && strcmp(d->name, name) == 0)
      return i;
  }
  return out->count;
}

/* The DAO prelude uses the type slots in the original scopes of act and
   outcomeSet. Neither import has to expose those types to the caller. */
static const SourceFile *dao_scope(Arena *arena, uint64_t mask, const SourceFile *act, const SourceFile *outcome) {
  SourceFile *file = arena_alloc(arena, sizeof *file);
  const SlotBinding bindings[] = {
    {"Member", act->bit}, {"Choice", act->bit}, {"Group", act->bit}, {"act", act->bit},
    {"Outcome", outcome->bit}, {"outcomeSet", outcome->bit}, {NULL, 0}
  };
  SlotBinding *slots = arena_alloc(arena, sizeof bindings);
  if (file == NULL || slots == NULL) return NULL;
  memcpy(slots, bindings, sizeof bindings);
  *file = (SourceFile){DAO_SOURCE_NAME, mask, slots};
  return file;
}

/* Insert one kernel per distinct set of slots, immediately after its last
   prerequisite. Files sharing slots share the same family and definitions.
   Each iteration removes at least one file from the remaining mask. */
static int splice_after(Arena *arena, size_t first, const char *trigger, const char *second,
                        const char *source, const char *text, size_t len, DeclList *out, Diag *diag) {
  typedef struct { size_t at; uint64_t visible; const SourceFile *file; } Splice;
  Splice plan[SOURCE_MAX_FILES];
  size_t n = 0;
  uint64_t remaining = UINT64_MAX;
  while (remaining != 0) {
    size_t a = def_at(out, first, trigger, remaining);
    if (a == out->count) break;
    uint64_t mask = scopes(&out->items[a]) & remaining;
    size_t b = second == NULL ? a : def_at(out, first, second, mask);
    if (b == out->count) {
      remaining &= ~mask;
      continue;
    }
    mask &= scopes(&out->items[b]);
    remaining &= ~mask;
    const SourceFile *file = out->items[a].file;
    if (file != out->items[b].file) {
      file = dao_scope(arena, mask, file, out->items[b].file);
      if (file == NULL) return diag_fail(diag, "OOM", NULL, "no memory for prelude scope");
    }
    size_t at = (a > b ? a : b) + 1u, k = n++;
    while (k > 0 && plan[k - 1u].at > at) {
      plan[k] = plan[k - 1u];
      k--;
    }
    plan[k] = (Splice){at, file == NULL ? 0 : mask, file};
  }
  if (n == 0) return 1;
  DeclList kernel = {NULL, 0, 0};
  if (!load_one(arena, source, ORIGIN_DOMAIN, text, len, &kernel, diag))
    return 0;
  size_t total = out->count + n * kernel.count;
  Decl *items = arena_alloc(arena, total * sizeof *items);
  if (items == NULL) return diag_fail(diag, "OOM", NULL, "no memory for prelude declarations");
  size_t start = 0, pos = 0;
  for (size_t i = 0; i < n; i++) {
    size_t count = plan[i].at - start;
    memcpy(items + pos, out->items + start, count * sizeof *items);
    pos += count;
    start = plan[i].at;
    for (size_t j = 0; j < kernel.count; j++) {
      items[pos] = kernel.items[j];
      items[pos].file = plan[i].file;
      items[pos++].visible_to = plan[i].visible;
    }
  }
  memcpy(items + pos, out->items + start, (out->count - start) * sizeof *items);
  *out = (DeclList){items, total, total};
  return 1;
}

/* The family Orbit goes directly after act. The DAO prelude goes after the
   last of Orbit (so after act) and outcomeSet. */
static int orbit_after_act(Arena *arena, size_t first, DeclList *out, Diag *diag) {
  return splice_after(arena, first, "act", NULL, ORBIT_SOURCE_NAME, orbit_source, sizeof orbit_source - 1u, out, diag)
      && splice_after(arena, first, "Orbit", "outcomeSet", DAO_SOURCE_NAME, dao_source, sizeof dao_source - 1u, out, diag);
}

static int load_program(Arena *arena, const char *source, const char *text, size_t len, DeclList *out, Diag *diag, int files) {
  size_t first;
  out->items = NULL;
  out->count = 0;
  out->cap = 0;
  if (!load_one(arena, "domain/domain.lang", ORIGIN_DOMAIN, (const char *)domain_source, domain_source_len, out, diag))
    return 0;
  first = out->count;
  int ok = files ? load_imports(arena, source, text, len, out, diag)
                 : load_one(arena, source, ORIGIN_PROGRAM, text, len, out, diag);
  return ok && orbit_after_act(arena, first, out, diag);
}

int front_load(Arena *arena, const char *source, const char *text, size_t len, DeclList *out, Diag *diag) {
  return load_program(arena, source, text, len, out, diag, 0);
}

int front_load_file(Arena *arena, const char *source, const char *text, size_t len, DeclList *out, Diag *diag) {
  return load_program(arena, source, text, len, out, diag, 1);
}

int front_load_domain(Arena *arena, const char *source, const char *domain, const char *text, size_t len, DeclList *out, Diag *diag) {
  size_t first;
  out->items = NULL;
  out->count = 0;
  out->cap = 0;
  if (!load_one(arena, "domain/domain.lang", ORIGIN_DOMAIN, (const char *)domain_source, domain_source_len, out, diag)
      || !load_one(arena, source, ORIGIN_DOMAIN, domain, strlen(domain), out, diag))
    return 0;
  first = out->count;
  return load_one(arena, source, ORIGIN_PROGRAM, text, len, out, diag)
      && orbit_after_act(arena, first, out, diag);
}
