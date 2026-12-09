/* OS shim table for the S5 runner (design section 6).
   In build/langc each shim is a static inline direct call. build/langc-fault
   is the same source list with -DERRAND_FAULT_SHIM=1: each shim counts its
   call and looks for a fault rule of ERRAND_FAULT (src/run/shim.c).
   sh_open and sh_openat always take the mode argument, so no shim is
   variadic. Include this file after the _POSIX_C_SOURCE definition. */
#ifndef LANG_RUN_SHIM_H
#define LANG_RUN_SHIM_H

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <signal.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#ifndef ERRAND_FAULT_SHIM
#define SH_FN(ret, name, params, call) \
  static inline ret sh_##name params { return call; }
#else
#define SH_FN(ret, name, params, call) ret sh_##name params;
#endif

/* POSIX.1-2008 has mkdtemp. The Darwin headers hide it when _POSIX_C_SOURCE
   is set, so the prototype is given here. */
char *mkdtemp(char *tmpl);

/* Files group (section 6.2). */
SH_FN(int, open, (const char *path, int flags, mode_t mode), open(path, flags, mode))
SH_FN(int, openat, (int dirfd, const char *path, int flags, mode_t mode), openat(dirfd, path, flags, mode))
SH_FN(ssize_t, read, (int fd, void *buf, size_t n), read(fd, buf, n))
SH_FN(ssize_t, write, (int fd, const void *buf, size_t n), write(fd, buf, n))
SH_FN(int, close, (int fd), close(fd))
SH_FN(int, fsync, (int fd), fsync(fd))
SH_FN(int, fchmod, (int fd, mode_t mode), fchmod(fd, mode))
SH_FN(int, rename, (const char *from, const char *to), rename(from, to))
SH_FN(int, unlink, (const char *path), unlink(path))
SH_FN(int, unlinkat, (int dirfd, const char *path, int flags), unlinkat(dirfd, path, flags))
SH_FN(int, rmdir, (const char *path), rmdir(path))
SH_FN(int, mkdir, (const char *path, mode_t mode), mkdir(path, mode))
SH_FN(int, stat, (const char *path, struct stat *st), stat(path, st))
SH_FN(int, lstat, (const char *path, struct stat *st), lstat(path, st))
SH_FN(int, fstat, (int fd, struct stat *st), fstat(fd, st))
SH_FN(DIR *, fdopendir, (int fd), fdopendir(fd))
SH_FN(struct dirent *, readdir, (DIR *dir), readdir(dir))
SH_FN(int, closedir, (DIR *dir), closedir(dir))
SH_FN(char *, mkdtemp, (char *tmpl), mkdtemp(tmpl))
SH_FN(char *, getcwd, (char *buf, size_t size), getcwd(buf, size))

/* Processes group and time group (section 6.2). sh_fcntl always takes the
   third int argument so no shim is variadic. */
SH_FN(int, pipe, (int fds[2]), pipe(fds))
SH_FN(pid_t, fork, (void), fork())
SH_FN(pid_t, waitpid, (pid_t pid, int *status, int options), waitpid(pid, status, options))
SH_FN(int, kill, (pid_t pid, int sig), kill(pid, sig))
SH_FN(int, poll, (struct pollfd *fds, nfds_t nfds, int timeout), poll(fds, nfds, timeout))
SH_FN(int, fcntl, (int fd, int cmd, int arg), fcntl(fd, cmd, arg))
SH_FN(int, clock_gettime, (clockid_t clk, struct timespec *ts), clock_gettime(clk, ts))

/* Network group (section 6.2). */
SH_FN(int, getaddrinfo, (const char *node, const char *service, const struct addrinfo *hints, struct addrinfo **res), getaddrinfo(node, service, hints, res))
SH_FN(int, socket, (int domain, int type, int protocol), socket(domain, type, protocol))
SH_FN(int, connect, (int fd, const struct sockaddr *addr, socklen_t len), connect(fd, addr, len))
SH_FN(int, getsockopt, (int fd, int level, int optname, void *optval, socklen_t *optlen), getsockopt(fd, level, optname, optval, optlen))
SH_FN(ssize_t, recv, (int fd, void *buf, size_t n, int flags), recv(fd, buf, n, flags))
SH_FN(ssize_t, send, (int fd, const void *buf, size_t n, int flags), send(fd, buf, n, flags))

/* Memory group (section 6.2): the reservation of section 5.4 only. The Darwin
   headers hide MAP_ANON when _POSIX_C_SOURCE is set, so the value is given
   here (the mkdtemp case above). */
#if !defined(MAP_ANON) && defined(__APPLE__)
#define MAP_ANON 0x1000
#endif
/* Darwin defines EHOSTDOWN as 64, but hides it when _POSIX_C_SOURCE is set
   without _DARWIN_C_SOURCE (the MAP_ANON and O_NOFOLLOW pattern). */
#if !defined(EHOSTDOWN) && defined(__APPLE__)
#define EHOSTDOWN 64
#endif
SH_FN(void *, mmap, (void *addr, size_t len, int prot, int flags, int fd, off_t off), mmap(addr, len, prot, flags, fd, off))

#undef SH_FN

/* Start step 4 (section 4.2). build/langc-fault parses ERRAND_FAULT and
   returns 0 on a spec that is not legal. build/langc does not read the
   variable and always returns 1. */
#ifndef ERRAND_FAULT_SHIM
static inline int sh_fault_init(void) {
  return 1;
}
#else
int sh_fault_init(void);
#endif

#endif
