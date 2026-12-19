/* The langc command line. SHARED by the tcc kits.
   Exit 0: ok. Exit 1: the program is refused. Exit 2: usage or IO. */
#define _POSIX_C_SOURCE 200809L /* S6 U5: open_memstream for the native module */
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "check_json.h"
#include "db/store.h"
#include "db/export.h"
#include "db/query.h"
#include "fmt.h"
#include "front/check.h"
#include "front/front.h"
#include "front/gen_lower.h"
#include "front/lower.h"
#include "mcp.h"
#include "native.h"
#include "run/run.h"
#include "serve.h"
#include "target.h"

#define ARENA_LIMIT_BYTES ((size_t)1 << 30)

typedef enum {
  CMD_CHECK,
  CMD_EVAL,
  CMD_IR,
  CMD_ABI,
  CMD_BUILD,
  CMD_ADD, /* notary-lang S3 U3 */
  CMD_EXPORT, /* notary-lang S3 U3 */
  CMD_RENAME, /* notary-lang S3 U4 */
  CMD_QUERY, /* notary-lang S3 U4 */
  CMD_RUN, /* errand-lang S5 U4 */
  CMD_IRRUN, /* errand-lang S6 U3 */
  CMD_FMT, /* errand-lang S8 U3 */
} Command;

/* errand-lang S6 U4 (Q-S6-7 (a)): the hidden --engine flag. S6 U5 adds the
   native engine for eval and ir. S6 U6 adds it for run, as the default. */
typedef enum {
  ENGINE_EVAL,
  ENGINE_NATIVE,
} Engine;

typedef struct {
  Command command;
  const char *prog_path;
  const char *entry;
  char **args;
  int arg_count;
  const char *out_path;
  int c99;
  CheckMode mode; /* orbit-lang S3: --kit selects the kit mode */
  const char *db_path; /* notary-lang S3 U3: --db PATH, default errand.db */
  Engine engine; /* errand-lang S6 U4: hidden --engine NAME, default eval */
  int db_set; /* errand-lang S6 U7: 1 when --db is given; run and build then take NAME from the db */
  int fmt_check; /* errand-lang S8 U3: fmt --check */
  int check_json; /* errand-lang S8 U5: check --json */
} Options;

static const struct {
  const char *word;
  Command command;
} COMMANDS[] = {
  {"check", CMD_CHECK},
  {"eval", CMD_EVAL},
  {"ir", CMD_IR},
  {"abi", CMD_ABI},
  {"build", CMD_BUILD},
  {"add", CMD_ADD},
  {"export", CMD_EXPORT},
  {"rename", CMD_RENAME},
  {"query", CMD_QUERY},
  {"run", CMD_RUN},
  {"irrun", CMD_IRRUN},
  {"fmt", CMD_FMT},
};

static int usage(FILE *err) {
  fputs("usage: langc [--kit] check [--json] PROG\n"
        "       langc fmt [--check] PROG\n"
        "       langc [--kit] eval PROG NAME [ARGS...]\n"
        "       langc run PROG NAME [ARGS...]\n"
        "       langc --db PATH run NAME [ARGS...]\n"
        "       langc [--kit] ir PROG\n"
        "       langc [--kit] abi PROG\n"
        "       langc [--kit] build PROG [NAME] -o OUT [--c99]\n"
        "       langc [--kit] --db PATH build NAME -o OUT [--c99]\n"
        "       langc [--kit] irrun PROG NAME [ARGS...] | --time REPS\n"
        "       langc [--kit] [--db PATH] add PROG\n"
        "       langc [--db PATH] export DIR\n"
        "       langc [--db PATH] rename OLD NEW\n"
        "       langc [--kit] [--db PATH] query FORM ARG\n"
        "       langc [--db PATH] mcp\n"
        "       langc [--db PATH] serve [--port N] [--once] [--preview]\n"
        "--kit: the kit mode, the trusted test scope of the kit gate\n"
        "--db: the codebase database (default errand.db in the cwd)\n", err);
  return 2;
}

static int find_command(const char *word, Command *out) {
  for (size_t i = 0; i < sizeof COMMANDS / sizeof COMMANDS[0]; i++) {
    if (strcmp(COMMANDS[i].word, word) == 0) {
      *out = COMMANDS[i].command;
      return 1;
    }
  }
  return 0;
}

static int parse_build_options(int argc, char **argv, Options *opt, Diag *diag) {
  /* S6 U7: `--db P build NAME ...` (NAME is argv[2]), `build PROG NAME ...`
     or the 2-arg IR form `build PROG -o OUT [--c99]` (Q-S6-13 (a)). */
  int file_entry = !opt->db_set && argc >= 4 && strcmp(argv[3], "-o") != 0 && strcmp(argv[3], "--c99") != 0 && argv[3][0] != '-';
  int start = file_entry ? 4 : 3;
  opt->entry = opt->db_set ? argv[2] : (file_entry ? argv[3] : NULL);
  for (int i = start; i < argc; i++) {
    int is_out = strcmp(argv[i], "-o") == 0 && i + 1 < argc;
    int is_c99 = strcmp(argv[i], "--c99") == 0;
    if (!is_out && !is_c99) return diag_fail(diag, "USAGE", NULL, "unknown build argument '%s'", argv[i]);
    opt->out_path = is_out ? argv[i + 1] : opt->out_path;
    opt->c99 |= is_c99;
    i += is_out;
  }
  return opt->out_path != NULL ? 1 : diag_fail(diag, "USAGE", NULL, "build needs -o OUT");
}

/* errand-lang S6 U5: native is valid only for eval and ir. S6 U6 (Q-S6-7
   (a)): native is also valid for run, and it is the default for run. */
static int parse_engine(const char *name, Options *opt, Diag *diag) {
  int is_native = strcmp(name, "native") == 0;
  int native_ok = opt->command == CMD_EVAL || opt->command == CMD_IR || opt->command == CMD_RUN;
  opt->engine = is_native ? ENGINE_NATIVE : ENGINE_EVAL;
  if (strcmp(name, "eval") == 0 || (is_native && native_ok)) return 1;
  return is_native ? diag_fail(diag, "USAGE", NULL, "engine 'native' supports only eval, ir and run")
                   : diag_fail(diag, "USAGE", NULL, "unknown engine '%s'", name);
}

/* ENGINE is the engine that the --engine name selects (S6 U5). Only
   `--engine native ir PROG DEF` uses it here: plain ir takes no DEF. */
static int parse_options(int argc, char **argv, Engine engine, int db_set, Options *opt, Diag *diag) {
  memset(opt, 0, sizeof *opt);
  opt->db_set = db_set;
  if (argc < 3 || !find_command(argv[1], &opt->command)) {
    return diag_fail(diag, "USAGE", NULL, "expected a command and a program path");
  }
  /* Only the command option position is reserved. Later words can be
     script arguments, Text values, query arguments, or output paths. */
  if (opt->command != CMD_FMT && strcmp(argv[2], "--check") == 0) {
    return diag_fail(diag, "USAGE", NULL, "--check is valid only with fmt");
  }
  if (opt->command != CMD_CHECK && strcmp(argv[2], "--json") == 0) {
    return diag_fail(diag, "USAGE", NULL, "--json is valid only with check");
  }
  opt->prog_path = argv[2];
  if (db_set && opt->command == CMD_RUN) {
    /* S6 U7: `--db P run NAME [ARGS...]`. */
    opt->entry = argv[2];
    opt->args = argv + 3;
    opt->arg_count = argc - 3;
    return 1;
  }
  switch (opt->command) {
    case CMD_IR:
      if (engine == ENGINE_NATIVE) {
        /* `--engine native ir PROG DEF --time REPS` (S6 U6) gives the start
           time of the module of DEF (native_ir_command). */
        int timed = argc == 6 && strcmp(argv[4], "--time") == 0;
        int one = argc == 4 || timed;
        opt->entry = one ? argv[3] : NULL;
        opt->args = timed ? argv + 4 : NULL;
        opt->arg_count = timed ? 2 : 0;
        return one ? 1 : diag_fail(diag, "USAGE", NULL, "ir with engine native needs one definition name");
      }
      return argc == 3 ? 1 : diag_fail(diag, "USAGE", NULL, "too many arguments");
    case CMD_CHECK:
      if (strcmp(argv[2], "--json") == 0) {
        for (int i = 3; i < argc; i++) {
          if (strcmp(argv[i], "--json") == 0) {
            return diag_fail(diag, "USAGE", NULL, "duplicate --json");
          }
        }
        if (argc < 4) return diag_fail(diag, "USAGE", NULL, "check --json needs a program path");
        if (argc > 4) return diag_fail(diag, "USAGE", NULL, "too many arguments");
        opt->check_json = 1;
        opt->prog_path = argv[3];
        return 1;
      }
      return argc == 3 ? 1 : diag_fail(diag, "USAGE", NULL, "too many arguments");
    case CMD_ABI:
    case CMD_ADD:
    case CMD_EXPORT:
      /* abi has one form: the name of each entry, one for each line. */
      return argc == 3 ? 1 : diag_fail(diag, "USAGE", NULL, "too many arguments");
    case CMD_FMT:
      if (strcmp(argv[2], "--check") == 0) {
        for (int i = 3; i < argc; i++) {
          if (strcmp(argv[i], "--check") == 0) {
            return diag_fail(diag, "USAGE", NULL, "duplicate --check");
          }
        }
        if (argc < 4) return diag_fail(diag, "USAGE", NULL, "fmt --check needs a program path");
        if (argc > 4) return diag_fail(diag, "USAGE", NULL, "too many arguments");
        opt->fmt_check = 1;
        opt->prog_path = argv[3];
        return 1;
      }
      return argc == 3 ? 1 : diag_fail(diag, "USAGE", NULL, "too many arguments");
    case CMD_EVAL:
    case CMD_RUN:
    case CMD_IRRUN:
      if (argc < 4)
        return diag_fail(diag, "USAGE", NULL, "%s needs a definition name",
                         opt->command == CMD_RUN ? "run" : (opt->command == CMD_IRRUN ? "irrun" : "eval"));
      opt->entry = argv[3];
      opt->args = argv + 4;
      opt->arg_count = argc - 4;
      return 1;
    case CMD_BUILD:
      return parse_build_options(argc, argv, opt, diag);
    case CMD_RENAME:
    case CMD_QUERY:
      /* rename OLD NEW and query FORM ARG: OLD or FORM is prog_path, NEW or
         ARG is entry. A FORM that query does not know is a usage fault. */
      opt->entry = argc == 4 ? argv[3] : NULL;
      if (argc != 4) return diag_fail(diag, "USAGE", NULL, "%s", opt->command == CMD_QUERY ? "query needs FORM and ARG" : "rename needs OLD and NEW");
      return opt->command != CMD_QUERY || query_form_known(opt->prog_path) ? 1 : diag_fail(diag, "USAGE", NULL, "unknown query form '%s'", opt->prog_path);
  }
  return 0;
}

static int read_source(Arena *arena, const char *path, char **out, size_t *len, Diag *diag) {
  FILE *file = fopen(path, "rb");
  if (file == NULL) return diag_fail(diag, "IO", NULL, "cannot open %s", path);
  char *buf = arena_alloc(arena, SOURCE_MAX_BYTES + 1);
  size_t count = buf == NULL ? 0 : fread(buf, 1, SOURCE_MAX_BYTES + 1, file);
  int read_error = ferror(file);
  fclose(file);
  if (buf == NULL) return diag_fail(diag, "OOM", NULL, "no memory for %s", path);
  if (read_error) return diag_fail(diag, "IO", NULL, "cannot read %s", path);
  if (count > SOURCE_MAX_BYTES) return diag_fail(diag, "IO_SIZE", NULL, "%s is larger than %zu bytes", path, SOURCE_MAX_BYTES);
  *out = buf;
  *len = count;
  return 1;
}

static int parse_u64_arg(const char *text, uint64_t *out) {
  uint64_t v = 0u;
  if (text == NULL || *text == '\0') return 0;
  for (; *text != '\0'; text++) {
    uint64_t d;
    if (*text < '0' || *text > '9') return 0;
    d = (uint64_t)(*text - '0');
    if (v > (UINT64_MAX - d) / 10u) return 0;
    v = v * 10u + d;
  }
  *out = v;
  return 1;
}

/* Runs one IR entry in memory via libtcc, or measures start time with
   `--time REPS`. Unknown entry, wrong arity or bad u64 gives USAGE (2). */
static int run_irrun(const Options *opt, const IrProgram *prog, Diag *diag) {
  size_t idx = prog->func_count;
  size_t i;
  uint64_t *args = NULL;
  uint64_t value = 0u;
  uint64_t status = 0u;
  int ok;
  if (strcmp(opt->entry, "--time") == 0) {
    uint64_t reps = 0u;
    uint64_t median_us = 0u;
    if (opt->arg_count != 1 || !parse_u64_arg(opt->args[0], &reps) || reps < 1u || reps > 31u) {
      return diag_fail(diag, "USAGE", NULL, "irrun --time needs a count from 1 to 31") + 2;
    }
    if (!native_start_us(prog, (unsigned)reps, &median_us, stderr)) return 1;
    printf("start_us %" PRIu64 "\n", median_us);
    return fflush(stdout) == 0 ? 0 : 1;
  }
  for (i = 0; i < prog->func_count; i++) {
    if (strcmp(prog->funcs[i].name, opt->entry) == 0) {
      idx = i;
      break;
    }
  }
  if (idx == prog->func_count) {
    return diag_fail(diag, "USAGE", NULL, "unknown entry '%s'", opt->entry) + 2;
  }
  if ((size_t)opt->arg_count != prog->funcs[idx].param_count) {
    return diag_fail(diag, "USAGE", NULL, "entry '%s' takes %zu arguments", opt->entry, prog->funcs[idx].param_count) + 2;
  }
  if (opt->arg_count > 0) {
    args = calloc((size_t)opt->arg_count, sizeof *args);
    if (args == NULL) return diag_fail(diag, "OOM", NULL, "out of memory") + 1;
    for (i = 0; i < (size_t)opt->arg_count; i++) {
      if (!parse_u64_arg(opt->args[i], &args[i])) {
        free(args);
        return diag_fail(diag, "USAGE", NULL, "argument %zu is not a decimal u64", i + 1u) + 2;
      }
    }
  }
  ok = native_run_entry(prog, (uint64_t)idx, args, &value, &status, stderr);
  free(args);
  if (!ok) return 1;
  if (status == 0u) printf("%" PRIu64 "\n", value);
  else if (status == 1u) puts("Refused");
  else printf("status %" PRIu64 "\n", status);
  return fflush(stdout) == 0 ? 0 : 1;
}

/* errand-lang S6 U5 (plan section 7): the index of the definition NAME, or
   def_count when no definition has this name. */
static uint32_t native_find_def(const Machine *m, const char *name) {
  uint32_t i;
  for (i = 0u; i < m->def_count; i++)
    if (def_visible(&m->defs[i]) && strcmp(m->defs[i].name, name) == 0) return i;
  return m->def_count;
}

/* Converts the definition OPT->entry and every definition it reaches, then
   writes the Value-model C99 module to a memory buffer (*TEXT, *LEN). The
   caller frees *TEXT. Returns 0, or the exit status after a diagnostic:
   1 for EVAL_ENTRY, a conversion refusal, OOM, INTERNAL or IO. */
static int native_module_at(Machine *m, uint32_t d, GlModule *mod, char **text, size_t *len);

static int native_module_text(const Options *opt, Machine *m, GlModule *mod, char **text, size_t *len, Diag *diag) {
  uint32_t d = native_find_def(m, opt->entry);
  *text = NULL;
  *len = 0;
  m->def = opt->entry;
  if (d == m->def_count) return diag_fail(diag, "EVAL_ENTRY", opt->entry, "no definition has this name") + 1;
  return native_module_at(m, d, mod, text, len);
}

/* errand-lang S6 U6: converts the definition D and every definition it
   reaches, then writes the module to *TEXT, *LEN (native_module_text). */
static int native_module_at(Machine *m, uint32_t d, GlModule *mod, char **text, size_t *len) {
  FILE *mem;
  int ok;
  int closed;
  *text = NULL;
  *len = 0;
  if (!gl_convert(m, d, mod)) return 1;
  mem = open_memstream(text, len);
  ok = mem != NULL && gl_emit(mod, mem, stderr);
  closed = mem == NULL || fclose(mem) == 0;
  if (mem == NULL || !closed) fputs("langc: IO: -: no memory stream for the native module\n", stderr);
  if (ok && closed && *text != NULL) return 0;
  free(*text);
  *text = NULL;
  return 1;
}

/* `--engine native ir PROG DEF`: writes the Value-model C99 module of DEF to
   stdout (plan section 7). With `--time REPS` (S6 U6, the `run start` gate
   row), writes `start_us N`: the median native_value_load time of the
   module, the start cost of the native engine for `langc run`. */
static int native_ir_command(const Options *opt, Machine *m, Diag *diag) {
  GlModule mod;
  char *text = NULL;
  size_t len = 0;
  uint64_t reps = 0u;
  uint64_t median_us = 0u;
  int timed = opt->arg_count == 2;
  int rc;
  int ok;
  if (timed && (!parse_u64_arg(opt->args[1], &reps) || reps < 1u || reps > 31u))
    return diag_fail(diag, "USAGE", NULL, "ir --time needs a count from 1 to 31") + 2;
  rc = native_module_text(opt, m, &mod, &text, &len, diag);
  if (timed) {
    ok = rc == 0 && native_value_start_us(m, text, len, (unsigned)reps, &median_us, stderr);
    m->native_apply = NULL;
    free(text);
    if (rc != 0) return rc;
    if (!ok) return 1;
    printf("start_us %" PRIu64 "\n", median_us);
    return fflush(stdout) == 0 ? 0 : 1;
  }
  ok = rc == 0 && fwrite(text, 1, len, stdout) == len && fflush(stdout) == 0;
  free(text);
  if (rc != 0) return rc;
  return ok ? 0 : diag_fail(diag, "IO", NULL, "cannot write the native module") + 1;
}

/* `--engine native eval PROG DEF ARGS`: converts, emits and loads the
   native module, then runs the same eval_command as the evaluator. */
static int native_eval_command(const Options *opt, Machine *m, Diag *diag) {
  GlModule mod;
  NativeModule *native = NULL;
  char *text = NULL;
  size_t len = 0;
  int rc = native_module_text(opt, m, &mod, &text, &len, diag);
  int ok = rc == 0 && native_value_load(m, text, len, &native, stderr);
  free(text);
  if (rc != 0) return rc;
  ok = ok && rt_install_meta(m, (const char *const *)mod.fn_names, mod.fn_count, mod.def_indices, mod.def_count);
  rc = ok ? eval_command(m, opt->entry, opt->args, opt->arg_count, stdout, stderr) : 1;
  m->native_apply = NULL;
  native_value_free(native);
  return rc;
}

/* errand-lang S6 U6 (plan section 7): `langc run` with engine native, the
   default. A name that is not a program Entry goes to run_command, which
   gives RUN_ENTRY (exit 126). The module is converted, emitted and loaded
   before run_command, so that run_reserve counts the arena use of
   gl_convert in a0 (Q-S6-4 (a)). A conversion refusal (NATIVE_REFUSE_KAN)
   is a start fault with exit 126; there is no fallback to the evaluator.
   The module stays loaded until run_command returns. */
/* Run start step 7 (run.c init_start_streams_and_pipe) finds the closed
   standard descriptors. The native load can open descriptors, and the
   lowest free one can be fd 0, 1 or 2. Thus each closed standard
   descriptor holds /dev/null during the load (HELD[fd] = 1), and
   native_release_std closes it again before run_command. */
static void native_hold_std(int held[3]) {
  int fd;
  for (fd = 0; fd < 3; fd++) {
    held[fd] = fcntl(fd, F_GETFD) == -1 && errno == EBADF;
    if (held[fd] && open("/dev/null", fd == 0 ? O_RDONLY : O_WRONLY) != fd) held[fd] = 0;
  }
}

static void native_release_std(const int held[3]) {
  int fd;
  for (fd = 0; fd < 3; fd++)
    if (held[fd]) close(fd);
}

static int native_run_command(const Options *opt, Machine *m) {
  GlModule mod;
  NativeModule *native = NULL;
  char *text = NULL;
  size_t len = 0;
  uint64_t budget = 0u;
  uint64_t cleanup = 0u;
  uint32_t d = native_find_def(m, opt->entry);
  const char *def = m->def;
  int held[3];
  int rc;
  int ok;
  if (d == m->def_count || m->defs[d].origin != ORIGIN_PROGRAM ||
      (!script_entry_info(m, d, &budget, &cleanup) && !serve_entry_info(m, d, NULL)))
    return run_command(m, opt->entry, opt->args, opt->arg_count, stderr);
  native_hold_std(held);
  m->def = opt->entry;
  rc = native_module_at(m, d, &mod, &text, &len);
  ok = rc == 0 && native_value_load(m, text, len, &native, stderr);
  free(text);
  ok = ok && rt_install_meta(m, (const char *const *)mod.fn_names, mod.fn_count, mod.def_indices, mod.def_count);
  m->def = def;
  native_release_std(held);
  rc = ok ? run_command(m, opt->entry, opt->args, opt->arg_count, stderr) : 126;
  m->native_apply = NULL;
  native_value_free(native);
  return rc;
}

/* errand-lang S6 U7 (Q-S6-13 (a)): single-entry build for a program Entry
   definition. Lowers the Entry definition plus the 11 domain decode roots
   needed by src/run/run.c, then emits standalone C99 (--c99) or links it
   against ERRAND_RT_LIB into a native executable. */
static int native_build_command(const Options *opt, Machine *m, Diag *diag) {
  static const char *const DECODE_NAMES[11] = {
    "respHttp", "respTrust", "respFsPath", "respFsUnit", "respFsBytes",
    "respFsNames", "respFsStat", "procResultOf", "respStdio", "respStdin",
    "interruptOfCode"
  };
  uint32_t roots[12];
  GlModule mod;
  uint64_t budget = 0u;
  uint64_t cleanup = 0u;
  uint64_t frame_cap = 0u;
  uint64_t state_cap = 0u;
  int is_serve = 0;
  ServeInfo si;
  uint32_t i;
  const char *saved_def = m->def;

  for (i = 0u; i < m->def_count; i++) {
    if (m->defs[i].origin == ORIGIN_PROGRAM && def_visible(&m->defs[i]) && strcmp(m->defs[i].name, opt->entry) == 0)
      break;
  }
  if (i == m->def_count) {
    diag->set = 0;
    return diag_fail(diag, "RUN_ENTRY", opt->entry, "no Entry definition has this name") + 1;
  }
  if (script_entry_info(m, i, &budget, &cleanup)) {
    is_serve = 0;
  } else if (serve_entry_info(m, i, &si)) {
    is_serve = 1;
    budget = si.budget;
    cleanup = si.cleanup;
    frame_cap = si.frame_cap;
    state_cap = si.state_cap;
  } else {
    diag->set = 0;
    return diag_fail(diag, "RUN_ENTRY", opt->entry, "no Entry definition has this name") + 1;
  }
  roots[0] = i;
  for (i = 0u; i < 11u; i++) {
    uint32_t d = native_find_def(m, DECODE_NAMES[i]);
    if (d == m->def_count)
      return diag_fail(diag, "INTERNAL", opt->entry, "missing Script decode definition '%s'", DECODE_NAMES[i]) + 1;
    roots[1u + i] = d;
  }
  m->def = opt->entry;
  if (!gl_convert_roots(m, roots, 12u, &mod)) {
    m->def = saved_def;
    return 1;
  }
  m->def = saved_def;

  if (opt->c99) {
    FILE *out = fopen(opt->out_path, "wb");
    int ok;
    int closed;
    if (out == NULL)
      return diag_fail(diag, "IO", NULL, "cannot write '%s'", opt->out_path) + 2;
    ok = gl_emit_standalone(m, &mod, opt->entry, budget, cleanup, is_serve, frame_cap, state_cap, out, stderr);
    closed = fclose(out) == 0;
    if (!ok || !closed) {
      if (ok && !closed)
        diag_fail(diag, "IO", NULL, "cannot write '%s'", opt->out_path);
      (void)unlink(opt->out_path);
      return ok ? 2 : 1;
    }
    return 0;
  }

  {
    char *text = NULL;
    size_t len = 0;
    FILE *mem = open_memstream(&text, &len);
    int ok = mem != NULL && gl_emit_standalone(m, &mod, opt->entry, budget, cleanup, is_serve, frame_cap, state_cap, mem, stderr);
    int closed = mem == NULL || fclose(mem) == 0;
    if (mem == NULL || !closed)
      fputs("langc: IO: -: no memory stream for the standalone source\n", stderr);
    if (!ok || !closed || text == NULL) {
      free(text);
      return 1;
    }
    ok = native_value_write(text, len, opt->out_path, stderr);
    free(text);
    return ok ? 0 : 1;
  }
}

/* Lowers the entries, then runs the ir, abi, irrun or build command. */
static int run_target(const Options *opt, Machine *machine, Diag *diag) {
  IrProgram prog;
  FILE *out;
  size_t i;
  int ok = 1;
  if (!lower_program(machine, &prog)) return 1;
  switch (opt->command) {
    case CMD_IR:
      ir_print(&prog, stdout);
      return 0;
    case CMD_ABI:
      for (i = 0; i < prog.func_count && ok; i++) ok = target_abi_line(&prog.funcs[i], stdout, stderr);
      return ok ? 0 : 1;
    case CMD_IRRUN:
      return run_irrun(opt, &prog, diag);
    case CMD_RENAME:
    case CMD_QUERY:
    case CMD_CHECK:
    case CMD_EVAL:
    case CMD_RUN:
    case CMD_BUILD:
    case CMD_ADD:
    case CMD_EXPORT:
    case CMD_FMT:
      break;
  }
  if (!opt->c99) return native_write(&prog, opt->out_path, stderr) ? 0 : 1;
  out = fopen(opt->out_path, "wb");
  if (out == NULL) return diag_fail(diag, "IO", NULL, "cannot write '%s'", opt->out_path) + 1;
  ok = target_write(&prog, out, stderr);
  return fclose(out) == 0 && ok ? 0 : 1;
}

/* notary-lang S3 U3 (Q-S3-6 (a)): the re-check context of add. */
/* The fault kind of the diag code CODE (S3 U3, ruling Q-S3-4 (a)). */
static const char *fault_kind(const char *code) {
  static const char *const contract[] = {"REFUSE_LAW", "REFUSE_TRAP", "REFUSE_PARTIAL"};
  static const char *const definition[] = {"REFUSE_REC", "REFUSE_CELL", "REFUSE_KIT"};
  size_t i;
  for (i = 0; i < sizeof contract / sizeof contract[0]; i++)
    if (strcmp(code, contract[i]) == 0) return "contract";
  for (i = 0; i < sizeof definition / sizeof definition[0]; i++)
    if (strcmp(code, definition[i]) == 0) return "definition";
  return strncmp(code, "NAME_", 5) == 0 ? "definition" : "type constraint";
}

/* One "add" fault line on OUT from DIAG: the constraint is PREFIX then the
   diag code, the hint is the diag message. The def "-" gives an empty name. */
static void add_fault(FILE *out, const Diag *diag, const char *prefix) {
  char constraint[96];
  const char *code = diag->code == NULL ? "?" : diag->code;
  snprintf(constraint, sizeof constraint, "%s%s", prefix, code);
  store_fault_line(out, "add", NULL, strcmp(diag->def, "-") == 0 ? "" : diag->def, fault_kind(code), constraint, diag->msg);
}

typedef struct {
  Arena *arena;
  const char *path;
  const DeclList *decls;
  CheckMode mode;
  Machine m2;
  Diag *diag;
} AddCtx;

/* Reuse the exact parsed file graph. Append only the exported dependents,
   so rechecking a transaction can never read a changed library from disk. */
static Machine *add_recheck(void *ctx, sqlite3 *db, const Machine *m, const unsigned char *keep, uint32_t keep_count, FILE *out) {
  AddCtx *c = ctx;
  char *printed = NULL;
  size_t printed_len = 0;
  DeclList decls = *c->decls;
  TokenList toks;
  const char **private_names = NULL;
  int rc = export_text(db, m, c->arena, keep, keep_count, &printed, &printed_len, &private_names, out);
  if (rc == 1) return NULL;
  char *copy = rc == 0 ? arena_strndup(c->arena, printed == NULL ? "" : printed, printed_len) : NULL;
  free(printed);
  if (copy == NULL) {
    store_fault_line(out, "add", NULL, "", "db", "re-check: no memory", "free memory and retry");
    return NULL;
  }
  if (lex_source(c->arena, c->path, copy, printed_len, &toks, c->diag)
      && parse_source(c->arena, c->path, ORIGIN_PROGRAM, &toks, &decls, c->diag)
      && check_program(c->arena, &decls, &c->m2, c->diag, c->mode)) {
    /* Temporary names exist only while parsing the database text. */
    for (uint32_t i = m->def_count; private_names != NULL && i < c->m2.def_count; i++) {
      for (size_t j = 0; private_names[j] != NULL; j++)
        if (strcmp(c->m2.defs[i].name, private_names[j]) == 0) c->m2.defs[i].visible_to = ~UINT64_C(1);
    }
    return &c->m2;
  }
  add_fault(out, c->diag, "re-check: ");
  return NULL;
}

/* notary-lang S3 U3: stores the checked program in the database at
   OPT->db_path. db_open closes the handle itself on a failure. */
static int add_command(const Options *opt, Arena *arena, const DeclList *decls, Machine *machine, Diag *diag) {
  sqlite3 *db = NULL;
  AddCtx ctx;
  DbStatus status = db_open(&db, opt->db_path, DB_OPEN_WRITE);
  if (status != DB_OK) return diag_fail(diag, "DB", NULL, "%s: %s", opt->db_path, db_status_text(status)) + 2;
  memset(&ctx, 0, sizeof ctx);
  ctx.arena = arena;
  ctx.path = opt->prog_path;
  ctx.decls = decls;
  ctx.mode = opt->mode;
  ctx.diag = diag;
  int rc = store_add(db, machine, add_recheck, &ctx, stdout);
  db_close(db);
  return rc;
}

/* notary-lang S3 U3: prints the program definitions of the database at PATH
   to DIR/program.lang (DIR must exist). MACHINE holds the domain only. */
static int export_command(const char *path, const char *dir, const Machine *machine, Arena *arena, Diag *diag) {
  sqlite3 *db = NULL;
  DbStatus status = db_open(&db, path, DB_OPEN_READ);
  if (status != DB_OK) return diag_fail(diag, "DB", NULL, "%s: %s", path, db_status_text(status)) + 2;
  int rc = export_program(db, machine, arena, dir, stdout);
  db_close(db);
  if (rc == 2) diag_fail(diag, "IO", NULL, "cannot write %s/program.lang (no memory or no such dir)", dir);
  return rc;
}

/* notary-lang S3 U4 (Q-S3-12 (a)): the check context of rename. */
typedef struct {
  Arena *arena;
  const char *path;
  const char *new_name;
  CheckMode mode;
  Machine m2;
  Diag *diag;
} RenameCtx;

/* The longest new name that rename_check reads. */
enum { RENAME_NAME_MAX = 255 };

/* NAME can go into the synthetic def text: not empty, not too long, and no
   byte that is a space, a control byte, a non-ASCII byte or a '-' (the
   comment mark is "--"). */
static int rename_name_plain(const char *name) {
  const unsigned char *s = (const unsigned char *)name;
  size_t n = 0;
  while (s[n] != '\0' && n < RENAME_NAME_MAX && s[n] > 0x20u && s[n] < 0x7fu && s[n] != '-') n++;
  return n != 0 && s[n] == '\0';
}

/* M has one program definition and its name is NAME. */
static int rename_only_def(const Machine *m, const char *name) {
  uint32_t program = 0;
  uint32_t named = 0;
  uint32_t i;
  for (i = 0; i < m->def_count; i++) {
    int own = m->defs[i].origin == ORIGIN_PROGRAM;
    program += own ? 1u : 0u;
    named += own && strcmp(m->defs[i].name, name) == 0 ? 1u : 0u;
  }
  return program == 1u && named == 1u;
}

/* The check hook of store_rename (S3 U3, ruling Q-S3-4 (a)): the new name
   alone is checked as `def NAME : Unit := unit` on the domain, into CTX->m2.
   The database is not read, so the cost does not grow with it, and a
   definition that has no surface form does not block a rename. Gives 1
   (accepted), 0 (refused: a diag, if any, stays for stderr) or -1 (one
   fault line printed on OUT). */
static int rename_check(void *ctx, sqlite3 *db, FILE *out) {
  RenameCtx *c = ctx;
  DeclList decls;
  (void)db;
  if (!rename_name_plain(c->new_name)) return 0;
  size_t cap = strlen(c->new_name) + 32u;
  char *text = arena_alloc(c->arena, cap);
  if (text == NULL) {
    store_fault_line(out, "rename", NULL, "", "db", "re-check: no memory", "free memory and retry");
    return -1;
  }
  int len = snprintf(text, cap, "def %s : Unit := unit\n", c->new_name);
  if (len < 0 || (size_t)len >= cap) return 0;
  if (!front_load(c->arena, c->path, text, (size_t)len, &decls, c->diag) || !check_program(c->arena, &decls, &c->m2, c->diag, c->mode)) return 0;
  return rename_only_def(&c->m2, c->new_name);
}

/* notary-lang S3 U4: renames the program name OPT->prog_path to OPT->entry
   in the database at OPT->db_path. */
static int rename_command(const Options *opt, Arena *arena, Diag *diag) {
  sqlite3 *db = NULL;
  RenameCtx ctx;
  DbStatus status = db_open(&db, opt->db_path, DB_OPEN_WRITE);
  if (status != DB_OK) return diag_fail(diag, "DB", NULL, "%s: %s", opt->db_path, db_status_text(status)) + 2;
  memset(&ctx, 0, sizeof ctx);
  ctx.arena = arena;
  ctx.path = opt->db_path;
  ctx.new_name = opt->entry;
  ctx.mode = opt->mode;
  ctx.diag = diag;
  int rc = store_rename(db, opt->prog_path, opt->entry, rename_check, &ctx, stdout);
  db_close(db);
  return rc;
}

/* notary-lang S3 U4: query OPT->prog_path (the FORM) OPT->entry (the ARG) on
   the database at OPT->db_path, opened read-only: a missing file is a diag
   and exit 2, and no file is made. */
static int query_command(const Options *opt, const Machine *machine, Arena *arena, Diag *diag) {
  sqlite3 *db = NULL;
  DbStatus status = db_open(&db, opt->db_path, DB_OPEN_READ);
  if (status != DB_OK) return diag_fail(diag, "DB", NULL, "%s: %s", opt->db_path, db_status_text(status)) + 2;
  int rc = query_run(db, machine, arena, opt->mode, opt->prog_path, opt->entry, stdout);
  db_close(db);
  return rc;
}

/* errand-lang S6 U7 (plan section 4, Q-S6-15 (a)): `--db P run NAME` and
   `--db P build NAME`. A temporary arena holds the domain Machine and the
   export of NAME from a read-only handle. TEXT and the entry name are copied
   into ARENA, and the handle and the temporary arena are released before
   front_load, so the db adds 0 bytes to the run. For run, the std fds are
   held, so that SQLite cannot take a closed fd 0, 1 or 2. Gives 0, or the
   exit code: run 126; build 2 (db_open) or 1 (resolve, export). */
static int db_load_target(Options *opt, Arena *arena, char **text, size_t *len, Diag *diag) {
  Arena tmp;
  DeclList decls;
  Machine domain;
  sqlite3 *db = NULL;
  char *printed = NULL;
  size_t printed_len = 0;
  const char *entry = NULL;
  int held[3];
  int is_run = opt->command == CMD_RUN;
  arena_init(&tmp, ARENA_LIMIT_BYTES);
  int ok = front_load(&tmp, opt->db_path, "", 0, &decls, diag) && check_program(&tmp, &decls, &domain, diag, opt->mode);
  int rc = ok ? 0 : 1;
  if (ok) {
    if (is_run) native_hold_std(held);
    DbStatus status = db_open(&db, opt->db_path, DB_OPEN_READ);
    rc = status == DB_OK ? 0 : diag_fail(diag, "DB", NULL, "%s: %s", opt->db_path, db_status_text(status)) + 2;
    ok = rc == 0 && db_export_target(db, &domain, &tmp, opt->entry, &printed, &printed_len, &entry, diag);
    rc = rc == 0 && !ok ? 1 : rc;
    if (status == DB_OK) db_close(db);
    if (is_run) native_release_std(held);
  }
  *text = ok ? arena_strndup(arena, printed == NULL ? "" : printed, printed_len) : NULL;
  *len = ok ? printed_len : 0u;
  opt->entry = ok ? arena_strndup(arena, entry, strlen(entry)) : opt->entry;
  ok = ok && *text != NULL && opt->entry != NULL;
  rc = rc == 0 && !ok ? diag_fail(diag, "DB", NULL, "no memory") + 1 : rc;
  free(printed);
  arena_release(&tmp);
  opt->prog_path = opt->db_path;
  return is_run && rc != 0 ? 126 : rc;
}

static int run(const Options *opt_in, Arena *arena, Diag *diag) {
  Options local = *opt_in;
  const Options *opt = &local;
  char *text = NULL;
  size_t len = 0;
  if (opt->command == CMD_FMT) {
    FmtBuf out;
    if (!read_source(arena, opt->prog_path, &text, &len, diag)) {
      return diag->code != NULL && strcmp(diag->code, "OOM") == 0 ? 1 : 2;
    }
    if (!fmt_source(arena, opt->prog_path, ORIGIN_PROGRAM, text, len, &out, diag)) return 1;
    if (opt->fmt_check) {
      if (out.len == len && (len == 0u || memcmp(out.data, text, len) == 0)) return 0;
      diag_fail(diag, "FMT_DIFF", NULL, "%s is not in the canonical form", opt->prog_path);
      return 1;
    }
    if ((out.len > 0u && fwrite(out.data, 1u, out.len, stdout) != out.len) || fflush(stdout) != 0) {
      diag_fail(diag, "IO", NULL, "cannot write formatted output");
      return 2;
    }
    return 0;
  }
  if (opt->command == CMD_CHECK && opt->check_json) {
    if (!read_source(arena, opt->prog_path, &text, &len, diag)) {
      int rc = diag->code != NULL && strcmp(diag->code, "OOM") == 0 ? 1 : 2;
      check_json_write(stdout, 0, NULL, NULL, diag);
      fflush(stdout);
      return rc;
    }
    int rc = check_json_file(arena, opt->mode, opt->prog_path, text, len, stdout, diag);
    if (fflush(stdout) != 0 && rc == 0) {
      diag_fail(diag, "IO", NULL, "cannot write check json output");
      return 2;
    }
    return rc;
  }
  /* S6 U7: run and build with --db read the closure text of NAME, not a file. */
  int db_mode = local.db_set && (local.command == CMD_RUN || local.command == CMD_BUILD);
  int db_rc = db_mode ? db_load_target(&local, arena, &text, &len, diag) : 0;
  if (db_rc != 0) return db_rc;
  /* export, rename and query read no file: the Machine holds the domain only. */
  int no_source = opt->command == CMD_EXPORT || opt->command == CMD_RENAME || opt->command == CMD_QUERY;
  if (!no_source && !db_mode && !read_source(arena, opt->prog_path, &text, &len, diag)) return opt->command == CMD_RUN ? 126 : 2;
  DeclList decls;
  Machine machine;
  /* S3 U3 (ruling Q-S3-4 (a)): a parse or check failure of add also gives
     one JSON fault line on stdout. The diag stays for stderr. */
  int loaded = no_source || db_mode
      ? front_load(arena, opt->prog_path, no_source ? "" : text, len, &decls, diag)
      : front_load_file(arena, opt->prog_path, text, len, &decls, diag);
  if (!loaded || !check_program(arena, &decls, &machine, diag, opt->mode)) {
    if (opt->command == CMD_ADD) add_fault(stdout, diag, "");
    if (!loaded && opt->command != CMD_RUN && diag->code != NULL
        && (strcmp(diag->code, "IO") == 0 || strcmp(diag->code, "IO_SIZE") == 0)) return 2;
    return opt->command == CMD_RUN ? 126 : 1;
  }
  switch (opt->command) {
    case CMD_CHECK:
      /* S7 U7: the check tool of `langc mcp` prints the same bytes. */
      check_summary_print(&machine, stdout);
      return 0;
    case CMD_EVAL:
      if (opt->engine == ENGINE_NATIVE) return native_eval_command(opt, &machine, diag);
      return eval_command(&machine, opt->entry, opt->args, opt->arg_count, stdout, stderr);
    case CMD_RUN:
      if (opt->engine == ENGINE_NATIVE) return native_run_command(opt, &machine);
      return run_command(&machine, opt->entry, opt->args, opt->arg_count, stderr);
    case CMD_ADD:
      return add_command(opt, arena, &decls, &machine, diag);
    case CMD_EXPORT:
      return export_command(opt->db_path, opt->prog_path, &machine, arena, diag);
    case CMD_RENAME:
      return rename_command(opt, arena, diag);
    case CMD_QUERY:
      return query_command(opt, &machine, arena, diag);
    case CMD_IR:
      if (opt->engine == ENGINE_NATIVE) return native_ir_command(opt, &machine, diag);
      break;
    case CMD_BUILD:
      if (opt->entry != NULL) return native_build_command(opt, &machine, diag);
      break;
    case CMD_ABI:
    case CMD_IRRUN:
    case CMD_FMT:
      break;
  }
  return run_target(opt, &machine, diag);
}

/* errand-lang S6 U7 (plan section 4): the prefix flags --kit, --db PATH and
   --engine NAME, in any order before the command, each at most once. BAD is
   the first flag that is repeated or has no argument. PRE is the count of
   prefix words. */
typedef struct {
  int kit;
  int db_set;
  const char *db_path;
  const char *engine;
  int pre;
  const char *bad;
} Prefix;

static void parse_prefix(int argc, char **argv, Prefix *p) {
  int i = 1;
  memset(p, 0, sizeof *p);
  p->db_path = "errand.db";
  while (i < argc && (strcmp(argv[i], "--kit") == 0 || strcmp(argv[i], "--db") == 0 || strcmp(argv[i], "--engine") == 0)) {
    int is_kit = strcmp(argv[i], "--kit") == 0;
    int is_db = strcmp(argv[i], "--db") == 0;
    int dup = (is_kit && p->kit) || (is_db && p->db_set) || (!is_kit && !is_db && p->engine != NULL);
    int missing = !is_kit && i + 1 >= argc;
    p->bad = p->bad == NULL && (dup || missing) ? argv[i] : p->bad;
    p->kit |= is_kit;
    p->db_set |= is_db;
    p->db_path = is_db && !missing ? argv[i + 1] : p->db_path;
    p->engine = !is_kit && !is_db && !missing ? argv[i + 1] : p->engine;
    i += is_kit || missing ? 1 : 2;
  }
  p->pre = i - 1;
}

/* errand-lang S7 U7 (docs/MCP.md section 2): `langc [--db PATH] mcp` takes
   no other prefix flag and no argument. ARGC counts the words from `mcp`
   on, plus one. */
static int mcp_command(int argc, const Prefix *pf, Diag *diag) {
  int ok = pf->bad != NULL ? diag_fail(diag, "USAGE", NULL, "flag '%s' is repeated or has no argument", pf->bad)
           : pf->kit ? diag_fail(diag, "USAGE", NULL, "flag '--kit' does not apply to mcp")
           : pf->engine != NULL ? diag_fail(diag, "USAGE", NULL, "flag '--engine' does not apply to mcp")
           : argc != 2 ? diag_fail(diag, "USAGE", NULL, "mcp takes no arguments")
           : 1;
  if (ok) return mcp_run(pf->db_path, stdin, stdout);
  diag_print(diag, stderr);
  usage(stderr);
  return 2;
}

/* errand-lang S8 U3 (Q-S8-0 (a)): `langc fmt` takes no prefix flags. */
static int fmt_prefix_ok(const Prefix *pf, Diag *diag) {
  if (pf->kit) return diag_fail(diag, "USAGE", NULL, "flag '--kit' does not apply to fmt");
  if (pf->db_set) return diag_fail(diag, "USAGE", NULL, "flag '--db' does not apply to fmt");
  if (pf->engine != NULL) return diag_fail(diag, "USAGE", NULL, "flag '--engine' does not apply to fmt");
  return 1;
}

int main(int argc, char **argv) {
  Diag diag;
  diag_init(&diag);
  Options opt;
  Prefix pf;
  parse_prefix(argc, argv, &pf);
  int pre = pf.pre;
  if (argc > pre + 1 && strcmp(argv[pre + 1], "mcp") == 0) return mcp_command(argc - pre, &pf, &diag);
  if (argc > pre + 1 && strcmp(argv[pre + 1], "serve") == 0) {
    int rc = pf.bad || pf.kit || pf.engine ? -1
      : serve_run(pf.db_set ? pf.db_path : NULL, argc - pre - 2, argv + pre + 2, serve_tool);
    if (rc >= 0) return rc;
    diag_fail(&diag, "USAGE", NULL, "invalid serve options (use --db only with --preview)");
    diag_print(&diag, stderr);
    return usage(stderr);
  }
  int is_run = argc > pre + 1 && strcmp(argv[pre + 1], "run") == 0;
  /* S6 U6 (Q-S6-7 (a)): native is the default engine for run only. */
  const char *engine_name = pf.engine != NULL ? pf.engine : (is_run ? "native" : "eval");
  Engine engine = strcmp(engine_name, "native") == 0 ? ENGINE_NATIVE : ENGINE_EVAL;
  int prefix_ok = pf.bad == NULL ? 1 : diag_fail(&diag, "USAGE", NULL, "flag '%s' is repeated or has no argument", pf.bad);
  if (!prefix_ok || !parse_options(argc - pre, argv + pre, engine, pf.db_set, &opt, &diag)
      || !(opt.command == CMD_FMT ? fmt_prefix_ok(&pf, &diag) : parse_engine(engine_name, &opt, &diag))) {
    diag_print(&diag, stderr);
    usage(stderr);
    return is_run ? 126 : 2;
  }
  opt.mode = pf.kit ? CHECK_KIT : CHECK_GUEST;
  opt.db_path = pf.db_path;
  Arena arena;
  arena_init(&arena, opt.command == CMD_RUN ? (size_t)RUN_ARENA_BYTES : ARENA_LIMIT_BYTES);
  int status = run(&opt, &arena, &diag);
  arena_release(&arena);
  if (status != 0 && diag.set) diag_print(&diag, stderr);
  return status;
}
