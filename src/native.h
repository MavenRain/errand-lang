/* The native back end of slice S6: src/native.c. `langc build PROG -o OUT`
   and `langc irrun PROG ...`. */
#ifndef LANG_NATIVE_H
#define LANG_NATIVE_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "ir.h"

/* Writes the C99 source of PROG (src/c99.c) to a memory buffer, compiles it
   with libtcc in process and writes the executable OUT_PATH. Returns 1, or 0
   after a message on ERR (BUILD_TCC for a libtcc fault). */
int native_write(const IrProgram *prog, const char *out_path, FILE *err);

/* Compiles the library form of PROG in memory with libtcc (-nostdlib, host
   memcpy/memmove/memset), calls entry INDEX on ARGS, and writes the result
   to *VALUE and *STATUS. Returns 1, or 0 after a message on ERR. */
int native_run_entry(const IrProgram *prog, uint64_t index, const uint64_t *args,
                     uint64_t *value, uint64_t *status, FILE *err);

/* Measures the median tcc_new + compile + relocate time in microseconds over
   REPS runs (1 to 31) of the library form of PROG. Returns 1, or 0 after a
   message on ERR. */
int native_start_us(const IrProgram *prog, unsigned reps, uint64_t *median_us, FILE *err);

/* errand-lang S6 U5: the in-memory Value-model module of
   src/front/gen_lower.c. */
struct Machine;
typedef struct NativeModule NativeModule;

/* Compiles the C99 module SRC (LEN bytes, SRC[LEN] is the NUL byte) in
   memory with libtcc (-nostdlib, host rt_* callbacks and memcpy, memmove,
   memset), gets its rt_module_apply entry and installs it in M with
   rt_install. Returns 1 and the module in *OUT, or 0 after a message on ERR
   (BUILD_TCC). */
int native_value_load(struct Machine *m, const char *src, size_t len, NativeModule **out, FILE *err);

/* Deletes the libtcc state of MOD. Call it after the last use of a
   CLOS_NATIVE value of the module. A NULL MOD does nothing. */
void native_value_free(NativeModule *mod);

/* errand-lang S6 U6: measures the median native_value_load time in
   microseconds over REPS loads (1 to 31) of the module SRC (LEN bytes). Each
   module is freed after its sample, and the free is not timed. M keeps the
   native_apply of the last (freed) module, so the caller clears it. Returns
   1, or 0 after a message on ERR. */
int native_value_start_us(struct Machine *m, const char *src, size_t len, unsigned reps, uint64_t *median_us,
                          FILE *err);

/* errand-lang S6 U7: compiles standalone C99 source SRC (LEN bytes, SRC[LEN]
   is the NUL byte) with libtcc (TCC_OUTPUT_EXE), links ERRAND_RT_LIB, and
   writes the native executable to OUT_PATH. Unlinks OUT_PATH on failure.
   Returns 1, or 0 after a BUILD_TCC line on ERR. */
int native_value_write(const char *src, size_t len, const char *out_path, FILE *err);

#endif
