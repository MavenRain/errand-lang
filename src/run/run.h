/* Slice S5 Script runner interface and constants (design sections 3, 4, 5). */
#ifndef LANG_RUN_RUN_H
#define LANG_RUN_RUN_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "front/core.h"
#include "front/script.h"

/* Entry and step limits (sections 3.1 and 4.1). */
#define RUN_BUDGET_MAX 1073741824ULL
#define RUN_COMMANDS_MAX 1000000ULL
#define RUN_CLEANUP_FUEL_MAX 256u
#define RUN_CLEANUP_WALL_MS 5000u
#define RUN_SWEEP_WALL_MS 2000u
#define RUN_CLEANUP_EVAL_STEPS 2000000u
#define RUN_TEMPDIRS_MAX 64u
#define FS_TREE_DEPTH_MAX 64u
#define RUN_SLEEP_MAX_MS 3600000u

/* Peak memory bound constants (section 5.1; final values verified in U7). */
/* errand-lang S6 U6 (Q-S6-4 (a)): the libtcc compile and relocate of the
   native module of langc run, before run_reserve. RUN_TCC_BYTES is a part
   of RUN_BASE_BYTES, thus RUN_FIXED_BYTES and each peak= line do not
   change. The measured delta for the largest test/run Entry (fs.lang
   fsGlobStar, 88,899 bytes of C) is approximately 1.8 MB. */
#define RUN_TCC_BYTES 4194304ULL
#define RUN_PROC_BYTES 29360128ULL
#define RUN_BASE_BYTES (RUN_PROC_BYTES + RUN_TCC_BYTES)
#define RUN_ARGS_BYTES 1048576ULL
#define RUN_ARENA_BYTES 2147483648ULL

#define RUN_TLS_BYTES 40066ULL
#define RUN_IO_SCRATCH_BYTES 65536ULL
#define RUN_PATH_SCRATCH_BYTES 4096ULL
/* Q-S5-11 (a): the two static tables of cmd_fs.c. 64 entries of 1040 bytes
   (fs_tempdirs) and 64 levels of 272 bytes (fs_sweep_stack). */
#define RUN_TEMPDIR_TABLE_BYTES 66560ULL
#define RUN_SWEEP_STACK_BYTES 17408ULL
#define RUN_SPAWN_SCRATCH_BYTES 262144ULL

#define RUN_STATIC_BYTES \
  (RUN_TLS_BYTES + TRUST_SCRATCH_BYTES + TRUST_TABLE_BYTES + \
   RUN_IO_SCRATCH_BYTES + RUN_PATH_SCRATCH_BYTES + \
   RUN_TEMPDIR_TABLE_BYTES + RUN_SWEEP_STACK_BYTES + \
   RUN_SPAWN_SCRATCH_BYTES)

#define RUN_FIXED_BYTES \
  (RUN_BASE_BYTES + RUN_ARGS_BYTES + RUN_ARENA_BYTES + RUN_STATIC_BYTES)

typedef enum {
#define RUN_CODE(name, exit_val) CODE_##name,
#include "run/codes.h"
#undef RUN_CODE
  CODE_COUNT
} RunCode;

typedef enum {
  RUN_BODY,
  RUN_HANDLER,
  RUN_SWEEP
} RunPhase;

/* World region and ledger (section 5.3; calloc backing in U4 to U6, mmap in U7). */
typedef struct {
  unsigned char *base;
  size_t budget;
  size_t used;
  size_t active_cap;
  int active;
} World;

void world_init(World *w, unsigned char *base, size_t budget);
void world_release(World *w);
unsigned char *world_begin(World *w, size_t cap);
unsigned char *world_commit(World *w, size_t len);
void world_abort(World *w);
/* Per-step reclaim (S7 Q-S7-4 (a)): the ledger position before a step. */
size_t world_mark(const World *w);
/* Sets the ledger back to MARK. Returns 0 (no change) while a write is
   active or when MARK is after the ledger position. */
int world_rewind(World *w, size_t mark);

typedef struct {
  Machine *m;
  const char *entry_name;
  char *const *argv;
  int argc;
  FILE *err;
  RunPhase phase;
  uint64_t budget;
  uint32_t cleanup_left;
  uint64_t commands_done;
  uint64_t phase_deadline_ns;
  int interrupted;
  int closed_fd[3];
  int wake_pipe[2];
  World world;
  void *reserve_base;
  size_t reserve_len;
  /* errand-lang S7 U4 (SPEC 6.2): the Serve frame buffer, carry-over buffer
     and state region, cut from the start of the BUDGET bytes. The world
     ledger gets the remaining bytes. Each cap is 0 for an Entry. */
  uint64_t frame_cap;
  uint64_t state_cap;
  unsigned char *frame_buf;
  unsigned char *carry_buf;
  unsigned char *state_buf;
  uint32_t ctor_serve_of;
  uint32_t ctor_frame_lines;
  uint32_t ctor_frame_chunks;
  uint32_t ctor_stdin_line;
  uint32_t ctor_stdin_over;
  uint32_t ctor_stdin_eof;
  uint32_t ctor_stdin_closed;
  uint32_t ctor_stdin_failed;
  uint32_t ctor_entry_of;
  uint32_t ctor_pure;
  uint32_t ctor_exit;
  uint32_t ctor_argv;
  uint32_t ctor_env;
  uint32_t ctor_cwd;
  uint32_t ctor_write_stdout;
  uint32_t ctor_write_stderr;
  uint32_t ctor_read_stdin;
  uint32_t ctor_utc_now;
  uint32_t ctor_monotonic_now;
  uint32_t ctor_sleep;
  uint32_t ctor_fs_read;
  uint32_t ctor_fs_write;
  uint32_t ctor_fs_append;
  uint32_t ctor_fs_replace;
  uint32_t ctor_fs_list;
  uint32_t ctor_fs_stat;
  uint32_t ctor_fs_mkdir;
  uint32_t ctor_fs_remove;
  uint32_t ctor_fs_copy;
  uint32_t ctor_fs_move;
  uint32_t ctor_fs_tempdir;
  uint32_t ctor_proc_run;
  uint32_t ctor_proc_pipe;
  uint32_t ctor_http_request;
  uint32_t ctor_system_trust;
  uint32_t def_resp_fs_path;
  uint32_t def_resp_fs_unit;
  uint32_t def_resp_fs_bytes;
  uint32_t def_resp_fs_names;
  uint32_t def_resp_fs_stat;
  uint32_t def_proc_result_of;
  uint32_t def_resp_stdio;
  uint32_t def_resp_stdin;
  uint32_t def_resp_http;
  uint32_t def_resp_trust;
  uint32_t def_interrupt_of_code;
  const Value *val_unit;
  uint32_t tempdir_count;
  int failed;
  int exit_code;
} RunState;

/* Runs the Entry definition NAME in M with guest arguments ARGS[0, ARG_COUNT).
   Returns the process exit code (0 to 255, 125, or 126). The host-only
   src/run/run_host.c finds NAME and its budget and cleanup fuel with the
   checker, then calls run_entry. */
int run_command(Machine *m, const char *name, char *const *args, int arg_count, FILE *err);

/* errand-lang S6 U7: runs the program Entry definition at index ENTRY_IDX
   of M, with the BUDGET and CLEANUP values of its Entry type. The caller
   must make sure that ENTRY_IDX is a program Entry definition. This
   function has no checker dependency, thus the runtime archive
   build/rt/librt.a can contain it. Returns the process exit code. */
int run_entry(Machine *m, uint32_t entry_idx, const char *name, uint64_t budget, uint64_t cleanup,
              char *const *args, int arg_count, FILE *err);

/* errand-lang S7 U4 (Q-S7-1 (a)): runs the program Serve definition at index
   SERVE_IDX of M on the evaluator engine, with the BUDGET, CLEANUP, frame cap
   and state cap of its Serve type (SPEC 6.2). The caller must make sure that
   SERVE_IDX is a program Serve definition. Returns the process exit code. */
int run_serve(Machine *m, uint32_t serve_idx, const char *name, uint64_t budget, uint64_t cleanup,
              uint64_t frame_cap, uint64_t state_cap, char *const *args, int arg_count, FILE *err);

/* Runner helpers shared across src/run/cmd_*.c. */
void run_grant(RunState *r);
int run_fail(RunState *r, RunCode code, int exit_code, const char *msg);
const Value *run_decode(RunState *r, uint32_t def_idx, const Value *arg);
uint32_t run_fs_code(int e);
uint32_t run_stdio_code(int e);
/* Copies ROOT into R->state_buf (bounded by R->state_cap) while keeping DAG
   sharing, so the caller can rewind the arena and world to MARK (S7 U5).
   Returns the copied root, or NULL after calling run_fail. */
const Value *run_state_copy(RunState *r, const ArenaMark *mark, const Value *root);
/* Compacts live fold values (ACC and post-mark def values) into one block at
   G->mark in a reserved-slice arena (S9 U3, Q-S9-12 (b)). Soft failures leave
   the arena unchanged, double G->limit, and return ACC. */
const Value *run_fold_compact(Machine *m, FoldGc *g, const Value *acc);

/* Command count and interrupt state (sections 4.3 and 4.5).
   run_count_command counts one complete command: commands_done + 1 in
   RUN_BODY, cleanup_left - 1 in RUN_HANDLER.
   run_sig_pending is 1 when a command at an S2 point must stop: one signal
   in RUN_BODY, or a second signal in RUN_HANDLER. A command that stops sets
   r->interrupted and gives no response.
   run_sig_last_num is the number of the last SIGINT or SIGTERM, or 0.
   run_monotonic_ns reads CLOCK_MONOTONIC through the shim (0 on a fault).
   run_handler_expired is 1 in RUN_HANDLER when NOW_NS is at or after
   phase_deadline_ns. */
void run_count_command(RunState *r);
int run_sig_pending(const RunState *r);
int run_sig_last_num(void);
int run_monotonic_ns(uint64_t *out_ns);
void run_drain_wake_pipe(RunState *r);
int run_handler_expired(const RunState *r, uint64_t now_ns);

/* B8 and B9 command handlers (src/run/cmd_env.c). Each runs the OS effect,
   counts the command, grants fresh evaluator fuel, and returns the decoded response. */
const Value *run_cmd_argv(RunState *r);
const Value *run_cmd_env(RunState *r, const Value *name_val);
const Value *run_cmd_cwd(RunState *r);
const Value *run_cmd_write_stdio(RunState *r, int fd, const Value *bytes_val);
const Value *run_cmd_read_stdin(RunState *r, uint64_t cap);
const Value *run_cmd_utc_now(RunState *r);
const Value *run_cmd_monotonic_now(RunState *r);
const Value *run_cmd_sleep(RunState *r, const Value *dur_val);

/* B6 file system command handlers and tempdir sweep (src/run/cmd_fs.c). */
const Value *run_cmd_fs_read(RunState *r, const Value *path_val, uint64_t cap);
const Value *run_cmd_fs_write(RunState *r, const Value *path_val, const Value *bytes_val);
const Value *run_cmd_fs_append(RunState *r, const Value *path_val, const Value *bytes_val);
const Value *run_cmd_fs_replace(RunState *r, const Value *path_val, const Value *bytes_val);
const Value *run_cmd_fs_list(RunState *r, const Value *path_val, uint64_t cap);
const Value *run_cmd_fs_stat(RunState *r, const Value *path_val, int follow);
const Value *run_cmd_fs_mkdir(RunState *r, const Value *path_val, int parents);
const Value *run_cmd_fs_remove(RunState *r, const Value *path_val);
const Value *run_cmd_fs_copy(RunState *r, const Value *from_val, const Value *to_val);
const Value *run_cmd_fs_move(RunState *r, const Value *from_val, const Value *to_val);
const Value *run_cmd_fs_tempdir(RunState *r);
void run_tempdirs_sweep(RunState *r);

/* The one IO scratch buffer of RUN_STATIC_BYTES (defined in src/run/cmd_fs.c).
   fsCopy and systemTrust use it; one command runs at a time. */
extern unsigned char run_io_scratch[RUN_IO_SCRATCH_BYTES];

/* B11 command handlers (src/run/cmd_http.c). REQ_VAL is an httpReqOf value
   and ANCHORS_VAL is a trustAnchorsOf value, each with one Bytes argument. */
const Value *run_cmd_system_trust(RunState *r, uint64_t cap);
const Value *run_cmd_http_request(RunState *r, const Value *req_val,
                                  const Value *body_val, const Value *anchors_val);

/* B7 process command handlers (src/run/cmd_proc.c). */
const Value *run_cmd_proc_run(RunState *r, const Value *spec_val, const Value *stdin_val);
const Value *run_cmd_proc_pipe(RunState *r, const Value *first_val,
                               const Value *stdin_val, const Value *second_val);

#endif
