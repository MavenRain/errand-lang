/* Slice S5 Script runner: start phase and step loop (design sections 3 and 4).
   Single-threaded, no thread-local storage. */
#define _POSIX_C_SOURCE 200809L

#include "run/run.h"
#include "run/shim.h"
#include "front/script.h"

#include <poll.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <string.h>
#include <unistd.h>

#define NO_INDEX UINT32_MAX

static volatile sig_atomic_t run_wake_wr = -1;

static void on_sigchld(int signo) {
  int saved = errno;
  unsigned char b = 0u;
  (void)signo;
  if (run_wake_wr >= 0) {
    ssize_t n = write((int)run_wake_wr, &b, 1u);
    (void)n;
  }
  errno = saved;
}

/* SIGINT and SIGTERM state (section 4.5). The handler function uses only
   volatile sig_atomic_t objects, write and _exit. The mask of the handler
   has SIGINT, SIGTERM and SIGCHLD, so no second handler runs in the count. */
static volatile sig_atomic_t run_sig_count = 0;
static volatile sig_atomic_t run_sig_last = 0;

static void on_sigint_term(int signo) {
  int saved = errno;
  unsigned char b = 0u;
  run_sig_last = signo;
  run_sig_count = run_sig_count + 1;
  if (run_sig_count >= 3)
    _exit(128 + signo);
  if (run_wake_wr >= 0) {
    ssize_t n = write((int)run_wake_wr, &b, 1u);
    (void)n;
  }
  errno = saved;
}

static const char *run_code_name(RunCode code) {
  switch (code) {
#define RUN_CODE(name, exit_val) case CODE_##name: return #name;
#include "run/codes.h"
#undef RUN_CODE
  case CODE_COUNT:
    break;
  }
  return "RUN_INTERNAL";
}

int run_fail(RunState *r, RunCode code, int exit_code, const char *msg) {
  if (!r->failed) {
    /* A fault in the handler phase is a bound end (section 4.5). */
    if (r->phase == RUN_HANDLER) {
      code = CODE_RUN_BOUND;
      exit_code = 128 + (int)run_sig_last;
    }
    fprintf(r->err, "langc: %s: %s: %s\n", run_code_name(code), r->entry_name, msg);
    r->failed = 1;
    r->exit_code = exit_code;
  }
  if (r->m != NULL && r->m->diag != NULL)
    r->m->diag->set = 0;
  return r->exit_code;
}

void run_grant(RunState *r) {
  r->m->fuel = r->phase == RUN_HANDLER ? RUN_CLEANUP_EVAL_STEPS : EVAL_FUEL_STEPS;
  r->m->depth = 0u;
  r->m->def = r->entry_name;
}

const Value *run_decode(RunState *r, uint32_t def_idx, const Value *arg) {
  const Value *fn = def_value(r->m, def_idx);
  if (fn == NULL)
    return NULL;
  return apply_value(r->m, fn, arg);
}

void run_count_command(RunState *r) {
  if (r->phase == RUN_BODY) {
    r->commands_done++;
  } else if (r->phase == RUN_HANDLER && r->cleanup_left > 0u) {
    r->cleanup_left--;
  }
}

int run_sig_pending(const RunState *r) {
  int count = (int)run_sig_count;
  if (r->phase == RUN_BODY)
    return count >= 1;
  if (r->phase == RUN_HANDLER)
    return count >= 2;
  return 0;
}

int run_sig_last_num(void) {
  return (int)run_sig_last;
}

int run_monotonic_ns(uint64_t *out_ns) {
  struct timespec ts;
  if (sh_clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
    return 0;
  if (ts.tv_sec < 0 || ts.tv_nsec < 0 || ts.tv_nsec >= 1000000000L)
    return 0;
  if ((uint64_t)ts.tv_sec > (UINT64_MAX - (uint64_t)ts.tv_nsec) / 1000000000ULL)
    return 0;
  *out_ns = (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
  return 1;
}

void run_drain_wake_pipe(RunState *r) {
  unsigned char buf[64];
  if (r->wake_pipe[0] < 0)
    return;
  for (;;) {
    ssize_t n = read(r->wake_pipe[0], buf, sizeof buf);
    if (n > 0)
      continue;
    if (n < 0 && errno == EINTR)
      continue;
    break;
  }
}

int run_handler_expired(const RunState *r, uint64_t now_ns) {
  return r->phase == RUN_HANDLER && now_ns >= r->phase_deadline_ns;
}

static int bound_end(RunState *r, const char *msg) {
  return run_fail(r, CODE_RUN_BOUND, 128 + (int)run_sig_last, msg);
}

static uint32_t scan_ctor(const Machine *m, const char *name) {
  uint32_t i;
  for (i = 0u; i < m->ctor_count; i++) {
    if (strcmp(m->ctors[i].name, name) == 0)
      return i;
  }
  return NO_INDEX;
}

static uint32_t scan_def(const Machine *m, const char *name, int program_only) {
  uint32_t i;
  for (i = 0u; i < m->def_count; i++) {
    if (program_only && m->defs[i].origin != ORIGIN_PROGRAM)
      continue;
    if (def_visible(&m->defs[i]) && strcmp(m->defs[i].name, name) == 0)
      return i;
  }
  return NO_INDEX;
}

static int is_fs_path_val(const Value *v) {
  return val_is(v, OP_FS_PATH_OF) && v->argc == 1u &&
         v->args[0]->kind == VAL_BYTES &&
         script_fs_path_valid(v->args[0]->bytes, v->args[0]->byte_len);
}

static int is_cmd_spec_val(const Value *v) {
  return val_is(v, OP_CMD_SPEC_OF) && v->argc == 1u &&
         v->args[0]->kind == VAL_BYTES &&
         script_cmd_spec_valid(v->args[0]->bytes, v->args[0]->byte_len);
}

static int is_http_req_val(const Value *v) {
  return val_is(v, OP_HTTP_REQ_OF) && v->argc == 1u &&
         v->args[0]->kind == VAL_BYTES &&
         script_http_req_valid(v->args[0]->bytes, v->args[0]->byte_len);
}

/* The shape only: run_cmd_http_request decodes the anchors of an https request. */
static int is_trust_anchors_val(const Value *v) {
  return val_is(v, OP_TRUST_ANCHORS_OF) && v->argc == 1u &&
         v->args[0]->kind == VAL_BYTES;
}

static int is_bool_val(const Value *v, int *out) {
  if (val_is(v, OP_BOOL_TRUE) && v->argc == 0u) {
    *out = 1;
    return 1;
  }
  if (val_is(v, OP_BOOL_FALSE) && v->argc == 0u) {
    *out = 0;
    return 1;
  }
  return 0;
}

static int resolve_domain_names(RunState *r) {
  const Machine *m = r->m;
  r->ctor_entry_of = scan_ctor(m, "entryOf");
  r->ctor_pure = scan_ctor(m, "scPure");
  r->ctor_exit = scan_ctor(m, "scExit");
  r->ctor_argv = scan_ctor(m, "scArgv");
  r->ctor_env = scan_ctor(m, "scEnv");
  r->ctor_cwd = scan_ctor(m, "scCwd");
  r->ctor_write_stdout = scan_ctor(m, "scWriteStdout");
  r->ctor_write_stderr = scan_ctor(m, "scWriteStderr");
  r->ctor_read_stdin = scan_ctor(m, "scReadStdin");
  r->ctor_utc_now = scan_ctor(m, "scUtcNow");
  r->ctor_monotonic_now = scan_ctor(m, "scMonotonicNow");
  r->ctor_sleep = scan_ctor(m, "scSleep");
  r->ctor_fs_read = scan_ctor(m, "scFsRead");
  r->ctor_fs_write = scan_ctor(m, "scFsWrite");
  r->ctor_fs_append = scan_ctor(m, "scFsAppend");
  r->ctor_fs_replace = scan_ctor(m, "scFsReplace");
  r->ctor_fs_list = scan_ctor(m, "scFsList");
  r->ctor_fs_stat = scan_ctor(m, "scFsStat");
  r->ctor_fs_mkdir = scan_ctor(m, "scFsMkdir");
  r->ctor_fs_remove = scan_ctor(m, "scFsRemove");
  r->ctor_fs_copy = scan_ctor(m, "scFsCopy");
  r->ctor_fs_move = scan_ctor(m, "scFsMove");
  r->ctor_fs_tempdir = scan_ctor(m, "scFsTempdir");
  r->ctor_proc_run = scan_ctor(m, "scProcRun");
  r->ctor_proc_pipe = scan_ctor(m, "scProcPipe");
  r->ctor_http_request = scan_ctor(m, "scHttpRequest");
  r->ctor_system_trust = scan_ctor(m, "scSystemTrust");
  r->def_resp_http = scan_def(m, "respHttp", 0);
  r->def_resp_trust = scan_def(m, "respTrust", 0);
  r->def_resp_fs_path = scan_def(m, "respFsPath", 0);
  r->def_resp_fs_unit = scan_def(m, "respFsUnit", 0);
  r->def_resp_fs_bytes = scan_def(m, "respFsBytes", 0);
  r->def_resp_fs_names = scan_def(m, "respFsNames", 0);
  r->def_resp_fs_stat = scan_def(m, "respFsStat", 0);
  r->def_proc_result_of = scan_def(m, "procResultOf", 0);
  r->def_resp_stdio = scan_def(m, "respStdio", 0);
  r->def_resp_stdin = scan_def(m, "respStdin", 0);
  r->def_interrupt_of_code = scan_def(m, "interruptOfCode", 0);
  r->val_unit = val_make(r->m, OP_UNIT_VAL, 0, 0, NULL, NULL, NULL);
  return r->ctor_entry_of != NO_INDEX &&
         r->ctor_pure != NO_INDEX &&
         r->ctor_exit != NO_INDEX &&
         r->ctor_argv != NO_INDEX &&
         r->ctor_env != NO_INDEX &&
         r->ctor_cwd != NO_INDEX &&
         r->ctor_write_stdout != NO_INDEX &&
         r->ctor_write_stderr != NO_INDEX &&
         r->ctor_read_stdin != NO_INDEX &&
         r->ctor_utc_now != NO_INDEX &&
         r->ctor_monotonic_now != NO_INDEX &&
         r->ctor_sleep != NO_INDEX &&
         r->ctor_fs_read != NO_INDEX &&
         r->ctor_fs_write != NO_INDEX &&
         r->ctor_fs_append != NO_INDEX &&
         r->ctor_fs_replace != NO_INDEX &&
         r->ctor_fs_list != NO_INDEX &&
         r->ctor_fs_stat != NO_INDEX &&
         r->ctor_fs_mkdir != NO_INDEX &&
         r->ctor_fs_remove != NO_INDEX &&
         r->ctor_fs_copy != NO_INDEX &&
         r->ctor_fs_move != NO_INDEX &&
         r->ctor_fs_tempdir != NO_INDEX &&
         r->ctor_proc_run != NO_INDEX &&
         r->ctor_proc_pipe != NO_INDEX &&
         r->ctor_http_request != NO_INDEX &&
         r->ctor_system_trust != NO_INDEX &&
         r->def_resp_http != NO_INDEX &&
         r->def_resp_trust != NO_INDEX &&
         r->def_resp_fs_path != NO_INDEX &&
         r->def_resp_fs_unit != NO_INDEX &&
         r->def_resp_fs_bytes != NO_INDEX &&
         r->def_resp_fs_names != NO_INDEX &&
         r->def_resp_fs_stat != NO_INDEX &&
         r->def_proc_result_of != NO_INDEX &&
         r->def_resp_stdio != NO_INDEX &&
         r->def_resp_stdin != NO_INDEX &&
         r->def_interrupt_of_code != NO_INDEX &&
         r->val_unit != NULL;
}

static int set_nonblock_cloexec(int fd) {
  int flags = fcntl(fd, F_GETFD);
  if (flags < 0 || fcntl(fd, F_SETFD, flags | FD_CLOEXEC) < 0)
    return 0;
  flags = fcntl(fd, F_GETFL);
  if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0)
    return 0;
  return 1;
}

static int init_start_streams_and_pipe(RunState *r) {
  int fd;
  struct sigaction sa;
  /* Patch closed standard descriptors BEFORE sh_pipe so the wake pipe never
     lands on fd 0, 1, or 2 (section 4.2 step 7). */
  for (fd = 0; fd < 3; fd++) {
    if (fcntl(fd, F_GETFD) == -1) {
      int nfd;
      if (errno != EBADF)
        return 0;
      nfd = open("/dev/null", fd == 0 ? O_RDONLY : O_WRONLY);
      if (nfd < 0)
        return 0;
      if (nfd != fd) {
        if (dup2(nfd, fd) < 0) {
          close(nfd);
          return 0;
        }
        close(nfd);
      }
      r->closed_fd[fd] = 1;
    }
  }
  if (sh_pipe(r->wake_pipe) != 0) {
    r->wake_pipe[0] = -1;
    r->wake_pipe[1] = -1;
    return 0;
  }
  if (!set_nonblock_cloexec(r->wake_pipe[0]) || !set_nonblock_cloexec(r->wake_pipe[1]))
    return 0;
  /* SIGPIPE is ignored from U4 (section 4.6). SIGCHLD wakes the self-pipe
     for process waits (section 4.5). SIGINT and SIGTERM get the handler of
     section 4.5: no SA_RESTART, mask SIGINT, SIGTERM and SIGCHLD. */
  run_wake_wr = (sig_atomic_t)r->wake_pipe[1];
  memset(&sa, 0, sizeof sa);
  sa.sa_handler = SIG_IGN;
  sigemptyset(&sa.sa_mask);
  if (sigaction(SIGPIPE, &sa, NULL) != 0)
    return 0;
  memset(&sa, 0, sizeof sa);
  sa.sa_handler = on_sigchld;
  sigemptyset(&sa.sa_mask);
  sigaddset(&sa.sa_mask, SIGINT);
  sigaddset(&sa.sa_mask, SIGTERM);
  sigaddset(&sa.sa_mask, SIGCHLD);
  if (sigaction(SIGCHLD, &sa, NULL) != 0)
    return 0;
  memset(&sa, 0, sizeof sa);
  sa.sa_handler = on_sigint_term;
  sa.sa_flags = 0;
  sigemptyset(&sa.sa_mask);
  sigaddset(&sa.sa_mask, SIGINT);
  sigaddset(&sa.sa_mask, SIGTERM);
  sigaddset(&sa.sa_mask, SIGCHLD);
  if (sigaction(SIGINT, &sa, NULL) != 0 || sigaction(SIGTERM, &sa, NULL) != 0)
    return 0;
  return 1;
}

static int fail_eval_diag(RunState *r) {
  const Diag *d = r->m->diag;
  if (d != NULL && d->set && d->code != NULL) {
    if (strcmp(d->code, "EVAL_FUEL") == 0)
      return run_fail(r, CODE_RUN_FUEL, 125, d->msg);
    if (strcmp(d->code, "EVAL_DEPTH") == 0)
      return run_fail(r, CODE_RUN_DEPTH, 125, d->msg);
    if (strcmp(d->code, "OOM") == 0)
      return run_fail(r, CODE_RUN_OOM, 125, d->msg);
    return run_fail(r, CODE_RUN_INTERNAL, 125, d->msg);
  }
  return run_fail(r, CODE_RUN_INTERNAL, 125, "evaluator returned no value");
}

static void run_cleanup(RunState *r) {
  struct sigaction sa;
  memset(&sa, 0, sizeof sa);
  sa.sa_handler = SIG_DFL;
  sigemptyset(&sa.sa_mask);
  (void)sigaction(SIGCHLD, &sa, NULL);
  (void)sigaction(SIGINT, &sa, NULL);
  (void)sigaction(SIGTERM, &sa, NULL);
  run_wake_wr = -1;
  if (r->wake_pipe[0] >= 0) {
    close(r->wake_pipe[0]);
    r->wake_pipe[0] = -1;
  }
  if (r->wake_pipe[1] >= 0) {
    close(r->wake_pipe[1]);
    r->wake_pipe[1] = -1;
  }
  world_release(&r->world);
  if (r->m != NULL) {
    r->m->fold_gc = NULL;
    r->m->pat_log = NULL;
  }
  if (r->reserve_base != NULL) {
    arena_unreserve(r->m->arena);
    (void)munmap(r->reserve_base, r->reserve_len);
    r->reserve_base = NULL;
    r->reserve_len = 0u;
  }
}

/* Start step 6 (sections 5.2 and 5.4). One sh_mmap call reserves the world
   region (the first BUDGET bytes) and the arena part (RUN_ARENA_BYTES - A0).
   After this call the arena does not call calloc. */
static int run_reserve(RunState *r) {
  Arena *arena = r->m->arena;
  size_t a0 = arena->used_bytes;
  size_t arena_part;
  size_t total;
  void *base;
  if (a0 > (size_t)RUN_ARENA_BYTES)
    return 0;
  arena_part = (size_t)RUN_ARENA_BYTES - a0;
  total = (size_t)r->budget + arena_part;
  base = sh_mmap(NULL, total, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
  if (base == MAP_FAILED)
    return 0;
  r->reserve_base = base;
  r->reserve_len = total;
  /* errand-lang S7 U4/U5 (SPEC 6.2): a Serve cuts its state region first
     (page aligned for Value/Env objects), then its frame and carry-over
     buffers, from the start of the BUDGET bytes. The world ledger gets the
     remaining bytes. For an Entry each cap is 0. */
  r->state_buf = (unsigned char *)base;
  r->frame_buf = r->state_buf + (size_t)r->state_cap;
  r->carry_buf = r->frame_buf + (size_t)r->frame_cap;
  world_init(&r->world, r->carry_buf + (size_t)r->frame_cap,
             (size_t)r->budget - 2u * (size_t)r->frame_cap - (size_t)r->state_cap);
  arena_reserve(arena, (unsigned char *)base + (size_t)r->budget, arena_part);
  return 1;
}

/* First signal in RUN_BODY at a safe point (section 4.5): the phase becomes
   RUN_HANDLER, the wall deadline starts, and ON_INTR (entryOnInterrupt or
   serveOnInterrupt) gets the interrupt value under grant F3. Returns the
   handler script, or NULL after a bound end. */
static const Value *enter_handler(RunState *r, const Value *on_intr) {
  Machine *m = r->m;
  int sig = (int)run_sig_last;
  uint64_t now_ns = 0u;
  uint64_t span = (uint64_t)RUN_CLEANUP_WALL_MS * 1000000ULL;
  const Value *code;
  const Value *intr;
  const Value *next;

  r->phase = RUN_HANDLER;
  r->interrupted = 0;
  if (run_sig_count >= 2) {
    bound_end(r, "a second signal arrived");
    return NULL;
  }
  if (!run_monotonic_ns(&now_ns)) {
    bound_end(r, "CLOCK_MONOTONIC failed in the handler phase");
    return NULL;
  }
  r->phase_deadline_ns = now_ns > UINT64_MAX - span ? UINT64_MAX : now_ns + span;
  run_drain_wake_pipe(r);
  run_grant(r);
  code = val_nat(m, sig == SIGINT ? 0u : 1u);
  intr = code == NULL ? NULL : run_decode(r, r->def_interrupt_of_code, code);
  next = intr == NULL ? NULL : apply_value(m, on_intr, intr);
  if (next == NULL || (m->diag != NULL && m->diag->set)) {
    fail_eval_diag(r);
    return NULL;
  }
  return next;
}

/* Runs the Script CUR to its end (section 4.3). ON_INTR gets the first
   signal. When PURE_OUT is not NULL and the body ends at scPure, the result
   value goes to *PURE_OUT and the return value is 0 (a Serve step). Else
   the return value is the process exit code. */
static int run_script(RunState *r, const Value *cur, const Value *on_intr, const Value **pure_out) {
  Machine *m = r->m;
  int rc = 0;
  if (pure_out != NULL)
    *pure_out = NULL;
  for (;;) {
    uint32_t inst;
    const Value *k = NULL;
    const Value *resp = NULL;
    int at_end = cur != NULL && val_is(cur, OP_CTOR) &&
                 (cur->inst == r->ctor_pure || cur->inst == r->ctor_exit);

    /* S1 safe point (sections 4.3 and 4.5). A body that is at scPure or
       scExit is complete: a signal does not start the handler. */
    if (r->phase == RUN_BODY && !at_end && (r->interrupted || run_sig_count >= 1)) {
      if (run_sig_count < 1) {
        rc = run_fail(r, CODE_RUN_INTERNAL, 125, "a command stopped with no signal");
        break;
      }
      cur = enter_handler(r, on_intr);
      if (cur == NULL) {
        rc = r->exit_code;
        break;
      }
      continue;
    }
    if (r->phase == RUN_HANDLER) {
      uint64_t now_ns = 0u;
      if (run_sig_count >= 2) {
        rc = bound_end(r, "a second signal arrived");
        break;
      }
      if (!run_monotonic_ns(&now_ns)) {
        rc = bound_end(r, "CLOCK_MONOTONIC failed in the handler phase");
        break;
      }
      if (run_handler_expired(r, now_ns)) {
        rc = bound_end(r, "the handler passed RUN_CLEANUP_WALL_MS");
        break;
      }
      if (r->interrupted) {
        rc = bound_end(r, "a handler command was stopped");
        break;
      }
    }

    if (cur == NULL || !val_is(cur, OP_CTOR)) {
      rc = run_fail(r, CODE_RUN_STUCK, 125, "script value is not a Script constructor");
      break;
    }
    inst = cur->inst;
    if (inst == r->ctor_pure && pure_out != NULL && r->phase == RUN_BODY) {
      *pure_out = cur->argc == 2u ? cur->args[1] : NULL;
      if (*pure_out == NULL)
        rc = run_fail(r, CODE_RUN_STUCK, 125, "step result is stuck");
      break;
    }
    if (inst == r->ctor_pure || inst == r->ctor_exit) {
      const Value *ec = cur->argc == 2u ? cur->args[1] : NULL;
      if (ec == NULL || !val_is(ec, OP_EXIT_CODE_OF) || ec->argc != 1u ||
          ec->args[0]->kind != VAL_NAT || ec->args[0]->nat > 255u) {
        rc = run_fail(r, CODE_RUN_STUCK, 125, "exit code value is stuck");
        break;
      }
      rc = (int)ec->args[0]->nat;
      break;
    }

    if (r->phase == RUN_BODY && r->commands_done >= RUN_COMMANDS_MAX) {
      rc = run_fail(r, CODE_RUN_COMMANDS, 125, "body exceeded RUN_COMMANDS_MAX commands");
      break;
    }
    if (r->phase == RUN_HANDLER && r->cleanup_left == 0u) {
      rc = bound_end(r, "the cleanup fuel is 0 at a command");
      break;
    }

    if (inst == r->ctor_argv && cur->argc == 2u) {
      k = cur->args[1];
      resp = run_cmd_argv(r);
    } else if (inst == r->ctor_env && cur->argc == 3u) {
      if (cur->args[1]->kind != VAL_BYTES) {
        rc = run_fail(r, CODE_RUN_STUCK, 125, "env name is stuck");
        break;
      }
      k = cur->args[2];
      resp = run_cmd_env(r, cur->args[1]);
    } else if (inst == r->ctor_cwd && cur->argc == 2u) {
      k = cur->args[1];
      resp = run_cmd_cwd(r);
    } else if (inst == r->ctor_write_stdout && cur->argc == 3u) {
      if (cur->args[1]->kind != VAL_BYTES) {
        rc = run_fail(r, CODE_RUN_STUCK, 125, "writeStdout payload is stuck");
        break;
      }
      k = cur->args[2];
      resp = run_cmd_write_stdio(r, 1, cur->args[1]);
    } else if (inst == r->ctor_write_stderr && cur->argc == 3u) {
      if (cur->args[1]->kind != VAL_BYTES) {
        rc = run_fail(r, CODE_RUN_STUCK, 125, "writeStderr payload is stuck");
        break;
      }
      k = cur->args[2];
      resp = run_cmd_write_stdio(r, 2, cur->args[1]);
    } else if (inst == r->ctor_read_stdin && cur->argc == 3u) {
      if (cur->args[1]->kind != VAL_NAT) {
        rc = run_fail(r, CODE_RUN_STUCK, 125, "readStdin cap is stuck");
        break;
      }
      k = cur->args[2];
      resp = run_cmd_read_stdin(r, cur->args[1]->nat);
    } else if (inst == r->ctor_utc_now && cur->argc == 2u) {
      k = cur->args[1];
      resp = run_cmd_utc_now(r);
    } else if (inst == r->ctor_monotonic_now && cur->argc == 2u) {
      k = cur->args[1];
      resp = run_cmd_monotonic_now(r);
    } else if (inst == r->ctor_sleep && cur->argc == 3u) {
      if (!val_is(cur->args[1], OP_DURATION_OF) || cur->args[1]->argc != 1u ||
          cur->args[1]->args[0]->kind != VAL_NAT) {
        rc = run_fail(r, CODE_RUN_STUCK, 125, "sleepBounded duration is stuck");
        break;
      }
      k = cur->args[2];
      resp = run_cmd_sleep(r, cur->args[1]);
    } else if (inst == r->ctor_fs_read && cur->argc == 4u) {
      if (!is_fs_path_val(cur->args[1]) || cur->args[2]->kind != VAL_NAT) {
        rc = run_fail(r, CODE_RUN_STUCK, 125, "fsRead argument is stuck");
        break;
      }
      k = cur->args[3];
      resp = run_cmd_fs_read(r, cur->args[1], cur->args[2]->nat);
    } else if (inst == r->ctor_fs_write && cur->argc == 4u) {
      if (!is_fs_path_val(cur->args[1]) || cur->args[2]->kind != VAL_BYTES) {
        rc = run_fail(r, CODE_RUN_STUCK, 125, "fsWrite argument is stuck");
        break;
      }
      k = cur->args[3];
      resp = run_cmd_fs_write(r, cur->args[1], cur->args[2]);
    } else if (inst == r->ctor_fs_append && cur->argc == 4u) {
      if (!is_fs_path_val(cur->args[1]) || cur->args[2]->kind != VAL_BYTES) {
        rc = run_fail(r, CODE_RUN_STUCK, 125, "fsAppend argument is stuck");
        break;
      }
      k = cur->args[3];
      resp = run_cmd_fs_append(r, cur->args[1], cur->args[2]);
    } else if (inst == r->ctor_fs_replace && cur->argc == 4u) {
      if (!is_fs_path_val(cur->args[1]) || cur->args[2]->kind != VAL_BYTES) {
        rc = run_fail(r, CODE_RUN_STUCK, 125, "fsReplace argument is stuck");
        break;
      }
      k = cur->args[3];
      resp = run_cmd_fs_replace(r, cur->args[1], cur->args[2]);
    } else if (inst == r->ctor_fs_list && cur->argc == 4u) {
      if (!is_fs_path_val(cur->args[1]) || cur->args[2]->kind != VAL_NAT) {
        rc = run_fail(r, CODE_RUN_STUCK, 125, "fsList argument is stuck");
        break;
      }
      k = cur->args[3];
      resp = run_cmd_fs_list(r, cur->args[1], cur->args[2]->nat);
    } else if (inst == r->ctor_fs_stat && cur->argc == 4u) {
      int follow = 0;
      if (!is_fs_path_val(cur->args[1]) || !is_bool_val(cur->args[2], &follow)) {
        rc = run_fail(r, CODE_RUN_STUCK, 125, "fsStat argument is stuck");
        break;
      }
      k = cur->args[3];
      resp = run_cmd_fs_stat(r, cur->args[1], follow);
    } else if (inst == r->ctor_fs_mkdir && cur->argc == 4u) {
      int parents = 0;
      if (!is_fs_path_val(cur->args[1]) || !is_bool_val(cur->args[2], &parents)) {
        rc = run_fail(r, CODE_RUN_STUCK, 125, "fsMkdir argument is stuck");
        break;
      }
      k = cur->args[3];
      resp = run_cmd_fs_mkdir(r, cur->args[1], parents);
    } else if (inst == r->ctor_fs_remove && cur->argc == 3u) {
      if (!is_fs_path_val(cur->args[1])) {
        rc = run_fail(r, CODE_RUN_STUCK, 125, "fsRemove path is stuck");
        break;
      }
      k = cur->args[2];
      resp = run_cmd_fs_remove(r, cur->args[1]);
    } else if (inst == r->ctor_fs_copy && cur->argc == 4u) {
      if (!is_fs_path_val(cur->args[1]) || !is_fs_path_val(cur->args[2])) {
        rc = run_fail(r, CODE_RUN_STUCK, 125, "fsCopy path is stuck");
        break;
      }
      k = cur->args[3];
      resp = run_cmd_fs_copy(r, cur->args[1], cur->args[2]);
    } else if (inst == r->ctor_fs_move && cur->argc == 4u) {
      if (!is_fs_path_val(cur->args[1]) || !is_fs_path_val(cur->args[2])) {
        rc = run_fail(r, CODE_RUN_STUCK, 125, "fsMove path is stuck");
        break;
      }
      k = cur->args[3];
      resp = run_cmd_fs_move(r, cur->args[1], cur->args[2]);
    } else if (inst == r->ctor_fs_tempdir && cur->argc == 2u) {
      k = cur->args[1];
      resp = run_cmd_fs_tempdir(r);
    } else if (inst == r->ctor_proc_run && cur->argc == 4u) {
      if (!is_cmd_spec_val(cur->args[1]) || cur->args[2]->kind != VAL_BYTES) {
        rc = run_fail(r, CODE_RUN_STUCK, 125, "procRun argument is stuck");
        break;
      }
      k = cur->args[3];
      resp = run_cmd_proc_run(r, cur->args[1], cur->args[2]);
    } else if (inst == r->ctor_proc_pipe && cur->argc == 5u) {
      if (!is_cmd_spec_val(cur->args[1]) || cur->args[2]->kind != VAL_BYTES ||
          !is_cmd_spec_val(cur->args[3])) {
        rc = run_fail(r, CODE_RUN_STUCK, 125, "procPipe argument is stuck");
        break;
      }
      k = cur->args[4];
      resp = run_cmd_proc_pipe(r, cur->args[1], cur->args[2], cur->args[3]);
    } else if (inst == r->ctor_http_request && cur->argc == 5u) {
      if (!is_http_req_val(cur->args[1]) || cur->args[2]->kind != VAL_BYTES ||
          !is_trust_anchors_val(cur->args[3])) {
        rc = run_fail(r, CODE_RUN_STUCK, 125, "httpRequest argument is stuck");
        break;
      }
      k = cur->args[4];
      resp = run_cmd_http_request(r, cur->args[1], cur->args[2], cur->args[3]);
    } else if (inst == r->ctor_system_trust && cur->argc == 3u) {
      if (cur->args[1]->kind != VAL_NAT) {
        rc = run_fail(r, CODE_RUN_STUCK, 125, "systemTrust argument is stuck");
        break;
      }
      k = cur->args[2];
      resp = run_cmd_system_trust(r, cur->args[1]->nat);
    } else {
      rc = run_fail(r, CODE_RUN_STUCK, 125, "script value is not a Script constructor");
      break;
    }

    if (r->failed) {
      rc = r->exit_code;
      break;
    }
    /* A stopped command gives no response and its continuation does not run
       (section 4.5). S1 starts the handler, or makes the bound end. */
    if (r->interrupted)
      continue;
    if (resp == NULL || (m->diag != NULL && m->diag->set)) {
      rc = fail_eval_diag(r);
      break;
    }

    cur = apply_value(m, k, resp);
    if (cur == NULL || (m->diag != NULL && m->diag->set)) {
      rc = fail_eval_diag(r);
      break;
    }
  }
  return rc;
}

/* errand-lang S7 U4 (Q-S7-3 (a), SPEC 6.1 and 6.2): the stdin frame reader
   of a Serve definition. FRAME and CARRY are the two buffers of CAP bytes at
   the start of the BUDGET bytes. A read never uses more memory. */
enum { SR_LINE, SR_OVER, SR_END, SR_STOP };
enum { SE_EOF, SE_CLOSED, SE_FAILED };

typedef struct {
  int lines;
  size_t cap;
  unsigned char *frame;
  size_t flen;
  unsigned char *carry;
  size_t coff;
  size_t clen;
  int dropping;
  int at_end;
  int end_kind;
  uint32_t end_errno;
} ServeReader;

static void serve_set_end(ServeReader *s, int kind, int e) {
  s->at_end = 1;
  s->end_kind = kind;
  s->end_errno = e < 0 ? 0u : (uint32_t)e;
}

/* Reads at most CAP bytes into the empty carry buffer through the OS shim.
   Returns 1 when bytes came, 0 at the end of stdin, or -1 when a signal
   stops the read (E-10 safe point). */
static int serve_fill(RunState *r, ServeReader *s) {
  for (;;) {
    struct pollfd pfds[2];
    nfds_t nfds = 1u;
    int pr;
    ssize_t n;
    if (run_sig_pending(r)) {
      run_drain_wake_pipe(r);
      r->interrupted = 1;
      return -1;
    }
    pfds[0].fd = 0;
    pfds[0].events = POLLIN;
    pfds[0].revents = 0;
    if (r->wake_pipe[0] >= 0) {
      pfds[1].fd = r->wake_pipe[0];
      pfds[1].events = POLLIN;
      pfds[1].revents = 0;
      nfds = 2u;
    }
    pr = sh_poll(pfds, nfds, -1);
    if (pr > 0 && nfds == 2u && (pfds[1].revents & POLLIN))
      run_drain_wake_pipe(r);
    if (run_sig_pending(r)) {
      r->interrupted = 1;
      return -1;
    }
    if (pr < 0) {
      if (errno == EINTR)
        continue;
      serve_set_end(s, SE_FAILED, errno);
      return 0;
    }
    if (pr == 0 || pfds[0].revents == 0)
      continue;
    if (pfds[0].revents & POLLNVAL) {
      serve_set_end(s, SE_CLOSED, EBADF);
      return 0;
    }
    n = sh_read(0, s->carry, s->cap);
    if (n > 0) {
      s->coff = 0u;
      s->clen = (size_t)n;
      return 1;
    }
    if (n == 0) {
      serve_set_end(s, SE_EOF, 0);
      return 0;
    }
    if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
      continue;
    serve_set_end(s, errno == EBADF ? SE_CLOSED : SE_FAILED, errno);
    return 0;
  }
}

/* Gives the next frame: SR_LINE (bytes in FRAME[0, FLEN)), SR_OVER, SR_END,
   or SR_STOP after a signal. frameLines splits at LF, removes the LF and
   keeps CR. A line over CAP gives SR_OVER, then the bytes up to and
   including the next LF go. A last line with no LF comes before a clean
   EOF. frameChunks gives CAP bytes, and the last chunk can be shorter. */
static int serve_next(RunState *r, ServeReader *s) {
  for (;;) {
    if (run_sig_pending(r)) {
      run_drain_wake_pipe(r);
      r->interrupted = 1;
      return SR_STOP;
    }
    while (s->clen > 0u) {
      unsigned char b = s->carry[s->coff];
      s->coff++;
      s->clen--;
      if (!s->lines) {
        s->frame[s->flen++] = b;
        if (s->flen == s->cap)
          return SR_LINE;
      } else if (s->dropping) {
        s->dropping = b != 0x0Au;
      } else if (b == 0x0Au) {
        return SR_LINE;
      } else if (s->flen == s->cap) {
        s->dropping = 1;
        s->flen = 0u;
        return SR_OVER;
      } else {
        s->frame[s->flen++] = b;
      }
    }
    if (s->at_end) {
      if (s->flen > 0u && s->end_kind == SE_EOF)
        return SR_LINE;
      s->flen = 0u;
      return SR_END;
    }
    if (serve_fill(r, s) < 0)
      return SR_STOP;
  }
}

/* stdinLine (a copy of the frame bytes in the arena) or stdinOver. U5 adds
   the per-step reclaim of the arena. */
static const Value *serve_frame_value(RunState *r, const ServeReader *s, int fr) {
  Machine *m = r->m;
  unsigned char *copy;
  const Value *bytes;
  if (fr == SR_OVER)
    return val_ctor(m, r->ctor_stdin_over, NULL, 0u);
  copy = arena_alloc(m->arena, s->flen + 1u);
  if (copy == NULL) {
    diag_fail(m->diag, "OOM", r->entry_name, "the arena limit is reached");
    return NULL;
  }
  memcpy(copy, s->frame, s->flen);
  bytes = val_bytes(m, copy, s->flen);
  return bytes == NULL ? NULL : val_ctor(m, r->ctor_stdin_line, &bytes, 1u);
}

static const Value *serve_end_value(RunState *r, const ServeReader *s) {
  Machine *m = r->m;
  const Value *code;
  if (s->end_kind == SE_EOF)
    return val_ctor(m, r->ctor_stdin_eof, NULL, 0u);
  if (s->end_kind == SE_CLOSED)
    return val_ctor(m, r->ctor_stdin_closed, NULL, 0u);
  code = val_nat(m, (uint64_t)s->end_errno);
  return code == NULL ? NULL : val_ctor(m, r->ctor_stdin_failed, &code, 1u);
}

static int serve_exit_code(RunState *r, const Value *ec) {
  if (ec == NULL || !val_is(ec, OP_EXIT_CODE_OF) || ec->argc != 1u ||
      ec->args[0]->kind != VAL_NAT || ec->args[0]->nat > 255u)
    return run_fail(r, CODE_RUN_STUCK, 125, "exit code value is stuck");
  return (int)ec->args[0]->nat;
}

static int resolve_serve_names(RunState *r) {
  const Machine *m = r->m;
  r->ctor_serve_of = scan_ctor(m, "serveOf");
  r->ctor_frame_lines = scan_ctor(m, "frameLines");
  r->ctor_frame_chunks = scan_ctor(m, "frameChunks");
  r->ctor_stdin_line = scan_ctor(m, "stdinLine");
  r->ctor_stdin_over = scan_ctor(m, "stdinOver");
  r->ctor_stdin_eof = scan_ctor(m, "stdinEof");
  r->ctor_stdin_closed = scan_ctor(m, "stdinClosed");
  r->ctor_stdin_failed = scan_ctor(m, "stdinFailed");
  return r->ctor_serve_of != NO_INDEX &&
         r->ctor_frame_lines != NO_INDEX &&
         r->ctor_frame_chunks != NO_INDEX &&
         r->ctor_stdin_line != NO_INDEX &&
         r->ctor_stdin_over != NO_INDEX &&
         r->ctor_stdin_eof != NO_INDEX &&
         r->ctor_stdin_closed != NO_INDEX &&
         r->ctor_stdin_failed != NO_INDEX;
}

static const Value *apply2(Machine *m, const Value *f, const Value *a, const Value *b) {
  const Value *g = apply_value(m, f, a);
  return g == NULL ? NULL : apply_value(m, g, b);
}

/* The Serve loop (Q-S7-1, Q-S7-5, Q-S7-6 (a)). SERVE_VAL is
   serveOf budget cleanup frame statecap (pack S (pair init (pair step onEnd)))
   onInterrupt. Each frame gets fresh per-step bounds, then step state frame
   runs as a Script (Sum ExitCode S): inl code ends the server, inr next
   continues with the state next. The end of stdin runs onEnd state end. A
   signal at a safe point drops the partial frame and runs onInterrupt. */
static int run_serve_loop(RunState *r, const Value *serve_val) {
  Machine *m = r->m;
  const Value *frame_spec = serve_val->args[2];
  const Value *seed = serve_val->args[4];
  const Value *on_intr = serve_val->args[5];
  const Value *payload;
  const Value *fns;
  const Value *state;
  ServeReader s;
  ArenaMark am;
  size_t wm;
  const struct PatLog *pat_log0;
  int rc = 0;

  if (!val_is(frame_spec, OP_CTOR) || frame_spec->argc != 1u ||
      (frame_spec->inst != r->ctor_frame_lines && frame_spec->inst != r->ctor_frame_chunks) ||
      frame_spec->args[0]->kind != VAL_NAT || frame_spec->args[0]->nat != r->frame_cap)
    return run_fail(r, CODE_RUN_STUCK, 125, "serveFrame value is stuck");
  payload = val_is(seed, OP_PACK) && seed->argc == 2u ? seed->args[1] : NULL;
  if (payload == NULL || !val_is(payload, OP_PAIR) || payload->argc != 2u ||
      !val_is(payload->args[1], OP_PAIR) || payload->args[1]->argc != 2u)
    return run_fail(r, CODE_RUN_STUCK, 125, "serveSeed value is stuck");
  state = payload->args[0];
  fns = payload->args[1];

  memset(&s, 0, sizeof s);
  s.lines = frame_spec->inst == r->ctor_frame_lines;
  s.cap = (size_t)r->frame_cap;
  s.frame = r->frame_buf;
  s.carry = r->carry_buf;
  if (r->closed_fd[0])
    serve_set_end(&s, SE_CLOSED, EBADF);

  am = arena_mark(m->arena);
  wm = world_mark(&r->world);
  pat_log0 = m->pat_log;
  m->reclaim_mark = &am;

  for (;;) {
    int fr = serve_next(r, &s);
    const Value *arg;
    const Value *script;
    const Value *out = NULL;
    const Value *next;
    uint32_t i;
    if (fr == SR_STOP) {
      s.flen = 0u;
      script = enter_handler(r, on_intr);
      rc = script == NULL ? r->exit_code : run_script(r, script, on_intr, NULL);
      break;
    }
    r->commands_done = 0u;
    run_grant(r);
    arg = fr == SR_END ? serve_end_value(r, &s) : serve_frame_value(r, &s, fr);
    s.flen = 0u;
    script = arg == NULL ? NULL : apply2(m, fr == SR_END ? fns->args[1] : fns->args[0], state, arg);
    if (script == NULL || (m->diag != NULL && m->diag->set)) {
      rc = fail_eval_diag(r);
      break;
    }
    rc = run_script(r, script, on_intr, fr == SR_END ? NULL : &out);
    if (r->failed || out == NULL)
      break;
    if (val_is(out, OP_INL) && out->argc == 1u) {
      rc = serve_exit_code(r, out->args[0]);
      break;
    }
    if (!val_is(out, OP_INR) || out->argc != 1u) {
      rc = run_fail(r, CODE_RUN_STUCK, 125, "step result is stuck");
      break;
    }
    next = run_state_copy(r, &am, out->args[0]);
    if (next == NULL) {
      rc = r->exit_code;
      break;
    }
    for (i = 0u; i < m->def_count; i++) {
      if (m->defs[i].value != NULL && arena_after_mark(m->arena, &am, m->defs[i].value))
        m->defs[i].value = NULL;
    }
    /* run_state_copy follows Glue caps through their owning values. The
       machine's pattern log must be restored before its frame nodes go away. */
    m->pat_log = pat_log0;
    arena_rewind(m->arena, am);
    if (!world_rewind(&r->world, wm)) {
      rc = run_fail(r, CODE_RUN_INTERNAL, 125, "cannot rewind the world ledger");
      break;
    }
    state = next;
  }
  m->pat_log = pat_log0;
  m->reclaim_mark = NULL;
  return rc;
}

/* Start phase (section 4.2) for an Entry (SERVE 0) or a Serve (SERVE 1). */
static int run_main(Machine *m, uint32_t idx, const char *name, uint64_t budget, uint64_t cleanup,
                    uint64_t frame_cap, uint64_t state_cap, int serve,
                    char *const *args, int arg_count, FILE *err) {
  RunState r;
  const Value *val;
  int rc = 0;

  run_sig_count = 0;
  run_sig_last = 0;
  memset(&r, 0, sizeof r);
  r.m = m;
  r.entry_name = name;
  r.argv = args;
  r.argc = arg_count;
  r.err = err;
  r.phase = RUN_BODY;
  r.wake_pipe[0] = -1;
  r.wake_pipe[1] = -1;

  /* Start step 3: the caller (run_command in src/run/run_host.c, or
     rt_run_standalone in src/run/rt_main.c) found NAME as a program Entry
     or Serve def. Check the index again; the standalone tables come from
     the emitted C. */
  if (idx >= m->def_count || m->defs[idx].origin != ORIGIN_PROGRAM)
    return run_fail(&r, CODE_RUN_ENTRY, 126, "no Entry definition has this name");
  r.budget = budget;
  r.cleanup_left = cleanup > RUN_CLEANUP_FUEL_MAX ? RUN_CLEANUP_FUEL_MAX : (uint32_t)cleanup;
  /* SERVE_BUDGET (SPEC 6.2): the checker makes sure that
     2 * frame_cap + state_cap <= budget. Check it again. */
  if (serve && (frame_cap == 0u || frame_cap > budget / 2u || state_cap > budget - 2u * frame_cap))
    return run_fail(&r, CODE_RUN_INTERNAL, 126, "the Serve caps are not in the budget");
  r.frame_cap = frame_cap;
  r.state_cap = state_cap;

  /* Start step 4: build/langc-fault parses ERRAND_FAULT (section 6.3).
     build/langc does not read the variable. */
  if (!sh_fault_init())
    return run_fail(&r, CODE_RUN_FAULT_SPEC, 126, "ERRAND_FAULT has a rule that is not legal");

  /* Start step 5: resolve Script/Entry (and Serve) constructors and decode defs. */
  if (!resolve_domain_names(&r))
    return run_fail(&r, CODE_RUN_INTERNAL, 126, "missing Script or Entry domain definition");
  if (serve && !resolve_serve_names(&r))
    return run_fail(&r, CODE_RUN_INTERNAL, 126, "missing Serve domain definition");

  /* Start step 6: the reservation of section 5.4. */
  if (!run_reserve(&r))
    return run_fail(&r, CODE_RUN_RESERVE, 126, "cannot reserve the memory bound");
  m->fold_gc = run_fold_compact;
  m->pat_log = NULL;

  /* Start step 7: closed stdio streams, wake pipe, SIGPIPE disposition. */
  if (!init_start_streams_and_pipe(&r)) {
    rc = run_fail(&r, CODE_RUN_START, 126, "cannot initialize wake pipe or signal state");
    run_cleanup(&r);
    return rc;
  }

  /* Start step 8: evaluate the Entry or Serve value. */
  run_grant(&r);
  val = def_value(m, idx);
  if (val == NULL || (m->diag != NULL && m->diag->set)) {
    rc = fail_eval_diag(&r);
    run_cleanup(&r);
    return rc;
  }
  if (serve) {
    if (!val_is(val, OP_CTOR) || val->inst != r.ctor_serve_of || val->argc != 6u)
      rc = run_fail(&r, CODE_RUN_INTERNAL, 125, "Serve definition did not evaluate to serveOf");
    else
      rc = run_serve_loop(&r, val);
  } else if (!val_is(val, OP_CTOR) || val->inst != r.ctor_entry_of || val->argc != 4u) {
    rc = run_fail(&r, CODE_RUN_INTERNAL, 125, "Entry definition did not evaluate to entryOf");
  } else {
    rc = run_script(&r, val->args[2], val->args[3], NULL);
  }

  run_tempdirs_sweep(&r);
  run_cleanup(&r);
  return rc;
}

int run_entry(Machine *m, uint32_t entry_idx, const char *name, uint64_t budget, uint64_t cleanup,
              char *const *args, int arg_count, FILE *err) {
  return run_main(m, entry_idx, name, budget, cleanup, 0u, 0u, 0, args, arg_count, err);
}

int run_serve(Machine *m, uint32_t serve_idx, const char *name, uint64_t budget, uint64_t cleanup,
              uint64_t frame_cap, uint64_t state_cap, char *const *args, int arg_count, FILE *err) {
  return run_main(m, serve_idx, name, budget, cleanup, frame_cap, state_cap, 1, args, arg_count, err);
}
