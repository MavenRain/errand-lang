/* Slice S5 B8 (environment and standard streams) and B9 (time) commands.
   Single-threaded, no thread-local storage, OS calls through shim.h only. */
#define _POSIX_C_SOURCE 200809L

#include "run/run.h"
#include "run/shim.h"
#include "front/script.h"

#include <errno.h>
#include <limits.h>
#include <string.h>

extern char **environ;

uint32_t run_fs_code(int e) {
  switch (e) {
  case ENOENT:
    return 1u;
  case EACCES:
  case EPERM:
  case EROFS:
    return 2u;
  case ENOTDIR:
    return 3u;
  case EISDIR:
    return 4u;
  case EEXIST:
    return 5u;
  case ENOTEMPTY:
    return 6u;
  case ENOSPC:
  case EDQUOT:
  case EFBIG:
    return 7u;
  case EXDEV:
    return 8u;
  case ENAMETOOLONG:
    return 9u;
  case EIO:
    return 10u;
  default:
    return 1000u + (e > 0 ? (uint32_t)e : 0u);
  }
}

uint32_t run_stdio_code(int e) {
  if (e == EPIPE || e == EBADF)
    return 1u;
  return 1000u + (e > 0 ? (uint32_t)e : 0u);
}

const Value *run_cmd_argv(RunState *r) {
  Machine *m = r->m;
  const Value *list;
  int i;
  run_count_command(r);
  run_grant(r);
  list = val_make(m, OP_NIL, 0, 0, NULL, NULL, NULL);
  for (i = r->argc - 1; i >= 0 && list != NULL; i--) {
    const char *s = r->argv[i];
    const Value *item = val_bytes(m, (const unsigned char *)s, strlen(s));
    list = item == NULL ? NULL : val_make(m, OP_CONS, 0, 2, item, list, NULL);
  }
  return list;
}

const Value *run_cmd_env(RunState *r, const Value *name_val) {
  Machine *m = r->m;
  const unsigned char *bytes = name_val->bytes;
  size_t len = name_val->byte_len;
  const char *found = NULL;
  size_t i;
  if (environ != NULL && len > 0u &&
      memchr(bytes, 0, len) == NULL && memchr(bytes, '=', len) == NULL) {
    for (i = 0u; environ[i] != NULL; i++) {
      const char *entry = environ[i];
      if (strncmp(entry, (const char *)bytes, len) == 0 && entry[len] == '=') {
        found = entry + len + 1u;
        break;
      }
    }
  }
  run_count_command(r);
  run_grant(r);
  if (found == NULL)
    return val_make(m, OP_NONE, 0, 0, NULL, NULL, NULL);
  return val_make(m, OP_SOME, 0, 1,
                  val_bytes(m, (const unsigned char *)found, strlen(found)),
                  NULL, NULL);
}

const Value *run_cmd_cwd(RunState *r) {
  Machine *m = r->m;
  char buf[FS_PATH_MAX_BYTES + 1u];
  uint32_t err_code = 0u;
  size_t len = 0u;
  const Value *coded;
  if (sh_getcwd(buf, sizeof buf) == NULL) {
    int e = errno;
    err_code = e == ERANGE ? 9u : run_fs_code(e);
  } else {
    len = strlen(buf);
    if (!script_fs_path_valid((const unsigned char *)buf, len))
      err_code = 9u;
  }
  run_count_command(r);
  run_grant(r);
  if (err_code != 0u) {
    coded = val_make(m, OP_INL, 0, 1, val_nat(m, err_code), NULL, NULL);
  } else {
    unsigned char *copy = arena_alloc(m->arena, len + 1u);
    const Value *raw;
    const Value *path;
    if (copy == NULL) {
      diag_fail(m->diag, "OOM", r->entry_name, "the arena limit is reached");
      return NULL;
    }
    memcpy(copy, buf, len);
    raw = val_bytes(m, copy, len);
    path = raw == NULL ? NULL : val_make(m, OP_FS_PATH_OF, 0, 1, raw, NULL, NULL);
    coded = path == NULL ? NULL : val_make(m, OP_INR, 0, 1, path, NULL, NULL);
  }
  return coded == NULL ? NULL : run_decode(r, r->def_resp_fs_path, coded);
}

static int poll_timeout_from_deadline(uint64_t now_ns, uint64_t deadline_ns, uint64_t max_ms) {
  uint64_t rem_ns;
  uint64_t rem_ms;
  if (now_ns >= deadline_ns)
    return 0;
  rem_ns = deadline_ns - now_ns;
  rem_ms = rem_ns / 1000000ULL + (rem_ns % 1000000ULL != 0u ? 1u : 0u);
  if (rem_ms == 0u)
    rem_ms = 1u;
  if (rem_ms > max_ms)
    rem_ms = max_ms;
  return (int)rem_ms;
}

const Value *run_cmd_write_stdio(RunState *r, int fd, const Value *bytes_val) {
  Machine *m = r->m;
  uint32_t err_code = 0u;
  const Value *coded;
  if (r->closed_fd[fd]) {
    err_code = 1u;
  } else {
    const unsigned char *p = bytes_val->bytes;
    size_t len = bytes_val->byte_len;
    size_t off = 0u;
    int zero_count = 0;
    while (off < len) {
      ssize_t n;
      if (run_sig_pending(r)) {
        run_drain_wake_pipe(r);
        r->interrupted = 1;
        return NULL;
      }
      n = sh_write(fd, p + off, len - off);
      if (n > 0) {
        off += (size_t)n;
        zero_count = 0;
      } else if (n == 0) {
        zero_count++;
        if (zero_count >= 2) {
          err_code = run_stdio_code(EIO);
          break;
        }
      } else {
        int e = errno;
        if (e == EINTR)
          continue;
        if (e == EAGAIN || e == EWOULDBLOCK) {
          struct pollfd pfds[2];
          nfds_t nfds = 1u;
          int timeout_ms = -1;
          int pr;
          if (run_sig_pending(r)) {
            run_drain_wake_pipe(r);
            r->interrupted = 1;
            return NULL;
          }
          if (r->phase == RUN_HANDLER) {
            uint64_t now_ns = 0u;
            if (!run_monotonic_ns(&now_ns)) {
              run_fail(r, CODE_RUN_CLOCK, 125, "CLOCK_MONOTONIC failed in writeStdio");
              return NULL;
            }
            if (run_handler_expired(r, now_ns)) {
              r->interrupted = 1;
              return NULL;
            }
            timeout_ms = poll_timeout_from_deadline(now_ns, r->phase_deadline_ns, (uint64_t)INT_MAX);
          }
          pfds[0].fd = fd;
          pfds[0].events = POLLOUT;
          pfds[0].revents = 0;
          if (r->wake_pipe[0] >= 0) {
            pfds[1].fd = r->wake_pipe[0];
            pfds[1].events = POLLIN;
            pfds[1].revents = 0;
            nfds = 2u;
          }
          pr = sh_poll(pfds, nfds, timeout_ms);
          if (pr > 0 && nfds == 2u && (pfds[1].revents & POLLIN))
            run_drain_wake_pipe(r);
          if (run_sig_pending(r)) {
            run_drain_wake_pipe(r);
            r->interrupted = 1;
            return NULL;
          }
          if (r->phase == RUN_HANDLER) {
            uint64_t now_ns = 0u;
            if (!run_monotonic_ns(&now_ns)) {
              run_fail(r, CODE_RUN_CLOCK, 125, "CLOCK_MONOTONIC failed in writeStdio");
              return NULL;
            }
            if (run_handler_expired(r, now_ns)) {
              r->interrupted = 1;
              return NULL;
            }
          }
          if (pr < 0 && errno != EINTR) {
            err_code = run_stdio_code(errno);
            break;
          }
          continue;
        }
        err_code = run_stdio_code(e);
        break;
      }
    }
  }
  run_count_command(r);
  run_grant(r);
  if (err_code != 0u)
    coded = val_make(m, OP_INL, 0, 1, val_nat(m, err_code), NULL, NULL);
  else
    coded = val_make(m, OP_INR, 0, 1, val_make(m, OP_UNIT_VAL, 0, 0, NULL, NULL, NULL), NULL, NULL);
  return coded == NULL ? NULL : run_decode(r, r->def_resp_stdio, coded);
}

const Value *run_cmd_read_stdin(RunState *r, uint64_t cap) {
  Machine *m = r->m;
  unsigned char *region = NULL;
  unsigned char *committed = NULL;
  size_t cap_sz = 0u;
  size_t len = 0u;
  uint32_t err_code = 0u;
  int over = 0;
  const Value *coded;

  if (r->closed_fd[0]) {
    err_code = 1u;
  } else {
    if (cap <= (uint64_t)SIZE_MAX) {
      cap_sz = (size_t)cap;
      region = world_begin(&r->world, cap_sz);
    }
    if (region == NULL) {
      over = 1;
    } else {
      for (;;) {
        unsigned char extra = 0u;
        struct pollfd pfds[2];
        nfds_t nfds = 1u;
        int timeout_ms = -1;
        int pr;
        ssize_t n;
        if (run_sig_pending(r)) {
          run_drain_wake_pipe(r);
          world_abort(&r->world);
          r->interrupted = 1;
          return NULL;
        }
        if (r->phase == RUN_HANDLER) {
          uint64_t now_ns = 0u;
          if (!run_monotonic_ns(&now_ns)) {
            world_abort(&r->world);
            run_fail(r, CODE_RUN_CLOCK, 125, "CLOCK_MONOTONIC failed in readStdin");
            return NULL;
          }
          if (run_handler_expired(r, now_ns)) {
            world_abort(&r->world);
            r->interrupted = 1;
            return NULL;
          }
          timeout_ms = poll_timeout_from_deadline(now_ns, r->phase_deadline_ns, (uint64_t)INT_MAX);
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
        pr = sh_poll(pfds, nfds, timeout_ms);
        if (pr > 0 && nfds == 2u && (pfds[1].revents & POLLIN))
          run_drain_wake_pipe(r);
        if (run_sig_pending(r)) {
          run_drain_wake_pipe(r);
          world_abort(&r->world);
          r->interrupted = 1;
          return NULL;
        }
        if (r->phase == RUN_HANDLER) {
          uint64_t now_ns = 0u;
          if (!run_monotonic_ns(&now_ns)) {
            world_abort(&r->world);
            run_fail(r, CODE_RUN_CLOCK, 125, "CLOCK_MONOTONIC failed in readStdin");
            return NULL;
          }
          if (run_handler_expired(r, now_ns)) {
            world_abort(&r->world);
            r->interrupted = 1;
            return NULL;
          }
        }
        if (pr < 0) {
          if (errno == EINTR)
            continue;
          err_code = run_stdio_code(errno);
          break;
        }
        if (pr == 0 || pfds[0].revents == 0)
          continue;
        if (pfds[0].revents & POLLNVAL) {
          err_code = run_stdio_code(EBADF);
          break;
        }
        if (len < cap_sz)
          n = sh_read(0, region + len, cap_sz - len);
        else
          n = sh_read(0, &extra, 1u);
        if (n > 0) {
          if (len < cap_sz) {
            len += (size_t)n;
          } else {
            over = 1;
            break;
          }
        } else if (n == 0) {
          break;
        } else {
          int e = errno;
          if (e == EINTR || e == EAGAIN || e == EWOULDBLOCK)
            continue;
          err_code = run_stdio_code(e);
          break;
        }
      }
      if (err_code == 0u && !over) {
        committed = world_commit(&r->world, len);
        if (committed == NULL) {
          world_abort(&r->world);
          diag_fail(m->diag, "OOM", r->entry_name, "world commit failed");
          return NULL;
        }
      } else {
        world_abort(&r->world);
      }
    }
  }

  run_count_command(r);
  run_grant(r);
  if (over) {
    const Value *zero = val_nat(m, 0u);
    coded = zero == NULL ? NULL : val_make(m, OP_INL, 0, 1, zero, NULL, NULL);
  } else if (err_code != 0u) {
    const Value *codev = val_nat(m, err_code);
    coded = codev == NULL ? NULL : val_make(m, OP_INL, 0, 1, codev, NULL, NULL);
  } else {
    const Value *raw = val_bytes(m, committed, len);
    coded = raw == NULL ? NULL : val_make(m, OP_INR, 0, 1, raw, NULL, NULL);
  }
  return coded == NULL ? NULL : run_decode(r, r->def_resp_stdin, coded);
}

const Value *run_cmd_utc_now(RunState *r) {
  Machine *m = r->m;
  struct timespec ts;
  int64_t secs;
  uint64_t micros;
  if (sh_clock_gettime(CLOCK_REALTIME, &ts) != 0 ||
      ts.tv_nsec < 0 || ts.tv_nsec >= 1000000000L ||
      (int64_t)ts.tv_sec < -(int64_t)UNIX_EPOCH_OFFSET_SECS ||
      (int64_t)ts.tv_sec > (int64_t)(315537897599ULL - UNIX_EPOCH_OFFSET_SECS)) {
    run_fail(r, CODE_RUN_CLOCK, 125, "CLOCK_REALTIME failed or gave an out-of-range time");
    return NULL;
  }
  secs = (int64_t)ts.tv_sec + (int64_t)UNIX_EPOCH_OFFSET_SECS;
  micros = (uint64_t)secs * 1000000ULL + (uint64_t)(ts.tv_nsec / 1000L);
  if (micros > UTC_TIME_MAX_MICROS) {
    run_fail(r, CODE_RUN_CLOCK, 125, "CLOCK_REALTIME exceeded UtcTime range");
    return NULL;
  }
  run_count_command(r);
  run_grant(r);
  return val_make(m, OP_UTC_TIME_OF, 0, 1, val_nat(m, micros), NULL, NULL);
}

const Value *run_cmd_monotonic_now(RunState *r) {
  Machine *m = r->m;
  uint64_t nanos = 0u;
  if (!run_monotonic_ns(&nanos)) {
    run_fail(r, CODE_RUN_CLOCK, 125, "CLOCK_MONOTONIC failed");
    return NULL;
  }
  run_count_command(r);
  run_grant(r);
  return val_make(m, OP_INSTANT_OF, 0, 1, val_nat(m, nanos), NULL, NULL);
}

const Value *run_cmd_sleep(RunState *r, const Value *dur_val) {
  uint64_t req_ns = dur_val->args[0]->nat;
  uint64_t max_ns = (uint64_t)RUN_SLEEP_MAX_MS * 1000000ULL;
  uint64_t wait_ns = req_ns > max_ns ? max_ns : req_ns;
  if (wait_ns > 0u) {
    uint64_t now_ns = 0u;
    uint64_t deadline_ns;
    if (!run_monotonic_ns(&now_ns)) {
      run_fail(r, CODE_RUN_CLOCK, 125, "CLOCK_MONOTONIC failed in sleepBounded");
      return NULL;
    }
    deadline_ns = now_ns > UINT64_MAX - wait_ns ? UINT64_MAX : now_ns + wait_ns;
    for (;;) {
      uint64_t wait_deadline = deadline_ns;
      int timeout_ms;
      struct pollfd pfd;
      int pr;
      if (run_sig_pending(r)) {
        run_drain_wake_pipe(r);
        r->interrupted = 1;
        return NULL;
      }
      if (run_handler_expired(r, now_ns)) {
        r->interrupted = 1;
        return NULL;
      }
      if (now_ns >= deadline_ns)
        break;
      if (r->phase == RUN_HANDLER && r->phase_deadline_ns < wait_deadline)
        wait_deadline = r->phase_deadline_ns;
      timeout_ms = poll_timeout_from_deadline(now_ns, wait_deadline, RUN_SLEEP_MAX_MS);
      pfd.fd = r->wake_pipe[0];
      pfd.events = POLLIN;
      pfd.revents = 0;
      pr = sh_poll(&pfd, 1u, timeout_ms);
      if (pr > 0 && (pfd.revents & POLLIN))
        run_drain_wake_pipe(r);
      if (run_sig_pending(r)) {
        run_drain_wake_pipe(r);
        r->interrupted = 1;
        return NULL;
      }
      if (pr < 0 && errno != EINTR) {
        run_fail(r, CODE_RUN_CLOCK, 125, "poll failed in sleepBounded");
        return NULL;
      }
      if (!run_monotonic_ns(&now_ns)) {
        run_fail(r, CODE_RUN_CLOCK, 125, "CLOCK_MONOTONIC failed in sleepBounded");
        return NULL;
      }
    }
  }
  run_count_command(r);
  run_grant(r);
  return r->val_unit;
}
