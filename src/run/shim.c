/* Fault control for build/langc-fault (design section 6.3).
   With -DERRAND_FAULT_SHIM=1 each shim counts its call and applies the rule
   of ERRAND_FAULT that selects that call. Without the flag this file has no
   code: the shims are the static inline calls of shim.h. */
#define _POSIX_C_SOURCE 200809L

#include "run/shim.h"

#ifndef ERRAND_FAULT_SHIM

typedef int ShimUnitIsNotEmpty;

#else

#include <errno.h>
#include <signal.h>
#include <stdint.h>
#include <string.h>

#define SHIM_LIST(X) \
  X(open) X(openat) X(read) X(write) X(close) X(fsync) X(fchmod) X(rename) \
  X(unlink) X(unlinkat) X(rmdir) X(mkdir) X(stat) X(lstat) X(fstat) \
  X(fdopendir) X(readdir) X(closedir) X(mkdtemp) X(getcwd) \
  X(pipe) X(fork) X(waitpid) X(kill) X(poll) X(fcntl) \
  X(clock_gettime) \
  X(getaddrinfo) X(socket) X(connect) X(getsockopt) X(recv) X(send) \
  X(mmap)

typedef enum {
#define X(name) SH_ID_##name,
  SHIM_LIST(X)
#undef X
  SH_ID_COUNT
} ShimId;

static const char *const SHIM_NAMES[SH_ID_COUNT] = {
#define X(name) #name,
  SHIM_LIST(X)
#undef X
};

typedef enum {
  ACT_ERRNO,
  ACT_EAI,
  ACT_SHORT,
  ACT_EOF,
  ACT_ADVANCE,
  ACT_SIGNAL
} ActKind;

typedef struct {
  ShimId shim;
  uint64_t k;
  ActKind kind;
  uint64_t arg;
} Rule;

#define FAULT_RULES_MAX 8u

static Rule fault_rules[FAULT_RULES_MAX];
static unsigned fault_rule_count;
static uint64_t shim_calls[SH_ID_COUNT];
static uint64_t clock_advance_ns;

typedef struct {
  const char *name;
  int value;
} ErrnoName;

/* The errno names of sections 6.4 to 6.7 and the 8 added names of 6.3. */
static const ErrnoName ERRNO_NAMES[] = {
  {"ENOENT", ENOENT}, {"EACCES", EACCES}, {"EPERM", EPERM}, {"EROFS", EROFS},
  {"ENOTDIR", ENOTDIR}, {"EISDIR", EISDIR}, {"EEXIST", EEXIST},
  {"ENOTEMPTY", ENOTEMPTY}, {"ENOSPC", ENOSPC}, {"EDQUOT", EDQUOT},
  {"EFBIG", EFBIG}, {"EXDEV", EXDEV}, {"ENAMETOOLONG", ENAMETOOLONG},
  {"EIO", EIO}, {"EPIPE", EPIPE}, {"EBADF", EBADF},
  {"EADDRNOTAVAIL", EADDRNOTAVAIL}, {"ECONNREFUSED", ECONNREFUSED},
  {"ECONNRESET", ECONNRESET}, {"EHOSTUNREACH", EHOSTUNREACH},
  {"ENETDOWN", ENETDOWN}, {"ENETUNREACH", ENETUNREACH},
  {"ENOTCONN", ENOTCONN}, {"ETIMEDOUT", ETIMEDOUT},
#ifdef EHOSTDOWN
  {"EHOSTDOWN", EHOSTDOWN},
#endif
  {"EINTR", EINTR}, {"EAGAIN", EAGAIN}, {"ENOMEM", ENOMEM},
  {"EMFILE", EMFILE}, {"EINVAL", EINVAL}, {"ELOOP", ELOOP}, {"EBUSY", EBUSY}
};

/* POSIX.1-2008 EAI codes for getaddrinfo (section 6.3). */
static const ErrnoName EAI_NAMES[] = {
  {"EAI_AGAIN", EAI_AGAIN}, {"EAI_BADFLAGS", EAI_BADFLAGS},
  {"EAI_FAIL", EAI_FAIL}, {"EAI_FAMILY", EAI_FAMILY},
  {"EAI_MEMORY", EAI_MEMORY}, {"EAI_NONAME", EAI_NONAME},
  {"EAI_OVERFLOW", EAI_OVERFLOW}, {"EAI_SERVICE", EAI_SERVICE},
  {"EAI_SOCKTYPE", EAI_SOCKTYPE}, {"EAI_SYSTEM", EAI_SYSTEM}
#ifdef EAI_ADDRFAMILY
  , {"EAI_ADDRFAMILY", EAI_ADDRFAMILY}
#endif
#ifdef EAI_NODATA
  , {"EAI_NODATA", EAI_NODATA}
#endif
};

static int span_eq(const char *s, size_t n, const char *lit) {
  return strlen(lit) == n && memcmp(s, lit, n) == 0;
}

static int span_prefix(const char *s, size_t n, const char *lit) {
  size_t k = strlen(lit);
  return n > k && memcmp(s, lit, k) == 0;
}

/* Reads decimal digits at S[0, N). All N bytes must be digits. */
static int span_u64(const char *s, size_t n, uint64_t *out) {
  uint64_t v = 0u;
  size_t i;
  if (n == 0u)
    return 0;
  for (i = 0u; i < n; i++) {
    uint64_t d;
    if (s[i] < '0' || s[i] > '9')
      return 0;
    d = (uint64_t)(s[i] - '0');
    if (v > (UINT64_MAX - d) / 10u)
      return 0;
    v = v * 10u + d;
  }
  *out = v;
  return 1;
}

static int parse_action(const char *p, size_t n, Rule *out) {
  size_t i;
  if (span_prefix(p, n, "errno:")) {
    for (i = 0u; i < sizeof ERRNO_NAMES / sizeof ERRNO_NAMES[0]; i++) {
      if (span_eq(p + 6, n - 6u, ERRNO_NAMES[i].name)) {
        out->kind = ACT_ERRNO;
        out->arg = (uint64_t)ERRNO_NAMES[i].value;
        return 1;
      }
    }
    return 0;
  }
  if (span_prefix(p, n, "eai:")) {
    if (out->shim != SH_ID_getaddrinfo)
      return 0;
    for (i = 0u; i < sizeof EAI_NAMES / sizeof EAI_NAMES[0]; i++) {
      if (span_eq(p + 4, n - 4u, EAI_NAMES[i].name)) {
        out->kind = ACT_EAI;
        out->arg = (uint64_t)i;
        return 1;
      }
    }
    return 0;
  }
  if (span_prefix(p, n, "short:")) {
    out->kind = ACT_SHORT;
    return (out->shim == SH_ID_read || out->shim == SH_ID_write ||
            out->shim == SH_ID_recv || out->shim == SH_ID_send) &&
           span_u64(p + 6, n - 6u, &out->arg) && out->arg >= 1u;
  }
  if (span_eq(p, n, "eof")) {
    out->kind = ACT_EOF;
    out->arg = 0u;
    return out->shim == SH_ID_read || out->shim == SH_ID_recv;
  }
  if (span_prefix(p, n, "advance:")) {
    out->kind = ACT_ADVANCE;
    return out->shim == SH_ID_clock_gettime && span_u64(p + 8, n - 8u, &out->arg);
  }
  if (span_eq(p, n, "signal:INT")) {
    out->kind = ACT_SIGNAL;
    out->arg = (uint64_t)SIGINT;
    return 1;
  }
  if (span_eq(p, n, "signal:TERM")) {
    out->kind = ACT_SIGNAL;
    out->arg = (uint64_t)SIGTERM;
    return 1;
  }
  return 0;
}

/* RULE := SHIM "@" K "=" ACTION, in S[0, N). */
static int parse_rule(const char *s, size_t n, Rule *out) {
  const char *at = memchr(s, '@', n);
  const char *eq;
  size_t i;
  size_t rest;
  int found = 0;
  if (at == NULL)
    return 0;
  for (i = 0u; i < SH_ID_COUNT && !found; i++) {
    if (span_eq(s, (size_t)(at - s), SHIM_NAMES[i])) {
      out->shim = (ShimId)i;
      found = 1;
    }
  }
  if (!found)
    return 0;
  rest = n - (size_t)(at + 1 - s);
  eq = memchr(at + 1, '=', rest);
  if (eq == NULL || !span_u64(at + 1, (size_t)(eq - (at + 1)), &out->k) || out->k == 0u)
    return 0;
  return parse_action(eq + 1, n - (size_t)(eq + 1 - s), out);
}

int sh_fault_init(void) {
  const char *spec = getenv("ERRAND_FAULT");
  fault_rule_count = 0u;
  if (spec == NULL || *spec == '\0')
    return 1;
  for (;;) {
    const char *comma = strchr(spec, ',');
    size_t n = comma == NULL ? strlen(spec) : (size_t)(comma - spec);
    if (fault_rule_count >= FAULT_RULES_MAX ||
        !parse_rule(spec, n, &fault_rules[fault_rule_count]))
      return 0;
    fault_rule_count++;
    if (comma == NULL)
      return 1;
    spec = comma + 1;
  }
}

/* Counts one call of shim ID and gives the rule that selects it, or NULL. */
static const Rule *shim_hit(ShimId id) {
  unsigned i;
  shim_calls[id]++;
  for (i = 0u; i < fault_rule_count; i++) {
    if (fault_rules[i].shim == id && fault_rules[i].k == shim_calls[id])
      return &fault_rules[i];
  }
  return NULL;
}

/* Returns 1 when the call is not made (errno is set). A signal rule raises
   its signal here, and the real call follows. */
static int shim_fail(const Rule *f) {
  if (f == NULL)
    return 0;
  if (f->kind == ACT_ERRNO) {
    errno = (int)f->arg;
    return 1;
  }
  if (f->kind == ACT_SIGNAL)
    raise((int)f->arg);
  return 0;
}

#define SH_PLAIN(ret, name, params, call, failval) \
  ret sh_##name params { \
    if (shim_fail(shim_hit(SH_ID_##name))) \
      return failval; \
    return call; \
  }

SH_PLAIN(int, open, (const char *path, int flags, mode_t mode), open(path, flags, mode), -1)
SH_PLAIN(int, openat, (int dirfd, const char *path, int flags, mode_t mode), openat(dirfd, path, flags, mode), -1)
SH_PLAIN(int, close, (int fd), close(fd), -1)
SH_PLAIN(int, fsync, (int fd), fsync(fd), -1)
SH_PLAIN(int, fchmod, (int fd, mode_t mode), fchmod(fd, mode), -1)
SH_PLAIN(int, rename, (const char *from, const char *to), rename(from, to), -1)
SH_PLAIN(int, unlink, (const char *path), unlink(path), -1)
SH_PLAIN(int, unlinkat, (int dirfd, const char *path, int flags), unlinkat(dirfd, path, flags), -1)
SH_PLAIN(int, rmdir, (const char *path), rmdir(path), -1)
SH_PLAIN(int, mkdir, (const char *path, mode_t mode), mkdir(path, mode), -1)
SH_PLAIN(int, stat, (const char *path, struct stat *st), stat(path, st), -1)
SH_PLAIN(int, lstat, (const char *path, struct stat *st), lstat(path, st), -1)
SH_PLAIN(int, fstat, (int fd, struct stat *st), fstat(fd, st), -1)
SH_PLAIN(DIR *, fdopendir, (int fd), fdopendir(fd), NULL)
SH_PLAIN(struct dirent *, readdir, (DIR *dir), readdir(dir), NULL)
SH_PLAIN(int, closedir, (DIR *dir), closedir(dir), -1)
SH_PLAIN(char *, mkdtemp, (char *tmpl), mkdtemp(tmpl), NULL)
SH_PLAIN(char *, getcwd, (char *buf, size_t size), getcwd(buf, size), NULL)
SH_PLAIN(int, pipe, (int fds[2]), pipe(fds), -1)
SH_PLAIN(pid_t, fork, (void), fork(), (pid_t)-1)
SH_PLAIN(pid_t, waitpid, (pid_t pid, int *status, int options), waitpid(pid, status, options), (pid_t)-1)
SH_PLAIN(int, kill, (pid_t pid, int sig), kill(pid, sig), -1)
SH_PLAIN(int, poll, (struct pollfd *fds, nfds_t nfds, int timeout), poll(fds, nfds, timeout), -1)
SH_PLAIN(int, fcntl, (int fd, int cmd, int arg), fcntl(fd, cmd, arg), -1)
SH_PLAIN(int, socket, (int domain, int type, int protocol), socket(domain, type, protocol), -1)
SH_PLAIN(int, connect, (int fd, const struct sockaddr *addr, socklen_t len), connect(fd, addr, len), -1)
SH_PLAIN(int, getsockopt, (int fd, int level, int optname, void *optval, socklen_t *optlen), getsockopt(fd, level, optname, optval, optlen), -1)
SH_PLAIN(void *, mmap, (void *addr, size_t len, int prot, int flags, int fd, off_t off), mmap(addr, len, prot, flags, fd, off), MAP_FAILED)

ssize_t sh_read(int fd, void *buf, size_t n) {
  const Rule *f = shim_hit(SH_ID_read);
  if (shim_fail(f))
    return -1;
  if (f != NULL && f->kind == ACT_EOF)
    return 0;
  if (f != NULL && f->kind == ACT_SHORT && n > f->arg)
    n = (size_t)f->arg;
  return read(fd, buf, n);
}

ssize_t sh_write(int fd, const void *buf, size_t n) {
  const Rule *f = shim_hit(SH_ID_write);
  if (shim_fail(f))
    return -1;
  if (f != NULL && f->kind == ACT_SHORT && n > f->arg)
    n = (size_t)f->arg;
  return write(fd, buf, n);
}

int sh_clock_gettime(clockid_t clk, struct timespec *ts) {
  const Rule *f = shim_hit(SH_ID_clock_gettime);
  if (shim_fail(f))
    return -1;
  if (f != NULL && f->kind == ACT_ADVANCE) {
    clock_advance_ns = f->arg > UINT64_MAX - clock_advance_ns
                           ? UINT64_MAX
                           : clock_advance_ns + f->arg;
  }
  if (clock_gettime(clk, ts) != 0)
    return -1;
  if (clock_advance_ns != 0u) {
    ts->tv_sec += (time_t)(clock_advance_ns / 1000000000ULL);
    ts->tv_nsec += (long)(clock_advance_ns % 1000000000ULL);
    if (ts->tv_nsec >= 1000000000L) {
      ts->tv_sec += 1;
      ts->tv_nsec -= 1000000000L;
    }
  }
  return 0;
}

int sh_getaddrinfo(const char *node, const char *service,
                   const struct addrinfo *hints, struct addrinfo **res) {
  const Rule *f = shim_hit(SH_ID_getaddrinfo);
  if (shim_fail(f)) {
    if (res != NULL)
      *res = NULL;
    return EAI_SYSTEM;
  }
  if (f != NULL && f->kind == ACT_EAI) {
    if (res != NULL)
      *res = NULL;
    return EAI_NAMES[(size_t)f->arg].value;
  }
  return getaddrinfo(node, service, hints, res);
}

ssize_t sh_recv(int fd, void *buf, size_t n, int flags) {
  const Rule *f = shim_hit(SH_ID_recv);
  if (shim_fail(f))
    return -1;
  if (f != NULL && f->kind == ACT_EOF)
    return 0;
  if (f != NULL && f->kind == ACT_SHORT && n > f->arg)
    n = (size_t)f->arg;
  return recv(fd, buf, n, flags);
}

ssize_t sh_send(int fd, const void *buf, size_t n, int flags) {
  const Rule *f = shim_hit(SH_ID_send);
  if (shim_fail(f))
    return -1;
  if (f != NULL && f->kind == ACT_SHORT && n > f->arg)
    n = (size_t)f->arg;
  return send(fd, buf, n, flags);
}

#endif
