/* errand-lang S6 U7: standalone executable driver runtime.
   The generated C99 main function calls rt_run_standalone with flat static
   metadata tables. This file unpacks those tables into the runner arena,
   installs rt_module_apply, and delegates execution to run_entry or run_serve.
   It has no checker, database, or libtcc dependency. */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "front/base.h"
#include "front/core.h"
#include "front/rt_abi.h"
#include "run/run.h"

extern const Value *rt_module_apply(Machine *m, uint32_t fn_id,
                                    const Value *const *env,
                                    uint32_t env_count, const Value *arg);

int rt_run_standalone(const char *entry_name,
                      const uint64_t *meta,
                      const char *const *fam_names,
                      const uint32_t *fam_u32,
                      const char *const *ctor_names,
                      const uint32_t *ctor_u32,
                      const uint32_t *field_u32,
                      const char *const *def_names,
                      const uint32_t *def_u32,
                      const char *const *fn_names,
                      int argc,
                      char **argv);

static int rt_fail_internal(const char *entry_name, const char *msg) {
  fprintf(stderr, "langc: RUN_INTERNAL: %s: %s\n", entry_name, msg);
  return 126;
}

static int rt_u32_from_u64(uint64_t v, uint32_t *out) {
  if (v > (uint64_t)UINT32_MAX)
    return 0;
  *out = (uint32_t)v;
  return 1;
}

int rt_run_standalone(const char *entry_name,
                      const uint64_t *meta,
                      const char *const *fam_names,
                      const uint32_t *fam_u32,
                      const char *const *ctor_names,
                      const uint32_t *ctor_u32,
                      const uint32_t *field_u32,
                      const char *const *def_names,
                      const uint32_t *def_u32,
                      const char *const *fn_names,
                      int argc,
                      char **argv) {
  const char *ename = entry_name != NULL ? entry_name : "-";
  uint32_t entry_def = 0u;
  uint64_t budget;
  uint64_t cleanup;
  uint64_t serve;
  uint64_t frame_cap;
  uint64_t state_cap;
  uint32_t fam_count = 0u;
  uint32_t ctor_count = 0u;
  uint32_t field_count = 0u;
  uint32_t def_count = 0u;
  uint32_t fn_count = 0u;
  Diag diag;
  Arena arena;
  Machine m;
  FieldInfo *fields = NULL;
  uint32_t i;
  char *const *guest_args;
  int guest_argc;
  int rc;

  if (meta == NULL || meta[8] != (uint64_t)RT_ABI_VERSION)
    return rt_fail_internal(ename, "runtime ABI version mismatch");

  if (!rt_u32_from_u64(meta[0], &entry_def) ||
      !rt_u32_from_u64(meta[3], &fam_count) ||
      !rt_u32_from_u64(meta[4], &ctor_count) ||
      !rt_u32_from_u64(meta[5], &field_count) ||
      !rt_u32_from_u64(meta[6], &def_count) ||
      !rt_u32_from_u64(meta[7], &fn_count))
    return rt_fail_internal(ename, "runtime metadata table count out of range");

  if ((fam_count > 0u && (fam_names == NULL || fam_u32 == NULL)) ||
      (ctor_count > 0u && (ctor_names == NULL || ctor_u32 == NULL)) ||
      (field_count > 0u && field_u32 == NULL) ||
      (def_count > 0u && (def_names == NULL || def_u32 == NULL)) ||
      (fn_count > 0u && fn_names == NULL))
    return rt_fail_internal(ename, "runtime metadata table is missing");

  budget = meta[1];
  cleanup = meta[2];
  serve = meta[9];
  frame_cap = meta[10];
  state_cap = meta[11];
  if (serve > 1u)
    return rt_fail_internal(ename, "runtime standalone mode out of range");

  diag_init(&diag);
  arena_init(&arena, (size_t)RUN_ARENA_BYTES);
  memset(&m, 0, sizeof m);
  m.arena = &arena;
  m.diag = &diag;
  m.def = ename;
  m.fuel = EVAL_FUEL_STEPS;

  if (fam_count > 0u) {
    if ((size_t)fam_count > SIZE_MAX / sizeof *m.families) {
      arena_release(&arena);
      return rt_fail_internal(ename, "family table size overflow");
    }
    m.families = arena_alloc(&arena, (size_t)fam_count * sizeof *m.families);
    if (m.families == NULL) {
      arena_release(&arena);
      return rt_fail_internal(ename, "out of memory for family metadata");
    }
    m.family_count = fam_count;
    m.family_cap = fam_count;
  }

  if (field_count > 0u) {
    if ((size_t)field_count > SIZE_MAX / sizeof *fields) {
      arena_release(&arena);
      return rt_fail_internal(ename, "field table size overflow");
    }
    fields = arena_alloc(&arena, (size_t)field_count * sizeof *fields);
    if (fields == NULL) {
      arena_release(&arena);
      return rt_fail_internal(ename, "out of memory for field metadata");
    }
  }

  if (ctor_count > 0u) {
    if ((size_t)ctor_count > SIZE_MAX / sizeof *m.ctors) {
      arena_release(&arena);
      return rt_fail_internal(ename, "constructor table size overflow");
    }
    m.ctors = arena_alloc(&arena, (size_t)ctor_count * sizeof *m.ctors);
    if (m.ctors == NULL) {
      arena_release(&arena);
      return rt_fail_internal(ename, "out of memory for constructor metadata");
    }
    m.ctor_count = ctor_count;
    m.ctor_cap = ctor_count;
  }

  if (def_count > 0u) {
    if ((size_t)def_count > SIZE_MAX / sizeof *m.defs) {
      arena_release(&arena);
      return rt_fail_internal(ename, "definition table size overflow");
    }
    m.defs = arena_alloc(&arena, (size_t)def_count * sizeof *m.defs);
    if (m.defs == NULL) {
      arena_release(&arena);
      return rt_fail_internal(ename, "out of memory for definition metadata");
    }
    m.def_count = def_count;
    m.def_cap = def_count;
  }

  for (i = 0u; i < fam_count; i++) {
    const uint32_t *row = &fam_u32[(size_t)i * 5u];
    uint32_t first_ctor = row[1];
    uint32_t nctors = row[2];
    uint32_t block_first = row[3];
    uint32_t block_count = row[4];
    if (first_ctor > ctor_count || nctors > ctor_count - first_ctor ||
        block_count == 0u || block_first > fam_count ||
        block_count > fam_count - block_first) {
      arena_release(&arena);
      return rt_fail_internal(ename, "family metadata is out of range");
    }
    m.families[i].name = fam_names[i] != NULL ? fam_names[i] : "";
    m.families[i].param_count = row[0];
    m.families[i].first_ctor = first_ctor;
    m.families[i].ctor_count = nctors;
    m.families[i].block_first = block_first;
    m.families[i].block_count = block_count;
  }

  for (i = 0u; i < field_count; i++) {
    const uint32_t *row = &field_u32[(size_t)i * 5u];
    uint32_t flags = row[0];
    fields[i].name = "";
    fields[i].type = NULL;
    fields[i].recursive = (flags & 1u) != 0u ? 1 : 0;
    fields[i].fun = (flags & 2u) != 0u ? 1 : 0;
    fields[i].dependent = (flags & 4u) != 0u ? 1 : 0;
    fields[i].over_recursive = (flags & 8u) != 0u ? 1 : 0;
    fields[i].path = (flags & 16u) != 0u ? 1 : 0;
    fields[i].fun_arity = row[1];
    fields[i].ends[0] = row[2];
    fields[i].ends[1] = row[3];
    fields[i].has_sort = 1;
    fields[i].sort = row[4];
  }

  for (i = 0u; i < ctor_count; i++) {
    const uint32_t *row = &ctor_u32[(size_t)i * 4u];
    uint32_t fam = row[0];
    uint32_t first_field = row[1];
    uint32_t nfields = row[2];
    if (fam >= fam_count || first_field > field_count ||
        nfields > field_count - first_field) {
      arena_release(&arena);
      return rt_fail_internal(ename, "constructor metadata is out of range");
    }
    m.ctors[i].name = ctor_names[i] != NULL ? ctor_names[i] : "";
    m.ctors[i].family = fam;
    m.ctors[i].fields = nfields > 0u ? &fields[first_field] : NULL;
    m.ctors[i].field_count = nfields;
    m.ctors[i].interval_count = row[3];
  }

  for (i = 0u; i < def_count; i++) {
    const uint32_t *row = &def_u32[(size_t)i * 2u];
    m.defs[i].name = def_names[i] != NULL ? def_names[i] : "";
    m.defs[i].origin = row[0] != 0u ? ORIGIN_PROGRAM : ORIGIN_DOMAIN;
    m.defs[i].body = NULL;
    m.defs[i].type = NULL;
    m.defs[i].value = NULL;
    m.defs[i].native = row[1] != 0u ? 1 : 0;
  }

  m.native_names = fn_names;
  m.native_fn_count = fn_count;
  if (!rt_install(&m, rt_module_apply)) {
    arena_release(&arena);
    return rt_fail_internal(ename, "cannot install native module");
  }

  guest_args = (argc > 1 && argv != NULL) ? argv + 1 : NULL;
  guest_argc = (argc > 1 && argv != NULL) ? argc - 1 : 0;
  rc = serve != 0u
      ? run_serve(&m, entry_def, ename, budget, cleanup, frame_cap, state_cap, guest_args, guest_argc, stderr)
      : run_entry(&m, entry_def, ename, budget, cleanup, guest_args, guest_argc, stderr);
  arena_release(&arena);
  return rc;
}
