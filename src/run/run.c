/* Slice S5 Script runner: start phase and step loop (design sections 3 and 4).
   Single-threaded, no thread-local storage. */
#define _POSIX_C_SOURCE 200809L

#include "run/run.h"
#include "run/shim.h"
#include "front/script.h"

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
    if (strcmp(m->defs[i].name, name) == 0)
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
  world_init(&r->world, base, (size_t)r->budget);
  arena_reserve(arena, (unsigned char *)base + (size_t)r->budget, arena_part);
  return 1;
}

/* First signal in RUN_BODY at a safe point (section 4.5): the phase becomes
   RUN_HANDLER, the wall deadline starts, and entryOnInterrupt gets the
   interrupt value under grant F3. Returns the handler script, or NULL after
   a bound end. */
static const Value *enter_handler(RunState *r, const Value *entry_val) {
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
  next = intr == NULL ? NULL : apply_value(m, entry_val->args[3], intr);
  if (next == NULL || (m->diag != NULL && m->diag->set)) {
    fail_eval_diag(r);
    return NULL;
  }
  return next;
}

int run_entry(Machine *m, uint32_t entry_idx, const char *name, uint64_t budget, uint64_t cleanup,
              char *const *args, int arg_count, FILE *err) {
  RunState r;
  const Value *entry_val;
  const Value *cur;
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
     def. Check the index again; the standalone tables come from the
     emitted C. */
  if (entry_idx >= m->def_count || m->defs[entry_idx].origin != ORIGIN_PROGRAM)
    return run_fail(&r, CODE_RUN_ENTRY, 126, "no Entry definition has this name");
  r.budget = budget;
  r.cleanup_left = cleanup > RUN_CLEANUP_FUEL_MAX ? RUN_CLEANUP_FUEL_MAX : (uint32_t)cleanup;

  /* Start step 4: build/langc-fault parses ERRAND_FAULT (section 6.3).
     build/langc does not read the variable. */
  if (!sh_fault_init())
    return run_fail(&r, CODE_RUN_FAULT_SPEC, 126, "ERRAND_FAULT has a rule that is not legal");

  /* Start step 5: resolve Script/Entry constructors and decode defs. */
  if (!resolve_domain_names(&r))
    return run_fail(&r, CODE_RUN_INTERNAL, 126, "missing Script or Entry domain definition");

  /* Start step 6: the reservation of section 5.4. */
  if (!run_reserve(&r))
    return run_fail(&r, CODE_RUN_RESERVE, 126, "cannot reserve the memory bound");

  /* Start step 7: closed stdio streams, wake pipe, SIGPIPE disposition. */
  if (!init_start_streams_and_pipe(&r)) {
    rc = run_fail(&r, CODE_RUN_START, 126, "cannot initialize wake pipe or signal state");
    run_cleanup(&r);
    return rc;
  }

  /* Start step 8: evaluate Entry value and extract entryBody. */
  run_grant(&r);
  entry_val = def_value(m, entry_idx);
  if (entry_val == NULL || (m->diag != NULL && m->diag->set)) {
    rc = fail_eval_diag(&r);
    run_cleanup(&r);
    return rc;
  }
  if (!val_is(entry_val, OP_CTOR) || entry_val->inst != r.ctor_entry_of || entry_val->argc != 4u) {
    rc = run_fail(&r, CODE_RUN_INTERNAL, 125, "Entry definition did not evaluate to entryOf");
    run_cleanup(&r);
    return rc;
  }
  cur = entry_val->args[2];

  /* Step loop (section 4.3). */
  for (;;) {
    uint32_t inst;
    const Value *k = NULL;
    const Value *resp = NULL;
    int at_end = cur != NULL && val_is(cur, OP_CTOR) &&
                 (cur->inst == r.ctor_pure || cur->inst == r.ctor_exit);

    /* S1 safe point (sections 4.3 and 4.5). A body that is at scPure or
       scExit is complete: a signal does not start the handler. */
    if (r.phase == RUN_BODY && !at_end && (r.interrupted || run_sig_count >= 1)) {
      if (run_sig_count < 1) {
        rc = run_fail(&r, CODE_RUN_INTERNAL, 125, "a command stopped with no signal");
        break;
      }
      cur = enter_handler(&r, entry_val);
      if (cur == NULL) {
        rc = r.exit_code;
        break;
      }
      continue;
    }
    if (r.phase == RUN_HANDLER) {
      uint64_t now_ns = 0u;
      if (run_sig_count >= 2) {
        rc = bound_end(&r, "a second signal arrived");
        break;
      }
      if (!run_monotonic_ns(&now_ns)) {
        rc = bound_end(&r, "CLOCK_MONOTONIC failed in the handler phase");
        break;
      }
      if (run_handler_expired(&r, now_ns)) {
        rc = bound_end(&r, "the handler passed RUN_CLEANUP_WALL_MS");
        break;
      }
      if (r.interrupted) {
        rc = bound_end(&r, "a handler command was stopped");
        break;
      }
    }

    if (cur == NULL || !val_is(cur, OP_CTOR)) {
      rc = run_fail(&r, CODE_RUN_STUCK, 125, "script value is not a Script constructor");
      break;
    }
    inst = cur->inst;
    if (inst == r.ctor_pure || inst == r.ctor_exit) {
      const Value *ec = cur->argc == 2u ? cur->args[1] : NULL;
      if (ec == NULL || !val_is(ec, OP_EXIT_CODE_OF) || ec->argc != 1u ||
          ec->args[0]->kind != VAL_NAT || ec->args[0]->nat > 255u) {
        rc = run_fail(&r, CODE_RUN_STUCK, 125, "exit code value is stuck");
        break;
      }
      rc = (int)ec->args[0]->nat;
      break;
    }

    if (r.phase == RUN_BODY && r.commands_done >= RUN_COMMANDS_MAX) {
      rc = run_fail(&r, CODE_RUN_COMMANDS, 125, "body exceeded RUN_COMMANDS_MAX commands");
      break;
    }
    if (r.phase == RUN_HANDLER && r.cleanup_left == 0u) {
      rc = bound_end(&r, "the cleanup fuel is 0 at a command");
      break;
    }

    if (inst == r.ctor_argv && cur->argc == 2u) {
      k = cur->args[1];
      resp = run_cmd_argv(&r);
    } else if (inst == r.ctor_env && cur->argc == 3u) {
      if (cur->args[1]->kind != VAL_BYTES) {
        rc = run_fail(&r, CODE_RUN_STUCK, 125, "env name is stuck");
        break;
      }
      k = cur->args[2];
      resp = run_cmd_env(&r, cur->args[1]);
    } else if (inst == r.ctor_cwd && cur->argc == 2u) {
      k = cur->args[1];
      resp = run_cmd_cwd(&r);
    } else if (inst == r.ctor_write_stdout && cur->argc == 3u) {
      if (cur->args[1]->kind != VAL_BYTES) {
        rc = run_fail(&r, CODE_RUN_STUCK, 125, "writeStdout payload is stuck");
        break;
      }
      k = cur->args[2];
      resp = run_cmd_write_stdio(&r, 1, cur->args[1]);
    } else if (inst == r.ctor_write_stderr && cur->argc == 3u) {
      if (cur->args[1]->kind != VAL_BYTES) {
        rc = run_fail(&r, CODE_RUN_STUCK, 125, "writeStderr payload is stuck");
        break;
      }
      k = cur->args[2];
      resp = run_cmd_write_stdio(&r, 2, cur->args[1]);
    } else if (inst == r.ctor_read_stdin && cur->argc == 3u) {
      if (cur->args[1]->kind != VAL_NAT) {
        rc = run_fail(&r, CODE_RUN_STUCK, 125, "readStdin cap is stuck");
        break;
      }
      k = cur->args[2];
      resp = run_cmd_read_stdin(&r, cur->args[1]->nat);
    } else if (inst == r.ctor_utc_now && cur->argc == 2u) {
      k = cur->args[1];
      resp = run_cmd_utc_now(&r);
    } else if (inst == r.ctor_monotonic_now && cur->argc == 2u) {
      k = cur->args[1];
      resp = run_cmd_monotonic_now(&r);
    } else if (inst == r.ctor_sleep && cur->argc == 3u) {
      if (!val_is(cur->args[1], OP_DURATION_OF) || cur->args[1]->argc != 1u ||
          cur->args[1]->args[0]->kind != VAL_NAT) {
        rc = run_fail(&r, CODE_RUN_STUCK, 125, "sleepBounded duration is stuck");
        break;
      }
      k = cur->args[2];
      resp = run_cmd_sleep(&r, cur->args[1]);
    } else if (inst == r.ctor_fs_read && cur->argc == 4u) {
      if (!is_fs_path_val(cur->args[1]) || cur->args[2]->kind != VAL_NAT) {
        rc = run_fail(&r, CODE_RUN_STUCK, 125, "fsRead argument is stuck");
        break;
      }
      k = cur->args[3];
      resp = run_cmd_fs_read(&r, cur->args[1], cur->args[2]->nat);
    } else if (inst == r.ctor_fs_write && cur->argc == 4u) {
      if (!is_fs_path_val(cur->args[1]) || cur->args[2]->kind != VAL_BYTES) {
        rc = run_fail(&r, CODE_RUN_STUCK, 125, "fsWrite argument is stuck");
        break;
      }
      k = cur->args[3];
      resp = run_cmd_fs_write(&r, cur->args[1], cur->args[2]);
    } else if (inst == r.ctor_fs_append && cur->argc == 4u) {
      if (!is_fs_path_val(cur->args[1]) || cur->args[2]->kind != VAL_BYTES) {
        rc = run_fail(&r, CODE_RUN_STUCK, 125, "fsAppend argument is stuck");
        break;
      }
      k = cur->args[3];
      resp = run_cmd_fs_append(&r, cur->args[1], cur->args[2]);
    } else if (inst == r.ctor_fs_replace && cur->argc == 4u) {
      if (!is_fs_path_val(cur->args[1]) || cur->args[2]->kind != VAL_BYTES) {
        rc = run_fail(&r, CODE_RUN_STUCK, 125, "fsReplace argument is stuck");
        break;
      }
      k = cur->args[3];
      resp = run_cmd_fs_replace(&r, cur->args[1], cur->args[2]);
    } else if (inst == r.ctor_fs_list && cur->argc == 4u) {
      if (!is_fs_path_val(cur->args[1]) || cur->args[2]->kind != VAL_NAT) {
        rc = run_fail(&r, CODE_RUN_STUCK, 125, "fsList argument is stuck");
        break;
      }
      k = cur->args[3];
      resp = run_cmd_fs_list(&r, cur->args[1], cur->args[2]->nat);
    } else if (inst == r.ctor_fs_stat && cur->argc == 4u) {
      int follow = 0;
      if (!is_fs_path_val(cur->args[1]) || !is_bool_val(cur->args[2], &follow)) {
        rc = run_fail(&r, CODE_RUN_STUCK, 125, "fsStat argument is stuck");
        break;
      }
      k = cur->args[3];
      resp = run_cmd_fs_stat(&r, cur->args[1], follow);
    } else if (inst == r.ctor_fs_mkdir && cur->argc == 4u) {
      int parents = 0;
      if (!is_fs_path_val(cur->args[1]) || !is_bool_val(cur->args[2], &parents)) {
        rc = run_fail(&r, CODE_RUN_STUCK, 125, "fsMkdir argument is stuck");
        break;
      }
      k = cur->args[3];
      resp = run_cmd_fs_mkdir(&r, cur->args[1], parents);
    } else if (inst == r.ctor_fs_remove && cur->argc == 3u) {
      if (!is_fs_path_val(cur->args[1])) {
        rc = run_fail(&r, CODE_RUN_STUCK, 125, "fsRemove path is stuck");
        break;
      }
      k = cur->args[2];
      resp = run_cmd_fs_remove(&r, cur->args[1]);
    } else if (inst == r.ctor_fs_copy && cur->argc == 4u) {
      if (!is_fs_path_val(cur->args[1]) || !is_fs_path_val(cur->args[2])) {
        rc = run_fail(&r, CODE_RUN_STUCK, 125, "fsCopy path is stuck");
        break;
      }
      k = cur->args[3];
      resp = run_cmd_fs_copy(&r, cur->args[1], cur->args[2]);
    } else if (inst == r.ctor_fs_move && cur->argc == 4u) {
      if (!is_fs_path_val(cur->args[1]) || !is_fs_path_val(cur->args[2])) {
        rc = run_fail(&r, CODE_RUN_STUCK, 125, "fsMove path is stuck");
        break;
      }
      k = cur->args[3];
      resp = run_cmd_fs_move(&r, cur->args[1], cur->args[2]);
    } else if (inst == r.ctor_fs_tempdir && cur->argc == 2u) {
      k = cur->args[1];
      resp = run_cmd_fs_tempdir(&r);
    } else if (inst == r.ctor_proc_run && cur->argc == 4u) {
      if (!is_cmd_spec_val(cur->args[1]) || cur->args[2]->kind != VAL_BYTES) {
        rc = run_fail(&r, CODE_RUN_STUCK, 125, "procRun argument is stuck");
        break;
      }
      k = cur->args[3];
      resp = run_cmd_proc_run(&r, cur->args[1], cur->args[2]);
    } else if (inst == r.ctor_proc_pipe && cur->argc == 5u) {
      if (!is_cmd_spec_val(cur->args[1]) || cur->args[2]->kind != VAL_BYTES ||
          !is_cmd_spec_val(cur->args[3])) {
        rc = run_fail(&r, CODE_RUN_STUCK, 125, "procPipe argument is stuck");
        break;
      }
      k = cur->args[4];
      resp = run_cmd_proc_pipe(&r, cur->args[1], cur->args[2], cur->args[3]);
    } else if (inst == r.ctor_http_request && cur->argc == 5u) {
      if (!is_http_req_val(cur->args[1]) || cur->args[2]->kind != VAL_BYTES ||
          !is_trust_anchors_val(cur->args[3])) {
        rc = run_fail(&r, CODE_RUN_STUCK, 125, "httpRequest argument is stuck");
        break;
      }
      k = cur->args[4];
      resp = run_cmd_http_request(&r, cur->args[1], cur->args[2], cur->args[3]);
    } else if (inst == r.ctor_system_trust && cur->argc == 3u) {
      if (cur->args[1]->kind != VAL_NAT) {
        rc = run_fail(&r, CODE_RUN_STUCK, 125, "systemTrust argument is stuck");
        break;
      }
      k = cur->args[2];
      resp = run_cmd_system_trust(&r, cur->args[1]->nat);
    } else {
      rc = run_fail(&r, CODE_RUN_STUCK, 125, "script value is not a Script constructor");
      break;
    }

    if (r.failed) {
      rc = r.exit_code;
      break;
    }
    /* A stopped command gives no response and its continuation does not run
       (section 4.5). S1 starts the handler, or makes the bound end. */
    if (r.interrupted)
      continue;
    if (resp == NULL || (m->diag != NULL && m->diag->set)) {
      rc = fail_eval_diag(&r);
      break;
    }

    cur = apply_value(m, k, resp);
    if (cur == NULL || (m->diag != NULL && m->diag->set)) {
      rc = fail_eval_diag(&r);
      break;
    }
  }

  run_tempdirs_sweep(&r);
  run_cleanup(&r);
  return rc;
}
