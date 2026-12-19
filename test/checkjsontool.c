/* Unit tests, hint table dumper, and RFC 8259 schema verifier for
   `langc check --json` (S8 U5, docs/CHECK-JSON.md). Pure C99, TinyCC clean. */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "check_json.h"
#include "front/base.h"
#include "front/front.h"
#include "front/json.h"
#include "front/lexer.h"
#include "front/parser.h"
#include "run/run.h"

static int failures = 0;

static void fail_msg(const char *name, const char *detail) {
  fprintf(stderr, "FAIL checkjsontool %s: %s\n", name, detail);
  failures++;
}

/* Command flags passed after an Entry name belong to the script. */
static void test_cli_script_args(void) {
  static const char *const engines[] = {"native", "eval"};
  static const char expected[] = "--json\n--check\n";
  size_t i;
  for (i = 0u; i < sizeof engines / sizeof engines[0]; i++) {
    FILE *out = tmpfile();
    pid_t child;
    pid_t waited;
    int status = 0;
    char buf[sizeof expected];
    size_t len;
    if (out == NULL) {
      fail_msg("script_args", "cannot create output file");
      continue;
    }
    child = fork();
    if (child == 0) {
      if (dup2(fileno(out), STDOUT_FILENO) < 0) _exit(127);
      execl("build/langc", "langc", "--engine", engines[i], "run",
            "test/run/env.lang", "argvEcho", "--json", "--check", (char *)NULL);
      _exit(127);
    }
    if (child < 0) {
      fclose(out);
      fail_msg("script_args", "cannot start langc");
      continue;
    }
    do {
      waited = waitpid(child, &status, 0);
    } while (waited < 0 && errno == EINTR);
    rewind(out);
    len = fread(buf, 1u, sizeof buf, out);
    if (waited != child || !WIFEXITED(status) || WEXITSTATUS(status) != 0 ||
        len != sizeof expected - 1u || memcmp(buf, expected, sizeof expected - 1u) != 0) {
      fail_msg("script_args", engines[i]);
    }
    fclose(out);
  }
}

/* Minimal JsonSink that checks strict RFC 8259 syntax, rejects duplicate keys,
   and records the top-level object's key sequence and schema value. */
typedef struct {
  int kind; /* 0 = other, 1 = object, 2 = string */
  int is_top;
  char **keys;
  size_t key_count;
  size_t key_cap;
  char *text;
  size_t text_len;
} JVal;

typedef struct {
  JVal **nodes;
  size_t count;
  size_t cap;
  int oom;
  int depth;
  char top_keys[16][32];
  size_t top_key_count;
  char schema_val[64];
  int has_schema;
  int top_is_obj;
} JSinkCtx;

static JVal *j_alloc(JSinkCtx *c, int kind) {
  JVal *v = calloc(1u, sizeof *v);
  if (v == NULL) {
    c->oom = 1;
    return NULL;
  }
  v->kind = kind;
  if (c->count == c->cap) {
    size_t ncap = c->cap == 0u ? 64u : c->cap * 2u;
    JVal **nn = realloc(c->nodes, ncap * sizeof *nn);
    if (nn == NULL) {
      free(v);
      c->oom = 1;
      return NULL;
    }
    c->nodes = nn;
    c->cap = ncap;
  }
  c->nodes[c->count++] = v;
  return v;
}

static void j_free_all(JSinkCtx *c) {
  size_t i;
  for (i = 0u; i < c->count; i++) {
    size_t k;
    for (k = 0u; k < c->nodes[i]->key_count; k++) free(c->nodes[i]->keys[k]);
    free(c->nodes[i]->keys);
    free(c->nodes[i]->text);
    free(c->nodes[i]);
  }
  free(c->nodes);
}

static void *s_null(void *ctx) {
  JSinkCtx *c = ctx;
  JVal *v = j_alloc(c, 0);
  return v != NULL ? v : (void *)c;
}

static void *s_bool(void *ctx, int b) {
  (void)b;
  return s_null(ctx);
}

static void *s_num(void *ctx, const char *d, size_t len) {
  (void)d;
  (void)len;
  return s_null(ctx);
}

static void *s_text(void *ctx, const char *utf8, size_t len) {
  JSinkCtx *c = ctx;
  JVal *v = j_alloc(c, 2);
  if (v == NULL) return (void *)c;
  v->text = malloc(len + 1u);
  if (v->text == NULL) {
    c->oom = 1;
    return v;
  }
  if (len > 0u) memcpy(v->text, utf8, len);
  v->text[len] = '\0';
  v->text_len = len;
  return v;
}

static void *s_arr_new(void *ctx) {
  JSinkCtx *c = ctx;
  c->depth++;
  return s_null(ctx);
}

static void *s_arr_push(void *ctx, void *arr, void *item) {
  (void)ctx;
  (void)item;
  return arr;
}

static void *s_arr_end(void *ctx, void *arr) {
  JSinkCtx *c = ctx;
  c->depth--;
  return arr;
}

static void *s_obj_new(void *ctx) {
  JSinkCtx *c = ctx;
  JVal *v = j_alloc(c, 1);
  if (v != NULL && c->depth == 0) {
    v->is_top = 1;
    c->top_is_obj = 1;
  }
  c->depth++;
  return v != NULL ? v : (void *)c;
}

static void *s_obj_key(void *ctx, void *obj, const char *utf8, size_t len, int *dup) {
  JSinkCtx *c = ctx;
  JVal *o = obj;
  size_t i;
  char *copy;
  *dup = 0;
  if (o == (void *)c || o->kind != 1) return (void *)c;
  for (i = 0u; i < o->key_count; i++) {
    if (strlen(o->keys[i]) == len && memcmp(o->keys[i], utf8, len) == 0) {
      *dup = 1;
      return o->keys[i];
    }
  }
  if (o->key_count == o->key_cap) {
    size_t ncap = o->key_cap == 0u ? 8u : o->key_cap * 2u;
    char **nk = realloc(o->keys, ncap * sizeof *nk);
    if (nk == NULL) {
      c->oom = 1;
      return (void *)c;
    }
    o->keys = nk;
    o->key_cap = ncap;
  }
  copy = malloc(len + 1u);
  if (copy == NULL) {
    c->oom = 1;
    return (void *)c;
  }
  if (len > 0u) memcpy(copy, utf8, len);
  copy[len] = '\0';
  o->keys[o->key_count++] = copy;
  if (o->is_top) {
    if (c->top_key_count < 16u) {
      size_t n = len < 31u ? len : 31u;
      memcpy(c->top_keys[c->top_key_count], utf8, n);
      c->top_keys[c->top_key_count][n] = '\0';
    }
    c->top_key_count++;
  }
  return copy;
}

static void *s_obj_put(void *ctx, void *obj, void *key, void *item) {
  JSinkCtx *c = ctx;
  JVal *o = obj;
  JVal *v = item;
  const char *k = key;
  if (o != (void *)c && o->is_top && k != (const char *)c &&
      strcmp(k, "schema") == 0 && v != (void *)c && v->kind == 2 && v->text != NULL) {
    size_t n = v->text_len < 63u ? v->text_len : 63u;
    memcpy(c->schema_val, v->text, n);
    c->schema_val[n] = '\0';
    c->has_schema = 1;
  }
  return obj;
}

static void *s_obj_end(void *ctx, void *obj) {
  JSinkCtx *c = ctx;
  c->depth--;
  return obj;
}

/* Verifies that BUF[0..LEN) is one single-line valid UTF-8 RFC 8259 JSON
   object terminated by one LF, with exact errand-check-v1 top-level keys. */
static int verify_schema_line(const char *buf, size_t len, const char **why) {
  static const char *const WANT_KEYS[5] = {
    "schema", "ok", "counts", "entries", "diagnostics"
  };
  JSinkCtx ctx;
  JsonSink sink;
  JsonError err;
  char *scratch;
  void *root;
  size_t i;

  if (len < 2u || buf[len - 1u] != '\n') {
    *why = "output does not end with LF";
    return 0;
  }
  for (i = 0u; i + 1u < len; i++) {
    if (buf[i] == '\n' || buf[i] == '\r') {
      *why = "output is not a single line";
      return 0;
    }
  }
  if (!utf8_valid((const unsigned char *)buf, len)) {
    *why = "output is not valid UTF-8";
    return 0;
  }
  scratch = malloc(len + 1u);
  if (scratch == NULL) {
    *why = "out of memory";
    return 0;
  }
  memset(&ctx, 0, sizeof ctx);
  memset(&err, 0, sizeof err);
  sink.ctx = &ctx;
  sink.null_value = s_null;
  sink.bool_value = s_bool;
  sink.int_value = s_num;
  sink.decimal_value = s_num;
  sink.text_value = s_text;
  sink.array_new = s_arr_new;
  sink.array_push = s_arr_push;
  sink.array_end = s_arr_end;
  sink.object_new = s_obj_new;
  sink.object_key = s_obj_key;
  sink.object_put = s_obj_put;
  sink.object_end = s_obj_end;

  root = json_parse(buf, len - 1u, scratch, &sink, &err);
  free(scratch);
  if (root == NULL || ctx.oom) {
    j_free_all(&ctx);
    *why = "json_parse rejected output";
    return 0;
  }
  if (!ctx.top_is_obj || ctx.top_key_count != 5u) {
    j_free_all(&ctx);
    *why = "top-level object must have 5 keys";
    return 0;
  }
  for (i = 0u; i < 5u; i++) {
    if (strcmp(ctx.top_keys[i], WANT_KEYS[i]) != 0) {
      j_free_all(&ctx);
      *why = "top-level key order mismatch";
      return 0;
    }
  }
  if (!ctx.has_schema || strcmp(ctx.schema_val, "errand-check-v1") != 0) {
    j_free_all(&ctx);
    *why = "schema is not errand-check-v1";
    return 0;
  }
  j_free_all(&ctx);
  return 1;
}

static char *read_tmp_all(FILE *f, size_t *out_len) {
  long pos;
  char *buf;
  size_t got;
  if (fflush(f) != 0) return NULL;
  if (fseek(f, 0, SEEK_END) != 0) return NULL;
  pos = ftell(f);
  if (pos < 0) return NULL;
  if (fseek(f, 0, SEEK_SET) != 0) return NULL;
  buf = malloc((size_t)pos + 1u);
  if (buf == NULL) return NULL;
  got = pos == 0 ? 0u : fread(buf, 1u, (size_t)pos, f);
  buf[got] = '\0';
  *out_len = got;
  return buf;
}

static void check_quote_case(const char *name, const char *in, size_t in_len, const char *want) {
  FILE *f = tmpfile();
  char *got;
  size_t got_len = 0u;
  if (f == NULL) {
    fail_msg(name, "tmpfile failed");
    return;
  }
  if (!check_json_put_string_n(f, in, in_len)) {
    fclose(f);
    fail_msg(name, "check_json_put_string_n returned 0");
    return;
  }
  got = read_tmp_all(f, &got_len);
  fclose(f);
  if (got == NULL) {
    fail_msg(name, "read_tmp_all failed");
    return;
  }
  if (got_len != strlen(want) || memcmp(got, want, got_len) != 0) {
    fprintf(stderr, "FAIL checkjsontool %s: want=%s got=%s\n", name, want, got);
    failures++;
  }
  free(got);
}

static void test_string_escaping(void) {
  char long_in[700];
  size_t i;
  FILE *f;
  char *got;
  size_t got_len = 0u;
  char *scratch;
  JSinkCtx ctx;
  JsonSink sink;
  JsonError err;
  void *root;

  check_quote_case("quote_null", NULL, 5u, "\"\"");
  check_quote_case("quote_empty", "", 0u, "\"\"");
  check_quote_case("quote_ascii", "hello", 5u, "\"hello\"");
  check_quote_case("quote_escapes", "a\"b\\c\bd\fe\nf\rg\th", 15u, "\"a\\\"b\\\\c\\bd\\fe\\nf\\rg\\th\"");
  check_quote_case("quote_ctrl", "\x00\x01\x1f", 3u, "\"\\u0000\\u0001\\u001f\"");
  check_quote_case("quote_utf8_ok", "caf\xC3\xA9\xE2\x9C\x93\xF0\x9F\x98\x80", 12u, "\"caf\xC3\xA9\xE2\x9C\x93\xF0\x9F\x98\x80\"");
  check_quote_case("quote_utf8_lone_cont", "a\x80" "b", 3u, "\"a\xEF\xBF\xBD" "b\"");
  check_quote_case("quote_utf8_ff", "\xFF", 1u, "\"\xEF\xBF\xBD\"");
  check_quote_case("quote_utf8_overlong", "\xC0\xAF", 2u, "\"\xEF\xBF\xBD\xEF\xBF\xBD\"");
  check_quote_case("quote_utf8_surrogate", "\xED\xA0\x80", 3u, "\"\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD\"");
  check_quote_case("quote_utf8_trunc", "\xE2\x9C", 2u, "\"\xEF\xBF\xBD\xEF\xBF\xBD\"");

  /* Cross the 256-byte internal chunk boundary with multi-byte UTF-8 and escapes. */
  for (i = 0u; i < 690u; i += 6u) {
    long_in[i + 0u] = 'a';
    long_in[i + 1u] = '"';
    long_in[i + 2u] = '\n';
    long_in[i + 3u] = (char)0xC3;
    long_in[i + 4u] = (char)0xA9;
    long_in[i + 5u] = (char)0xFF;
  }
  f = tmpfile();
  if (f == NULL || !check_json_put_string_n(f, long_in, 690u)) {
    if (f != NULL) fclose(f);
    fail_msg("quote_long", "write failed");
    return;
  }
  got = read_tmp_all(f, &got_len);
  fclose(f);
  if (got == NULL || !utf8_valid((const unsigned char *)got, got_len)) {
    fail_msg("quote_long", "invalid UTF-8");
    free(got);
    return;
  }
  scratch = malloc(got_len + 1u);
  memset(&ctx, 0, sizeof ctx);
  memset(&err, 0, sizeof err);
  sink.ctx = &ctx;
  sink.null_value = s_null;
  sink.bool_value = s_bool;
  sink.int_value = s_num;
  sink.decimal_value = s_num;
  sink.text_value = s_text;
  sink.array_new = s_arr_new;
  sink.array_push = s_arr_push;
  sink.array_end = s_arr_end;
  sink.object_new = s_obj_new;
  sink.object_key = s_obj_key;
  sink.object_put = s_obj_put;
  sink.object_end = s_obj_end;
  root = scratch != NULL ? json_parse(got, got_len, scratch, &sink, &err) : NULL;
  if (root == NULL) fail_msg("quote_long", "json_parse failed on chunked string");
  j_free_all(&ctx);
  free(scratch);
  free(got);
}

static void test_hints(void) {
  size_t n = check_json_hint_count();
  const char *fb = check_json_hint_fallback();
  size_t i;

  if (n == 0u) {
    fail_msg("hints_empty", "hint table is empty");
    return;
  }
  if (strcmp(fb, "Read the message, correct the named definition, then run langc check again.") != 0) {
    fail_msg("hints_fallback_text", fb);
  }
  for (i = 0u; i < n; i++) {
    const char *c = check_json_hint_code_at(i);
    const char *h = check_json_hint_text_at(i);
    size_t hlen;
    size_t j;
    if (c == NULL || c[0] == '\0' || h == NULL || h[0] == '\0') {
      fail_msg("hints_null_row", "empty code or hint");
      continue;
    }
    hlen = strlen(h);
    if (h[0] < 'A' || h[0] > 'Z' || h[hlen - 1u] != '.') {
      fail_msg("hints_sentence", c);
    }
    for (j = 0u; j < hlen; j++) {
      if (h[j] == '\n' || h[j] == '\r') fail_msg("hints_newline", c);
      if (j + 2u < hlen && (unsigned char)h[j] == 0xE2u && (unsigned char)h[j + 1u] == 0x80u &&
          ((unsigned char)h[j + 2u] == 0x93u || (unsigned char)h[j + 2u] == 0x94u)) {
        fail_msg("hints_dash", c);
      }
    }
    if (strcmp(check_json_hint(c), h) != 0) {
      fail_msg("hints_lookup", c);
    }
    if (i + 1u < n) {
      const char *next = check_json_hint_code_at(i + 1u);
      if (strcmp(c, next) >= 0) {
        fail_msg("hints_order", c);
      }
    }
  }
  if (check_json_hint_code_at(n) != NULL || check_json_hint_text_at(n) != NULL) {
    fail_msg("hints_oob", "expected NULL at index n");
  }
  if (strcmp(check_json_hint("NO_SUCH_CODE"), fb) != 0) fail_msg("hints_unknown", "expected fallback");
  if (strcmp(check_json_hint("AAA_UNKNOWN"), fb) != 0) fail_msg("hints_low", "expected fallback");
  if (strcmp(check_json_hint("ZZZ_UNKNOWN"), fb) != 0) fail_msg("hints_high", "expected fallback");
  if (strcmp(check_json_hint(""), fb) != 0) fail_msg("hints_empty_code", "expected fallback");
  if (strcmp(check_json_hint(NULL), fb) != 0) fail_msg("hints_null_code", "expected fallback");
}

static void test_diag_pos(void) {
  Diag d;
  Arena arena;
  TokenList toks;
  DeclList decls;

  diag_init(&d);
  if (d.line != 0 || d.col != 0) fail_msg("diag_init", "expected 0:0");
  diag_fail_at(&d, "LEX_CHAR", NULL, 3, 7, "first");
  diag_fail_at(&d, "PARSE_EXPECT", "x", 9, 2, "second");
  if (!d.set || strcmp(d.code, "LEX_CHAR") != 0 || d.line != 3 || d.col != 7) {
    fail_msg("diag_first_wins", "first failure must win");
  }

  arena_init(&arena, (size_t)1 << 20);
  diag_init(&d);
  if (lex_source(&arena, "t.lang", "def a : Nat := 1\ndef b : Nat := ?\n", 34u, &toks, &d) != 0 ||
      strcmp(d.code, "LEX_CHAR") != 0 || d.line != 2 || d.col != 16) {
    fail_msg("diag_lex_pos", "expected LEX_CHAR at 2:16");
  }
  diag_init(&d);
  if (lex_source(&arena, "t.lang", "def a : Nat := (1\n", 18u, &toks, &d) == 0) {
    fail_msg("diag_parse_lex", "unexpected lex fail");
  } else {
    memset(&decls, 0, sizeof decls);
    if (parse_source(&arena, "t.lang", ORIGIN_PROGRAM, &toks, &decls, &d) != 0 ||
        strcmp(d.code, "PARSE_EXPECT") != 0 || strcmp(d.def, "a") != 0 || d.line != 2 || d.col != 1) {
      fail_msg("diag_parse_pos", "expected PARSE_EXPECT for a at 2:1");
    }
  }
  arena_release(&arena);
}

static void expect_contains(const char *name, const char *haystack, const char *needle) {
  if (strstr(haystack, needle) == NULL) {
    fprintf(stderr, "FAIL checkjsontool %s: missing '%s' in %s", name, needle, haystack);
    failures++;
  }
}

static void run_source(const char *name, CheckMode mode, const char *domain, const char *src, size_t arena_bytes, int want_rc, const char *const *needles, size_t needle_count, const char *file) {
  Arena arena;
  Diag diag;
  FILE *f;
  char *got;
  size_t got_len = 0u;
  int rc;
  const char *why = NULL;
  size_t i;

  arena_init(&arena, arena_bytes);
  diag_init(&diag);
  f = tmpfile();
  if (f == NULL) {
    arena_release(&arena);
    fail_msg(name, "tmpfile failed");
    return;
  }
  rc = file != NULL
    ? check_json_file(&arena, mode, file, src, strlen(src), f, &diag)
    : domain != NULL
    ? check_json_run_domain(&arena, mode, "unit.lang", domain, src, strlen(src), f, &diag)
    : check_json_run(&arena, mode, "unit.lang", src, strlen(src), f, &diag);
  got = read_tmp_all(f, &got_len);
  fclose(f);
  arena_release(&arena);

  if (got == NULL) {
    fail_msg(name, "read_tmp_all failed");
    return;
  }
  if (rc != want_rc) {
    fprintf(stderr, "FAIL checkjsontool %s: want rc=%d got rc=%d out=%s", name, want_rc, rc, got);
    failures++;
  } else if (!verify_schema_line(got, got_len, &why)) {
    fprintf(stderr, "FAIL checkjsontool %s: schema error (%s): %s", name, why, got);
    failures++;
  } else {
    for (i = 0u; i < needle_count; i++) {
      expect_contains(name, got, needles[i]);
    }
  }
  free(got);
}

static void run_case(const char *name, CheckMode mode, const char *domain, const char *src, size_t arena_bytes, int want_rc, const char *const *needles, size_t needle_count) {
  run_source(name, mode, domain, src, arena_bytes, want_rc, needles, needle_count, NULL);
}

static void test_check_json_run(void) {
  char entry_needles_buf[2][128];
  const char *ok_needles[] = {
    "\"ok\":true", "\"parsed\":2,\"typed\":2,\"laws\":0", "\"entries\":[]", "\"diagnostics\":[]"
  };
  const char *lex_needles[] = {
    "\"ok\":false", "\"parsed\":0,\"typed\":0,\"laws\":0,\"domain\":{\"defs\":0,\"laws\":0}",
    "\"entries\":[]", "\"code\":\"LEX_CHAR\",\"def\":\"\",\"line\":2,\"col\":16"
  };
  const char *parse_needles[] = {
    "\"ok\":false", "\"parsed\":0,\"typed\":0,\"laws\":0,\"domain\":{\"defs\":0,\"laws\":0}",
    "\"code\":\"PARSE_EXPECT\",\"def\":\"x\",\"line\":2,\"col\":1"
  };
  const char *prefix_needles[] = {
    "\"ok\":false", "\"parsed\":3,\"typed\":2,\"laws\":0",
    "\"entries\":[]", "\"code\":\"TYPE_MISMATCH\",\"def\":\"bad\",\"line\":4,\"col\":1"
  };
  const char *dup_needles[] = {
    "\"ok\":false", "\"parsed\":2,\"typed\":1,\"laws\":0",
    "\"code\":\"REFUSE_NAME\",\"def\":\"dup\",\"line\":3,\"col\":1"
  };
  const char *law_needles[] = {
    "\"ok\":true", "\"parsed\":1,\"typed\":1,\"laws\":0", ",\"laws\":1}"
  };
  const char *oom_needles[] = {
    "\"ok\":false", "\"parsed\":0,\"typed\":0,\"laws\":0,\"domain\":{\"defs\":0,\"laws\":0}",
    "\"code\":\"OOM\",\"def\":\"\",\"line\":null,\"col\":null"
  };
  const char *entry_needles[4];
  const char *entry_fail_needles[] = {
    "\"ok\":false", "\"parsed\":2,\"typed\":1,\"laws\":0", "\"entries\":[]",
    "\"code\":\"TYPE_MISMATCH\",\"def\":\"bad\",\"line\":2,\"col\":1"
  };

  run_case("run_ok", CHECK_GUEST, NULL,
           "def a : Nat := 1\ndef b : Nat := a\n",
           (size_t)1 << 26, 0, ok_needles, 4u);

  const char *inline_import[] = {"\"ok\":false", "\"code\":\"IMPORT_SOURCE\"", "\"line\":1,\"col\":1"};
  run_case("inline_import", CHECK_GUEST, NULL,
           "import \"test/import/lib/config.lang\"\n",
           (size_t)1 << 26, 1, inline_import, 3u);
  const char *file_ok[] = {"\"ok\":true", "\"parsed\":8,\"typed\":8", "\"diagnostics\":[]"};
  const char *file_bad[] = {"\"ok\":false", "\"code\":\"IMPORT_NAME\"", "\"line\":1,\"col\":27"};
  run_source("file_import", CHECK_GUEST, NULL,
             "import \"lib/nested.lang\" (defaultPath)\nimport \"lib/./config.lang\"\ndef p : Option FsPath := defaultPath\n",
             (size_t)1 << 26, 0, file_ok, 3u, "test/import/nested.lang");
  run_source("file_unknown", CHECK_GUEST, NULL, "import \"lib/nested.lang\" (notHere)\n",
             (size_t)1 << 26, 1, file_bad, 3u, "test/import/nested.lang");

  snprintf(entry_needles_buf[0], sizeof entry_needles_buf[0],
           "{\"kind\":\"entry\",\"name\":\"e1\",\"budget\":128,\"cleanup\":%u,\"statecap\":null,\"peak\":%llu}",
           (unsigned)RUN_CLEANUP_FUEL_MAX, (unsigned long long)(128ULL + RUN_FIXED_BYTES));
  snprintf(entry_needles_buf[1], sizeof entry_needles_buf[1],
           "{\"kind\":\"serve\",\"name\":\"s1\",\"budget\":4096,\"cleanup\":8,\"statecap\":512,\"peak\":%llu}",
           (unsigned long long)(4096ULL + RUN_FIXED_BYTES));
  entry_needles[0] = "\"ok\":true";
  entry_needles[1] = entry_needles_buf[0];
  entry_needles[2] = entry_needles_buf[1];
  entry_needles[3] = "\"diagnostics\":[]";
  run_case("run_entries", CHECK_GUEST, NULL,
           "def e1 : Entry := entryOf 128 999 (scriptPure ExitCode (exitCodeOf 0)) (fun (_ : Interrupt) => exit ExitCode (exitCodeOf 130))\n"
           "def s1 : Serve := serveOf 4096 8 (frameLines 1024) 512 (pack Nat (pair 0 (pair (fun (s : Nat) (_ : StdinFrame) => scPure (Sum ExitCode Nat) (inr s)) (fun (_ : Nat) (_ : StdinEnd) => scPure ExitCode (exitCodeOf 0))))) (fun (_ : Interrupt) => exit ExitCode (exitCodeOf 130))\n",
           (size_t)1 << 26, 0, entry_needles, 4u);

  run_case("run_entry_then_fail", CHECK_GUEST, NULL,
           "def e1 : Entry := entryOf 128 0 (scriptPure ExitCode (exitCodeOf 0)) (fun (_ : Interrupt) => exit ExitCode (exitCodeOf 130))\n"
           "def bad : Nat := true\n",
           (size_t)1 << 26, 1, entry_fail_needles, 4u);

  run_case("run_lex", CHECK_GUEST, NULL,
           "def a : Nat := 1\ndef b : Nat := ?\n",
           (size_t)1 << 26, 1, lex_needles, 4u);

  run_case("run_parse", CHECK_GUEST, NULL,
           "def x : Nat := (natAdd 1 2\n",
           (size_t)1 << 26, 1, parse_needles, 3u);

  run_case("run_prefix_check", CHECK_GUEST, NULL,
           "def a : Nat := 1\n"
           "def b : Nat := 2\n"
           "\n"
           "def bad : Nat := true\n",
           (size_t)1 << 26, 1, prefix_needles, 4u);

  run_case("run_dup_name", CHECK_GUEST, NULL,
           "def dup : Nat := 1\n"
           "\n"
           "def dup : Nat := 2\n",
           (size_t)1 << 26, 1, dup_needles, 3u);

  run_case("run_domain_law", CHECK_GUEST,
           "law def unitDomainLaw : Path Nat 0 0 := refl\n",
           "def a : Nat := 1\n",
           (size_t)1 << 26, 0, law_needles, 3u);

  run_case("run_oom", CHECK_GUEST, NULL,
           "def a : Nat := 1\n",
           64u, 1, oom_needles, 3u);
}

static int cmd_hints(void) {
  size_t n = check_json_hint_count();
  size_t i;
  for (i = 0u; i < n; i++) {
    const char *c = check_json_hint_code_at(i);
    const char *h = check_json_hint_text_at(i);
    if (c == NULL || h == NULL || h[0] == '\0') return 1;
    if (i > 0u && strcmp(check_json_hint_code_at(i - 1u), c) >= 0) return 1;
    puts(c);
  }
  return 0;
}

static int cmd_hints_table(void) {
  size_t n = check_json_hint_count();
  const char *fb = check_json_hint_fallback();
  size_t i;
  if (fb == NULL || fb[0] == '\0') return 1;
  for (i = 0u; i < n; i++) {
    const char *c = check_json_hint_code_at(i);
    const char *h = check_json_hint_text_at(i);
    if (c == NULL || h == NULL || h[0] == '\0') return 1;
    if (i > 0u && strcmp(check_json_hint_code_at(i - 1u), c) >= 0) return 1;
    printf("%s\t%s\n", c, h);
  }
  printf("*\t%s\n", fb);
  return 0;
}

static int cmd_parse_json(const char *path) {
  FILE *in = path != NULL ? fopen(path, "rb") : stdin;
  char *buf = NULL;
  size_t len = 0u;
  size_t cap = 0u;
  const char *why = NULL;
  int ok;

  if (in == NULL) {
    fprintf(stderr, "checkjsontool parse-json: cannot open %s\n", path);
    return 1;
  }
  for (;;) {
    size_t got;
    if (len + 4096u > cap) {
      size_t ncap = cap == 0u ? 4096u : cap * 2u;
      char *nb = realloc(buf, ncap);
      if (nb == NULL) {
        free(buf);
        if (path != NULL) fclose(in);
        fprintf(stderr, "checkjsontool parse-json: out of memory\n");
        return 1;
      }
      buf = nb;
      cap = ncap;
    }
    got = fread(buf + len, 1u, cap - len, in);
    len += got;
    if (got == 0u) break;
  }
  if (path != NULL) fclose(in);
  ok = verify_schema_line(buf == NULL ? "" : buf, len, &why);
  free(buf);
  if (!ok) {
    fprintf(stderr, "checkjsontool parse-json: %s\n", why);
    return 1;
  }
  return 0;
}

int main(int argc, char **argv) {
  if (argc == 2 && strcmp(argv[1], "unit") == 0) {
    test_string_escaping();
    test_hints();
    test_diag_pos();
    test_check_json_run();
    test_cli_script_args();
    if (failures == 0) {
      puts("checkjsontool unit: ok");
      return 0;
    }
    fprintf(stderr, "checkjsontool unit: %d failures\n", failures);
    return 1;
  }
  if (argc == 2 && strcmp(argv[1], "hints") == 0) {
    return cmd_hints();
  }
  if (argc == 2 && strcmp(argv[1], "hints-table") == 0) {
    return cmd_hints_table();
  }
  if ((argc == 2 || argc == 3) && strcmp(argv[1], "parse-json") == 0) {
    return cmd_parse_json(argc == 3 ? argv[2] : NULL);
  }
  fprintf(stderr, "usage: checkjsontool unit | hints | hints-table | parse-json [FILE]\n");
  return 2;
}
