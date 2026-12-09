/* Slice S5 B7 process commands: procRun and procPipe (design sections 2.3,
   4.6, 5.3, 6.2, 6.5). Single-threaded, no thread-local storage, no malloc,
   parent-side OS calls through shim.h only. */
#define _POSIX_C_SOURCE 200809L

#include "run/run.h"
#include "run/shim.h"
#include "front/script.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern char **environ;

#define SPAWN_ARGV_MAX 4096u
#define SPAWN_ENVP_MAX 8192u
#define SPAWN_STRBUF_MAX 131072u
#define SPAWN_EXEC_PATH_MAX 4096u

typedef struct {
  char *argv[SPAWN_ARGV_MAX];
  char *envp[SPAWN_ENVP_MAX];
  char strbuf[SPAWN_STRBUF_MAX];
  char cwd[FS_PATH_MAX_BYTES + 1u];
  char exec_path[SPAWN_EXEC_PATH_MAX];
  int has_cwd;
} SpawnScratch;

typedef char spawn_scratch_fits[(sizeof(SpawnScratch) <= RUN_SPAWN_SCRATCH_BYTES) ? 1 : -1];

static SpawnScratch proc_spawn_scratch;
static const unsigned char PROC_EMPTY_BYTES[1] = {0u};

typedef struct {
  int fd;
  unsigned char *buf;
  size_t cap;
  size_t len;
} CaptureStream;

typedef struct {
  pid_t pid;
  int reaped;
  int status;
} ProcChild;

typedef enum {
  SUP_DONE,
  SUP_OVER,
  SUP_TIMED_OUT,
  SUP_INTERRUPTED,
  SUP_FAULT,
  SUP_CLOCK_FAIL
} SupResult;

static void close_quiet(int fd) {
  int rc;
  if (fd < 0)
    return;
  do {
    rc = sh_close(fd);
  } while (rc < 0 && errno == EINTR);
}

static void close_fd_slot(int *fd) {
  if (*fd >= 0) {
    close_quiet(*fd);
    *fd = -1;
  }
}

static int fd_set_cloexec(int fd, int *out_err) {
  int flags = sh_fcntl(fd, F_GETFD, 0);
  if (flags < 0 || sh_fcntl(fd, F_SETFD, flags | FD_CLOEXEC) < 0) {
    *out_err = errno;
    return 0;
  }
  return 1;
}

static int fd_set_nonblock(int fd, int *out_err) {
  int flags = sh_fcntl(fd, F_GETFL, 0);
  if (flags < 0 || sh_fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) {
    *out_err = errno;
    return 0;
  }
  return 1;
}

/* Creates a pipe with FD_CLOEXEC on both ends, and O_NONBLOCK on the parent
   end selected by NONBLOCK_END (0 for read end, 1 for write end, -1 for none). */
static int make_pipe(int fds[2], int nonblock_end, int *out_err) {
  fds[0] = -1;
  fds[1] = -1;
  if (sh_pipe(fds) != 0) {
    *out_err = errno;
    fds[0] = -1;
    fds[1] = -1;
    return 0;
  }
  if (!fd_set_cloexec(fds[0], out_err) || !fd_set_cloexec(fds[1], out_err)) {
    close_fd_slot(&fds[0]);
    close_fd_slot(&fds[1]);
    return 0;
  }
  if ((nonblock_end == 0 || nonblock_end == 1) &&
      !fd_set_nonblock(fds[nonblock_end], out_err)) {
    close_fd_slot(&fds[0]);
    close_fd_slot(&fds[1]);
    return 0;
  }
  return 1;
}

static int env_overridden(const unsigned char *spec, size_t spec_len,
                          const ScriptCmdSpecView *v,
                          const char *entry, size_t name_len) {
  size_t pos = v->env_off;
  uint32_t i;
  for (i = 0u; i < v->env_count; i++) {
    ScriptBytes en;
    ScriptBytes ev;
    if (!script_cmd_spec_next_env(spec, spec_len, &pos, &en, &ev))
      return 0;
    if (en.len == name_len && memcmp(en.ptr, entry, name_len) == 0)
      return 1;
  }
  return 0;
}

/* Populates S from a validated CmdSpec using only script_cmd_spec_* accessors.
   Returns 1 on success, or 0 when a pointer table or scratch buffer overflows
   (which maps to procSpawnFailed fsLimit, code 11). */
static int spawn_prepare(SpawnScratch *s, const unsigned char *spec,
                         size_t spec_len, const ScriptCmdSpecView *v) {
  size_t str_used = 0u;
  size_t pos;
  size_t envc = 0u;
  uint32_t i;

  if (v->argc == 0u || v->argc >= SPAWN_ARGV_MAX)
    return 0;
  s->has_cwd = v->cwd_flag ? 1 : 0;
  if (s->has_cwd) {
    if (v->cwd.len > FS_PATH_MAX_BYTES)
      return 0;
    memcpy(s->cwd, v->cwd.ptr, v->cwd.len);
    s->cwd[v->cwd.len] = '\0';
  } else {
    s->cwd[0] = '\0';
  }

  pos = v->argv_off;
  for (i = 0u; i < v->argc; i++) {
    ScriptBytes arg;
    if (!script_cmd_spec_next_arg(spec, spec_len, &pos, &arg))
      return 0;
    if (arg.len + 1u > sizeof(s->strbuf) - str_used)
      return 0;
    s->argv[i] = s->strbuf + str_used;
    if (arg.len > 0u)
      memcpy(s->argv[i], arg.ptr, arg.len);
    s->argv[i][arg.len] = '\0';
    str_used += arg.len + 1u;
  }
  s->argv[v->argc] = NULL;

  if (v->env_mode == 0u && environ != NULL) {
    size_t j;
    for (j = 0u; environ[j] != NULL; j++) {
      const char *entry = environ[j];
      const char *eq = strchr(entry, '=');
      if (eq != NULL &&
          env_overridden(spec, spec_len, v, entry, (size_t)(eq - entry)))
        continue;
      if (envc >= SPAWN_ENVP_MAX - 1u)
        return 0;
      s->envp[envc++] = environ[j];
    }
  }

  pos = v->env_off;
  for (i = 0u; i < v->env_count; i++) {
    ScriptBytes en;
    ScriptBytes ev;
    size_t need;
    char *dst;
    if (!script_cmd_spec_next_env(spec, spec_len, &pos, &en, &ev))
      return 0;
    if (envc >= SPAWN_ENVP_MAX - 1u)
      return 0;
    if (en.len > sizeof(s->strbuf) || ev.len > sizeof(s->strbuf) ||
        en.len + ev.len + 2u > sizeof(s->strbuf) - str_used)
      return 0;
    need = en.len + 1u + ev.len + 1u;
    dst = s->strbuf + str_used;
    memcpy(dst, en.ptr, en.len);
    dst[en.len] = '=';
    if (ev.len > 0u)
      memcpy(dst + en.len + 1u, ev.ptr, ev.len);
    dst[en.len + 1u + ev.len] = '\0';
    s->envp[envc++] = dst;
    str_used += need;
  }
  s->envp[envc] = NULL;
  return 1;
}

/* Child side helpers (between fork and execve): raw POSIX calls only, no shims. */
static void child_fail(int status_wr, int err) {
  unsigned char buf[4];
  uint32_t u = err > 0 ? (uint32_t)err : (uint32_t)EIO;
  size_t off = 0u;
  buf[0] = (unsigned char)(u & 0xffu);
  buf[1] = (unsigned char)((u >> 8) & 0xffu);
  buf[2] = (unsigned char)((u >> 16) & 0xffu);
  buf[3] = (unsigned char)((u >> 24) & 0xffu);
  while (off < 4u) {
    ssize_t n = write(status_wr, buf + off, 4u - off);
    if (n > 0)
      off += (size_t)n;
    else if (n < 0 && errno == EINTR)
      continue;
    else
      break;
  }
  (void)close(status_wr);
  _exit(127);
}

static void child_reset_signals(void) {
  struct sigaction sa;
  sigset_t empty;
  memset(&sa, 0, sizeof sa);
  sa.sa_handler = SIG_DFL;
  sigemptyset(&sa.sa_mask);
  (void)sigaction(SIGPIPE, &sa, NULL);
  (void)sigaction(SIGINT, &sa, NULL);
  (void)sigaction(SIGTERM, &sa, NULL);
  (void)sigaction(SIGCHLD, &sa, NULL);
  sigemptyset(&empty);
  (void)sigprocmask(SIG_SETMASK, &empty, NULL);
}

static const char *child_find_path(char *const *envp) {
  size_t i;
  for (i = 0u; envp[i] != NULL; i++) {
    if (strncmp(envp[i], "PATH=", 5u) == 0)
      return envp[i] + 5u;
  }
  return NULL;
}

static void child_exec(SpawnScratch *s, int status_wr) {
  const char *prog = s->argv[0];
  const char *path;
  const char *p;
  size_t prog_len;
  int saved_err = 0;

  if (strchr(prog, '/') != NULL) {
    execve(prog, s->argv, s->envp);
    child_fail(status_wr, errno);
  }

  path = child_find_path(s->envp);
  if (path == NULL)
    path = "/usr/bin:/bin";
  if (*path == '\0')
    child_fail(status_wr, ENOENT);

  prog_len = strlen(prog);
  p = path;
  for (;;) {
    const char *colon = strchr(p, ':');
    size_t seg_len = colon == NULL ? strlen(p) : (size_t)(colon - p);
    size_t need;
    int e;
    if (seg_len == 0u) {
      need = 2u + prog_len;
      if (need >= sizeof(s->exec_path)) {
        if (saved_err == 0)
          saved_err = ENAMETOOLONG;
      } else {
        s->exec_path[0] = '.';
        s->exec_path[1] = '/';
        memcpy(s->exec_path + 2u, prog, prog_len + 1u);
        execve(s->exec_path, s->argv, s->envp);
        e = errno;
        if (e == EACCES || e == EPERM || e == EISDIR) {
          if (saved_err == 0 || saved_err == ENOENT || saved_err == ENOTDIR)
            saved_err = e;
        } else if (e == ENOENT || e == ENOTDIR || e == ELOOP || e == ENAMETOOLONG) {
          if (saved_err == 0)
            saved_err = e;
        } else {
          child_fail(status_wr, e);
        }
      }
    } else {
      int has_slash = p[seg_len - 1u] == '/';
      need = seg_len + (has_slash ? 0u : 1u) + prog_len;
      if (need >= sizeof(s->exec_path)) {
        if (saved_err == 0)
          saved_err = ENAMETOOLONG;
      } else {
        size_t off = seg_len;
        memcpy(s->exec_path, p, seg_len);
        if (!has_slash)
          s->exec_path[off++] = '/';
        memcpy(s->exec_path + off, prog, prog_len + 1u);
        execve(s->exec_path, s->argv, s->envp);
        e = errno;
        if (e == EACCES || e == EPERM || e == EISDIR) {
          if (saved_err == 0 || saved_err == ENOENT || saved_err == ENOTDIR)
            saved_err = e;
        } else if (e == ENOENT || e == ENOTDIR || e == ELOOP || e == ENAMETOOLONG) {
          if (saved_err == 0)
            saved_err = e;
        } else {
          child_fail(status_wr, e);
        }
      }
    }
    if (colon == NULL)
      break;
    p = colon + 1;
  }
  child_fail(status_wr, saved_err != 0 ? saved_err : ENOENT);
}

static void child_run(SpawnScratch *s, int in_fd, int out_fd, int err_fd,
                      int status_wr, const int *close_list, size_t close_count) {
  size_t i;
  child_reset_signals();
  (void)setpgid(0, 0);

  if (status_wr >= 0 && status_wr <= 2) {
    int nfd = fcntl(status_wr, F_DUPFD, 3);
    if (nfd < 0)
      child_fail(status_wr, errno);
    (void)fcntl(nfd, F_SETFD, FD_CLOEXEC);
    (void)close(status_wr);
    status_wr = nfd;
  }

  if (in_fd != 0) {
    if (dup2(in_fd, 0) < 0)
      child_fail(status_wr, errno);
  }
  if (out_fd != 1) {
    if (dup2(out_fd, 1) < 0)
      child_fail(status_wr, errno);
  }
  if (err_fd != 2) {
    if (dup2(err_fd, 2) < 0)
      child_fail(status_wr, errno);
  }

  if (in_fd > 2 && in_fd != status_wr)
    (void)close(in_fd);
  if (out_fd > 2 && out_fd != status_wr && out_fd != in_fd)
    (void)close(out_fd);
  if (err_fd > 2 && err_fd != status_wr && err_fd != in_fd && err_fd != out_fd)
    (void)close(err_fd);
  for (i = 0u; i < close_count; i++) {
    int fd = close_list[i];
    if (fd > 2 && fd != status_wr && fd != in_fd && fd != out_fd && fd != err_fd)
      (void)close(fd);
  }

  if (s->has_cwd && chdir(s->cwd) != 0)
    child_fail(status_wr, errno);
  child_exec(s, status_wr);
}

static void kill_and_reap(ProcChild *c) {
  int status;
  pid_t wr;
  if (c->pid <= 0)
    return;
  if (sh_kill(-c->pid, SIGKILL) < 0 && errno == ESRCH && !c->reaped)
    (void)sh_kill(c->pid, SIGKILL);
  if (c->reaped)
    return;
  do {
    wr = sh_waitpid(c->pid, &status, 0);
  } while (wr < 0 && errno == EINTR);
  if (wr == c->pid) {
    c->reaped = 1;
    c->status = status;
  }
}

/* Reads the child exec status pipe. Returns 1 on EOF (exec succeeded).
   Returns 0 on failure and sets either *OUT_CHILD_ERR (child errno from chdir
   or execve) or *OUT_SUP_ERR (parent-side read fault). */
static int read_exec_status(int fd, int *out_child_err, int *out_sup_err) {
  unsigned char buf[4];
  size_t got = 0u;
  *out_child_err = 0;
  *out_sup_err = 0;
  while (got < 4u) {
    ssize_t n = sh_read(fd, buf + got, 4u - got);
    if (n > 0) {
      got += (size_t)n;
    } else if (n == 0) {
      break;
    } else {
      if (errno == EINTR)
        continue;
      *out_sup_err = errno;
      return 0;
    }
  }
  if (got == 0u)
    return 1;
  if (got == 4u) {
    uint32_t u = (uint32_t)buf[0] | ((uint32_t)buf[1] << 8) |
                 ((uint32_t)buf[2] << 16) | ((uint32_t)buf[3] << 24);
    *out_child_err = (int)u;
    return 0;
  }
  *out_sup_err = EIO;
  return 0;
}

static SupResult proc_supervise(RunState *r, ProcChild *children, size_t nchildren,
                                int *in_fd, const unsigned char *stdin_ptr,
                                size_t stdin_len, CaptureStream *streams,
                                size_t nstreams, uint64_t deadline_ns,
                                int *out_sup_err) {
  size_t stdin_off = 0u;
  *out_sup_err = 0;

  if (*in_fd >= 0 && stdin_len == 0u)
    close_fd_slot(in_fd);

  for (;;) {
    int all_done = 1;
    uint64_t now_ns = 0u;
    uint64_t wait_deadline = deadline_ns;
    uint64_t rem_ns;
    uint64_t rem_ms;
    struct pollfd pfds[5];
    nfds_t nfds = 0u;
    int wake_idx = -1;
    int in_idx = -1;
    int stream_idx[3];
    int pr;
    size_t i;

    if (run_sig_pending(r)) {
      run_drain_wake_pipe(r);
      return SUP_INTERRUPTED;
    }

    for (i = 0u; i < nchildren; i++) {
      if (!children[i].reaped)
        all_done = 0;
    }
    for (i = 0u; i < nstreams; i++) {
      if (streams[i].fd >= 0)
        all_done = 0;
    }
    if (all_done) {
      close_fd_slot(in_fd);
      run_drain_wake_pipe(r);
      return SUP_DONE;
    }

    if (!run_monotonic_ns(&now_ns))
      return SUP_CLOCK_FAIL;
    if (run_handler_expired(r, now_ns))
      return SUP_INTERRUPTED;
    if (now_ns >= deadline_ns)
      return SUP_TIMED_OUT;
    if (r->phase == RUN_HANDLER && r->phase_deadline_ns < wait_deadline)
      wait_deadline = r->phase_deadline_ns;

    rem_ns = wait_deadline - now_ns;
    rem_ms = rem_ns / 1000000ULL + (rem_ns % 1000000ULL != 0u ? 1u : 0u);
    if (rem_ms == 0u)
      rem_ms = 1u;
    if (rem_ms > (uint64_t)INT_MAX)
      rem_ms = (uint64_t)INT_MAX;

    if (r->wake_pipe[0] >= 0) {
      wake_idx = (int)nfds;
      pfds[nfds].fd = r->wake_pipe[0];
      pfds[nfds].events = POLLIN;
      pfds[nfds].revents = 0;
      nfds++;
    }
    if (*in_fd >= 0) {
      in_idx = (int)nfds;
      pfds[nfds].fd = *in_fd;
      pfds[nfds].events = POLLOUT;
      pfds[nfds].revents = 0;
      nfds++;
    }
    for (i = 0u; i < nstreams; i++) {
      stream_idx[i] = -1;
      if (streams[i].fd >= 0) {
        stream_idx[i] = (int)nfds;
        pfds[nfds].fd = streams[i].fd;
        pfds[nfds].events = POLLIN;
        pfds[nfds].revents = 0;
        nfds++;
      }
    }

    pr = sh_poll(pfds, nfds, (int)rem_ms);
    if (pr > 0 && wake_idx >= 0 && (pfds[wake_idx].revents & POLLIN))
      run_drain_wake_pipe(r);
    if (run_sig_pending(r)) {
      run_drain_wake_pipe(r);
      return SUP_INTERRUPTED;
    }
    if (pr < 0) {
      if (errno != EINTR) {
        *out_sup_err = errno;
        return SUP_FAULT;
      }
    } else if (pr > 0) {
      if (in_idx >= 0 && pfds[in_idx].revents != 0) {
        short rev = pfds[in_idx].revents;
        if (rev & POLLNVAL) {
          *out_sup_err = EBADF;
          return SUP_FAULT;
        }
        if (rev & (POLLERR | POLLHUP)) {
          close_fd_slot(in_fd);
        } else if (rev & POLLOUT) {
          ssize_t n = sh_write(*in_fd, stdin_ptr + stdin_off, stdin_len - stdin_off);
          if (n > 0) {
            stdin_off += (size_t)n;
            if (stdin_off >= stdin_len)
              close_fd_slot(in_fd);
          } else if (n == 0) {
            close_fd_slot(in_fd);
          } else {
            int e = errno;
            if (e == EPIPE) {
              close_fd_slot(in_fd);
            } else if (e != EINTR && e != EAGAIN && e != EWOULDBLOCK) {
              *out_sup_err = e;
              return SUP_FAULT;
            }
          }
        }
      }

      for (i = 0u; i < nstreams; i++) {
        int idx = stream_idx[i];
        short rev;
        if (idx < 0)
          continue;
        rev = pfds[idx].revents;
        if (rev == 0)
          continue;
        if (rev & POLLNVAL) {
          *out_sup_err = EBADF;
          return SUP_FAULT;
        }
        if (rev & (POLLIN | POLLHUP | POLLERR)) {
          if (streams[i].len < streams[i].cap) {
            ssize_t n = sh_read(streams[i].fd, streams[i].buf + streams[i].len,
                                streams[i].cap - streams[i].len);
            if (n > 0) {
              streams[i].len += (size_t)n;
            } else if (n == 0) {
              close_fd_slot(&streams[i].fd);
            } else {
              int e = errno;
              if (e != EINTR && e != EAGAIN && e != EWOULDBLOCK) {
                *out_sup_err = e;
                return SUP_FAULT;
              }
            }
          } else {
            unsigned char extra = 0u;
            ssize_t n = sh_read(streams[i].fd, &extra, 1u);
            if (n > 0) {
              return SUP_OVER;
            } else if (n == 0) {
              close_fd_slot(&streams[i].fd);
            } else {
              int e = errno;
              if (e != EINTR && e != EAGAIN && e != EWOULDBLOCK) {
                *out_sup_err = e;
                return SUP_FAULT;
              }
            }
          }
        }
      }
    }

    for (i = 0u; i < nchildren; i++) {
      int st = 0;
      pid_t wr;
      if (children[i].reaped)
        continue;
      do {
        wr = sh_waitpid(children[i].pid, &st, WNOHANG);
      } while (wr < 0 && errno == EINTR);
      if (wr == children[i].pid) {
        children[i].reaped = 1;
        children[i].status = st;
        (void)sh_kill(-children[i].pid, SIGKILL);
        if (i == 0u)
          close_fd_slot(in_fd);
      } else if (wr < 0) {
        *out_sup_err = errno;
        return SUP_FAULT;
      }
    }
  }
}

static void decode_wait_status(int status, uint64_t *out_kind, uint64_t *out_num) {
  if (WIFEXITED(status)) {
    *out_kind = 0u;
    *out_num = (uint64_t)WEXITSTATUS(status);
  } else if (WIFSIGNALED(status)) {
    *out_kind = 1u;
    *out_num = (uint64_t)WTERMSIG(status);
  } else {
    *out_kind = 2u;
    *out_num = 1000u + (uint64_t)EIO;
  }
}

static const Value *decode_proc_result(RunState *r, uint64_t kind, uint64_t num,
                                       const unsigned char *out_ptr, size_t out_len,
                                       const unsigned char *err_ptr, size_t err_len) {
  Machine *m = r->m;
  const Value *fn = def_value(m, r->def_proc_result_of);
  const Value *v_kind;
  const Value *v_num;
  const Value *v_out;
  const Value *v_err;
  const Value *res;
  if (fn == NULL)
    return NULL;
  v_kind = val_nat(m, kind);
  v_num = val_nat(m, num);
  v_out = val_bytes(m, out_len == 0u ? PROC_EMPTY_BYTES : out_ptr, out_len);
  v_err = val_bytes(m, err_len == 0u ? PROC_EMPTY_BYTES : err_ptr, err_len);
  if (v_kind == NULL || v_num == NULL || v_out == NULL || v_err == NULL)
    return NULL;
  res = apply_value(m, fn, v_kind);
  if (res == NULL)
    return NULL;
  res = apply_value(m, res, v_num);
  if (res == NULL)
    return NULL;
  res = apply_value(m, res, v_out);
  if (res == NULL)
    return NULL;
  return apply_value(m, res, v_err);
}

static uint64_t add_deadline_ns(uint64_t start_ns, uint64_t dur_ns) {
  return start_ns > UINT64_MAX - dur_ns ? UINT64_MAX : start_ns + dur_ns;
}

const Value *run_cmd_proc_run(RunState *r, const Value *spec_val, const Value *stdin_val) {
  const Value *raw_spec = spec_val->args[0];
  ScriptCmdSpecView view;
  unsigned char *region = NULL;
  unsigned char *committed = NULL;
  size_t out_cap_sz = 0u;
  size_t err_cap_sz = 0u;
  size_t total_cap = 0u;
  uint64_t start_ns = 0u;
  uint64_t deadline_ns = 0u;
  int in_pipe[2] = {-1, -1};
  int out_pipe[2] = {-1, -1};
  int err_pipe[2] = {-1, -1};
  int st_pipe[2] = {-1, -1};
  ProcChild child;
  CaptureStream streams[2];
  uint64_t res_kind = 4u;
  uint64_t res_num = 0u;
  const unsigned char *out_ptr = PROC_EMPTY_BYTES;
  size_t out_len = 0u;
  const unsigned char *err_ptr = PROC_EMPTY_BYTES;
  size_t err_len = 0u;
  int err_no = 0;
  int child_err = 0;
  int sup_err = 0;
  int world_active = 0;
  int keep_bytes = 0;
  SupResult sr;

  memset(&child, 0, sizeof child);
  memset(streams, 0, sizeof streams);
  streams[0].fd = -1;
  streams[1].fd = -1;

  if (!script_cmd_spec_parse(raw_spec->bytes, raw_spec->byte_len, &view)) {
    run_fail(r, CODE_RUN_INTERNAL, 125, "procRun received invalid CmdSpec");
    return NULL;
  }

  /* L1: reserve stdout_cap + stderr_cap before any OS effect. */
  if (view.stdout_cap <= (uint64_t)SIZE_MAX &&
      view.stderr_cap <= (uint64_t)SIZE_MAX &&
      view.stdout_cap <= (uint64_t)SIZE_MAX - view.stderr_cap) {
    out_cap_sz = (size_t)view.stdout_cap;
    err_cap_sz = (size_t)view.stderr_cap;
    total_cap = out_cap_sz + err_cap_sz;
    region = world_begin(&r->world, total_cap);
  }
  if (region == NULL) {
    run_count_command(r);
    run_grant(r);
    return decode_proc_result(r, 4u, 0u, PROC_EMPTY_BYTES, 0u, PROC_EMPTY_BYTES, 0u);
  }
  world_active = 1;

  if (!run_monotonic_ns(&start_ns)) {
    world_abort(&r->world);
    run_fail(r, CODE_RUN_CLOCK, 125, "CLOCK_MONOTONIC failed in procRun");
    return NULL;
  }
  if (run_sig_pending(r) || run_handler_expired(r, start_ns)) {
    run_drain_wake_pipe(r);
    world_abort(&r->world);
    r->interrupted = 1;
    return NULL;
  }
  deadline_ns = add_deadline_ns(start_ns, view.timeout_nanos);

  if (!spawn_prepare(&proc_spawn_scratch, raw_spec->bytes, raw_spec->byte_len, &view)) {
    res_kind = 2u;
    res_num = 11u;
    goto finish;
  }

  if (!make_pipe(in_pipe, 1, &err_no) ||
      !make_pipe(out_pipe, 0, &err_no) ||
      !make_pipe(err_pipe, 0, &err_no) ||
      !make_pipe(st_pipe, -1, &err_no)) {
    res_kind = 2u;
    res_num = run_fs_code(err_no);
    goto finish;
  }

  child.pid = sh_fork();
  if (child.pid < 0) {
    res_kind = 2u;
    res_num = run_fs_code(errno);
    goto finish;
  }
  if (child.pid == 0) {
    int extras[6];
    extras[0] = in_pipe[1];
    extras[1] = out_pipe[0];
    extras[2] = err_pipe[0];
    extras[3] = st_pipe[0];
    extras[4] = r->wake_pipe[0];
    extras[5] = r->wake_pipe[1];
    child_run(&proc_spawn_scratch, in_pipe[0], out_pipe[1], err_pipe[1],
              st_pipe[1], extras, 6u);
  }

  (void)setpgid(child.pid, child.pid);
  close_fd_slot(&in_pipe[0]);
  close_fd_slot(&out_pipe[1]);
  close_fd_slot(&err_pipe[1]);
  close_fd_slot(&st_pipe[1]);

  if (!read_exec_status(st_pipe[0], &child_err, &sup_err)) {
    close_fd_slot(&st_pipe[0]);
    kill_and_reap(&child);
    res_kind = 2u;
    res_num = child_err != 0 ? (uint64_t)run_fs_code(child_err)
                             : 1000u + (uint64_t)(sup_err > 0 ? sup_err : EIO);
    goto finish;
  }
  close_fd_slot(&st_pipe[0]);

  streams[0].fd = out_pipe[0];
  streams[0].buf = region;
  streams[0].cap = out_cap_sz;
  streams[0].len = 0u;
  out_pipe[0] = -1;

  streams[1].fd = err_pipe[0];
  streams[1].buf = region + out_cap_sz;
  streams[1].cap = err_cap_sz;
  streams[1].len = 0u;
  err_pipe[0] = -1;

  sr = proc_supervise(r, &child, 1u, &in_pipe[1], stdin_val->bytes,
                      stdin_val->byte_len, streams, 2u, deadline_ns, &sup_err);
  if (sr == SUP_CLOCK_FAIL) {
    kill_and_reap(&child);
    close_fd_slot(&in_pipe[1]);
    close_fd_slot(&streams[0].fd);
    close_fd_slot(&streams[1].fd);
    run_drain_wake_pipe(r);
    world_abort(&r->world);
    run_fail(r, CODE_RUN_CLOCK, 125, "CLOCK_MONOTONIC failed in procRun");
    return NULL;
  }
  if (sr == SUP_INTERRUPTED) {
    kill_and_reap(&child);
    close_fd_slot(&in_pipe[1]);
    close_fd_slot(&streams[0].fd);
    close_fd_slot(&streams[1].fd);
    run_drain_wake_pipe(r);
    world_abort(&r->world);
    r->interrupted = 1;
    return NULL;
  }
  if (sr == SUP_DONE) {
    decode_wait_status(child.status, &res_kind, &res_num);
    if (res_kind == 0u || res_kind == 1u)
      keep_bytes = 1;
  } else if (sr == SUP_TIMED_OUT) {
    kill_and_reap(&child);
    res_kind = 3u;
    res_num = 0u;
    keep_bytes = 1;
  } else if (sr == SUP_OVER) {
    kill_and_reap(&child);
    res_kind = 4u;
    res_num = 0u;
  } else {
    kill_and_reap(&child);
    res_kind = 2u;
    res_num = 1000u + (uint64_t)(sup_err > 0 ? sup_err : EIO);
  }

finish:
  close_fd_slot(&in_pipe[0]);
  close_fd_slot(&in_pipe[1]);
  close_fd_slot(&out_pipe[0]);
  close_fd_slot(&out_pipe[1]);
  close_fd_slot(&err_pipe[0]);
  close_fd_slot(&err_pipe[1]);
  close_fd_slot(&st_pipe[0]);
  close_fd_slot(&st_pipe[1]);
  close_fd_slot(&streams[0].fd);
  close_fd_slot(&streams[1].fd);
  run_drain_wake_pipe(r);

  if (world_active) {
    if (keep_bytes) {
      out_len = streams[0].len;
      err_len = streams[1].len;
      if (err_len > 0u && out_len != out_cap_sz)
        memmove(region + out_len, region + out_cap_sz, err_len);
      committed = world_commit(&r->world, out_len + err_len);
      if (committed == NULL) {
        world_abort(&r->world);
        diag_fail(r->m->diag, "OOM", r->entry_name, "world commit failed");
        return NULL;
      }
      out_ptr = out_len == 0u ? PROC_EMPTY_BYTES : committed;
      err_ptr = err_len == 0u ? PROC_EMPTY_BYTES : committed + out_len;
    } else {
      world_abort(&r->world);
    }
  }

  run_count_command(r);
  run_grant(r);
  return decode_proc_result(r, res_kind, res_num, out_ptr, out_len, err_ptr, err_len);
}

const Value *run_cmd_proc_pipe(RunState *r, const Value *first_val,
                               const Value *stdin_val, const Value *second_val) {
  const Value *raw1 = first_val->args[0];
  const Value *raw2 = second_val->args[0];
  ScriptCmdSpecView v1;
  ScriptCmdSpecView v2;
  unsigned char *region = NULL;
  unsigned char *committed = NULL;
  size_t err1_cap_sz = 0u;
  size_t out2_cap_sz = 0u;
  size_t err2_cap_sz = 0u;
  size_t total_cap = 0u;
  uint64_t start_ns = 0u;
  uint64_t timeout_ns = 0u;
  uint64_t deadline_ns = 0u;
  int in_pipe[2] = {-1, -1};
  int mid_pipe[2] = {-1, -1};
  int err1_pipe[2] = {-1, -1};
  int st1_pipe[2] = {-1, -1};
  int out2_pipe[2] = {-1, -1};
  int err2_pipe[2] = {-1, -1};
  int st2_pipe[2] = {-1, -1};
  ProcChild children[2];
  CaptureStream streams[3];
  uint64_t k1 = 4u;
  uint64_t n1 = 0u;
  uint64_t k2 = 4u;
  uint64_t n2 = 0u;
  const unsigned char *err1_ptr = PROC_EMPTY_BYTES;
  size_t err1_len = 0u;
  const unsigned char *out2_ptr = PROC_EMPTY_BYTES;
  size_t out2_len = 0u;
  const unsigned char *err2_ptr = PROC_EMPTY_BYTES;
  size_t err2_len = 0u;
  int err_no = 0;
  int child_err = 0;
  int sup_err = 0;
  int world_active = 0;
  int keep_bytes = 0;
  SupResult sr;
  const Value *r1;
  const Value *r2;

  memset(children, 0, sizeof children);
  memset(streams, 0, sizeof streams);
  streams[0].fd = -1;
  streams[1].fd = -1;
  streams[2].fd = -1;

  if (!script_cmd_spec_parse(raw1->bytes, raw1->byte_len, &v1) ||
      !script_cmd_spec_parse(raw2->bytes, raw2->byte_len, &v2)) {
    run_fail(r, CODE_RUN_INTERNAL, 125, "procPipe received invalid CmdSpec");
    return NULL;
  }

  /* L1: reserve stderr1_cap + stdout2_cap + stderr2_cap before any OS effect. */
  if (v1.stderr_cap <= (uint64_t)SIZE_MAX &&
      v2.stdout_cap <= (uint64_t)SIZE_MAX &&
      v2.stderr_cap <= (uint64_t)SIZE_MAX &&
      v1.stderr_cap <= (uint64_t)SIZE_MAX - v2.stdout_cap &&
      v1.stderr_cap + v2.stdout_cap <= (uint64_t)SIZE_MAX - v2.stderr_cap) {
    err1_cap_sz = (size_t)v1.stderr_cap;
    out2_cap_sz = (size_t)v2.stdout_cap;
    err2_cap_sz = (size_t)v2.stderr_cap;
    total_cap = err1_cap_sz + out2_cap_sz + err2_cap_sz;
    region = world_begin(&r->world, total_cap);
  }
  if (region == NULL) {
    run_count_command(r);
    run_grant(r);
    r1 = decode_proc_result(r, 4u, 0u, PROC_EMPTY_BYTES, 0u, PROC_EMPTY_BYTES, 0u);
    r2 = r1 == NULL ? NULL : decode_proc_result(r, 4u, 0u, PROC_EMPTY_BYTES, 0u, PROC_EMPTY_BYTES, 0u);
    return r2 == NULL ? NULL : val_make(r->m, OP_PAIR, 0, 2, r1, r2, NULL);
  }
  world_active = 1;

  if (!run_monotonic_ns(&start_ns)) {
    world_abort(&r->world);
    run_fail(r, CODE_RUN_CLOCK, 125, "CLOCK_MONOTONIC failed in procPipe");
    return NULL;
  }
  if (run_sig_pending(r) || run_handler_expired(r, start_ns)) {
    run_drain_wake_pipe(r);
    world_abort(&r->world);
    r->interrupted = 1;
    return NULL;
  }
  timeout_ns = v1.timeout_nanos < v2.timeout_nanos ? v1.timeout_nanos : v2.timeout_nanos;
  deadline_ns = add_deadline_ns(start_ns, timeout_ns);

  /* Stage 1: spawn first command (stdin -> mid_pipe[1], err1_pipe[1]). */
  if (!spawn_prepare(&proc_spawn_scratch, raw1->bytes, raw1->byte_len, &v1)) {
    k1 = 2u; n1 = 11u;
    k2 = 2u; n2 = 11u;
    goto finish;
  }
  if (!make_pipe(in_pipe, 1, &err_no) ||
      !make_pipe(mid_pipe, -1, &err_no) ||
      !make_pipe(err1_pipe, 0, &err_no) ||
      !make_pipe(st1_pipe, -1, &err_no)) {
    k1 = 2u; n1 = run_fs_code(err_no);
    k2 = 2u; n2 = n1;
    goto finish;
  }

  children[0].pid = sh_fork();
  if (children[0].pid < 0) {
    k1 = 2u; n1 = run_fs_code(errno);
    k2 = 2u; n2 = n1;
    goto finish;
  }
  if (children[0].pid == 0) {
    int extras[6];
    extras[0] = in_pipe[1];
    extras[1] = mid_pipe[0];
    extras[2] = err1_pipe[0];
    extras[3] = st1_pipe[0];
    extras[4] = r->wake_pipe[0];
    extras[5] = r->wake_pipe[1];
    child_run(&proc_spawn_scratch, in_pipe[0], mid_pipe[1], err1_pipe[1],
              st1_pipe[1], extras, 6u);
  }

  (void)setpgid(children[0].pid, children[0].pid);
  close_fd_slot(&in_pipe[0]);
  close_fd_slot(&mid_pipe[1]);
  close_fd_slot(&err1_pipe[1]);
  close_fd_slot(&st1_pipe[1]);
  if (stdin_val->byte_len == 0u)
    close_fd_slot(&in_pipe[1]);

  if (!read_exec_status(st1_pipe[0], &child_err, &sup_err)) {
    close_fd_slot(&st1_pipe[0]);
    kill_and_reap(&children[0]);
    k1 = 2u;
    n1 = child_err != 0 ? (uint64_t)run_fs_code(child_err)
                        : 1000u + (uint64_t)(sup_err > 0 ? sup_err : EIO);
    k2 = 2u;
    n2 = n1;
    goto finish;
  }
  close_fd_slot(&st1_pipe[0]);

  /* Stage 2: spawn second command (mid_pipe[0] -> out2_pipe[1], err2_pipe[1]). */
  if (!spawn_prepare(&proc_spawn_scratch, raw2->bytes, raw2->byte_len, &v2)) {
    kill_and_reap(&children[0]);
    k1 = 2u; n1 = 11u;
    k2 = 2u; n2 = 11u;
    goto finish;
  }
  if (!make_pipe(out2_pipe, 0, &err_no) ||
      !make_pipe(err2_pipe, 0, &err_no) ||
      !make_pipe(st2_pipe, -1, &err_no)) {
    kill_and_reap(&children[0]);
    k1 = 2u; n1 = run_fs_code(err_no);
    k2 = 2u; n2 = n1;
    goto finish;
  }

  children[1].pid = sh_fork();
  if (children[1].pid < 0) {
    int fe = errno;
    kill_and_reap(&children[0]);
    k1 = 2u; n1 = run_fs_code(fe);
    k2 = 2u; n2 = n1;
    goto finish;
  }
  if (children[1].pid == 0) {
    int extras[7];
    extras[0] = in_pipe[1];
    extras[1] = err1_pipe[0];
    extras[2] = out2_pipe[0];
    extras[3] = err2_pipe[0];
    extras[4] = st2_pipe[0];
    extras[5] = r->wake_pipe[0];
    extras[6] = r->wake_pipe[1];
    child_run(&proc_spawn_scratch, mid_pipe[0], out2_pipe[1], err2_pipe[1],
              st2_pipe[1], extras, 7u);
  }

  (void)setpgid(children[1].pid, children[1].pid);
  close_fd_slot(&mid_pipe[0]);
  close_fd_slot(&out2_pipe[1]);
  close_fd_slot(&err2_pipe[1]);
  close_fd_slot(&st2_pipe[1]);

  if (!read_exec_status(st2_pipe[0], &child_err, &sup_err)) {
    close_fd_slot(&st2_pipe[0]);
    kill_and_reap(&children[0]);
    kill_and_reap(&children[1]);
    k1 = 2u;
    n1 = child_err != 0 ? (uint64_t)run_fs_code(child_err)
                        : 1000u + (uint64_t)(sup_err > 0 ? sup_err : EIO);
    k2 = 2u;
    n2 = n1;
    goto finish;
  }
  close_fd_slot(&st2_pipe[0]);

  streams[0].fd = err1_pipe[0];
  streams[0].buf = region;
  streams[0].cap = err1_cap_sz;
  streams[0].len = 0u;
  err1_pipe[0] = -1;

  streams[1].fd = out2_pipe[0];
  streams[1].buf = region + err1_cap_sz;
  streams[1].cap = out2_cap_sz;
  streams[1].len = 0u;
  out2_pipe[0] = -1;

  streams[2].fd = err2_pipe[0];
  streams[2].buf = region + err1_cap_sz + out2_cap_sz;
  streams[2].cap = err2_cap_sz;
  streams[2].len = 0u;
  err2_pipe[0] = -1;

  sr = proc_supervise(r, children, 2u, &in_pipe[1], stdin_val->bytes,
                      stdin_val->byte_len, streams, 3u, deadline_ns, &sup_err);
  if (sr == SUP_CLOCK_FAIL) {
    kill_and_reap(&children[0]);
    kill_and_reap(&children[1]);
    close_fd_slot(&in_pipe[1]);
    close_fd_slot(&streams[0].fd);
    close_fd_slot(&streams[1].fd);
    close_fd_slot(&streams[2].fd);
    run_drain_wake_pipe(r);
    world_abort(&r->world);
    run_fail(r, CODE_RUN_CLOCK, 125, "CLOCK_MONOTONIC failed in procPipe");
    return NULL;
  }
  if (sr == SUP_INTERRUPTED) {
    kill_and_reap(&children[0]);
    kill_and_reap(&children[1]);
    close_fd_slot(&in_pipe[1]);
    close_fd_slot(&streams[0].fd);
    close_fd_slot(&streams[1].fd);
    close_fd_slot(&streams[2].fd);
    run_drain_wake_pipe(r);
    world_abort(&r->world);
    r->interrupted = 1;
    return NULL;
  }
  if (sr == SUP_DONE) {
    decode_wait_status(children[0].status, &k1, &n1);
    decode_wait_status(children[1].status, &k2, &n2);
    if ((k1 == 0u || k1 == 1u) && (k2 == 0u || k2 == 1u))
      keep_bytes = 1;
  } else if (sr == SUP_TIMED_OUT) {
    kill_and_reap(&children[0]);
    kill_and_reap(&children[1]);
    k1 = 3u; n1 = 0u;
    k2 = 3u; n2 = 0u;
    keep_bytes = 1;
  } else if (sr == SUP_OVER) {
    kill_and_reap(&children[0]);
    kill_and_reap(&children[1]);
    k1 = 4u; n1 = 0u;
    k2 = 4u; n2 = 0u;
  } else {
    uint64_t code = 1000u + (uint64_t)(sup_err > 0 ? sup_err : EIO);
    kill_and_reap(&children[0]);
    kill_and_reap(&children[1]);
    k1 = 2u; n1 = code;
    k2 = 2u; n2 = code;
  }

finish:
  close_fd_slot(&in_pipe[0]);
  close_fd_slot(&in_pipe[1]);
  close_fd_slot(&mid_pipe[0]);
  close_fd_slot(&mid_pipe[1]);
  close_fd_slot(&err1_pipe[0]);
  close_fd_slot(&err1_pipe[1]);
  close_fd_slot(&st1_pipe[0]);
  close_fd_slot(&st1_pipe[1]);
  close_fd_slot(&out2_pipe[0]);
  close_fd_slot(&out2_pipe[1]);
  close_fd_slot(&err2_pipe[0]);
  close_fd_slot(&err2_pipe[1]);
  close_fd_slot(&st2_pipe[0]);
  close_fd_slot(&st2_pipe[1]);
  close_fd_slot(&streams[0].fd);
  close_fd_slot(&streams[1].fd);
  close_fd_slot(&streams[2].fd);
  run_drain_wake_pipe(r);

  if (world_active) {
    if (keep_bytes) {
      err1_len = streams[0].len;
      out2_len = streams[1].len;
      err2_len = streams[2].len;
      if (out2_len > 0u && err1_len != err1_cap_sz)
        memmove(region + err1_len, region + err1_cap_sz, out2_len);
      if (err2_len > 0u && err1_len + out2_len != err1_cap_sz + out2_cap_sz)
        memmove(region + err1_len + out2_len, region + err1_cap_sz + out2_cap_sz, err2_len);
      committed = world_commit(&r->world, err1_len + out2_len + err2_len);
      if (committed == NULL) {
        world_abort(&r->world);
        diag_fail(r->m->diag, "OOM", r->entry_name, "world commit failed");
        return NULL;
      }
      err1_ptr = err1_len == 0u ? PROC_EMPTY_BYTES : committed;
      out2_ptr = out2_len == 0u ? PROC_EMPTY_BYTES : committed + err1_len;
      err2_ptr = err2_len == 0u ? PROC_EMPTY_BYTES : committed + err1_len + out2_len;
    } else {
      world_abort(&r->world);
    }
  }

  run_count_command(r);
  run_grant(r);
  r1 = decode_proc_result(r, k1, n1, PROC_EMPTY_BYTES, 0u, err1_ptr, err1_len);
  r2 = r1 == NULL ? NULL : decode_proc_result(r, k2, n2, out2_ptr, out2_len, err2_ptr, err2_len);
  return r2 == NULL ? NULL : val_make(r->m, OP_PAIR, 0, 2, r1, r2, NULL);
}
