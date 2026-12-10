/* UBSan runner for one statically linked native Value-model module (S6 U5).
   Usage: nativeubsan [--kit] PROG DEF [ARGS...] */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "front/check.h"
#include "front/core.h"
#include "front/front.h"
#include "front/gen_lower.h"

#define NATIVE_UBSAN_ARENA ((size_t)1 << 30)

extern const struct Value *rt_module_apply(struct Machine *m, uint32_t fn_id,
                                           const struct Value *const *env, uint32_t env_count,
                                           const struct Value *arg);

static int native_ubsan_read(Arena *arena, const char *path, char **out, size_t *len, Diag *diag) {
  FILE *file = fopen(path, "rb");
  char *buf;
  size_t count;
  int read_error;
  if (file == NULL) return diag_fail(diag, "IO", NULL, "cannot open %s", path);
  buf = arena_alloc(arena, SOURCE_MAX_BYTES + 1u);
  count = buf == NULL ? 0u : fread(buf, 1u, SOURCE_MAX_BYTES + 1u, file);
  read_error = ferror(file);
  fclose(file);
  if (buf == NULL) return diag_fail(diag, "OOM", NULL, "no memory for %s", path);
  if (read_error) return diag_fail(diag, "IO", NULL, "cannot read %s", path);
  if (count > SOURCE_MAX_BYTES) return diag_fail(diag, "IO_SIZE", NULL, "%s is larger than %zu bytes", path, SOURCE_MAX_BYTES);
  *out = buf;
  *len = count;
  return 1;
}

static uint32_t native_ubsan_find_def(const Machine *m, const char *name) {
  uint32_t i;
  for (i = 0u; i < m->def_count; i++)
    if (strcmp(m->defs[i].name, name) == 0) return i;
  return m->def_count;
}

int main(int argc, char **argv) {
  int kit = argc > 1 && strcmp(argv[1], "--kit") == 0 ? 1 : 0;
  CheckMode mode = kit ? CHECK_KIT : CHECK_GUEST;
  const char *prog_path;
  const char *def_name;
  char **args;
  int arg_count;
  Arena arena;
  Diag diag;
  char *text = NULL;
  size_t len = 0u;
  DeclList decls;
  Machine machine;
  GlModule mod;
  uint32_t d;
  int status = 1;
  if (argc - kit < 3) {
    fputs("usage: nativeubsan [--kit] PROG DEF [ARGS...]\n", stderr);
    return 2;
  }
  prog_path = argv[kit + 1];
  def_name = argv[kit + 2];
  args = argv + kit + 3;
  arg_count = argc - kit - 3;
  diag_init(&diag);
  arena_init(&arena, NATIVE_UBSAN_ARENA);
  if (!native_ubsan_read(&arena, prog_path, &text, &len, &diag)) {
    status = 2;
  } else if (front_load(&arena, prog_path, text, len, &decls, &diag)
             && check_program(&arena, &decls, &machine, &diag, mode)) {
    d = native_ubsan_find_def(&machine, def_name);
    machine.def = def_name;
    if (d == machine.def_count) {
      diag_fail(&diag, "EVAL_ENTRY", def_name, "no definition has this name");
    } else if (gl_convert(&machine, d, &mod)
               && rt_install(&machine, rt_module_apply)
               && rt_install_meta(&machine, (const char *const *)mod.fn_names, mod.fn_count, mod.def_indices, mod.def_count)) {
      status = eval_command(&machine, def_name, args, arg_count, stdout, stderr);
      machine.native_apply = NULL;
    }
  }
  if (status != 0 && diag.set) diag_print(&diag, stderr);
  arena_release(&arena);
  return status;
}
