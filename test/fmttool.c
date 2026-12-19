/* Test driver for canonical formatter and structural AST equality (S8 U3).
   Usage: fmttool unit
          fmttool fixed [--domain] FILE...
   Pure C99, TinyCC clean, total operations. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fmt.h"
#include "front/base.h"
#include "front/lexer.h"
#include "front/parser.h"

#define FMTTOOL_ARENA_BYTES ((size_t)64 << 20)
#define FMTTOOL_MAX_FILE ((size_t)16 << 20)

static int unit_fails = 0;

static void fail_msg(const char *name, const char *detail) {
  fprintf(stderr, "FAIL %s: %s\n", name, detail);
  unit_fails++;
}

static char *read_all(const char *path, size_t *out_len) {
  FILE *f = fopen(path, "rb");
  char *buf;
  size_t cap = 4096u;
  size_t len = 0u;
  if (f == NULL) return NULL;
  buf = malloc(cap);
  if (buf == NULL) {
    fclose(f);
    return NULL;
  }
  for (;;) {
    size_t got;
    if (len + 1u >= cap) {
      size_t next_cap = cap * 2u;
      char *next;
      if (next_cap > FMTTOOL_MAX_FILE + 1u || next_cap < cap) {
        free(buf);
        fclose(f);
        return NULL;
      }
      next = realloc(buf, next_cap);
      if (next == NULL) {
        free(buf);
        fclose(f);
        return NULL;
      }
      buf = next;
      cap = next_cap;
    }
    got = fread(buf + len, 1u, cap - len - 1u, f);
    len += got;
    if (got == 0u) {
      if (ferror(f)) {
        free(buf);
        fclose(f);
        return NULL;
      }
      break;
    }
  }
  fclose(f);
  buf[len] = '\0';
  *out_len = len;
  return buf;
}

typedef struct {
  Import *imports;
  DeclList decls;
} ParsedFile;

static int file_equal(const ParsedFile *a, const ParsedFile *b) {
  const Import *x = a->imports, *y = b->imports;
  while (x != NULL && y != NULL) {
    if (strcmp(x->path, y->path) != 0 || x->count != y->count) return 0;
    for (size_t i = 0; i < x->count; i++)
      if (strcmp(x->names[i].name, y->names[i].name) != 0) return 0;
    x = x->next;
    y = y->next;
  }
  return x == y && fmt_decls_equal(&a->decls, &b->decls);
}

static int parse_with_trivia(Arena *arena, const char *source, Origin origin, const char *text, size_t len, ParsedFile *out, TriviaList *trivia, Diag *diag) {
  TokenList toks = {NULL, 0u};
  memset(out, 0, sizeof *out);
  trivia->items = NULL;
  trivia->count = 0u;
  if (!lex_source_trivia(arena, source, text, len, &toks, trivia, diag)) return 0;
  return parse_file(arena, source, origin, &toks, &out->imports, &out->decls, diag);
}

/* Verifies that every TRIVIA_COMMENT in A matches B in text and order. */
static int comments_equal(const TriviaList *a, const TriviaList *b) {
  size_t i = 0u;
  size_t j = 0u;
  for (;;) {
    while (i < a->count && a->items[i].kind != TRIVIA_COMMENT) i++;
    while (j < b->count && b->items[j].kind != TRIVIA_COMMENT) j++;
    if (i >= a->count || j >= b->count) return i >= a->count && j >= b->count;
    if (a->items[i].len != b->items[j].len) return 0;
    if (a->items[i].len > 0u && memcmp(a->items[i].text, b->items[j].text, a->items[i].len) != 0) return 0;
    i++;
    j++;
  }
}

static int cmd_fixed(int argc, char **argv) {
  Origin origin = ORIGIN_PROGRAM;
  int start = 2;
  size_t files = 0u;
  size_t skipped = 0u;
  size_t diffs = 0u;
  int io_errs = 0;

  if (start < argc && strcmp(argv[start], "--domain") == 0) {
    origin = ORIGIN_DOMAIN;
    start++;
  }
  if (start >= argc) {
    fputs("usage: fmttool fixed [--domain] FILE...\n", stderr);
    return 2;
  }
  for (int i = start; i < argc; i++) {
    const char *path = argv[i];
    size_t len = 0u;
    char *text = read_all(path, &len);
    Arena arena;
    Diag diag;
    ParsedFile d1, d2;
    TriviaList tr1;
    TriviaList tr2;
    FmtBuf t1;
    FmtBuf t2;
    const char *t1_data;
    const char *t2_data;

    if (text == NULL) {
      fprintf(stderr, "FAIL fixed io: cannot read %s\n", path);
      io_errs++;
      continue;
    }
    arena_init(&arena, FMTTOOL_ARENA_BYTES);
    diag_init(&diag);
    if (!parse_with_trivia(&arena, path, origin, text, len, &d1, &tr1, &diag)) {
      skipped++;
      arena_release(&arena);
      free(text);
      continue;
    }
    files++;
    diag_init(&diag);
    if (!fmt_source(&arena, path, origin, text, len, &t1, &diag)) {
      fprintf(stderr, "FAIL fixed fmt1 %s: %s\n", path, diag.msg);
      diffs++;
      arena_release(&arena);
      free(text);
      continue;
    }
    t1_data = t1.data == NULL ? "" : t1.data;
    diag_init(&diag);
    if (!parse_with_trivia(&arena, path, origin, t1_data, t1.len, &d2, &tr2, &diag)) {
      fprintf(stderr, "FAIL fixed reparse %s: %s: %s\n", path, diag.code == NULL ? "?" : diag.code, diag.msg);
      diffs++;
      arena_release(&arena);
      free(text);
      continue;
    }
    if (!file_equal(&d1, &d2)) {
      fprintf(stderr, "FAIL fixed ast %s: reparsed AST differs\n", path);
      diffs++;
      arena_release(&arena);
      free(text);
      continue;
    }
    if (!comments_equal(&tr1, &tr2)) {
      fprintf(stderr, "FAIL fixed comments %s: comment text or order changed\n", path);
      diffs++;
      arena_release(&arena);
      free(text);
      continue;
    }
    diag_init(&diag);
    if (!fmt_source(&arena, path, origin, t1_data, t1.len, &t2, &diag)) {
      fprintf(stderr, "FAIL fixed fmt2 %s: %s\n", path, diag.msg);
      diffs++;
      arena_release(&arena);
      free(text);
      continue;
    }
    t2_data = t2.data == NULL ? "" : t2.data;
    if (t1.len != t2.len || (t1.len > 0u && memcmp(t1_data, t2_data, t1.len) != 0)) {
      fprintf(stderr, "FAIL fixed idempotence %s: fmt(fmt(x)) != fmt(x)\n", path);
      diffs++;
    }
    arena_release(&arena);
    free(text);
  }
  printf("%zu files / %zu skipped / %zu diffs\n", files, skipped, diffs);
  return diffs == 0u && io_errs == 0 ? 0 : 1;
}

static void check_fmt_case_origin(const char *name, Origin origin, const char *input, const char *want) {
  Arena arena;
  Diag diag;
  ParsedFile d1, d2;
  TriviaList tr1;
  TriviaList tr2;
  FmtBuf t1;
  FmtBuf t2;
  const char *got1;
  const char *got2;
  size_t in_len = strlen(input);
  size_t want_len = want == NULL ? 0u : strlen(want);

  arena_init(&arena, FMTTOOL_ARENA_BYTES);
  diag_init(&diag);
  if (!parse_with_trivia(&arena, name, origin, input, in_len, &d1, &tr1, &diag)) {
    fail_msg(name, diag.msg);
    arena_release(&arena);
    return;
  }
  diag_init(&diag);
  if (!fmt_source(&arena, name, origin, input, in_len, &t1, &diag)) {
    fail_msg(name, diag.msg);
    arena_release(&arena);
    return;
  }
  got1 = t1.data == NULL ? "" : t1.data;
  if (want != NULL && (t1.len != want_len || (want_len > 0u && memcmp(got1, want, want_len) != 0))) {
    fprintf(stderr, "FAIL %s: output mismatch\n  want: [%s]\n  got:  [%.*s]\n", name, want, (int)t1.len, got1);
    unit_fails++;
    arena_release(&arena);
    return;
  }
  diag_init(&diag);
  if (!parse_with_trivia(&arena, name, origin, got1, t1.len, &d2, &tr2, &diag)) {
    fail_msg(name, "reparse failed");
    arena_release(&arena);
    return;
  }
  if (!file_equal(&d1, &d2)) {
    fail_msg(name, "AST round-trip mismatch");
    arena_release(&arena);
    return;
  }
  if (!comments_equal(&tr1, &tr2)) {
    fail_msg(name, "comment preservation mismatch");
    arena_release(&arena);
    return;
  }
  diag_init(&diag);
  if (!fmt_source(&arena, name, origin, got1, t1.len, &t2, &diag)) {
    fail_msg(name, "second fmt failed");
    arena_release(&arena);
    return;
  }
  got2 = t2.data == NULL ? "" : t2.data;
  if (t2.len != t1.len || (t1.len > 0u && memcmp(got1, got2, t1.len) != 0)) {
    fail_msg(name, "not a fixed point");
  }
  arena_release(&arena);
}

static void check_fmt_case(const char *name, const char *input, const char *want) {
  check_fmt_case_origin(name, ORIGIN_PROGRAM, input, want);
}

static void check_fmt_decls_case(const char *name, const char *input, const char *want) {
  Arena arena;
  Diag diag;
  ParsedFile d1;
  TriviaList tr;
  FmtBuf out;
  const char *got;
  size_t want_len = strlen(want);

  arena_init(&arena, FMTTOOL_ARENA_BYTES);
  diag_init(&diag);
  if (!parse_with_trivia(&arena, name, ORIGIN_PROGRAM, input, strlen(input), &d1, &tr, &diag)) {
    fail_msg(name, diag.msg);
    arena_release(&arena);
    return;
  }
  fmt_buf_init(&out, &arena);
  if (!fmt_decls(&d1.decls, &out, &diag)) {
    fail_msg(name, diag.msg);
    arena_release(&arena);
    return;
  }
  got = out.data == NULL ? "" : out.data;
  if (out.len != want_len || (want_len > 0u && memcmp(got, want, want_len) != 0)) {
    fprintf(stderr, "FAIL %s: fmt_decls mismatch\n  want: [%s]\n  got:  [%.*s]\n", name, want, (int)out.len, got);
    unit_fails++;
  }
  arena_release(&arena);
}

static void check_fmt_refusal(const char *name, const char *input, size_t len, const char *want_code) {
  Arena arena;
  Diag diag;
  FmtBuf out;

  arena_init(&arena, FMTTOOL_ARENA_BYTES);
  diag_init(&diag);
  if (fmt_source(&arena, name, ORIGIN_PROGRAM, input, len, &out, &diag)) {
    fail_msg(name, "expected refusal, got success");
  } else if (!diag.set || diag.code == NULL || strcmp(diag.code, want_code) != 0) {
    fprintf(stderr, "FAIL %s: want code %s, got %s\n", name, want_code, diag.code == NULL ? "NULL" : diag.code);
    unit_fails++;
  }
  arena_release(&arena);
}

static void check_eq_case(const char *name, Origin oa, const char *a, Origin ob, const char *b, int want) {
  Arena arena;
  Diag diag;
  ParsedFile da, db;
  TriviaList ta;
  TriviaList tb;
  int got;

  arena_init(&arena, FMTTOOL_ARENA_BYTES);
  diag_init(&diag);
  if (!parse_with_trivia(&arena, "a", oa, a, strlen(a), &da, &ta, &diag)) {
    fail_msg(name, "parse a failed");
    arena_release(&arena);
    return;
  }
  diag_init(&diag);
  if (!parse_with_trivia(&arena, "b", ob, b, strlen(b), &db, &tb, &diag)) {
    fail_msg(name, "parse b failed");
    arena_release(&arena);
    return;
  }
  got = file_equal(&da, &db);
  if (got != want) {
    fprintf(stderr, "FAIL %s: fmt_decls_equal want %d, got %d\n", name, want, got);
    unit_fails++;
  }
  arena_release(&arena);
}

static void test_literals_and_atoms(void) {
  check_fmt_case("nat_zero", "def n : Nat := 0\n", "def n : Nat := 0\n");
  check_fmt_case("nat_lead_zeros", "def n : Nat := 0000\n", "def n : Nat := 0\n");
  check_fmt_case("nat_trim_zeros", "def n : Nat := 00042\n", "def n : Nat := 42\n");
  check_fmt_case("nat_u64_max", "def n : Nat := 18446744073709551615\n", "def n : Nat := 18446744073709551615\n");
  check_fmt_case("nat_bigint", "def n : Nat := 000123456789012345678901234567890\n", "def n : Nat := 123456789012345678901234567890\n");
  check_fmt_case("int_neg_zero", "def i : Int := -0\n", "def i : Int := -0\n");
  check_fmt_case("int_neg_zeros", "def i : Int := -000\n", "def i : Int := -0\n");
  check_fmt_case("int_neg_trim", "def i : Int := -0007\n", "def i : Int := -7\n");
  check_fmt_case("int_bigint", "def i : Int := -0099999999999999999999999999999\n", "def i : Int := -99999999999999999999999999999\n");
  check_fmt_case("univ_levels", "def u : Type 2 := Type 0\n", "def u : Type 2 := Type 0\n");
  check_fmt_case("text_empty", "def t : Text := \"\"\n", "def t : Text := \"\"\n");
  check_fmt_case("text_escapes",
                 "def t : Text := \"a\\\\b\\\"c\\nd\\te\\rf\\{g\\u{0000}\\u{0007}\\u{001F}\\u{7F}\"\n",
                 "def t : Text := \"a\\\\b\\\"c\\nd\\te\\rf\\{g\\u{0}\\u{7}\\u{1f}\\u{7f}\"\n");
  check_fmt_case("text_utf8_verbatim",
                 "def t : Text := \"caf\xC3\xA9 \xE2\x82\xAC \xF0\x9F\x98\x80\"\n",
                 "def t : Text := \"caf\xC3\xA9 \xE2\x82\xAC \xF0\x9F\x98\x80\"\n");
  check_fmt_case("bytes_empty", "def b : Bytes := b\"\"\n", "def b : Bytes := b\"\"\n");
  check_fmt_case("bytes_escapes",
                 "def b : Bytes := b\"a{b}\\\\c\\\"d\\ne\\tf\\r\\x00\\x07\\x1F\\x7F\\x80\\xFF\"\n",
                 "def b : Bytes := b\"a{b}\\\\c\\\"d\\ne\\tf\\r\\x00\\x07\\x1f\\x7f\\x80\\xff\"\n");
  check_fmt_case("interp_basic", "def s : Text := \"hi {x}!\"\n", "def s : Text := \"hi {x}!\"\n");
  check_fmt_case("interp_adjacent", "def s : Text := \"{a}{b}\"\n", "def s : Text := \"{a}{b}\"\n");
  check_fmt_case("interp_escaped_brace", "def s : Text := \"a\\{b}{x}\\n\"\n", "def s : Text := \"a\\{b}{x}\\n\"\n");
  check_fmt_case("interp_nested_text", "def s : Text := \"a{\"b\"}c\"\n", "def s : Text := \"a{\"b\"}c\"\n");
  check_fmt_case("interp_nested_interp", "def s : Text := \"a{f \"b{x}c\"}d\"\n", "def s : Text := \"a{f \"b{x}c\"}d\"\n");
  check_fmt_case("interp_hole_list_and_fun", "def s : Text := \"a{[1, 2]}b{fun x => x}c\"\n", "def s : Text := \"a{[1, 2]}b{fun x => x}c\"\n");
}

static void test_precedence_and_parens(void) {
  /* Left-associative chains and right operands needing parentheses. */
  check_fmt_case("app_chain", "def f : A := ((a b) c)\n", "def f : A := a b c\n");
  check_fmt_case("app_right_paren", "def f : A := a (b c)\n", "def f : A := a (b c)\n");
  check_fmt_case("papp_chain", "def f : A := (p @ i) @ j\n", "def f : A := p @ i @ j\n");
  check_fmt_case("papp_right_paren", "def f : A := p @ (q @ i)\n", "def f : A := p @ (q @ i)\n");
  check_fmt_case("meet_chain", "def f : I := (i /\\ j) /\\ k\n", "def f : I := i /\\ j /\\ k\n");
  check_fmt_case("meet_right_paren", "def f : I := i /\\ (j /\\ k)\n", "def f : I := i /\\ (j /\\ k)\n");
  check_fmt_case("join_chain", "def f : I := (i \\/ j) \\/ k\n", "def f : I := i \\/ j \\/ k\n");
  check_fmt_case("join_right_paren", "def f : I := i \\/ (j \\/ k)\n", "def f : I := i \\/ (j \\/ k)\n");
  check_fmt_case("mixed_prec", "def f : A := (f x) @ i /\\ (g y) @ j \\/ h z\n", "def f : A := f x @ i /\\ g y @ j \\/ h z\n");
  check_fmt_case("mixed_parens", "def f : A := ((a \\/ b) /\\ c) @ d e\n", "def f : A := ((a \\/ b) /\\ c) @ d e\n");
  check_fmt_case("papp_head_of_app", "def f : A := (p @ i) x\n", "def f : A := (p @ i) x\n");
  check_fmt_case("ineg_atom", "def f : I := ~~i\n", "def f : I := ~~i\n");
  check_fmt_case("ineg_of_meet", "def f : I := ~(i /\\ j)\n", "def f : I := ~(i /\\ j)\n");
  check_fmt_case("ineg_of_app", "def f : I := ~(f x)\n", "def f : I := ~(f x)\n");
  check_fmt_case("ineg_arg", "def f : A := g ~i\n", "def f : A := g ~i\n");

  /* Pi and binder grouping. */
  check_fmt_case("pi_right_assoc", "def t : Type 0 := A -> (B -> C)\n", "def t : Type 0 := A -> B -> C\n");
  check_fmt_case("pi_left_paren", "def t : Type 0 := (A -> B) -> C\n", "def t : Type 0 := (A -> B) -> C\n");
  check_fmt_case("pi_dep_left_paren", "def t : Type 0 := ((x : A) -> B) -> C\n", "def t : Type 0 := ((x : A) -> B) -> C\n");
  check_fmt_case("pi_merge", "def t : Type 0 := (x : A) -> (y : A) -> (z : B) -> C\n", "def t : Type 0 := (x y : A) -> (z : B) -> C\n");
  check_fmt_case("pi_merge_norm_nat", "def t : Type 0 := (x : Vec 001) -> (y : Vec 1) -> C\n", "def t : Type 0 := (x y : Vec 1) -> C\n");

  /* Lambdas, curried heads, List after `fun ... =>`, systems. */
  check_fmt_case("lam_merge", "def f : A := fun x => fun (y : B) => fun (z : B) => fun w => x\n", "def f : A := fun x (y z : B) w => x\n");
  check_fmt_case("lam_list_direct", "def f : A := fun x => ([1, 2])\n", "def f : A := fun x => ([1, 2])\n");
  check_fmt_case("lam_list_empty", "def f : A := fun x => ([])\n", "def f : A := fun x => ([])\n");
  check_fmt_case("lam_list_app_head", "def f : A := fun x => ([1, 2] y)\n", "def f : A := fun x => ([1, 2] y)\n");
  check_fmt_case("lam_list_papp_head", "def f : A := fun x => ([1] @ i)\n", "def f : A := fun x => ([1] @ i)\n");
  check_fmt_case("lam_list_meet_head", "def f : A := fun x => ([1] /\\ j)\n", "def f : A := fun x => ([1] /\\ j)\n");
  check_fmt_case("lam_list_join_head", "def f : A := fun x => ([1] \\/ j)\n", "def f : A := fun x => ([1] \\/ j)\n");
  check_fmt_case("lam_list_arrow_head", "def f : A := fun x => ([1] -> B)\n", "def f : A := fun x => ([1] -> B)\n");
  check_fmt_case("lam_system_empty", "def f : A := fun i => []\n", "def f : A := fun i => [ ]\n");
  check_fmt_case("lam_system_branches", "def f : A := fun i => [i0 -> a, i1 /\\ ~j -> g x]\n", "def f : A := fun i => [ i0 -> a, i1 /\\ ~j -> g x ]\n");

  /* List literals and items. */
  check_fmt_case("list_empty", "def xs : List Nat := []\n", "def xs : List Nat := []\n");
  check_fmt_case("list_items",
                 "def xs : A := [1, fun x => x, (x : A) -> B, (A -> B), Sigma (x : A) B, i \\/ j, []]\n",
                 "def xs : A := [1, fun x => x, (x : A) -> B, (A -> B), Sigma (x : A) B, i \\/ j, []]\n");

  /* Sigma normalization and atom precedence. */
  check_fmt_case("sigma_star", "def s : Type 0 := (x : A) * B\n", "def s : Type 0 := Sigma (x : A) B\n");
  check_fmt_case("sigma_merge", "def s : Type 0 := (x : A) * (y : A) * B\n", "def s : Type 0 := Sigma (x y : A) B\n");
  check_fmt_case("sigma_nested_diff", "def s : Type 0 := Sigma (x : A) (Sigma (y : B) C)\n", "def s : Type 0 := Sigma (x : A) Sigma (y : B) C\n");
  check_fmt_case("sigma_body_app", "def s : Type 0 := (x : A) * f x\n", "def s : Type 0 := Sigma (x : A) (f x)\n");
  check_fmt_case("sigma_body_arrow", "def s : Type 0 := (x : A) * (B -> C)\n", "def s : Type 0 := Sigma (x : A) (B -> C)\n");
  check_fmt_case("sigma_body_ineg", "def s : Type 0 := Sigma (x : A) ~i\n", "def s : Type 0 := Sigma (x : A) ~i\n");
  check_fmt_case("sigma_app_arg_and_head", "def s : Type 0 := (f Sigma (x : A) B) x\n", "def s : Type 0 := f Sigma (x : A) B x\n");

  /* Constructor result stop_bracket mode. */
  check_fmt_case("ctor_result_list_arg",
                 "family F := c : F ([1, 2])\n",
                 "family F := c : F ([1, 2])\n");
  check_fmt_case("ctor_result_list_arg_boundary",
                 "family F := c (i : I) : F ([1, 2]) [ i0 -> a ]\n",
                 "family F := c (i : I) : F ([1, 2]) [ i0 -> a ]\n");
  check_fmt_case("ctor_result_reset_in_parens_list_interp",
                 "family F := c : F (g [1]) ([h [2]]) \"a{k [3]}b\" [ i0 -> a ]\n",
                 "family F := c : F (g [1]) ([h [2]]) \"a{k [3]}b\" [ i0 -> a ]\n");
  check_fmt_case("ctor_result_group_keeps_stop",
                 "family F := c : (x : F ([1])) -> F ([2]) [ i0 -> a ]\n",
                 "family F := c : (x : F ([1])) -> F ([2]) [ i0 -> a ]\n");
}

static void test_decls_comments_and_blanks(void) {
  check_fmt_case("imports",
                 " -- lib\nimport  \"missing file.lang\" -- whole\n\nimport\"a\\{b.lang\"(x, -- names\n y)\n\ndef z:Nat:=x\n",
                 "-- lib\n-- whole\nimport \"missing file.lang\"\n\n-- names\nimport \"a\\{b.lang\" (x, y)\n\ndef z : Nat := x\n");
  check_fmt_case("import_only", "import \"lib.lang\"(foo)", "import \"lib.lang\" (foo)\n");
  /* Empty, blank-only, comment-only, CRLF. */
  check_fmt_case("empty", "", "");
  check_fmt_case("blank_only", "\n\n  \t\n\r\n", "");
  check_fmt_case("comment_only", "-- only a comment\n  -- another\n", "-- only a comment\n-- another\n");
  check_fmt_case("comment_only_blanks", "\n\n-- a\n\n\n-- b\n\n", "-- a\n\n-- b\n");
  check_fmt_case("comment_eof_no_lf", "-- eof", "-- eof\n");
  check_fmt_case("crlf_input", "-- hi\r\n\r\n\r\ndef x : Nat := 1\r\n", "-- hi\n\ndef x : Nat := 1\n");
  check_fmt_case("crlf_same_line_comment", "def x : Nat := 1 -- note\r\n", "-- note\ndef x : Nat := 1\n");

  /* All declaration forms and field merging. */
  check_fmt_case("decl_def_rec", "def rec f : Nat -> Nat := fun n => n\n", "def rec f : Nat -> Nat := fun n => n\n");
  check_fmt_case("decl_axiom", "axiom p : Type 0\n", "axiom p : Type 0\n");
  check_fmt_case("decl_family_params_ctors",
                 "family Vec (a : Type 0) (b : Type 0) : Nat -> Type 0 := nil : Vec a b 0 | cons (x : a) (y : a) : Vec a b 1\n",
                 "family Vec (a b : Type 0) : Nat -> Type 0 := nil : Vec a b 0 | cons (x y : a) : Vec a b 1\n");
  check_fmt_case("decl_cofamily",
                 "cofamily Stream (a : Type 0) := mk (head : a) (tail : Stream a)\n",
                 "cofamily Stream (a : Type 0) := mk (head : a) (tail : Stream a)\n");
  check_fmt_case("decl_state_history",
                 "state S := mk (a : Nat) (b : Nat) history (c : Nat) history (d : Nat) (e : Nat)\n",
                 "state S := mk (a b : Nat) history (c d : Nat) (e : Nat)\n");
  check_fmt_case_origin("decl_law_and_sealed",
                        ORIGIN_DOMAIN,
                        "-- before law\nlaw def rec f : Nat := 1\n\n-- before sealed\nsealed family Box (a : Type 0) := box (x : a)\n",
                        "-- before law\nlaw def rec f : Nat := 1\n\n-- before sealed\nsealed family Box (a : Type 0) := box (x : a)\n");
  check_fmt_case("decl_mutual_and_comments",
                 "-- first\nfamily Even := ez | es (o : Odd)\n-- before and\nand Odd := os (e : Even)\n",
                 "-- first\nfamily Even := ez | es (o : Odd)\n-- before and\nand Odd := os (e : Even)\n");

  /* Comment movement: inside decl, same-line trailing, trailing block, blank runs. */
  check_fmt_case("comment_inside_decl",
                 "def a : Nat :=\n  -- inside a\n  1\n",
                 "-- inside a\ndef a : Nat := 1\n");
  check_fmt_case("comment_inside_family",
                 "family T :=\n  -- ctor 1\n  c1\n  -- ctor 2\n  | c2\n",
                 "-- ctor 1\n-- ctor 2\nfamily T := c1 | c2\n");
  check_fmt_case("comment_same_line_trailing",
                 "def a : Nat := 1 -- on a\ndef b : Nat := 2 -- on b\n",
                 "-- on a\ndef a : Nat := 1\n-- on b\ndef b : Nat := 2\n");
  check_fmt_case("comment_before_inside_trailing",
                 "-- before\ndef a : Nat :=\n  -- inside\n  1 -- trailing\n",
                 "-- before\n-- inside\n-- trailing\ndef a : Nat := 1\n");
  check_fmt_case("blank_collapse_and_trim",
                 "\n\n\ndef a : Nat := 1\n\n\n\ndef b : Nat := 2\n\n\n",
                 "def a : Nat := 1\n\ndef b : Nat := 2\n");
  check_fmt_case("blank_inside_decl_dropped",
                 "def a : Nat :=\n\n\n  1\n",
                 "def a : Nat := 1\n");
  check_fmt_case("trailing_comment_block",
                 "def a : Nat := 1\n\n\n-- end 1\n-- end 2\n\n",
                 "def a : Nat := 1\n\n-- end 1\n-- end 2\n");
  check_fmt_case("detached_header_and_internal",
                 "-- file header\n\n\ndef a : Nat :=\n  -- note\n  1\n",
                 "-- file header\n\n-- note\ndef a : Nat := 1\n");

  /* Direct fmt_decls check (strips comments and blank lines). */
  check_fmt_decls_case("fmt_decls_plain",
                       "-- drop\n\ndef a : Nat := 001\n\ndef b : Nat := 2\n",
                       "def a : Nat := 1\ndef b : Nat := 2\n");
}

static void test_equality(void) {
  check_eq_case("eq_whitespace_parens", ORIGIN_PROGRAM, "def a : Nat := (f x) y\n", ORIGIN_PROGRAM, "def  a : Nat :=\n  f x y\n", 1);
  check_eq_case("eq_nat_zeros", ORIGIN_PROGRAM, "def a : Nat := 007\n", ORIGIN_PROGRAM, "def a : Nat := 7\n", 1);
  check_eq_case("eq_int_neg_zero", ORIGIN_PROGRAM, "def a : Int := -00\n", ORIGIN_PROGRAM, "def a : Int := -0\n", 1);
  check_eq_case("eq_sigma_forms", ORIGIN_PROGRAM, "def s : Type 0 := (x : A) * B\n", ORIGIN_PROGRAM, "def s : Type 0 := Sigma (x : A) B\n", 1);
  check_eq_case("eq_lam_curried", ORIGIN_PROGRAM, "def f : A := fun x => fun y => x\n", ORIGIN_PROGRAM, "def f : A := fun x y => x\n", 1);
  check_eq_case("eq_pi_grouped", ORIGIN_PROGRAM, "def t : Type 0 := (x : A) -> (y : A) -> B\n", ORIGIN_PROGRAM, "def t : Type 0 := (x y : A) -> B\n", 1);

  check_eq_case("neq_nat_vs_int_zero", ORIGIN_PROGRAM, "def a : Int := 0\n", ORIGIN_PROGRAM, "def a : Int := -0\n", 0);
  check_eq_case("neq_nat_val", ORIGIN_PROGRAM, "def a : Nat := 1\n", ORIGIN_PROGRAM, "def a : Nat := 2\n", 0);
  check_eq_case("neq_text_vs_bytes", ORIGIN_PROGRAM, "def a : T := \"a\"\n", ORIGIN_PROGRAM, "def a : T := b\"a\"\n", 0);
  check_eq_case("neq_text_val", ORIGIN_PROGRAM, "def a : Text := \"a\"\n", ORIGIN_PROGRAM, "def a : Text := \"b\"\n", 0);
  check_eq_case("neq_univ", ORIGIN_PROGRAM, "def a : Type 0 := Type 0\n", ORIGIN_PROGRAM, "def a : Type 0 := Type 1\n", 0);
  check_eq_case("neq_rec_flag", ORIGIN_PROGRAM, "def f : Nat := 1\n", ORIGIN_PROGRAM, "def rec f : Nat := 1\n", 0);
  check_eq_case("neq_law_flag", ORIGIN_DOMAIN, "def f : Nat := 1\n", ORIGIN_DOMAIN, "law def f : Nat := 1\n", 0);
  check_eq_case("neq_sealed_flag", ORIGIN_DOMAIN, "family F := c\n", ORIGIN_DOMAIN, "sealed family F := c\n", 0);
  check_eq_case("neq_state_flag", ORIGIN_PROGRAM, "family F := c\n", ORIGIN_PROGRAM, "state F := c\n", 0);
  check_eq_case("neq_history_mark", ORIGIN_PROGRAM, "state S := mk (x : Nat)\n", ORIGIN_PROGRAM, "state S := mk history (x : Nat)\n", 0);
  check_eq_case("neq_origin", ORIGIN_PROGRAM, "def a : Nat := 1\n", ORIGIN_DOMAIN, "def a : Nat := 1\n", 0);
  check_eq_case("neq_decl_count", ORIGIN_PROGRAM, "def a : Nat := 1\n", ORIGIN_PROGRAM, "def a : Nat := 1\ndef b : Nat := 2\n", 0);
  check_eq_case("neq_ctor_boundary", ORIGIN_PROGRAM, "family F := c : F\n", ORIGIN_PROGRAM, "family F := c : F [ i0 -> a ]\n", 0);
}

static void test_refusals(void) {
  static const char bad_utf8[] = "def t : Text := \"\xFF\"\n";
  check_fmt_refusal("refuse_lex_char", "def x : Nat := @\n", 17u, "PARSE_EXPECT");
  check_fmt_refusal("refuse_lex_bad_char", "def x : Nat := ?\n", 17u, "LEX_CHAR");
  check_fmt_refusal("refuse_lex_string", "def x : Text := \"unclosed\n", 26u, "LEX_STRING");
  check_fmt_refusal("refuse_lex_utf8", bad_utf8, sizeof bad_utf8 - 1u, "LEX_UTF8");
  check_fmt_refusal("refuse_parse_expect", "def x := 1\n", 11u, "PARSE_EXPECT");

  /* OOM on tiny arena. */
  {
    Arena tiny;
    Diag diag;
    FmtBuf out;
    arena_init(&tiny, 32u);
    diag_init(&diag);
    if (fmt_source(&tiny, "oom", ORIGIN_PROGRAM, "def a : Nat := 1\n", 17u, &out, &diag)) {
      fail_msg("refuse_oom", "expected OOM refusal");
    } else if (!diag.set || diag.code == NULL || strcmp(diag.code, "OOM") != 0) {
      fail_msg("refuse_oom", "wrong diag code for OOM");
    }
    arena_release(&tiny);
  }

  /* Synthetic invalid UTF-8 TERM_TEXT passed to fmt_decls reports LEX_UTF8. */
  {
    static const unsigned char invalid[] = {0xFFu, 0x80u};
    Arena arena;
    Diag diag;
    FmtBuf out;
    Term ty;
    Term body;
    Decl d;
    DeclList list;
    memset(&ty, 0, sizeof ty);
    memset(&body, 0, sizeof body);
    memset(&d, 0, sizeof d);
    ty.kind = TERM_VAR;
    ty.name = "Text";
    body.kind = TERM_TEXT;
    body.bytes = invalid;
    body.byte_len = sizeof invalid;
    d.kind = DECL_DEF;
    d.origin = ORIGIN_PROGRAM;
    d.name = "bad";
    d.type = &ty;
    d.body = &body;
    d.block_first = 0u;
    d.block_count = 1u;
    list.items = &d;
    list.count = 1u;
    list.cap = 1u;

    arena_init(&arena, FMTTOOL_ARENA_BYTES);
    diag_init(&diag);
    fmt_buf_init(&out, &arena);
    if (fmt_decls(&list, &out, &diag)) {
      fail_msg("refuse_bad_text_decls", "expected LEX_UTF8 refusal");
    } else if (!diag.set || diag.code == NULL || strcmp(diag.code, "LEX_UTF8") != 0) {
      fail_msg("refuse_bad_text_decls", "wrong diag code for synthetic bad UTF-8");
    }
    arena_release(&arena);
  }
}

static void test_sigma_at_parse_depth(void) {
  Arena arena;
  FmtBuf input;
  arena_init(&arena, FMTTOOL_ARENA_BYTES);

  /* 998 star bodies + atom C reaches PARSE_MAX_DEPTH (1000) when Sigma parses
     its innermost binder type (1 + 998 + 1 = 1000). */
  fmt_buf_init(&input, &arena);
  fmt_buf_puts(&input, "def s : ");
  for (size_t i = 0u; i < 998u; i++) {
    fmt_buf_puts(&input, i % 2u == 0u ? "(x : A) * " : "(y : B) * ");
  }
  fmt_buf_puts(&input, "C := x\n");
  fmt_buf_put(&input, "\0", 1u);
  if (input.failed) {
    fail_msg("sigma_depth_atom", "could not build input");
  } else {
    check_fmt_case("sigma_depth_atom", input.data, NULL);
  }

  /* 998 star bodies + `F A` reaches PARSE_MAX_DEPTH (1000) after fmt adds `(F A)`. */
  fmt_buf_init(&input, &arena);
  fmt_buf_puts(&input, "def s : ");
  for (size_t i = 0u; i < 998u; i++) {
    fmt_buf_puts(&input, i % 2u == 0u ? "(x : A) * " : "(y : B) * ");
  }
  fmt_buf_puts(&input, "F A := x\n");
  fmt_buf_put(&input, "\0", 1u);
  if (input.failed) {
    fail_msg("sigma_depth_app", "could not build input");
  } else {
    check_fmt_case("sigma_depth_app", input.data, NULL);
  }

  /* 1000 star bodies exceeds PARSE_MAX_DEPTH (1000) and refuses with PARSE_DEPTH. */
  fmt_buf_init(&input, &arena);
  fmt_buf_puts(&input, "def s : ");
  for (size_t i = 0u; i < 1000u; i++) {
    fmt_buf_puts(&input, "(x : A) * ");
  }
  fmt_buf_puts(&input, "C := x\n");
  if (input.failed) {
    fail_msg("sigma_depth_refuse", "could not build input");
  } else {
    check_fmt_refusal("sigma_depth_refuse", input.data, input.len, "PARSE_DEPTH");
  }

  arena_release(&arena);
}

static void test_deep_left_spines(void) {
  const size_t N = 100000u;
  size_t cap = 32u + N * 2u;
  char *src = malloc(cap);
  size_t pos = 0u;
  Arena arena;
  Diag diag;
  ParsedFile d1, d2;
  TriviaList tr1;
  TriviaList tr2;
  FmtBuf t1;
  FmtBuf t2;

  if (src == NULL) {
    fail_msg("spine_100k", "malloc failed");
    return;
  }
  memcpy(src + pos, "def s : Nat := f", 16u);
  pos += 16u;
  for (size_t i = 0u; i < N; i++) {
    src[pos++] = ' ';
    src[pos++] = 'x';
  }
  src[pos++] = '\n';
  src[pos] = '\0';

  arena_init(&arena, (size_t)256 << 20);
  diag_init(&diag);
  if (!parse_with_trivia(&arena, "spine_100k", ORIGIN_PROGRAM, src, pos, &d1, &tr1, &diag)) {
    fail_msg("spine_100k", diag.msg);
  } else if (!fmt_source(&arena, "spine_100k", ORIGIN_PROGRAM, src, pos, &t1, &diag)) {
    fail_msg("spine_100k", diag.msg);
  } else if (t1.len != pos || memcmp(t1.data, src, pos) != 0) {
    fail_msg("spine_100k", "formatted output differs from canonical spine");
  } else if (!parse_with_trivia(&arena, "spine_100k", ORIGIN_PROGRAM, t1.data, t1.len, &d2, &tr2, &diag)) {
    fail_msg("spine_100k", "reparse failed");
  } else if (!file_equal(&d1, &d2)) {
    fail_msg("spine_100k", "AST mismatch");
  } else if (!fmt_source(&arena, "spine_100k", ORIGIN_PROGRAM, t1.data, t1.len, &t2, &diag)
             || t2.len != t1.len || memcmp(t1.data, t2.data, t1.len) != 0) {
    fail_msg("spine_100k", "second format mismatch");
  }
  arena_release(&arena);
  free(src);
}

static int cmd_unit(void) {
  test_literals_and_atoms();
  test_precedence_and_parens();
  test_decls_comments_and_blanks();
  test_equality();
  test_refusals();
  test_sigma_at_parse_depth();
  test_deep_left_spines();
  if (unit_fails == 0) {
    puts("fmttool unit: ok");
    return 0;
  }
  fprintf(stderr, "fmttool unit: %d failures\n", unit_fails);
  return 1;
}

int main(int argc, char **argv) {
  if (argc == 2 && strcmp(argv[1], "unit") == 0) {
    return cmd_unit();
  }
  if (argc >= 3 && strcmp(argv[1], "fixed") == 0) {
    return cmd_fixed(argc, argv);
  }
  fputs("usage: fmttool unit\n       fmttool fixed [--domain] FILE...\n", stderr);
  return 2;
}
