/* The langc command line. SHARED by the tcc kits.
   Exit 0: ok. Exit 1: the program is refused. Exit 2: usage or IO. */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "db/store.h"
#include "db/export.h"
#include "db/query.h"
#include "front/check.h"
#include "front/front.h"
#include "front/lower.h"
#include "run/run.h"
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
} Command;

typedef struct {
  Command command;
  const char *prog_path;
  const char *entry;
  char **args;
  int arg_count;
  const char *out_path;
  int runtime;
  CheckMode mode; /* orbit-lang S3: --kit selects the kit mode */
  const char *db_path; /* notary-lang S3 U3: --db PATH, default errand.db */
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
};

static int usage(FILE *err) {
  fputs("usage: langc [--kit] check PROG\n"
        "       langc [--kit] eval PROG NAME [ARGS...]\n"
        "       langc run PROG NAME [ARGS...]\n"
        "       langc [--kit] ir PROG\n"
        "       langc [--kit] abi PROG\n"
        "       langc [--kit] build PROG -o OUT [--runtime]\n"
        "       langc [--kit] [--db PATH] add PROG\n"
        "       langc [--db PATH] export DIR\n"
        "       langc [--db PATH] rename OLD NEW\n"
        "       langc [--kit] [--db PATH] query FORM ARG\n"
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
  for (int i = 3; i < argc; i++) {
    int is_out = strcmp(argv[i], "-o") == 0 && i + 1 < argc;
    int is_runtime = strcmp(argv[i], "--runtime") == 0;
    if (!is_out && !is_runtime) return diag_fail(diag, "USAGE", NULL, "unknown build argument '%s'", argv[i]);
    opt->out_path = is_out ? argv[i + 1] : opt->out_path;
    opt->runtime |= is_runtime;
    i += is_out;
  }
  return opt->out_path != NULL ? 1 : diag_fail(diag, "USAGE", NULL, "build needs -o OUT");
}

static int parse_options(int argc, char **argv, Options *opt, Diag *diag) {
  memset(opt, 0, sizeof *opt);
  if (argc < 3 || !find_command(argv[1], &opt->command)) {
    return diag_fail(diag, "USAGE", NULL, "expected a command and a program path");
  }
  opt->prog_path = argv[2];
  switch (opt->command) {
    case CMD_CHECK:
    case CMD_IR:
    case CMD_ABI:
    case CMD_ADD:
    case CMD_EXPORT:
      /* abi has one form: the name of each entry, one for each line. */
      return argc == 3 ? 1 : diag_fail(diag, "USAGE", NULL, "too many arguments");
    case CMD_EVAL:
    case CMD_RUN:
      if (argc < 4) return diag_fail(diag, "USAGE", NULL, "%s needs a definition name", opt->command == CMD_RUN ? "run" : "eval");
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

/* Lowers the entries, then runs the ir, abi or build command. */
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
    case CMD_RENAME:
    case CMD_QUERY:
    case CMD_CHECK:
    case CMD_EVAL:
    case CMD_RUN:
    case CMD_BUILD:
    case CMD_ADD:
    case CMD_EXPORT:
      break;
  }
  out = fopen(opt->out_path, "wb");
  if (out == NULL) return diag_fail(diag, "IO", NULL, "cannot write '%s'", opt->out_path) + 1;
  ok = target_write(&prog, opt->runtime ? TARGET_PART_RUNTIME : TARGET_PART_MAIN, out, stderr);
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
  const char *text;
  size_t len;
  CheckMode mode;
  Machine m2;
  Diag *diag;
} AddCtx;

/* The re-check hook of store_add: the file text, a newline, then the export
   print of KEEP, checked again into CTX->m2. A failure prints one fault line
   and keeps the diag for stderr. */
static Machine *add_recheck(void *ctx, sqlite3 *db, const Machine *m, const unsigned char *keep, uint32_t keep_count, FILE *out) {
  AddCtx *c = ctx;
  char *printed = NULL;
  size_t printed_len = 0;
  DeclList decls;
  int rc = export_text(db, m, c->arena, keep, keep_count, &printed, &printed_len, out);
  if (rc == 1) return NULL;
  char *joined = rc == 0 ? arena_alloc(c->arena, c->len + printed_len + 2u) : NULL;
  if (joined == NULL) {
    free(printed);
    store_fault_line(out, "add", NULL, "", "db", "re-check: no memory", "free memory and retry");
    return NULL;
  }
  size_t joined_len = c->len + 1u + printed_len;
  memcpy(joined, c->text, c->len);
  joined[c->len] = '\n';
  if (printed_len != 0) memcpy(joined + c->len + 1u, printed, printed_len);
  joined[joined_len] = '\0';
  free(printed);
  if (front_load(c->arena, c->path, joined, joined_len, &decls, c->diag) && check_program(c->arena, &decls, &c->m2, c->diag, c->mode)) return &c->m2;
  add_fault(out, c->diag, "re-check: ");
  return NULL;
}

/* notary-lang S3 U3: stores the checked program in the database at
   OPT->db_path. db_open closes the handle itself on a failure. */
static int add_command(const Options *opt, Arena *arena, const char *text, size_t len, Machine *machine, Diag *diag) {
  sqlite3 *db = NULL;
  AddCtx ctx;
  DbStatus status = db_open(&db, opt->db_path, DB_OPEN_WRITE);
  if (status != DB_OK) return diag_fail(diag, "DB", NULL, "%s: %s", opt->db_path, db_status_text(status)) + 2;
  memset(&ctx, 0, sizeof ctx);
  ctx.arena = arena;
  ctx.path = opt->prog_path;
  ctx.text = text;
  ctx.len = len;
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

static int run(const Options *opt, Arena *arena, Diag *diag) {
  char *text = NULL;
  size_t len = 0;
  /* export, rename and query read no file: the Machine holds the domain only. */
  int no_source = opt->command == CMD_EXPORT || opt->command == CMD_RENAME || opt->command == CMD_QUERY;
  if (!no_source && !read_source(arena, opt->prog_path, &text, &len, diag)) return opt->command == CMD_RUN ? 126 : 2;
  DeclList decls;
  Machine machine;
  /* S3 U3 (ruling Q-S3-4 (a)): a parse or check failure of add also gives
     one JSON fault line on stdout. The diag stays for stderr. */
  if (!front_load(arena, opt->prog_path, no_source ? "" : text, len, &decls, diag) || !check_program(arena, &decls, &machine, diag, opt->mode)) {
    if (opt->command == CMD_ADD) add_fault(stdout, diag, "");
    return opt->command == CMD_RUN ? 126 : 1;
  }
  switch (opt->command) {
    case CMD_CHECK: {
      uint32_t i;
      for (i = 0u; i < machine.def_count; i++) {
        uint64_t budget = 0u;
        uint64_t cleanup = 0u;
        if (script_entry_info(&machine, i, &budget, &cleanup)) {
          uint64_t cleanup_cap = cleanup > RUN_CLEANUP_FUEL_MAX ? RUN_CLEANUP_FUEL_MAX : cleanup;
          uint64_t peak = budget + RUN_FIXED_BYTES;
          printf("entry %s budget=%llu cleanup=%llu peak=%llu\n",
                 machine.defs[i].name,
                 (unsigned long long)budget,
                 (unsigned long long)cleanup_cap,
                 (unsigned long long)peak);
        }
      }
      puts("ok");
      return 0;
    }
    case CMD_EVAL:
      return eval_command(&machine, opt->entry, opt->args, opt->arg_count, stdout, stderr);
    case CMD_RUN:
      return run_command(&machine, opt->entry, opt->args, opt->arg_count, stderr);
    case CMD_ADD:
      return add_command(opt, arena, text, len, &machine, diag);
    case CMD_EXPORT:
      return export_command(opt->db_path, opt->prog_path, &machine, arena, diag);
    case CMD_RENAME:
      return rename_command(opt, arena, diag);
    case CMD_QUERY:
      return query_command(opt, &machine, arena, diag);
    case CMD_IR:
    case CMD_ABI:
    case CMD_BUILD:
      break;
  }
  return run_target(opt, &machine, diag);
}

int main(int argc, char **argv) {
  Diag diag;
  diag_init(&diag);
  Options opt;
  int kit = argc > 1 && strcmp(argv[1], "--kit") == 0;
  int dbarg = argc > kit + 2 && strcmp(argv[kit + 1], "--db") == 0 ? 2 : 0;
  int is_run = argc > kit + dbarg + 1 && strcmp(argv[kit + dbarg + 1], "run") == 0;
  if (!parse_options(argc - kit - dbarg, argv + kit + dbarg, &opt, &diag)) {
    diag_print(&diag, stderr);
    usage(stderr);
    return is_run ? 126 : 2;
  }
  opt.mode = kit ? CHECK_KIT : CHECK_GUEST;
  opt.db_path = dbarg != 0 ? argv[kit + 2] : "errand.db";
  Arena arena;
  arena_init(&arena, opt.command == CMD_RUN ? (size_t)RUN_ARENA_BYTES : ARENA_LIMIT_BYTES);
  int status = run(&opt, &arena, &diag);
  arena_release(&arena);
  if (status != 0 && diag.set) diag_print(&diag, stderr);
  return status;
}
