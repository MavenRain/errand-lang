/* Path regressions. Each row checks a definition, prints its type and its
 * value, checks the printed text again and compares the two results with
 * conv_values. This is the port of coin-lang test/path-regressions.c
 * (582ecef) onto this kit's harness shape (test/fronttool.c): the source is
 * parsed as a domain, so a row that needs a family or a domain definition
 * carries it in a prelude that both programs share. */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "front/check.h"
#include "front/lexer.h"
#include "front/parser.h"

/* Shared prelude text: the transport def and the Trunc1 family are each
   written once and used by more than one prelude below. */
#define TRANSPORT_DEF \
  "def transport : (X : Type 0) -> (Y : Type 0) -> Path (Type 0) X Y -> X -> Y :=\n" \
  "  fun (X : Type 0) => fun (Y : Type 0) => fun (p : Path (Type 0) X Y) => fun (a : X) => transp (fun (i : I) => p @ i) i0 a\n"
#define TRUNC1_FAMILY \
  "family Trunc1 (A : Type 0) := trunc1 (truncOf : A) | squash1 (squashFrom : Trunc1 A) (squashTo : Trunc1 A) (i : I) [ ~i -> squashFrom, i -> squashTo ]\n"

static const char LOT[] = "family Lot (n : Nat) := makeLot (amount : Nat)\n";
static const char TRANSPORT[] = TRANSPORT_DEF;
static const char S1[] = "family S1 := base | loop (i : I) [ ~i -> base, i -> base ]\n";
static const char TRUNC0[] =
  "family Trunc0 (A : Type 0) := trunc0 (trunc0Of : A) | squash0 (squash0From : Trunc0 A) (squash0To : Trunc0 A) (squash0Left : Path (Trunc0 A) squash0From squash0To) (squash0Right : Path (Trunc0 A) squash0From squash0To) (i : I) (j : I) [ ~i -> squash0Left @ j, i -> squash0Right @ j, ~j -> squash0From, j -> squash0To ]\n";
static const char TRUNC1[] = TRUNC1_FAMILY;
static const char PARAM_HIT[] =
  TRUNC1_FAMILY
  "family ParamHit (a : Trunc1 Nat) := paramPoint (paramValue : Trunc1 Nat) |\n"
  "  paramLoop (i : I) [ ~i -> paramPoint a a, i -> paramPoint a a ]\n";

/* pathSym of the domain library. The rules of transpBack at a line of paths
   and at a Glue line take it by name, and pathtool has no domain, so a
   prelude gives it. */
#define PATH_SYM \
  "def pathSym : (A : Type 0) -> (x : A) -> (y : A) -> Path A x y -> Path A y x := fun (A : Type 0) => fun (x : A) => fun (y : A) => fun (p : Path A x y) => " \
  "fun (i : I) => hcomp A (~i \\/ i) (fun (j : I) => [ ~i -> p @ j, i -> x ]) x\n"
/* The domain defs that the Glue rows use (S5, coin-lang 91d7091): the
   tool embeds no domain, so the rows take them as a prelude. */
static const char EQUIV[] =
  TRANSPORT_DEF
  PATH_SYM
  "def isContr : (A : Type 0) -> Type 0 :=\n"
  "  fun (A : Type 0) => Sigma (c : A) ((x : A) -> Path A c x)\n"
  "def fiber : (A : Type 0) -> (B : Type 0) -> (f : A -> B) -> (y : B) -> Type 0 :=\n"
  "  fun (A : Type 0) => fun (B : Type 0) => fun (f : A -> B) => fun (y : B) => Sigma (x : A) (Path B y (f x))\n"
  "def isEquiv : (A : Type 0) -> (B : Type 0) -> (f : A -> B) -> Type 0 :=\n"
  "  fun (A : Type 0) => fun (B : Type 0) => fun (f : A -> B) => (y : B) -> isContr (fiber A B f y)\n"
  "def Equiv : (A : Type 0) -> (B : Type 0) -> Type 0 :=\n"
  "  fun (A : Type 0) => fun (B : Type 0) => Sigma (f : A -> B) (isEquiv A B f)\n"
  "def idEquiv : (A : Type 0) -> Equiv A A :=\n"
  "  fun (A : Type 0) => pack (fun (x : A) => x) (fun (y : A) =>\n"
  "    pack (pack y refl) (fun (z : fiber A A (fun (x : A) => x) y) =>\n"
  "      fun (i : I) => pack (payload z @ i) (fun (j : I) => payload z @ (i /\\ j))))\n"
  "def ua : (A : Type 0) -> (B : Type 0) -> (e : Equiv A B) -> Path (Type 0) A B :=\n"
  "  fun (A : Type 0) => fun (B : Type 0) => fun (e : Equiv A B) =>\n"
  "    fun (i : I) => Glue B (~i \\/ i) (fun (_ : I) => [ ~i -> pack A e, i -> pack B (idEquiv B) ])\n";

/* The transpBack rows (Dedekind D2): P and Q are variables, so no line of
   these rows is constant and a stuck transport shows its direction. */
#define LINES_TYPE \
  "(A : Type 0) -> (B : Type 0) -> (C : Type 0) -> (D : Type 0) -> (P : Path (Type 0) A B) -> (Q : Path (Type 0) C D) -> "
#define LINES_FUN \
  "fun (A : Type 0) => fun (B : Type 0) => fun (C : Type 0) => fun (D : Type 0) => fun (P : Path (Type 0) A B) => fun (Q : Path (Type 0) C D) => "
#define DATA_LINE "fun (i : I) => Prod (Option (P @ i)) (Sum (P @ i) (Q @ i))"
#define DEP_TYPE \
  "(R : (X : Type 0) -> X -> Type 0) -> (A : Type 0) -> (B : Type 0) -> (P : Path (Type 0) A B) -> "
#define DEP_FUN \
  "fun (R : (X : Type 0) -> X -> Type 0) => fun (A : Type 0) => fun (B : Type 0) => fun (P : Path (Type 0) A B) => "
#define DEP_LINE "fun (i : I) => Sigma (x : P @ i) (R (P @ i) x)"
#define ONE_TYPE "(A : Type 0) -> (B : Type 0) -> (P : Path (Type 0) A B) -> "
#define ONE_FUN "fun (A : Type 0) => fun (B : Type 0) => fun (P : Path (Type 0) A B) => "
#define BOX_LINE "(fun (i : I) => Box (P @ i))"
#define DEP_BOX_LINE "(fun (i : I) => Dep (P @ i))"
#define TRUNC0_LINE "(fun (i : I) => Trunc0 (P @ i))"
#define TRUNC1_LINE "(fun (i : I) => Trunc1 (P @ i))"
#define PATHS_TYPE ONE_TYPE \
  "(x0 : A) -> (x1 : B) -> (x : PathP (fun (i : I) => P @ i) x0 x1) -> (y0 : A) -> (y1 : B) -> (y : PathP (fun (i : I) => P @ i) y0 y1) -> "
#define PATHS_FUN ONE_FUN \
  "fun (x0 : A) => fun (x1 : B) => fun (x : PathP (fun (i : I) => P @ i) x0 x1) => fun (y0 : A) => fun (y1 : B) => fun (y : PathP (fun (i : I) => P @ i) y0 y1) => "
#define PATHS_LINE "(fun (i : I) => Path (P @ i) (x @ i) (y @ i))"
#define SQUARE_TYPE \
  "(A0 : Type 0) -> (A1 : Type 0) -> (B0 : Type 0) -> (B1 : Type 0) -> (P0 : Path (Type 0) A0 B0) -> (P1 : Path (Type 0) A1 B1) -> (S0 : Path (Type 0) A0 A1) -> (S1 : Path (Type 0) B0 B1) -> " \
  "(S : PathP (fun (i : I) => Path (Type 0) (P0 @ i) (P1 @ i)) S0 S1) -> (x0 : A0) -> (x1 : B0) -> (x : PathP (fun (i : I) => P0 @ i) x0 x1) -> " \
  "(y0 : A1) -> (y1 : B1) -> (y : PathP (fun (i : I) => P1 @ i) y0 y1) -> (u : PathP (fun (j : I) => S1 @ j) x1 y1) -> "
#define SQUARE_FUN \
  "fun (A0 : Type 0) => fun (A1 : Type 0) => fun (B0 : Type 0) => fun (B1 : Type 0) => fun (P0 : Path (Type 0) A0 B0) => fun (P1 : Path (Type 0) A1 B1) => fun (S0 : Path (Type 0) A0 A1) => fun (S1 : Path (Type 0) B0 B1) => " \
  "fun (S : PathP (fun (i : I) => Path (Type 0) (P0 @ i) (P1 @ i)) S0 S1) => fun (x0 : A0) => fun (x1 : B0) => fun (x : PathP (fun (i : I) => P0 @ i) x0 x1) => " \
  "fun (y0 : A1) => fun (y1 : B1) => fun (y : PathP (fun (i : I) => P1 @ i) y0 y1) => fun (u : PathP (fun (j : I) => S1 @ j) x1 y1) => "
#define SQUARE_LINE "(fun (i : I) => PathP (fun (j : I) => (S @ i) @ j) (x @ i) (y @ i))"
static const char PATHS[] = PATH_SYM;
static const char PATHS_BACK[] =
  "def moved : " PATHS_TYPE "(u : Path B x1 y1) -> PathP " PATHS_LINE " (transpBack " PATHS_LINE " i0 u) u := " PATHS_FUN
  "fun (u : Path B x1 y1) => fun (r : I) => transpBack (fun (i : I) => Path (P @ (i \\/ r)) (x @ (i \\/ r)) (y @ (i \\/ r))) r u\n";
static const char BOX[] = "family Box (A : Type 0) := box (boxed : A)\n";
/* A cell signature has only type parameters, and a field of parameter type
   is alone in its constructor (rule R1). So the dependent field is a path
   at an earlier recursive field. */
static const char DEP_BOX[] = PATH_SYM
  "family Dep (A : Type 0) := depPoint (depOf : A) | dep (depFst : Dep A) (depSnd : Path (Dep A) depFst depFst)\n";
static const char DEP_BOX_FORWARD[] =
  "def moved : " ONE_TYPE "(x : Dep A) -> (u : Path (Dep A) x x) -> PathP " DEP_BOX_LINE " (dep A x u) (transp " DEP_BOX_LINE " i0 (dep A x u)) := " ONE_FUN
  "fun (x : Dep A) => fun (u : Path (Dep A) x x) => fun (r : I) => transp (fun (i : I) => Dep (P @ (i /\\ r))) (~r) (dep A x u)\n";
static const char DEP_BOX_BACK[] =
  "def moved : " ONE_TYPE "(y : Dep B) -> (v : Path (Dep B) y y) -> PathP " DEP_BOX_LINE " (transpBack " DEP_BOX_LINE " i0 (dep B y v)) (dep B y v) := " ONE_FUN
  "fun (y : Dep B) => fun (v : Path (Dep B) y y) => fun (r : I) => transpBack (fun (i : I) => Dep (P @ (i \\/ r))) r (dep B y v)\n";

static const char GLUE_BACK[] =
  "def original : (A : Type 0) -> (B : Type 0) -> (C : Type 0) -> (D : Type 0) -> (P : Path (Type 0) A B) -> (Q : Path (Type 0) C D) -> (e0 : Equiv A C) -> (e1 : Equiv B D) ->\n"
  "  (e : PathP (fun (i : I) => Equiv (P @ i) (Q @ i)) e0 e1) -> (y : B) -> PathP (fun (j : I) => Glue C j (fun (_ : I) => [ j -> pack A e0 ]))\n"
  "  (transpBack (fun (i : I) => Glue (Q @ i) i0 (fun (_ : I) => [ ])) i0 (glue (fun (_ : I) => [ ]) (witness e1 y))) (transpBack (fun (i : I) => P @ i) i0 y) :=\n"
  "  fun (A : Type 0) => fun (B : Type 0) => fun (C : Type 0) => fun (D : Type 0) => fun (P : Path (Type 0) A B) => fun (Q : Path (Type 0) C D) => fun (e0 : Equiv A C) => fun (e1 : Equiv B D) =>\n"
  "  fun (e : PathP (fun (i : I) => Equiv (P @ i) (Q @ i)) e0 e1) => fun (y : B) => fun (j : I) =>\n"
  "    transpBack (fun (i : I) => Glue (Q @ i) j (fun (_ : I) => [ j -> pack (P @ i) (e @ i) ])) i0 (glue (fun (_ : I) => [ j -> y ]) (witness e1 y))\n";

/* A printed type and value can each be larger than the input program.
   Measure the complete text before passing it to the lexer. */
static const char *program_text(Arena *arena, const char *format, ...) {
  va_list args;
  char *text;
  int len, written;
  va_start(args, format);
  len = vsnprintf(NULL, 0, format, args);
  va_end(args);
  if (len < 0)
    return NULL;
  text = arena_alloc(arena, (size_t)len + 1u);
  if (text == NULL)
    return NULL;
  va_start(args, format);
  written = vsnprintf(text, (size_t)len + 1u, format, args);
  va_end(args);
  return written == len ? text : NULL;
}

static int checked(Arena *arena, Machine *m, Diag *diag, const char *source) {
  TokenList tokens = {0};
  DeclList decls = {0};
  diag_init(diag);
  if (source == NULL)
    return diag_fail(diag, "INTERNAL", NULL, "could not assemble the path regression program");
  return lex_source(arena, "path-regression", source, strlen(source), &tokens, diag)
      && parse_source(arena, "path-regression", ORIGIN_DOMAIN, &tokens, &decls, diag)
      && check_program(arena, &decls, m, diag, CHECK_KIT);
}

static int roundtrip(const char *label, const char *prelude, const char *source) {
  Arena arena;
  Machine m, replay;
  Diag diag;
  char type[131072], value[131072];
  int ok;
  uint32_t index;
  arena_init(&arena, (size_t)128 << 20);
  ok = checked(&arena, &m, &diag, program_text(&arena, "%s%s", prelude, source));
  index = ok ? m.def_count - 1u : 0u;
  if (ok)
    ok = value_print(&m, NULL, 0, m.defs[index].type, type, sizeof type)
      && value_print(&m, NULL, 0, def_value(&m, index), value, sizeof value);
  if (ok) {
    const char *program = program_text(&arena, "%sdef replay : %s := %s\n", prelude, type, value);
    ok = checked(&arena, &replay, &diag, program);
    if (!ok && program != NULL) fprintf(stderr, "%s\n", program);
  }
  if (ok)
    ok = conv_values(&m, 0, m.defs[index].type, replay.defs[replay.def_count - 1u].type)
      && conv_values(&m, 0, def_value(&m, index), def_value(&replay, replay.def_count - 1u));
  if (!ok) {
    fprintf(stderr, "FAIL %s\n", label);
    diag_print(&diag, stderr);
  }
  arena_release(&arena);
  return ok;
}

/* The last definition of SOURCE is a path below ARGC arguments. Its normal
   form at an open interval variable, restricted to each end, must be its
   value at that end. A check of the ends alone does not see a wrong tube,
   as the Glue type reduces there first. */
static int restricts(const char *label, const char *prelude, const char *source, uint32_t argc) {
  Arena arena;
  Machine m;
  Diag diag;
  const Value *path;
  const Core *normal;
  const Env *env;
  int ok;
  int side;
  uint32_t k;
  arena_init(&arena, (size_t)128 << 20);
  ok = checked(&arena, &m, &diag, program_text(&arena, "%s%s", prelude, source));
  path = ok ? def_value(&m, m.def_count - 1u) : NULL;
  for (k = 0; path != NULL && k < argc; k++)
    path = apply_value(&m, path, val_var(&m, k));
  normal = path == NULL ? NULL
    : quote_value(&m, argc + 1u, path_apply(&m, path, val_ivar(&m, argc), NULL, NULL));
  ok = normal != NULL;
  for (side = 0; ok && side < 2; side++) {
    env = NULL;
    for (k = 0; k < argc; k++)
      env = env_push(&m, env, val_var(&m, k));
    env = env_push(&m, env, val_iend(&m, side));
    ok = conv_values(&m, argc, eval_core(&m, env, normal),
      path_apply(&m, path, val_iend(&m, side), NULL, NULL)) && !diag.set;
    if (!ok) fprintf(stderr, "%s: the restriction to i%d differs\n", label, side);
  }
  if (!ok) {
    fprintf(stderr, "FAIL %s\n", label);
    if (diag.set) diag_print(&diag, stderr);
  }
  arena_release(&arena);
  return ok;
}

/* A stuck internal finite case has no surface syntax: the printer refuses
   it (S5, ported from coin-lang 44c917f). */
static int print_refused(const char *label, const char *prelude, const char *source) {
  Arena arena;
  Machine m;
  Diag diag;
  char value[8192];
  int ok;
  arena_init(&arena, (size_t)128 << 20);
  ok = checked(&arena, &m, &diag, program_text(&arena, "%s%s", prelude, source));
  if (ok)
    ok = !value_print(&m, NULL, 0, def_value(&m, m.def_count - 1u), value, sizeof value)
      && !diag.set;
  if (!ok) {
    fprintf(stderr, "FAIL %s: an internal finite case has no surface syntax\n", label);
    if (diag.set) diag_print(&diag, stderr);
  }
  arena_release(&arena);
  return ok;
}

/* Glue composition and system conversion (S5, ported from coin-lang
   34acff5): ACCEPTS checks a program, SYSTEM_CONVERSION compares two
   systems by branch values and face coverage. */
static int accepts(const char *label, const char *prelude, const char *source) {
  Arena arena;
  Machine m;
  Diag diag;
  int ok;
  arena_init(&arena, (size_t)128 << 20);
  ok = checked(&arena, &m, &diag, program_text(&arena, "%s%s", prelude, source));
  if (!ok) {
    fprintf(stderr, "FAIL %s\n", label);
    diag_print(&diag, stderr);
  }
  arena_release(&arena);
  return ok;
}

static int refuses(const char *label, const char *prelude, const char *source, const char *code) {
  Arena arena;
  Machine m;
  Diag diag;
  int ok;
  arena_init(&arena, (size_t)128 << 20);
  ok = !checked(&arena, &m, &diag, program_text(&arena, "%s%s", prelude, source))
    && diag.set && diag.code != NULL && strcmp(diag.code, code) == 0;
  if (!ok) {
    fprintf(stderr, "FAIL %s: expected %s, got %s\n", label, code, diag.set && diag.code != NULL ? diag.code : "ok");
    if (diag.set) diag_print(&diag, stderr);
  }
  arena_release(&arena);
  return ok;
}

/* Direct evaluator guards on interval arguments (rule R9). */
static int interval_value_guards(void) {
  Arena arena;
  Machine m;
  Diag diag;
  const Value *bad;
  const Value *p;
  int ok;
  arena_init(&arena, (size_t)128 << 20);
  ok = checked(&arena, &m, &diag, "def seed : Path Nat 0 0 := fun (i : I) => 0\n");
  if (ok) {
    bad = val_nat(&m, 0);
    ok = path_apply(&m, val_var(&m, 0), bad, bad, bad) == NULL
      && diag.set && diag.code != NULL && strcmp(diag.code, "INTERNAL") == 0;
  }
  if (ok) {
    diag_init(&diag);
    p = def_value(&m, m.def_count - 1u);
    ok = p != NULL && closure_apply(&m, p, val_nat(&m, 0)) == NULL
      && diag.set && diag.code != NULL && strcmp(diag.code, "INTERNAL") == 0;
  }
  if (!ok) {
    fprintf(stderr, "FAIL interval value guards\n");
    if (diag.set) diag_print(&diag, stderr);
  }
  arena_release(&arena);
  return ok;
}

static int system_conversion(void) {
  Arena arena;
  Machine m;
  Diag diag;
  Value lines[2] = {{0}, {0}};
  Value negative;
  IConj conjunction;
  uint32_t negative_lit = 1;
  const Value *points[2];
  const Value *args[6];
  const Value *i;
  const Value *ni;
  const Value *original;
  const Value *other;
  int ok;
  uint32_t k;
  arena_init(&arena, (size_t)128 << 20);
  ok = checked(&arena, &m, &diag, "def seed : Nat := 0\n");
  if (ok) {
    for (k = 0; k < 2u; k++) {
      points[k] = val_nat(&m, k);
      lines[k].kind = VAL_PLAM;
      lines[k].tag = CLOS_CONST;
      lines[k].args = &points[k];
      lines[k].argc = 1;
    }
    i = val_ivar(&m, 0);
    negative = *i;
    conjunction.lits = &negative_lit;
    conjunction.count = 1;
    negative.conj = &conjunction;
    ni = &negative;
    args[0] = i; args[1] = &lines[0];
    args[2] = ni; args[3] = &lines[1];
    original = val_op(&m, VAL_OP, OP_SYSTEM, 0, 0, args, 4);
    args[0] = ni; args[1] = &lines[1];
    args[2] = i; args[3] = &lines[0];
    other = val_op(&m, VAL_OP, OP_SYSTEM, 0, 0, args, 4);
    ok = conv_values(&m, 2, original, other);
    args[1] = &lines[0]; args[3] = &lines[1];
    other = val_op(&m, VAL_OP, OP_SYSTEM, 0, 0, args, 4);
    ok = ok && !conv_values(&m, 2, original, other);
    args[0] = i; args[1] = &lines[0];
    other = val_op(&m, VAL_OP, OP_SYSTEM, 0, 0, args, 2);
    ok = ok && !conv_values(&m, 2, original, other);
    args[2] = ni; args[3] = &lines[1];
    args[4] = face_meet(&m, i, val_ivar(&m, 1)); args[5] = &lines[0];
    other = val_op(&m, VAL_OP, OP_SYSTEM, 0, 0, args, 6);
    ok = ok && conv_values(&m, 2, original, other) && !diag.set;
  }
  if (!ok) {
    fprintf(stderr, "FAIL system conversion: order, values, coverage or refinement\n");
    if (diag.set) diag_print(&diag, stderr);
  }
  arena_release(&arena);
  return ok;
}

/* A coherent system may have many branches on the same face. Repeating
   its evaluation makes allocation of every intermediate prefix visible. */
#define EIGHT_TUBES "i1 -> x, i1 -> x, i1 -> x, i1 -> x, i1 -> x, i1 -> x, i1 -> x, i1 -> x"

int main(void) {
  int failed = 0;
  /* The projection forces inference of the path's line. Quoting the type
     at an open i must preserve the cap when that line is taken at i1. */
  failed += !interval_value_guards();
  failed += !accepts("Glue caps in an inferred dependent path", EQUIV,
    "def G : Type 0 := Glue Nat i0 (fun (_ : I) => [])\n"
    "def capsAtOne : (F : G -> Type 0) -> (f : (x : G) -> F x) -> (g : G) ->\n"
    "  Path (Prod (F g) (Prod (F g) (F g)))\n"
    "    ((first (pair (fun (i : I) => pair (f (hcomp G i (fun (_ : I) => [ i -> g ]) g))\n"
    "      (pair (f (transp (fun (_ : I) => G) i g)) (f (transpBack (fun (_ : I) => G) i g)))) unit)) @ i1)\n"
    "    (pair (f g) (pair (f g) (f g))) :=\n"
    "  fun (F : G -> Type 0) (f : (x : G) -> F x) (g : G) => refl\n");
  /* Conversion must compare Kan caps on OP_GLUE_ELEM so capped and uncapped
     values cannot be equated at open i when they differ at the cap face. */
  failed += !refuses("capped transp glue element is not convertible with uncapped glue", EQUIV,
    "def G : Type 0 := Glue Nat i0 (fun (_ : I) => [])\n"
    "def bad : (g : G) -> Path G g (glue (fun (_ : I) => []) (unglue g)) :=\n"
    "  fun (g : G) =>\n"
    "    (fun (i : I) =>\n"
    "      (fun (x : Path G (transp (fun (_ : I) => G) i g)\n"
    "                       (glue (fun (_ : I) => []) (unglue (transp (fun (_ : I) => G) i g)))) => x)\n"
    "      refl) @ i1\n", "PATH_END");
  failed += !refuses("capped hcomp glue element is not convertible with uncapped glue", EQUIV,
    "def G : Type 0 := Glue Nat i0 (fun (_ : I) => [])\n"
    "def bad : (g : G) -> Path G g (glue (fun (_ : I) => []) (unglue g)) :=\n"
    "  fun (g : G) =>\n"
    "    (fun (i : I) =>\n"
    "      (fun (x : Path G (hcomp G i (fun (_ : I) => [ i -> g ]) g)\n"
    "                       (glue (fun (_ : I) => []) (hcomp Nat i (fun (_ : I) => [ i -> unglue g ]) (unglue g)))) => x)\n"
    "      refl) @ i1\n", "PATH_END");
  /* A capped glue element has no replayable surface syntax. */
  failed += !print_refused("capped glue element from hcomp", EQUIV,
    "def G : Type 0 := Glue Nat i0 (fun (_ : I) => [])\n"
    "def original : (g : G) -> Path G (hcomp G i0 (fun (_ : I) => []) g) g :=\n"
    "  fun (g : G) (i : I) => hcomp G i (fun (_ : I) => [ i -> g ]) g\n");
  failed += !print_refused("capped glue element from transp", EQUIV,
    "def G : Type 0 := Glue Nat i0 (fun (_ : I) => [])\n"
    "def original : (g : G) -> Path G (transp (fun (_ : I) => G) i0 g) g :=\n"
    "  fun (g : G) (i : I) => transp (fun (_ : I) => G) i g\n");
  failed += !print_refused("capped glue element from transpBack", EQUIV,
    "def G : Type 0 := Glue Nat i0 (fun (_ : I) => [])\n"
    "def original : (g : G) -> Path G (transpBack (fun (_ : I) => G) i0 g) g :=\n"
    "  fun (g : G) (i : I) => transpBack (fun (_ : I) => G) i g\n");
  failed += !accepts("restrict a closure over a flat list", "",
    "def repeated : List Nat := fold (fun (xs : List Nat) => cons 0 xs) [0] 2500\n"
    "def stationary : List Nat -> Path Nat 0 0 :=\n"
    "  fun (_ : List Nat) (i : I) => hcomp Nat i (fun (_ : I) => [ i -> 0 ]) 0\n"
    "def longEnvironment : Path (Path Nat 0 0) (stationary repeated) (stationary [0]) := refl\n");
  failed += !accepts("restrict both the head and a neutral list tail", "",
    "def movingList : (A B : Type 0) -> (x y : A) -> (p : Path A x y) ->\n"
    "  (xs ys : List A) -> (q : Path (List A) xs ys) -> (f : List A -> B) ->\n"
    "  Path (Path B (hcomp B i0 (fun (_ : I) => []) (f (cons x xs))) (f (cons y ys)))\n"
    "    (fun (i : I) => (fun (zs : List A) => hcomp B i (fun (_ : I) => [ i -> f zs ]) (f zs)) (cons (p @ i) (q @ i)))\n"
    "    (fun (i : I) => hcomp B i (fun (_ : I) => [ i -> f (cons y ys) ]) (f (cons (p @ i) (q @ i)))) :=\n"
    "  fun (A B : Type 0) (x y : A) (p : Path A x y) (xs ys : List A) (q : Path (List A) xs ys) (f : List A -> B) => refl\n");
  failed += !accepts("evaluate a wide system within the arena", "",
    "def wide : Nat -> Nat := fun (x : Nat) => hcomp Nat i1 (fun (_ : I) => [ "
    EIGHT_TUBES ", " EIGHT_TUBES ", " EIGHT_TUBES ", " EIGHT_TUBES ", "
    EIGHT_TUBES ", " EIGHT_TUBES ", " EIGHT_TUBES ", " EIGHT_TUBES " ]) x\n"
    "def lawWide : (x : Nat) -> Path Nat (fold wide x 2048) x := fun (x : Nat) => refl\n");
  /* The two endpoints alone print more than 32 KiB. */
  failed += !roundtrip("large backward transport proof", "",
    "def twiceText : Text -> Text := fun (x : Text) => textConcat x x\n"
    "def expandedText : Text := twiceText (twiceText (twiceText (twiceText (twiceText "
    "(twiceText (twiceText (twiceText (twiceText (twiceText \"0123456789abcdef\")))))))))\n"
    "def lawLongReplay : Path Text (transpBack (fun (_ : I) => Text) i0 expandedText) expandedText := refl\n");
  failed += !roundtrip("PathP binder capture", "",
    "def original : Sigma (PathP : Nat) (Path Nat PathP PathP) := pack 0 refl\n");
  failed += !roundtrip("anonymous funExt argument", "",
    "def original : (h : (_ : Nat) -> Path Nat 0 0) -> Path (Nat -> Nat) (fun n => 0) (fun n => 0) := fun h => funExt h\n");
  failed += !roundtrip("application of a path of functions", "",
    "def original : (p : Path (Nat -> Nat) (fun n => n) (fun n => n)) -> Path Nat 0 0 := fun p => fun (i : I) => (p @ i) 0\n");
  failed += !roundtrip("dependent congruence", LOT,
    "def original : (p : Path Nat 0 0) -> PathP (fun (i : I) => Lot (p @ i)) (makeLot 0 7) (makeLot 0 7) := fun p => cong (fun (n : Nat) => makeLot n 7) p\n");
  failed += !roundtrip("dependent symmetry", "",
    "def original : (A : Path (Type 0) Nat Nat) -> (p : PathP (fun (j : I) => A @ j) 0 1) -> PathP (fun (i : I) => A @ ~i) 1 0 := fun A p => sym p\n");
  failed += !roundtrip("dependent function extensionality", "",
    "def original : (A : Path (Type 0) Nat Nat) -> (h : (n : Nat) -> PathP (fun (j : I) => A @ j) n n) -> PathP (fun (i : I) => Nat -> A @ i) (fun n => n) (fun n => n) := fun A h => funExt h\n");
  failed += !roundtrip("stuck transport fill", TRANSPORT,
    "def original : PathP (fun (i : I) => (p : Path (Type 0) Nat Nat) -> p @ i) (fun (p : Path (Type 0) Nat Nat) => 0) (fun (p : Path (Type 0) Nat Nat) => transport Nat Nat p 0) := fun (i : I) => fun (p : Path (Type 0) Nat Nat) => transp (fun (j : I) => p @ (i /\\ j)) (~i) 0\n");
  failed += !roundtrip("stuck hcomp with two keys", "",
    "def original : (n : Nat) -> (p : Path Nat n n) -> Path Nat n n := fun n p => fun (j : I) => hcomp Nat (~j \\/ j) (fun (i : I) => [ ~j -> n, j -> p @ i ]) (p @ j)\n");
  failed += !roundtrip("stuck transport in a Path line", "",
    "def original : (A : Type 0) -> (x : A) -> (y : A) -> (r : Path A x y) -> (p : Path A x x) -> Path A y y := fun A x y r p => transp (fun (i : I) => Path A (r @ i) (r @ i)) i0 p\n");
  failed += !roundtrip("dead constructor branch", "",
    "def original : (x : Prod Nat Nat) -> (n : Nat) -> (p : Path Nat n n) -> Path (Prod Nat Nat) (pair n 0) (pair n 0) := fun x n p => fun (j : I) => hcomp (Prod Nat Nat) (~j \\/ j) (fun (i : I) => [ ~j -> pair n 0, j -> pair (p @ i) 0, i0 -> x ]) (pair n 0)\n");
  failed += !roundtrip("dependent Sigma composition", "",
    "def original : (n : Nat) -> (p : Path Nat n n) -> Path (Sigma (x : Nat) (Path Nat x x)) (pack n refl) (pack n refl) := fun n p => fun (j : I) => hcomp (Sigma (x : Nat) (Path Nat x x)) (~j \\/ j) (fun (i : I) => [ ~j -> pack n refl, j -> pack (p @ i) refl ]) (pack n refl)\n");
  failed += !roundtrip("universe function composition", "",
    "def original : (p : Path (Nat -> Type 0) (fun n => Nat) (fun n => Nat)) -> Path (Nat -> Type 0) (fun n => Nat) (fun n => Nat) := fun p => fun (j : I) => hcomp (Nat -> Type 0) (~j \\/ j) (fun (i : I) => [ ~j -> (fun n => Nat), j -> p @ i ]) (fun n => Nat)\n");
  failed += !roundtrip("universe Sigma composition", "",
    "def original : (p : Path (Sigma (x : Nat) (Type 0)) (pack 0 Nat) (pack 0 Nat)) -> Path (Sigma (x : Nat) (Type 0)) (pack 0 Nat) (pack 0 Nat) := fun p => fun (j : I) => hcomp (Sigma (x : Nat) (Type 0)) (~j \\/ j) (fun (i : I) => [ ~j -> pack 0 Nat, j -> p @ i ]) (pack 0 Nat)\n");
  failed += !roundtrip("universe product composition", "",
    "def original : (p : Path (Prod Nat (Type 0)) (pair 0 Nat) (pair 0 Nat)) -> Path (Prod Nat (Type 0)) (pair 0 Nat) (pair 0 Nat) := fun p => fun (j : I) => hcomp (Prod Nat (Type 0)) (~j \\/ j) (fun (i : I) => [ ~j -> pair 0 Nat, j -> pair 0 Nat ]) (pair 0 Nat)\n");
  failed += !roundtrip("universe path composition", "",
    "def original : (p : Path (Path (Type 0) Nat Nat) refl refl) -> Path (Path (Type 0) Nat Nat) refl refl := fun p => fun (j : I) => hcomp (Path (Type 0) Nat Nat) (~j \\/ j) (fun (i : I) => [ ~j -> refl, j -> p @ i ]) refl\n");
  failed += !roundtrip("transport of a universe path", "",
    "def original : (p : Path (Type 0) Nat Nat) -> Path (Type 0) Nat Nat := fun p => transp (fun (_ : I) => Path (Type 0) Nat Nat) i0 p\n");
  failed += !roundtrip("face action on a local type", "",
    "def original : (P : Path (Type 0) Nat Nat) -> PathP (fun (j : I) => (n : P @ j) -> P @ j) (fun (n : Nat) => n) (fun (n : Nat) => n) := fun P => fun (j : I) => fun (n : P @ j) => hcomp (P @ j) (~j \\/ j) (fun (i : I) => [ ~j -> n, j -> n ]) n\n");
  failed += !roundtrip("a branch on a disjunctive face", "",
    "def original : (p : Path Nat 0 1) -> PathP (fun (j : I) => Path Nat (p @ j) (p @ j)) refl refl := fun p => fun (j : I) => hcomp (Path Nat (p @ j) (p @ j)) (~j \\/ j) (fun (i : I) => [ ~j \\/ j -> refl ]) refl\n");
  /* Row R27 (sealed-lang S3; Nat since S2): a Nat base with no live branch is the base. */
  failed += !roundtrip("hcomp over a literal Nat base", "",
    "def original : Nat := hcomp Nat i0 (fun (i : I) => [ ]) 7\n");
  failed += !roundtrip("formal hcomp at a HIT", S1,
    "def original : Path S1 base base := fun (j : I) => hcomp S1 (~j \\/ j) (fun (i : I) => [ ~j -> base, j -> loop i ]) (loop j)\n");
  failed += !roundtrip("path constructor at a neutral interval", S1,
    "def original : PathP (fun (i : I) => Path S1 base (loop i)) refl (fun (j : I) => loop j) := fun (i : I) => fun (j : I) => loop (i /\\ j)\n");
  failed += !roundtrip("transport of a formal hcomp at Trunc1 along a parameter line", TRUNC1,
    "def original : (A : Type 0) -> (B : Type 0) -> (p : Path (Type 0) A B) -> (a : A) -> (b : A) ->\n"
    "  Path (Trunc1 B) (transp (fun (i : I) => Trunc1 (p @ i)) i0 (trunc1 A a)) (transp (fun (i : I) => Trunc1 (p @ i)) i0 (trunc1 A a)) :=\n"
    "  fun (A : Type 0) => fun (B : Type 0) => fun (p : Path (Type 0) A B) => fun (a : A) => fun (b : A) => fun (j : I) =>\n"
    "  transp (fun (i : I) => Trunc1 (p @ i)) i0 (hcomp (Trunc1 A) (~j \\/ j)\n"
    "    (fun (i : I) => [ ~j -> trunc1 A a, j -> squash1 A (trunc1 A b) (trunc1 A a) i ]) (squash1 A (trunc1 A a) (trunc1 A b) j))\n");
  failed += !roundtrip("transport preserves a parameter-dependent HIT boundary", PARAM_HIT,
    "def endpoint : ParamHit (trunc1 Nat 1) :=\n"
    "  transp (fun (i : I) => ParamHit (squash1 Nat (trunc1 Nat 0) (trunc1 Nat 1) i)) i0\n"
    "    (paramPoint (trunc1 Nat 0) (trunc1 Nat 0))\n"
    "def original : Path (ParamHit (trunc1 Nat 1)) endpoint endpoint :=\n"
    "  fun (j : I) => transp (fun (i : I) => ParamHit (squash1 Nat (trunc1 Nat 0) (trunc1 Nat 1) i)) i0\n"
    "    (paramLoop (trunc1 Nat 0) j)\n");
  /* The transport of a dimension-2 constructor along a parameter line stays
     stuck. Its boundary branches are path applications, not recursive
     fields, so a field rebuild needs a boundary correction. */
  failed += !roundtrip("transport of squash0 along a parameter line stays stuck", TRUNC0,
    "def original : (A : Type 0) -> (B : Type 0) -> (p : Path (Type 0) A B) -> (x : Trunc0 A) -> (y : Trunc0 A) ->\n"
    "  (u : Path (Trunc0 A) x y) -> (v : Path (Trunc0 A) x y) ->\n"
    "  Path (Path (Trunc0 B) (transp (fun (k : I) => Trunc0 (p @ k)) i0 x) (transp (fun (k : I) => Trunc0 (p @ k)) i0 y))\n"
    "    (fun (j : I) => transp (fun (k : I) => Trunc0 (p @ k)) i0 (u @ j)) (fun (j : I) => transp (fun (k : I) => Trunc0 (p @ k)) i0 (v @ j)) :=\n"
    "  fun (A : Type 0) => fun (B : Type 0) => fun (p : Path (Type 0) A B) => fun (x : Trunc0 A) => fun (y : Trunc0 A) =>\n"
    "  fun (u : Path (Trunc0 A) x y) => fun (v : Path (Trunc0 A) x y) =>\n"
    "  fun (i : I) => fun (j : I) => transp (fun (k : I) => Trunc0 (p @ k)) i0 (squash0 A x y u v i j)\n");
  /* Boundary images must fold path fields just as evaluation does. */
  failed += !roundtrip("fold boundary maps a point constructor path field",
    "family HH := hhBase | hhNode (hhX : HH) (hhY : HH) (hhP : Path HH hhX hhY) | hhLoop (i : I) [ ~i -> hhNode hhBase hhBase refl, i -> hhNode hhBase hhBase refl ]\n",
    "def original : Path Nat 0 0 := fun (t : I) => fold 0 (fun (x : Nat) (y : Nat) (p : Path Nat x y) => p @ t) refl (hhLoop t)\n");
  failed += !roundtrip("fold square boundary preserves captured intervals in path fields",
    "family HH := hhBase | hhNode (hhX : HH) (hhY : HH) (hhP : Path HH hhX hhY)\n"
    "  | hhSquare (hhU : HH) (hhV : Path HH hhU hhU) (i : I) (j : I) [ ~i -> hhNode hhU hhU (fun (k : I) => hhV @ (j /\\ ~j /\\ k /\\ ~k)),\n"
    "      i -> hhNode hhU hhU (fun (k : I) => hhV @ (j /\\ ~j /\\ k /\\ ~k)), ~j -> hhNode hhU hhU refl, j -> hhNode hhU hhU refl ]\n",
    "def original : HH -> HH := fun (z : HH) => fold hhBase (fun (x : HH) (y : HH) (p : Path HH x y) => hhNode x y p) (fun (x : HH) (p : Path HH x x) => fun (a : I) => fun (b : I) => hhSquare x p a b) z\n");
  failed += !roundtrip("stuck Fin addition", "",
    "def original : (r : Fin 11) -> Fin 11 := fun (r : Fin 11) => finAdd 11 r 3\n");
  failed += !print_refused("finite case function printing", "",
    "def original : (k : Fin 2) -> Path (Fin 2) (finAdd 2 k 0) k := fun k => refl\n");
  failed += !print_refused("finite case path printing", "",
    "def p : (k : Fin 2) -> Path (Fin 2) (finAdd 2 k 0) k := fun k => refl\n"
    "def original : Path (Fin 2 -> Fin 2) (fun k => finAdd 2 k 0) (fun k => k) := funExt p\n");
  failed += !roundtrip("Glue type at a neutral face", EQUIV,
    "def original : (A : Type 0) -> (e : Equiv A A) -> (f : Equiv A A) -> Path (Type 0) A A := fun A e f => fun (i : I) => Glue A (~i \\/ i) (fun (_ : I) => [ ~i -> pack A e, i -> pack A f ])\n");
  failed += !roundtrip("stuck unglue", EQUIV,
    "def original : (A : Type 0) -> (e : Equiv A A) -> (x : A) -> (y : A) -> (g : PathP (fun (i : I) => Glue A (~i \\/ i) (fun (_ : I) => [ ~i -> pack A e, i -> pack A e ])) x y) -> Path A (witness e x) (witness e y) := fun A e x y g => fun (i : I) => unglue (g @ i)\n");
  failed += !roundtrip("univalence at a Glue endpoint", EQUIV,
    "def G : Type 0 := Glue (Fin 3) i0 (fun (_ : I) => [ ])\n"
    "def u : G := glue (fun (_ : I) => [ ]) 0\n"
    "def original : G := transport G G (ua G G (idEquiv G)) u\n");
  failed += !roundtrip("unglue at a nested Glue face", EQUIV,
    "def G : Type 0 := Glue (Fin 3) i0 (fun (_ : I) => [ ])\n"
    "def u : G := glue (fun (_ : I) => [ ]) 0\n"
    "def p : PathP (fun (i : I) => Glue G (~i \\/ i) (fun (_ : I) => [ ~i -> pack G (idEquiv G), i -> pack G (idEquiv G) ])) u u := fun (i : I) => glue (fun (_ : I) => [ ~i -> u, i -> u ]) u\n"
    "def original : PathP (fun (i : I) => Path G (unglue (p @ i)) u) refl refl := fun (i : I) => refl\n");
  failed += !system_conversion();
  failed += !accepts("transport at a Glue with a stable face", EQUIV,
    "def G : Path (Type 0) (Fin 3) (Fin 3) := fun (r : I) => Glue (Fin 3) (~r \\/ r) (fun (_ : I) => [ ~r -> pack (Fin 3) (idEquiv (Fin 3)), r -> pack (Fin 3) (idEquiv (Fin 3)) ])\n"
    "def g : PathP (fun (r : I) => G @ r) 0 0 := fun (r : I) => glue (fun (_ : I) => [ ~r -> 0, r -> 0 ]) 0\n"
    "def same : PathP (fun (r : I) => Path (Fin 3) (unglue (transp (fun (_ : I) => G @ r) i0 (g @ r))) 0) refl refl := fun (r : I) => refl\n");
  failed += !accepts("transport at a Glue with a nonempty constancy face", EQUIV,
    "def G : Path (Type 0) (Fin 3) (Fin 3) := fun (r : I) => Glue (Fin 3) (~r \\/ r) (fun (_ : I) => [ ~r -> pack (Fin 3) (idEquiv (Fin 3)), r -> pack (Fin 3) (idEquiv (Fin 3)) ])\n"
    "def g : PathP (fun (r : I) => G @ r) 0 0 := fun (r : I) => glue (fun (_ : I) => [ ~r -> 0, r -> 0 ]) 0\n"
    "def same : PathP (fun (r : I) => Path (Fin 3) (unglue (transp (fun (_ : I) => G @ r) r (g @ r))) 0) refl refl := fun (r : I) => refl\n");
  failed += !roundtrip("transp along a neutral Pi line", "",
    "def moved : " LINES_TYPE "(f : A -> C) -> B -> D := " LINES_FUN
    "fun (f : A -> C) => transp (fun (i : I) => (P @ i) -> (Q @ i)) i0 f\n");
  failed += !roundtrip("transpBack along a neutral Pi line", "",
    "def moved : " LINES_TYPE "(f : B -> D) -> A -> C := " LINES_FUN
    "fun (f : B -> D) => transpBack (fun (i : I) => (P @ i) -> (Q @ i)) i0 f\n");
  failed += !restricts("transp along a Pi line that is constant on a face", "",
    "def moved : " LINES_TYPE "(f : A -> C) -> PathP (fun (r : I) => (P @ r) -> (Q @ r)) f (transp (fun (i : I) => (P @ i) -> (Q @ i)) i0 f) := " LINES_FUN
    "fun (f : A -> C) => fun (r : I) => transp (fun (i : I) => (P @ (i /\\ r)) -> (Q @ (i /\\ r))) (~r) f\n", 7);
  /* A program cannot declare a family (rule R1), so the laws of transpBack
     at a family are rows. */
  failed += !accepts("law: transpBack at a field of a family", BOX,
    "def lawFamilyBack : " ONE_TYPE "(b : B) ->\n"
    "  Path (Box A) (transpBack " BOX_LINE " i0 (box B b)) (box A (transpBack (fun (i : I) => P @ i) i0 b)) :=\n"
    "  " ONE_FUN "fun (b : B) => refl\n");
  failed += !accepts("law: transpBack at a dependent field of a family", DEP_BOX,
    "def lawFamilyBackDep : " ONE_TYPE "(x : Dep B) -> (y : Path (Dep B) x x) ->\n"
    "  Path (Dep A) (transpBack " DEP_BOX_LINE " i0 (dep B x y))\n"
    "    (dep A (transpBack " DEP_BOX_LINE " i0 x)\n"
    "      (transpBack (fun (i : I) => Path (Dep (P @ i)) (transpBack (fun (j : I) => Dep (P @ (i \\/ j))) i x) (transpBack (fun (j : I) => Dep (P @ (i \\/ j))) i x)) i0 y)) :=\n"
    "  " ONE_FUN "fun (x : Dep B) => fun (y : Path (Dep B) x x) => refl\n");
  failed += !accepts("law: transpBack at a path constructor", TRUNC1,
    "def lawPathCtorBack : " ONE_TYPE "(x : Trunc1 B) -> (y : Trunc1 B) ->\n"
    "  Path (Path (Trunc1 A) (transpBack " TRUNC1_LINE " i0 x) (transpBack " TRUNC1_LINE " i0 y))\n"
    "    (fun (j : I) => transpBack " TRUNC1_LINE " i0 (squash1 B x y j))\n"
    "    (fun (j : I) => squash1 A (transpBack " TRUNC1_LINE " i0 x) (transpBack " TRUNC1_LINE " i0 y) j) :=\n"
    "  " ONE_FUN "fun (x : Trunc1 B) => fun (y : Trunc1 B) => refl\n");
  failed += !accepts("law: transpBack at a formal hcomp of a family", TRUNC1,
    "def lawHcompBack : " ONE_TYPE "(a : B) -> (b : B) ->\n"
    "  Path (Path (Trunc1 A) (transpBack " TRUNC1_LINE " i0 (trunc1 B a)) (transpBack " TRUNC1_LINE " i0 (trunc1 B a)))\n"
    "    (fun (j : I) => transpBack " TRUNC1_LINE " i0 (hcomp (Trunc1 B) (~j \\/ j) (fun (i : I) => [ ~j -> trunc1 B a, j -> squash1 B (trunc1 B b) (trunc1 B a) i ]) (squash1 B (trunc1 B a) (trunc1 B b) j)))\n"
    "    (fun (j : I) => hcomp (Trunc1 A) (~j \\/ j)\n"
    "      (fun (k : I) => [ ~j -> transpBack " TRUNC1_LINE " i0 (trunc1 B a), j -> transpBack " TRUNC1_LINE " i0 (squash1 B (trunc1 B b) (trunc1 B a) k) ])\n"
    "      (transpBack " TRUNC1_LINE " i0 (squash1 B (trunc1 B a) (trunc1 B b) j))) :=\n"
    "  " ONE_FUN "fun (a : B) => fun (b : B) => refl\n");
  failed += !roundtrip("transpBack and transp at a family with a parameter", BOX,
    "def original : " ONE_TYPE "(a : A) -> (b : B) -> Prod (Box A) (Box B) := " ONE_FUN
    "fun (a : A) => fun (b : B) => pair (transpBack " BOX_LINE " i0 (box B b)) (transp " BOX_LINE " i0 (box A a))\n");
  failed += !roundtrip("transpBack and transp at a dependent field", DEP_BOX,
    "def original : " ONE_TYPE "(x : Dep A) -> (u : Path (Dep A) x x) -> (y : Dep B) -> (v : Path (Dep B) y y) -> Prod (Dep A) (Dep B) := " ONE_FUN
    "fun (x : Dep A) => fun (u : Path (Dep A) x x) => fun (y : Dep B) => fun (v : Path (Dep B) y y) => pair (transpBack " DEP_BOX_LINE " i0 (dep B y v)) (transp " DEP_BOX_LINE " i0 (dep A x u))\n");
  failed += !roundtrip("transpBack at a path constructor", TRUNC1,
    "def original : " ONE_TYPE "(x : Trunc1 B) -> (y : Trunc1 B) -> Path (Trunc1 A) (transpBack " TRUNC1_LINE " i0 x) (transpBack " TRUNC1_LINE " i0 y) := " ONE_FUN
    "fun (x : Trunc1 B) => fun (y : Trunc1 B) => fun (j : I) => transpBack " TRUNC1_LINE " i0 (squash1 B x y j)\n");
  /* The boundary of squash0 is not a recursive field: transpBack stays
     stuck there, in its own direction. */
  failed += !roundtrip("stuck transpBack at a boundary with a path field", TRUNC0,
    "def original : " ONE_TYPE "(x : Trunc0 B) -> (y : Trunc0 B) -> (p : Path (Trunc0 B) x y) -> (q : Path (Trunc0 B) x y) ->\n"
    "  Path (Path (Trunc0 A) (transpBack " TRUNC0_LINE " i0 x) (transpBack " TRUNC0_LINE " i0 y)) (fun (j : I) => transpBack " TRUNC0_LINE " i0 (p @ j)) (fun (j : I) => transpBack " TRUNC0_LINE " i0 (q @ j)) := " ONE_FUN "\n"
    "  fun (x : Trunc0 B) => fun (y : Trunc0 B) => fun (p : Path (Trunc0 B) x y) => fun (q : Path (Trunc0 B) x y) => fun (i : I) => fun (j : I) => transpBack " TRUNC0_LINE " i0 (squash0 B x y p q i j)\n");
  failed += !restricts("transp along a family line that is constant on a face", BOX,
    "def moved : " ONE_TYPE "(a : A) -> PathP " BOX_LINE " (box A a) (transp " BOX_LINE " i0 (box A a)) := " ONE_FUN
    "fun (a : A) => fun (r : I) => transp (fun (i : I) => Box (P @ (i /\\ r))) (~r) (box A a)\n", 4);
  failed += !restricts("transpBack along a family line that is constant on a face", BOX,
    "def moved : " ONE_TYPE "(b : B) -> PathP " BOX_LINE " (transpBack " BOX_LINE " i0 (box B b)) (box B b) := " ONE_FUN
    "fun (b : B) => fun (r : I) => transpBack (fun (i : I) => Box (P @ (i \\/ r))) r (box B b)\n", 4);
  /* A transport returns its base on its face, so RESTRICTS does not see the
     line of a field there. The check of the printed line in ROUNDTRIP does. */
  failed += !restricts("transp at a dependent field, constant on a face", DEP_BOX, DEP_BOX_FORWARD, 5);
  failed += !restricts("transpBack at a dependent field, constant on a face", DEP_BOX, DEP_BOX_BACK, 5);
  failed += !roundtrip("transp at a dependent field, printed line on a face", DEP_BOX, DEP_BOX_FORWARD);
  failed += !roundtrip("transpBack at a dependent field, printed line on a face", DEP_BOX, DEP_BOX_BACK);
  failed += !restricts("transpBack at a path constructor, constant on a face", TRUNC1,
    "def moved : " ONE_TYPE "(x : Trunc1 B) -> (y : Trunc1 B) ->\n"
    "  PathP (fun (r : I) => Path (Trunc1 (P @ r)) (transpBack (fun (i : I) => Trunc1 (P @ (i \\/ r))) r x) (transpBack (fun (i : I) => Trunc1 (P @ (i \\/ r))) r y))\n"
    "    (fun (j : I) => transpBack " TRUNC1_LINE " i0 (squash1 B x y j)) (fun (j : I) => squash1 B x y j) :=\n"
    "  " ONE_FUN "fun (x : Trunc1 B) => fun (y : Trunc1 B) => fun (r : I) => fun (j : I) => transpBack (fun (i : I) => Trunc1 (P @ (i \\/ r))) r (squash1 B x y j)\n", 5);
  failed += !restricts("transpBack along a Pi line that is constant on a face", "",
    "def moved : " LINES_TYPE "(f : B -> D) -> PathP (fun (r : I) => (P @ r) -> (Q @ r)) (transpBack (fun (i : I) => (P @ i) -> (Q @ i)) i0 f) f := " LINES_FUN
    "fun (f : B -> D) => fun (r : I) => transpBack (fun (i : I) => (P @ (i \\/ r)) -> (Q @ (i \\/ r))) r f\n", 7);
  failed += !roundtrip("transp along a neutral Sigma line", "",
    "def moved : " DEP_TYPE "(z : Sigma (x : A) (R A x)) -> Sigma (x : B) (R B x) := " DEP_FUN
    "fun (z : Sigma (x : A) (R A x)) => transp (" DEP_LINE ") i0 z\n");
  failed += !roundtrip("transpBack along a neutral Sigma line", "",
    "def moved : " DEP_TYPE "(z : Sigma (x : B) (R B x)) -> Sigma (x : A) (R A x) := " DEP_FUN
    "fun (z : Sigma (x : B) (R B x)) => transpBack (" DEP_LINE ") i0 z\n");
  failed += !restricts("transp along a Sigma line that is constant on a face", "",
    "def moved : " DEP_TYPE "(z : Sigma (x : A) (R A x)) -> PathP (" DEP_LINE ") z (transp (" DEP_LINE ") i0 z) := " DEP_FUN
    "fun (z : Sigma (x : A) (R A x)) => fun (r : I) => transp (fun (i : I) => Sigma (x : P @ (i /\\ r)) (R (P @ (i /\\ r)) x)) (~r) z\n", 5);
  failed += !restricts("transpBack along a Sigma line that is constant on a face", "",
    "def moved : " DEP_TYPE "(z : Sigma (x : B) (R B x)) -> PathP (" DEP_LINE ") (transpBack (" DEP_LINE ") i0 z) z := " DEP_FUN
    "fun (z : Sigma (x : B) (R B x)) => fun (r : I) => transpBack (fun (i : I) => Sigma (x : P @ (i \\/ r)) (R (P @ (i \\/ r)) x)) r z\n", 5);
  failed += !roundtrip("transp into the parts of data types", "",
    "def moved : " LINES_TYPE "(a : A) -> (c : C) -> Prod (Option B) (Sum B D) := " LINES_FUN
    "fun (a : A) => fun (c : C) => transp (" DATA_LINE ") i0 (pair (some a) (inr c))\n");
  failed += !roundtrip("transpBack into the parts of data types", "",
    "def moved : " LINES_TYPE "(b : B) -> (e : D) -> Prod (Option A) (Sum A C) := " LINES_FUN
    "fun (b : B) => fun (e : D) => transpBack (" DATA_LINE ") i0 (pair (some b) (inr e))\n");
  failed += !roundtrip("transpBack along a list line at a neutral tail", "",
    "def moved : " LINES_TYPE "(b : B) -> (t : List B) -> List A := " LINES_FUN
    "fun (b : B) => fun (t : List B) => transpBack (fun (i : I) => List (P @ i)) i0 (cons b t)\n");
  failed += !restricts("transpBack into data types on a line that is constant on a face", "",
    "def moved : " LINES_TYPE "(b : B) -> (e : D) -> PathP (" DATA_LINE ") (transpBack (" DATA_LINE ") i0 (pair (some b) (inr e))) (pair (some b) (inr e)) := " LINES_FUN
    "fun (b : B) => fun (e : D) => fun (r : I) => transpBack (fun (i : I) => Prod (Option (P @ (i \\/ r))) (Sum (P @ (i \\/ r)) (Q @ (i \\/ r)))) r (pair (some b) (inr e))\n", 8);
  failed += !restricts("transp along a list line that is constant on a face", "",
    "def moved : " LINES_TYPE "(a : A) -> (t : List A) -> PathP (fun (r : I) => List (P @ r)) (cons a t) (transp (fun (i : I) => List (P @ i)) i0 (cons a t)) := " LINES_FUN
    "fun (a : A) => fun (t : List A) => fun (r : I) => transp (fun (i : I) => List (P @ (i /\\ r))) (~r) (cons a t)\n", 8);
  failed += !restricts("transpBack along a list line that is constant on a face", "",
    "def moved : " LINES_TYPE "(b : B) -> (t : List B) -> PathP (fun (r : I) => List (P @ r)) (transpBack (fun (i : I) => List (P @ i)) i0 (cons b t)) (cons b t) := " LINES_FUN
    "fun (b : B) => fun (t : List B) => fun (r : I) => transpBack (fun (i : I) => List (P @ (i \\/ r))) r (cons b t)\n", 8);
  /* A line of paths: the comp of transpBack turns each tube with pathSym.
     The type and the two ends move along the line. */
  failed += !roundtrip("transpBack along a line of paths", PATHS,
    "def original : " PATHS_TYPE "(u : Path B x1 y1) -> Path A x0 y0 := " PATHS_FUN
    "fun (u : Path B x1 y1) => transpBack " PATHS_LINE " i0 u\n");
  failed += !roundtrip("transpBack along a line of paths, printed line on a face", PATHS, PATHS_BACK);
  failed += !restricts("transpBack along a line of paths that is constant on a face", PATHS, PATHS_BACK, 10);
  failed += !restricts("transp along a line of paths that is constant on a face", PATHS,
    "def moved : " PATHS_TYPE "(u : Path A x0 y0) -> PathP " PATHS_LINE " u (transp " PATHS_LINE " i0 u) := " PATHS_FUN
    "fun (u : Path A x0 y0) => fun (r : I) => transp (fun (i : I) => Path (P @ (i /\\ r)) (x @ (i /\\ r)) (y @ (i /\\ r))) (~r) u\n", 10);
  failed += !roundtrip("transpBack turns a path", PATHS,
    "def turned : (A : Type 0) -> (X : Type 0) -> (f : X -> A) -> (x : X) -> (y : A) -> (p : Path A y (f x)) -> Path A (f x) y := "
    "fun (A : Type 0) => fun (X : Type 0) => fun (f : X -> A) => fun (x : X) => fun (y : A) => fun (p : Path A y (f x)) => transpBack (fun (k : I) => Path A (f x) (p @ k)) i0 refl\n");
  failed += !roundtrip("transpBack along a square of types", PATHS,
    "def original : " SQUARE_TYPE "PathP (fun (j : I) => S0 @ j) x0 y0 := " SQUARE_FUN "transpBack " SQUARE_LINE " i0 u\n");
  failed += !restricts("transpBack along a square of types that is constant on a face", PATHS,
    "def moved : " SQUARE_TYPE "PathP " SQUARE_LINE " (transpBack " SQUARE_LINE " i0 u) u := " SQUARE_FUN
    "fun (r : I) => transpBack (fun (i : I) => PathP (fun (j : I) => (S @ (i \\/ r)) @ j) (x @ (i \\/ r)) (y @ (i \\/ r))) r u\n", 16);
  /* The key of e holds only at the end of the line, so the tube of
     transp_glue is the path of the center of a fiber of e. */
  failed += !restricts("transport into the equivalence of a Glue type", EQUIV,
    "def unglued : (A : Type 0) -> (B : Type 0) -> (e : Equiv A B) -> (y : B) -> Path B (transp (fun (_ : I) => B) i0 y) (witness e (transp (fun (i : I) => ua A B e @ ~i) i0 y)) := fun (A : Type 0) (B : Type 0) (e : Equiv A B) (y : B) (r : I) => unglue (transp (fun (i : I) => ua A B e @ (~i \\/ ~r)) i0 y)\n", 4);
  /* transpBack at Glue. In the ua rows no face of the Glue holds on the full
     line, but in the row with phi = r the face r does. In the other rows the
     face j is stable, and the base and the equivalence go along the line. */
  failed += !accepts("law: transpBack at a Glue line with no face", EQUIV,
    "def glueLaw : (C : Type 0) -> (D : Type 0) -> (Q : Path (Type 0) C D) -> (u : Glue D i0 (fun (_ : I) => [ ])) ->\n"
    "  Path C (unglue (transpBack (fun (i : I) => Glue (Q @ i) i0 (fun (_ : I) => [ ])) i0 u))\n"
    "    (hcomp C i0 (fun (_ : I) => [ ]) (hcomp C i0 (fun (_ : I) => [ ]) (transpBack (fun (i : I) => Q @ i) i0 (unglue u)))) :=\n"
    "  fun (C : Type 0) => fun (D : Type 0) => fun (Q : Path (Type 0) C D) => fun (u : Glue D i0 (fun (_ : I) => [ ])) => refl\n");
  failed += !roundtrip("transpBack along ua of a neutral equivalence", EQUIV,
    "def original : (A : Type 0) -> (B : Type 0) -> (e : Equiv A B) -> (y : B) -> A := fun (A : Type 0) => fun (B : Type 0) => fun (e : Equiv A B) => fun (y : B) =>\n"
    "  transpBack (fun (i : I) => ua A B e @ i) i0 y\n");
  failed += !restricts("transpBack along ua that is constant on a face", EQUIV,
    "def moved : (A : Type 0) -> (B : Type 0) -> (e : Equiv A B) -> (y : B) -> PathP (fun (i : I) => ua A B e @ i) (transpBack (fun (i : I) => ua A B e @ i) i0 y) y :=\n"
    "  fun (A : Type 0) => fun (B : Type 0) => fun (e : Equiv A B) => fun (y : B) => fun (r : I) => transpBack (fun (i : I) => ua A B e @ (i \\/ r)) r y\n", 4);
  failed += !roundtrip("transpBack along a Glue line with a stable face", EQUIV,
    "def original : " ONE_TYPE "(y : B) -> PathP (fun (j : I) => Glue A j (fun (_ : I) => [ j -> pack A (idEquiv A) ]))\n"
    "  (transpBack (fun (i : I) => Glue (P @ i) i0 (fun (_ : I) => [ ])) i0 (glue (fun (_ : I) => [ ]) y)) (transpBack (fun (i : I) => P @ i) i0 y) := " ONE_FUN
    "fun (y : B) => fun (j : I) => transpBack (fun (i : I) => Glue (P @ i) j (fun (_ : I) => [ j -> pack (P @ i) (idEquiv (P @ i)) ])) i0 (glue (fun (_ : I) => [ j -> y ]) y)\n");
  failed += !restricts("transpBack along a Glue line with a line of equivalences", EQUIV, GLUE_BACK, 10);
  /* Checking the printed term also checks the fill against the other faces. */
  failed += !roundtrip("fill of transpBack at Glue with a line of equivalences", EQUIV, GLUE_BACK);
  /* The fill keeps phi (r) on the stable face j. unglue shows the tube of the
     base: at j = i1 its normal form must be the image of transpBack at phi. */
  failed += !restricts("unglue of transpBack at a constant Glue with phi and a stable face", EQUIV,
    "def moved : (A : Type 0) -> (C : Type 0) -> (e : Equiv A C) -> (y : A) -> PathP (fun (j : I) => Path C (unglue (transpBack (fun (_ : I) => Glue C j (fun (_ : I) => [ j -> pack A e ])) i0 (glue (fun (_ : I) => [ j -> y ]) (witness e y)))) (witness e y))\n"
    "  (fun (r : I) => unglue (transpBack (fun (_ : I) => Glue C i0 (fun (_ : I) => [ ])) r (glue (fun (_ : I) => [ ]) (witness e y)))) (fun (r : I) => witness e (transpBack (fun (_ : I) => A) r y)) :=\n"
    "  fun (A : Type 0) => fun (C : Type 0) => fun (e : Equiv A C) => fun (y : A) => fun (j : I) => fun (r : I) => unglue (transpBack (fun (_ : I) => Glue C j (fun (_ : I) => [ j -> pack A e ])) r (glue (fun (_ : I) => [ j -> y ]) (witness e y)))\n", 4);
  failed += !restricts("transpBack along a Glue line with no face and phi", EQUIV,
    "def moved : " ONE_TYPE "(y : B) -> PathP (fun (r : I) => Glue (P @ r) i0 (fun (_ : I) => [ ]))\n"
    "  (transpBack (fun (i : I) => Glue (P @ i) i0 (fun (_ : I) => [ ])) i0 (glue (fun (_ : I) => [ ]) y)) (glue (fun (_ : I) => [ ]) y) := " ONE_FUN
    "fun (y : B) => fun (r : I) => transpBack (fun (i : I) => Glue (P @ (i \\/ r)) i0 (fun (_ : I) => [ ])) r (glue (fun (_ : I) => [ ]) y)\n", 4);
  failed += !accepts("Glue composition with reordered faces", EQUIV,
    "def G : Path (Type 0) (Fin 3) (Fin 3) := fun (j : I) => Glue (Fin 3) (~j \\/ j) (fun (_ : I) => [ ~j -> pack (Fin 3) (idEquiv (Fin 3)), j -> pack (Fin 3) (idEquiv (Fin 3)) ])\n"
    "def g : PathP (fun (j : I) => G @ j) 0 0 := fun (j : I) => glue (fun (_ : I) => [ ~j \\/ j -> 0 ]) 0\n"
    "def same : PathP (fun (j : I) => Path (G @ j) (hcomp (G @ j) (~j \\/ j) (fun (_ : I) => [ ~j -> g @ j, j -> g @ j ]) (g @ j)) (g @ j)) refl refl := fun (j : I) => refl\n");
  failed += !accepts("Glue composition under a stronger face", EQUIV,
    "def G0 : Path (Type 0) (Fin 3) (Fin 3) := fun (j : I) => Glue (Fin 3) (~j \\/ j) (fun (_ : I) => [ ~j -> pack (Fin 3) (idEquiv (Fin 3)), j -> pack (Fin 3) (idEquiv (Fin 3)) ])\n"
    "def g0 : PathP (fun (j : I) => G0 @ j) 0 0 := fun (j : I) => glue (fun (_ : I) => [ ~j \\/ j -> 0 ]) 0\n"
    "def G1 : Path (Type 0) (Fin 3) (Fin 3) := fun (j : I) => Glue (Fin 3) (~j \\/ j) (fun (_ : I) => [ ~j -> pack (Fin 3) (idEquiv (Fin 3)), j -> pack (Fin 3) (idEquiv (Fin 3)), ~j -> pack (Fin 3) (idEquiv (Fin 3)) ])\n"
    "def g1 : PathP (fun (j : I) => G1 @ j) 0 0 := fun (j : I) => glue (fun (_ : I) => [ ~j \\/ j -> 0 ]) 0\n"
    "def G : Path (Path (Type 0) (Fin 3) (Fin 3)) G0 G1 := fun (i : I) => fun (j : I) => Glue (Fin 3) (~j \\/ j) (fun (_ : I) => [ ~j -> pack (Fin 3) (idEquiv (Fin 3)), j -> pack (Fin 3) (idEquiv (Fin 3)), ~j /\\ i -> pack (Fin 3) (idEquiv (Fin 3)) ])\n"
    "def g : PathP (fun (i : I) => PathP (fun (j : I) => G @ i @ j) 0 0) g0 g1 := fun (i : I) => fun (j : I) => glue (fun (_ : I) => [ ~j \\/ j -> 0 ]) 0\n"
    "def same0 : PathP (fun (j : I) => Path (G0 @ j) (hcomp (G0 @ j) (~j \\/ j) (fun (_ : I) => [ ~j -> g0 @ j, j -> g0 @ j ]) (g0 @ j)) (g0 @ j)) refl refl := fun (j : I) => refl\n"
    "def same1 : PathP (fun (j : I) => Path (G1 @ j) (hcomp (G1 @ j) (~j \\/ j) (fun (_ : I) => [ ~j -> g1 @ j, j -> g1 @ j ]) (g1 @ j)) (g1 @ j)) refl refl := fun (j : I) => refl\n"
    "def same : PathP (fun (i : I) => PathP (fun (j : I) => Path (G @ i @ j) (hcomp (G @ i @ j) (~j \\/ j) (fun (_ : I) => [ ~j -> g @ i @ j, j -> g @ i @ j ]) (g @ i @ j)) (g @ i @ j)) refl refl) same0 same1 := fun (i : I) => fun (j : I) => refl\n");
  /* General W-type Kan operations and neutral fold/elim roundtrips (Q-S2-1). */
  failed += !roundtrip("transport of parameterized W-type along ua",
    "def isContr : (A : Type 0) -> Type 0 := fun (A : Type 0) => Sigma (c : A) ((x : A) -> Path A c x)\n"
    "def fiber : (A : Type 0) -> (B : Type 0) -> (f : A -> B) -> (y : B) -> Type 0 := fun A B f y => Sigma (x : A) (Path B y (f x))\n"
    "def isEquiv : (A : Type 0) -> (B : Type 0) -> (f : A -> B) -> Type 0 := fun A B f => (y : B) -> isContr (fiber A B f y)\n"
    "def Equiv : (A : Type 0) -> (B : Type 0) -> Type 0 := fun A B => Sigma (f : A -> B) (isEquiv A B f)\n"
    "def idEquiv : (A : Type 0) -> Equiv A A := fun A => pack (fun (x : A) => x) (fun (y : A) => pack (pack y refl) (fun (z : fiber A A (fun (x : A) => x) y) => fun (i : I) => pack (payload z @ i) (fun (j : I) => payload z @ (i /\\ j))))\n"
    "def ua : (A : Type 0) -> (B : Type 0) -> (e : Equiv A B) -> Path (Type 0) A B := fun A B e => fun (i : I) => Glue B (~i \\/ i) (fun (_ : I) => [ ~i -> pack A e, i -> pack B (idEquiv B) ])\n"
    "family Sc (A : Type 0) := scPure (scVal : A) | scAsk (scNext : Flag -> Sc A)\n",
    "def original : Sc (Fin 3) := transp (fun (i : I) => Sc (ua (Fin 3) (Fin 3) (idEquiv (Fin 3)) @ i)) i0 (scAsk (Fin 3) (fun (b : Flag) => scPure (Fin 3) 2))\n");
  failed += !roundtrip("hcomp on parameterized W-type",
    "family Sc (A : Type 0) := scPure (scVal : A) | scAsk (scNext : Flag -> Sc A)\n",
    "def original : (x : Sc Nat) -> (p : Path (Sc Nat) x x) -> Path (Sc Nat) x x :=\n"
    "  fun (x : Sc Nat) (p : Path (Sc Nat) x x) => fun (j : I) => hcomp (Sc Nat) (~j \\/ j) (fun (i : I) => [ ~j -> x, j -> p @ i ]) (p @ j)\n");
  failed += !roundtrip("neutral fold and elim over 2-ary dependent W-type",
    "family DepW := depLeaf (depVal : Nat) | depNode (depStep : (n : Nat) -> Fin n -> DepW)\n"
    "def depId : DepW -> DepW := fun (d : DepW) => fold depLeaf depNode d\n",
    "def original : (d : DepW) -> Path DepW (depId d) d :=\n"
    "  fun (d : DepW) => elim (fun (w : DepW) => Path DepW (depId w) w) (fun (v : Nat) => refl)\n"
    "    (fun (f : (n : Nat) -> Fin n -> DepW) (ih : (n : Nat) -> (k : Fin n) -> Path DepW (depId (f n k)) (f n k)) =>\n"
    "      fun (i : I) => depNode (fun (n : Nat) (k : Fin n) => ih n k @ i)) d\n");
  failed += !roundtrip("fold_fun_field on neutral 2-ary function field",
    "family DepW := depLeaf (depVal : Nat) | depNode (depStep : (n : Nat) -> Fin n -> DepW)\n"
    "def depId : DepW -> DepW := fun (d : DepW) => fold depLeaf depNode d\n",
    "def original : ((n : Nat) -> Fin n -> DepW) -> DepW := fun (f : (n : Nat) -> Fin n -> DepW) => depId (depNode f)\n");
  failed += !roundtrip("elim_fun_field on neutral 2-ary function field",
    "family DepW := depLeaf (depVal : Nat) | depNode (depStep : (n : Nat) -> Fin n -> DepW)\n"
    "def depId : DepW -> DepW := fun (d : DepW) => fold depLeaf depNode d\n"
    "def depIdLaw : (d : DepW) -> Path DepW (depId d) d :=\n"
    "  fun (d : DepW) => elim (fun (w : DepW) => Path DepW (depId w) w) (fun (v : Nat) => refl)\n"
    "    (fun (f : (n : Nat) -> Fin n -> DepW) (ih : (n : Nat) -> (k : Fin n) -> Path DepW (depId (f n k)) (f n k)) =>\n"
    "      fun (i : I) => depNode (fun (n : Nat) (k : Fin n) => ih n k @ i)) d\n",
    "def original : (f : (n : Nat) -> Fin n -> DepW) -> Path DepW (depId (depNode f)) (depNode f) :=\n"
    "  fun (f : (n : Nat) -> Fin n -> DepW) => depIdLaw (depNode f)\n");
  if (failed == 0)
    puts("path regressions: passed");
  else
    printf("FAIL path regressions: %d failed\n", failed);
  return failed != 0;
}
