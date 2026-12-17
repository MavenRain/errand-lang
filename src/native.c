/* The native back end (errand-lang S6 U3, port of notary-lang src/native.c).
   The C99 text of src/c99.c goes to a memory stream (open_memstream, POSIX
   2008). Then libtcc compiles it in process:
   - native_write compiles the driver form with TCC_OUTPUT_EXE and writes an
     executable file (`langc build PROG -o OUT`).
   - native_run_entry compiles the library form in memory with
     TCC_OUTPUT_MEMORY and -nostdlib (Q-S6-3 (a)), binds memcpy, memmove and
     memset from host libc, and calls errand_ir_call (`langc irrun`).
   - native_start_us measures the median tcc_new + compile + relocate time
     over REPS runs (`langc irrun PROG --time REPS`).
   - native_value_start_us measures the median native_value_load time of a
     Value-model module (`langc --engine native ir PROG DEF --time REPS`),
     the start cost of the native engine for `langc run`. */
#define _POSIX_C_SOURCE 200809L
#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <libtcc.h>

#include "c99.h"
#include "front/rt_abi.h"
#include "native.h"

#ifndef TCC_LIB_DIR
#error "the Makefile gives TCC_LIB_DIR, the directory of libtcc1.a and include/"
#endif
#ifndef ERRAND_RT_LIB
#error "the Makefile gives ERRAND_RT_LIB, the path to the runtime archive"
#endif

typedef struct {
  FILE *err;
  int set;
} NativeErr;

typedef uint64_t (*IrCallFn)(uint64_t, const uint64_t *, uint64_t *);

/* The first libtcc message is the BUILD_TCC line; later ones add nothing. */
static void native_tcc_error(void *opaque, const char *msg) {
  NativeErr *e = opaque;
  if (!e->set) fprintf(e->err, "langc: BUILD_TCC: -: %s\n", msg);
  e->set = 1;
}

static char *emit_c99_text(const IrProgram *prog, int lib, FILE *err) {
  char *text = NULL;
  size_t len = 0;
  FILE *mem = open_memstream(&text, &len);
  int ok = mem != NULL && (lib ? c99_write_lib(prog, mem, err) : c99_write(prog, mem, err));
  int closed = mem == NULL || fclose(mem) == 0;
  if (mem == NULL || !closed) fputs("langc: IO: -: no memory stream for the C99 source\n", err);
  if (ok && closed && text != NULL) return text;
  free(text);
  return NULL;
}

/* On macOS libtcc passes the output name to the signing command.
   For a path outside the simple name set, give the signer a private
   relative name. Move the signed file within its destination directory.
   This runs only in the single-threaded build command. */
static int native_private_name(const char *path) {
#ifdef __APPLE__
  static const char simple[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_./-";
  return path[0] == '-' || path[strspn(path, simple)] != '\0';
#else
  (void)path;
  return 0;
#endif
}

static int native_output(TCCState *s, const char *path) {
#ifdef __APPLE__
  if (native_private_name(path)) {
    const char *slash = strrchr(path, '/');
    const char *leaf = slash != NULL ? slash + 1 : path;
    char dir[] = ".langc.XXXXXX";
    char file[sizeof dir + sizeof "/exe"];
    int saved = -1;
    int ok = 0;
    if (*leaf == '\0') return 0;
    if (slash != NULL) {
      char *parent = strndup(path, (size_t)(leaf - path));
      if (parent == NULL) return 0;
      saved = open(".", O_RDONLY | O_CLOEXEC);
      if (saved < 0 || chdir(parent) != 0) {
        if (saved >= 0) (void)close(saved);
        free(parent);
        return 0;
      }
      free(parent);
    }
    if (mkdtemp(dir) != NULL) {
      (void)snprintf(file, sizeof file, "%s/exe", dir);
      ok = tcc_output_file(s, file) == 0 && rename(file, leaf) == 0;
      if (!ok) (void)unlink(file);
      (void)rmdir(dir);
    }
    if (saved >= 0) {
      int rc;
      do {
        rc = fchdir(saved);
      } while (rc != 0 && errno == EINTR);
      if (rc != 0) ok = 0;
      (void)close(saved);
    }
    return ok;
  }
#endif
  return tcc_output_file(s, path) == 0;
}

static int native_compile_exe(const char *text, const char *out_path, NativeErr *e) {
  TCCState *s = tcc_new();
  int ok = s != NULL;
  if (s == NULL) native_tcc_error(e, "tcc_new failed");
  if (ok) {
    tcc_set_error_func(s, e, native_tcc_error);
    tcc_set_lib_path(s, TCC_LIB_DIR);
    ok = tcc_set_options(s, "-w") == 0 && tcc_set_output_type(s, TCC_OUTPUT_EXE) == 0 &&
         tcc_compile_string(s, text) == 0 && native_output(s, out_path);
    tcc_delete(s);
  }
  if (!ok) native_tcc_error(e, "libtcc failed");
  return ok;
}

static const void *fn_ptr_mem3(void *(*fn)(void *, const void *, size_t)) {
  const void *p = NULL;
  memcpy(&p, &fn, sizeof p);
  return p;
}

static const void *fn_ptr_memset(void *(*fn)(void *, int, size_t)) {
  const void *p = NULL;
  memcpy(&p, &fn, sizeof p);
  return p;
}

static uint64_t diff_us(struct timespec t0, struct timespec t1) {
  uint64_t s0 = t0.tv_sec > 0 ? (uint64_t)t0.tv_sec : 0u;
  uint64_t s1 = t1.tv_sec > 0 ? (uint64_t)t1.tv_sec : 0u;
  uint64_t n0 = t0.tv_nsec > 0 ? (uint64_t)t0.tv_nsec : 0u;
  uint64_t n1 = t1.tv_nsec > 0 ? (uint64_t)t1.tv_nsec : 0u;
  uint64_t ns0 = s0 * 1000000000u + n0;
  uint64_t ns1 = s1 * 1000000000u + n1;
  return ns1 > ns0 ? (ns1 - ns0) / 1000u : 0u;
}

static int native_compile_mem(const char *text, NativeErr *e, TCCState **out_state, void **out_sym,
                              uint64_t *elapsed_out) {
  struct timespec t0;
  struct timespec t1;
  TCCState *s;
  void *sym = NULL;
  int ok;
  if (elapsed_out != NULL) clock_gettime(CLOCK_MONOTONIC, &t0);
  s = tcc_new();
  ok = s != NULL;
  if (s == NULL) native_tcc_error(e, "tcc_new failed");
  if (ok) {
    tcc_set_error_func(s, e, native_tcc_error);
    tcc_set_lib_path(s, TCC_LIB_DIR);
    ok = tcc_set_options(s, "-nostdlib -w") == 0 &&
         tcc_set_output_type(s, TCC_OUTPUT_MEMORY) == 0 &&
         tcc_compile_string(s, text) == 0 &&
         tcc_add_symbol(s, "memcpy", fn_ptr_mem3((memcpy))) == 0 &&
         tcc_add_symbol(s, "memmove", fn_ptr_mem3((memmove))) == 0 &&
         tcc_add_symbol(s, "memset", fn_ptr_memset((memset))) == 0 &&
         tcc_relocate(s) >= 0;
  }
  if (elapsed_out != NULL) {
    clock_gettime(CLOCK_MONOTONIC, &t1);
    *elapsed_out = diff_us(t0, t1);
  }
  if (ok) {
    sym = tcc_get_symbol(s, "errand_ir_call");
    if (sym == NULL) {
      native_tcc_error(e, "missing errand_ir_call");
      ok = 0;
    }
  }
  if (!ok) {
    if (s != NULL) tcc_delete(s);
    native_tcc_error(e, "libtcc failed");
    return 0;
  }
  *out_state = s;
  *out_sym = sym;
  return 1;
}

int native_write(const IrProgram *prog, const char *out_path, FILE *err) {
  NativeErr e = {err, 0};
  char *text = emit_c99_text(prog, 0, err);
  int ok = text != NULL && native_compile_exe(text, out_path, &e);
  free(text);
  return ok;
}

int native_run_entry(const IrProgram *prog, uint64_t index, const uint64_t *args,
                     uint64_t *value, uint64_t *status, FILE *err) {
  NativeErr e = {err, 0};
  char *text = emit_c99_text(prog, 1, err);
  TCCState *s = NULL;
  void *sym = NULL;
  IrCallFn fn = NULL;
  uint64_t dummy = 0u;
  int ok = text != NULL && native_compile_mem(text, &e, &s, &sym, NULL);
  free(text);
  if (!ok) return 0;
  memcpy(&fn, &sym, sizeof fn);
  *status = 0u;
  *value = fn(index, args != NULL ? args : &dummy, status);
  tcc_delete(s);
  return 1;
}

/* Sorts SAMPLES[0..REPS) (insertion sort, REPS is 1 to 31) and gives the
   median. */
static uint64_t native_median_us(uint64_t *samples, unsigned reps) {
  unsigned i;
  unsigned j;
  for (i = 1u; i < reps; i++) {
    uint64_t key = samples[i];
    j = i;
    while (j > 0u && samples[j - 1u] > key) {
      samples[j] = samples[j - 1u];
      j--;
    }
    samples[j] = key;
  }
  return (reps % 2u == 1u) ? samples[reps / 2u] : (samples[reps / 2u - 1u] + samples[reps / 2u]) / 2u;
}

int native_start_us(const IrProgram *prog, unsigned reps, uint64_t *median_us, FILE *err) {
  NativeErr e = {err, 0};
  uint64_t samples[31];
  unsigned i;
  char *text;
  int ok = reps >= 1u && reps <= 31u;
  if (!ok) {
    native_tcc_error(&e, "invalid repetition count");
    return 0;
  }
  text = emit_c99_text(prog, 1, err);
  if (text == NULL) return 0;
  for (i = 0u; i < reps && ok; i++) {
    TCCState *s = NULL;
    void *sym = NULL;
    ok = native_compile_mem(text, &e, &s, &sym, &samples[i]);
    if (ok) tcc_delete(s);
  }
  free(text);
  if (!ok) return 0;
  *median_us = native_median_us(samples, reps);
  return 1;
}

/* errand-lang S6 U5 (plan section 6): the in-memory Value-model module of
   src/front/gen_lower.c. libtcc compiles it with -nostdlib. The runtime
   callbacks of src/front/rt_abi.h and memcpy, memmove and memset come from
   the host. The TCCState lives until native_value_free. */
struct NativeModule {
  TCCState *state;
};

typedef struct {
  const char *name;
  const void *addr;
} NativeSym;

/* The bits of the function pointer at SLOT (SIZE bytes) as a data pointer,
   or NULL when the sizes differ. */
static const void *native_fn_bits(const void *slot, size_t size) {
  const void *p = NULL;
  if (size == sizeof p) memcpy(&p, slot, sizeof p);
  return p;
}

static int native_value_symbols(TCCState *s) {
  const struct Value *(*const f_global)(struct Machine *, uint32_t) = rt_global;
  const struct Value *(*const f_nat)(struct Machine *, uint64_t) = rt_nat;
  uint32_t (*const f_nat_get)(struct Machine *, const struct Value *, uint64_t *) = rt_nat_get;
  const struct Value *(*const f_int)(struct Machine *, uint32_t, const uint32_t *, uint32_t) = rt_int_limbs;
  const struct Value *(*const f_text)(struct Machine *, const uint32_t *, uint32_t) = rt_text;
  const struct Value *(*const f_bytes)(struct Machine *, const uint32_t *, uint32_t) = rt_bytes;
  const struct Value *(*const f_univ)(struct Machine *, uint64_t) = rt_univ;
  const struct Value *(*const f_closure)(struct Machine *, uint32_t, const struct Value *const *, uint32_t) = rt_closure;
  const struct Value *(*const f_apply)(struct Machine *, const struct Value *, const struct Value *) = rt_apply;
  const struct Value *(*const f_op)(struct Machine *, uint32_t, uint32_t, uint32_t, const struct Value *const *, uint32_t) = rt_op;
  uint32_t (*const f_pick)(struct Machine *, const struct Value *, uint32_t) = rt_fin_pick;
  uint32_t (*const f_spend)(struct Machine *, uint64_t) = rt_spend;
  uint32_t (*const f_enter)(struct Machine *) = rt_enter;
  void (*const f_leave)(struct Machine *) = rt_leave;
  const struct Value *(*const f_none)(struct Machine *) = rt_none;
  const struct Value *const *(*const f_list_heads)(struct Machine *, const struct Value *, const struct Value *, const struct Value *, uint64_t *, const struct Value **) = rt_list_heads;
  const struct Value *const *(*const f_map_view)(struct Machine *, const struct Value *, uint64_t *) = rt_map_view;
  uint32_t (*const f_unfold_step)(struct Machine *, const struct Value *, uint64_t, const struct Value *, const struct Value *, const struct Value **, const struct Value **, const struct Value **) = rt_unfold_step;
  const struct Value *(*const f_list_build)(struct Machine *, const struct Value *const *, uint64_t, const struct Value *) = rt_list_build;
  const struct Value *(*const f_nil)(struct Machine *) = rt_nil;
  uint32_t (*const f_ctor_plain)(struct Machine *, const struct Value *, uint32_t, uint32_t, uint32_t, uint32_t *) = rt_ctor_plain;
  const struct Value *(*const f_arg)(struct Machine *, const struct Value *, uint32_t) = rt_arg;
  const struct Value *(*const f_fold_node)(struct Machine *, uint32_t, const struct Value *const *, uint32_t, const struct Value *) = rt_fold_node;
  const struct Value *(*const f_fold_fun)(struct Machine *, uint32_t, const struct Value *const *, uint32_t, uint32_t, uint32_t, const struct Value *) = rt_fold_fun;
  const struct Value **(*const f_slots)(struct Machine *, uint32_t) = rt_slots;
  uint32_t *(*const f_words)(struct Machine *, uint32_t) = rt_words;
  struct FoldGc *(*const f_fold_begin)(struct Machine *) = rt_fold_begin;
  const struct Value *(*const f_fold_step)(struct Machine *, struct FoldGc *, const struct Value *) = rt_fold_step;
  const NativeSym syms[] = {
    {"rt_global", native_fn_bits(&f_global, sizeof f_global)},
    {"rt_nat", native_fn_bits(&f_nat, sizeof f_nat)},
    {"rt_nat_get", native_fn_bits(&f_nat_get, sizeof f_nat_get)},
    {"rt_int_limbs", native_fn_bits(&f_int, sizeof f_int)},
    {"rt_text", native_fn_bits(&f_text, sizeof f_text)},
    {"rt_bytes", native_fn_bits(&f_bytes, sizeof f_bytes)},
    {"rt_univ", native_fn_bits(&f_univ, sizeof f_univ)},
    {"rt_closure", native_fn_bits(&f_closure, sizeof f_closure)},
    {"rt_apply", native_fn_bits(&f_apply, sizeof f_apply)},
    {"rt_op", native_fn_bits(&f_op, sizeof f_op)},
    {"rt_fin_pick", native_fn_bits(&f_pick, sizeof f_pick)},
    {"rt_spend", native_fn_bits(&f_spend, sizeof f_spend)},
    {"rt_enter", native_fn_bits(&f_enter, sizeof f_enter)},
    {"rt_leave", native_fn_bits(&f_leave, sizeof f_leave)},
    {"rt_none", native_fn_bits(&f_none, sizeof f_none)},
    {"rt_list_heads", native_fn_bits(&f_list_heads, sizeof f_list_heads)},
    {"rt_map_view", native_fn_bits(&f_map_view, sizeof f_map_view)},
    {"rt_unfold_step", native_fn_bits(&f_unfold_step, sizeof f_unfold_step)},
    {"rt_list_build", native_fn_bits(&f_list_build, sizeof f_list_build)},
    {"rt_nil", native_fn_bits(&f_nil, sizeof f_nil)},
    {"rt_ctor_plain", native_fn_bits(&f_ctor_plain, sizeof f_ctor_plain)},
    {"rt_arg", native_fn_bits(&f_arg, sizeof f_arg)},
    {"rt_fold_node", native_fn_bits(&f_fold_node, sizeof f_fold_node)},
    {"rt_fold_fun", native_fn_bits(&f_fold_fun, sizeof f_fold_fun)},
    {"rt_slots", native_fn_bits(&f_slots, sizeof f_slots)},
    {"rt_words", native_fn_bits(&f_words, sizeof f_words)},
    {"rt_fold_begin", native_fn_bits(&f_fold_begin, sizeof f_fold_begin)},
    {"rt_fold_step", native_fn_bits(&f_fold_step, sizeof f_fold_step)},
    {"memcpy", fn_ptr_mem3((memcpy))},
    {"memmove", fn_ptr_mem3((memmove))},
    {"memset", fn_ptr_memset((memset))},
  };
  size_t i;
  int ok = 1;
  for (i = 0; i < sizeof syms / sizeof syms[0] && ok; i++)
    ok = syms[i].addr != NULL && tcc_add_symbol(s, syms[i].name, syms[i].addr) == 0;
  return ok;
}

int native_value_load(struct Machine *m, const char *src, size_t len, NativeModule **out, FILE *err) {
  NativeErr e = {err, 0};
  NativeModule *mod = NULL;
  TCCState *s = NULL;
  void *sym = NULL;
  RtApplyFn fn = NULL;
  int ok = m != NULL && src != NULL && out != NULL && memchr(src, '\0', len) == NULL && src[len] == '\0';
  if (out != NULL) *out = NULL;
  if (!ok) native_tcc_error(&e, "no native module source");
  s = ok ? tcc_new() : NULL;
  ok = ok && s != NULL;
  if (ok) {
    tcc_set_error_func(s, &e, native_tcc_error);
    tcc_set_lib_path(s, TCC_LIB_DIR);
    ok = tcc_set_options(s, "-nostdlib -w") == 0 &&
         tcc_set_output_type(s, TCC_OUTPUT_MEMORY) == 0 &&
         native_value_symbols(s) &&
         tcc_compile_string(s, src) == 0 &&
         tcc_relocate(s) >= 0;
  }
  sym = ok ? tcc_get_symbol(s, RT_APPLY_SYMBOL) : NULL;
  ok = ok && sym != NULL && sizeof fn == sizeof sym;
  if (ok) memcpy(&fn, &sym, sizeof fn);
  ok = ok && rt_install(m, fn);
  mod = ok ? malloc(sizeof *mod) : NULL;
  ok = ok && mod != NULL;
  if (!ok) {
    if (s != NULL) tcc_delete(s);
    native_tcc_error(&e, "libtcc failed for the native module");
    return 0;
  }
  mod->state = s;
  *out = mod;
  return 1;
}

void native_value_free(NativeModule *mod) {
  if (mod == NULL) return;
  tcc_delete(mod->state);
  free(mod);
}

int native_value_start_us(struct Machine *m, const char *src, size_t len, unsigned reps, uint64_t *median_us,
                          FILE *err) {
  NativeErr e = {err, 0};
  uint64_t samples[31];
  unsigned i;
  int ok = reps >= 1u && reps <= 31u;
  if (!ok) native_tcc_error(&e, "invalid repetition count");
  for (i = 0u; i < reps && ok; i++) {
    struct timespec t0;
    struct timespec t1;
    NativeModule *mod = NULL;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    ok = native_value_load(m, src, len, &mod, err);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    samples[i] = diff_us(t0, t1);
    native_value_free(mod);
  }
  if (ok) *median_us = native_median_us(samples, reps);
  return ok;
}

int native_value_write(const char *src, size_t len, const char *out_path, FILE *err) {
  NativeErr e = {err, 0};
  TCCState *s = NULL;
  int ok = src != NULL && out_path != NULL && memchr(src, '\0', len) == NULL && src[len] == '\0';
  if (!ok) {
    native_tcc_error(&e, "no standalone C99 source");
    return 0;
  }
  if (access(ERRAND_RT_LIB, R_OK) != 0) {
    if (err != NULL)
      fprintf(err, "langc: BUILD_TCC: -: cannot read runtime archive '%s'\n", ERRAND_RT_LIB);
    (void)unlink(out_path);
    return 0;
  }
  s = tcc_new();
  ok = s != NULL;
  if (s == NULL) native_tcc_error(&e, "tcc_new failed");
  if (ok) {
    tcc_set_error_func(s, &e, native_tcc_error);
    tcc_set_lib_path(s, TCC_LIB_DIR);
    ok = tcc_set_options(s, "-w") == 0 &&
         tcc_set_output_type(s, TCC_OUTPUT_EXE) == 0 &&
         tcc_compile_string(s, src) == 0 &&
         tcc_add_file(s, ERRAND_RT_LIB) == 0 &&
         native_output(s, out_path);
    tcc_delete(s);
  }
  if (!ok) {
    if (!native_private_name(out_path)) (void)unlink(out_path);
    native_tcc_error(&e, "libtcc failed for the standalone executable");
  }
  return ok;
}
