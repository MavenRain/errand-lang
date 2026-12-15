/* The libtcc in-memory probe of slice S1 (docs/PLAN.md T3, Q-S1-9).
   Links the ELF libtcc archive, compiles a C string in memory, relocates it,
   calls its entry (with one host callback via tcc_add_symbol), and checks
   that invalid C text is refused.
   Exit 0: PROBE OK. Exit 1: a step failed. Exit 2: usage. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <libtcc.h>

#ifndef TCC_LIB_DIR
#error "Makefile gives TCC_LIB_DIR, the directory of libtcc1.a and include/"
#endif

static const char PROG_OK[] =
  "extern unsigned long long host_add(unsigned long long a, unsigned long long b);\n"
  "unsigned long long errand_entry(unsigned long long x, unsigned long long y) {\n"
  "  return host_add(x, y) + 2ULL;\n"
  "}\n";

static const char PROG_BAD[] =
  "int broken( { return ; }\n";

typedef struct {
  int count;
  char first[160];
} ErrBox;

static void on_error(void *opaque, const char *msg) {
  ErrBox *e = (ErrBox *)opaque;
  if (e->count == 0 && msg != NULL) {
    size_t n = strlen(msg);
    if (n >= sizeof e->first) n = sizeof e->first - 1u;
    memcpy(e->first, msg, n);
    e->first[n] = '\0';
  }
  e->count++;
}

static unsigned long long host_add(unsigned long long a, unsigned long long b) {
  return a + b;
}

typedef unsigned long long (*EntryFn)(unsigned long long, unsigned long long);

static int fail(const char *step, const char *msg) {
  printf("PROBE FAIL %s %s\n", step, msg != NULL ? msg : "error");
  return 1;
}

static int run_ok(void) {
  TCCState *s = tcc_new();
  ErrBox err;
  void *sym;
  EntryFn fn;
  unsigned long long got;
  memset(&err, 0, sizeof err);
  if (s == NULL) return fail("new", "tcc_new-null");
  tcc_set_error_func(s, &err, on_error);
  tcc_set_lib_path(s, TCC_LIB_DIR);
  if (tcc_set_output_type(s, TCC_OUTPUT_MEMORY) != 0) {
    tcc_delete(s);
    return fail("output-type", err.first);
  }
  if (tcc_compile_string(s, PROG_OK) != 0) {
    tcc_delete(s);
    return fail("compile", err.first);
  }
  if (tcc_add_symbol(s, "host_add", (const void *)host_add) != 0) {
    tcc_delete(s);
    return fail("add-symbol", err.first);
  }
  if (tcc_relocate(s) < 0) {
    tcc_delete(s);
    return fail("relocate", err.first);
  }
  sym = tcc_get_symbol(s, "errand_entry");
  if (sym == NULL) {
    tcc_delete(s);
    return fail("get-symbol", "missing-errand_entry");
  }
  /* Copy the function pointer via memcpy to satisfy ISO C99 strict checks. */
  memcpy(&fn, &sym, sizeof fn);
  got = fn(19ULL, 21ULL);
  tcc_delete(s);
  if (got != 42ULL) {
    printf("PROBE FAIL result got-%llu-want-42\n", got);
    return 1;
  }
  return 0;
}

static int run_bad_control(void) {
  TCCState *s = tcc_new();
  ErrBox err;
  int rc;
  memset(&err, 0, sizeof err);
  if (s == NULL) return fail("control-new", "tcc_new-null");
  tcc_set_error_func(s, &err, on_error);
  tcc_set_lib_path(s, TCC_LIB_DIR);
  if (tcc_set_output_type(s, TCC_OUTPUT_MEMORY) != 0) {
    tcc_delete(s);
    return fail("control-output-type", err.first);
  }
  rc = tcc_compile_string(s, PROG_BAD);
  tcc_delete(s);
  if (rc == 0) return fail("control-compile", "accepted-invalid-c");
  if (err.count == 0) return fail("control-error", "no-error-callback");
  return 0;
}

int main(int argc, char **argv) {
  (void)argv;
  if (argc != 1) {
    fputs("usage: libtcc-probe\n", stderr);
    return 2;
  }
  if (run_ok() != 0) return 1;
  if (run_bad_control() != 0) return 1;
  printf("PROBE OK libtcc result 42 control refused\n");
  return 0;
}
