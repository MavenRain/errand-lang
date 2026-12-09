/* Slice S5 B6 file system commands and tempdir sweep (design sections 2.2,
   4.7, 5.3, 6.2). Single-threaded, no thread-local storage, no malloc/qsort,
   all OS calls through shim.h only. */
#define _POSIX_C_SOURCE 200809L

#include "run/run.h"
#include "run/shim.h"
#include "front/script.h"

#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* POSIX.1-2008 has O_NOFOLLOW. Darwin headers hide it when _POSIX_C_SOURCE
   is set without _DARWIN_C_SOURCE. */
#if defined(__APPLE__) && !defined(O_NOFOLLOW)
#define O_NOFOLLOW 0x00000100
#endif

#define SWEEP_PASSES_MAX 64u
#define SWEEP_NAME_MAX 256u

typedef struct {
  char path[FS_PATH_MAX_BYTES + 1u];
  dev_t dev;
  ino_t ino;
} TempdirEntry;

typedef struct {
  int fd;
  DIR *dir;
  char name[SWEEP_NAME_MAX];
} SweepLevel;

unsigned char run_io_scratch[RUN_IO_SCRATCH_BYTES];
static uint64_t fs_replace_seq = 0ULL;
static TempdirEntry fs_tempdirs[RUN_TEMPDIRS_MAX];
static SweepLevel fs_sweep_stack[FS_TREE_DEPTH_MAX];

/* Q-S5-11 (a): each static table is a part of RUN_STATIC_BYTES (section 5.1).
   The C99 form of a static assertion, as in cmd_proc.c. */
typedef char run_io_scratch_fits[(sizeof(run_io_scratch) <= RUN_IO_SCRATCH_BYTES) ? 1 : -1];
typedef char fs_tempdirs_fit[(sizeof(fs_tempdirs) <= RUN_TEMPDIR_TABLE_BYTES) ? 1 : -1];
typedef char fs_sweep_stack_fits[(sizeof(fs_sweep_stack) <= RUN_SWEEP_STACK_BYTES) ? 1 : -1];

static int open_retry(const char *path, int flags, mode_t mode) {
  int fd;
  do {
    fd = sh_open(path, flags, mode);
  } while (fd < 0 && errno == EINTR);
  return fd;
}

static int openat_retry(int dirfd, const char *path, int flags, mode_t mode) {
  int fd;
  do {
    fd = sh_openat(dirfd, path, flags, mode);
  } while (fd < 0 && errno == EINTR);
  return fd;
}

static int close_retry(int fd) {
  int rc;
  do {
    rc = sh_close(fd);
  } while (rc < 0 && errno == EINTR);
  return rc;
}

static void close_quiet(int fd) {
  (void)close_retry(fd);
}

static int fsync_retry(int fd) {
  int rc;
  do {
    rc = sh_fsync(fd);
  } while (rc < 0 && errno == EINTR);
  return rc;
}

static int fchmod_retry(int fd, mode_t mode) {
  int rc;
  do {
    rc = sh_fchmod(fd, mode);
  } while (rc < 0 && errno == EINTR);
  return rc;
}

static int rename_retry(const char *from, const char *to) {
  int rc;
  do {
    rc = sh_rename(from, to);
  } while (rc < 0 && errno == EINTR);
  return rc;
}

static int unlink_retry(const char *path) {
  int rc;
  do {
    rc = sh_unlink(path);
  } while (rc < 0 && errno == EINTR);
  return rc;
}

static void unlink_quiet(const char *path) {
  (void)unlink_retry(path);
}

static int unlinkat_retry(int dirfd, const char *path, int flags) {
  int rc;
  do {
    rc = sh_unlinkat(dirfd, path, flags);
  } while (rc < 0 && errno == EINTR);
  return rc;
}

static int rmdir_retry(const char *path) {
  int rc;
  do {
    rc = sh_rmdir(path);
  } while (rc < 0 && errno == EINTR);
  return rc;
}

static void rmdir_quiet(const char *path) {
  (void)rmdir_retry(path);
}

static int mkdir_retry(const char *path, mode_t mode) {
  int rc;
  do {
    rc = sh_mkdir(path, mode);
  } while (rc < 0 && errno == EINTR);
  return rc;
}

static int stat_retry(const char *path, struct stat *st) {
  int rc;
  do {
    rc = sh_stat(path, st);
  } while (rc < 0 && errno == EINTR);
  return rc;
}

static int lstat_retry(const char *path, struct stat *st) {
  int rc;
  do {
    rc = sh_lstat(path, st);
  } while (rc < 0 && errno == EINTR);
  return rc;
}

static int fstat_retry(int fd, struct stat *st) {
  int rc;
  do {
    rc = sh_fstat(fd, st);
  } while (rc < 0 && errno == EINTR);
  return rc;
}

static DIR *fdopendir_retry(int fd) {
  DIR *dir;
  do {
    dir = sh_fdopendir(fd);
  } while (dir == NULL && errno == EINTR);
  return dir;
}

static int closedir_retry(DIR *dir) {
  int rc;
  do {
    rc = sh_closedir(dir);
  } while (rc < 0 && errno == EINTR);
  return rc;
}

static void closedir_quiet(DIR *dir) {
  (void)closedir_retry(dir);
}

static void copy_fs_path(const Value *path_val, char out[FS_PATH_MAX_BYTES + 1u],
                         size_t *out_len) {
  const Value *raw = path_val->args[0];
  size_t len = raw->byte_len;
  if (len > FS_PATH_MAX_BYTES)
    len = FS_PATH_MAX_BYTES;
  if (len > 0u)
    memcpy(out, raw->bytes, len);
  out[len] = '\0';
  if (out_len != NULL)
    *out_len = len;
}

static int write_all(int fd, const unsigned char *buf, size_t len, int *err_out) {
  size_t off = 0u;
  int zero_streak = 0;
  while (off < len) {
    ssize_t n = sh_write(fd, buf + off, len - off);
    if (n < 0) {
      if (errno == EINTR)
        continue;
      *err_out = errno;
      return 0;
    }
    if (n == 0) {
      zero_streak++;
      if (zero_streak >= 2) {
        *err_out = EIO;
        return 0;
      }
      continue;
    }
    zero_streak = 0;
    off += (size_t)n;
  }
  return 1;
}

static const Value *finish_fs_unit(RunState *r, uint32_t err_code) {
  Machine *m = r->m;
  const Value *coded;
  run_count_command(r);
  run_grant(r);
  if (err_code != 0u) {
    coded = val_make(m, OP_INL, 0, 1, val_nat(m, err_code), NULL, NULL);
  } else {
    coded = val_make(m, OP_INR, 0, 1,
                     val_make(m, OP_UNIT_VAL, 0, 0, NULL, NULL, NULL), NULL, NULL);
  }
  return coded == NULL ? NULL : run_decode(r, r->def_resp_fs_unit, coded);
}

static uint64_t stat_kind(mode_t mode) {
  if (S_ISREG(mode))
    return 0ULL;
  if (S_ISDIR(mode))
    return 1ULL;
  if (S_ISLNK(mode))
    return 2ULL;
  return 3ULL;
}

static uint64_t stat_modified_micros(const struct stat *st) {
  int64_t sec = (int64_t)st->st_mtime;
#if defined(__APPLE__)
  int64_t nsec = (int64_t)st->st_mtimensec;
#else
  int64_t nsec = (int64_t)st->st_mtim.tv_nsec;
#endif
  int64_t min_sec = -(int64_t)UNIX_EPOCH_OFFSET_SECS;
  int64_t max_sec = (int64_t)(UTC_TIME_MAX_MICROS / 1000000ULL - UNIX_EPOCH_OFFSET_SECS);
  uint64_t total_sec;
  uint64_t micros;
  if (nsec < 0)
    nsec = 0;
  else if (nsec > 999999999)
    nsec = 999999999;
  if (sec < min_sec)
    return 0ULL;
  if (sec > max_sec)
    return UTC_TIME_MAX_MICROS;
  total_sec = (uint64_t)(sec + (int64_t)UNIX_EPOCH_OFFSET_SECS);
  micros = total_sec * 1000000ULL + (uint64_t)(nsec / 1000);
  if (micros > UTC_TIME_MAX_MICROS)
    micros = UTC_TIME_MAX_MICROS;
  return micros;
}

static void slot_read(const unsigned char *slots, size_t idx, uint64_t out[2]) {
  memcpy(out, slots + idx * 16u, 16u);
}

static void slot_write(unsigned char *slots, size_t idx, const uint64_t in[2]) {
  memcpy(slots + idx * 16u, in, 16u);
}

static int slot_cmp(const unsigned char *region, const unsigned char *slots,
                    size_t i, size_t j) {
  uint64_t a[2];
  uint64_t b[2];
  size_t min_len;
  slot_read(slots, i, a);
  slot_read(slots, j, b);
  min_len = (size_t)(a[1] < b[1] ? a[1] : b[1]);
  if (min_len > 0u) {
    int c = memcmp(region + (size_t)a[0], region + (size_t)b[0], min_len);
    if (c != 0)
      return c;
  }
  if (a[1] < b[1])
    return -1;
  if (a[1] > b[1])
    return 1;
  return 0;
}

static void slot_swap(unsigned char *slots, size_t i, size_t j) {
  uint64_t a[2];
  uint64_t b[2];
  slot_read(slots, i, a);
  slot_read(slots, j, b);
  slot_write(slots, i, b);
  slot_write(slots, j, a);
}

static void sift_down(const unsigned char *region, unsigned char *slots,
                      size_t start, size_t end) {
  size_t root = start;
  while (root * 2u + 1u < end) {
    size_t child = root * 2u + 1u;
    size_t best = root;
    if (slot_cmp(region, slots, best, child) < 0)
      best = child;
    if (child + 1u < end && slot_cmp(region, slots, best, child + 1u) < 0)
      best = child + 1u;
    if (best == root)
      return;
    slot_swap(slots, root, best);
    root = best;
  }
}

static void sort_slots(const unsigned char *region, unsigned char *slots, size_t n) {
  size_t i;
  if (n < 2u)
    return;
  i = n / 2u;
  while (i > 0u) {
    i--;
    sift_down(region, slots, i, n);
  }
  i = n;
  while (i > 1u) {
    i--;
    slot_swap(slots, 0u, i);
    sift_down(region, slots, 0u, i);
  }
}

const Value *run_cmd_fs_read(RunState *r, const Value *path_val, uint64_t cap) {
  Machine *m = r->m;
  char path[FS_PATH_MAX_BYTES + 1u];
  unsigned char *region = NULL;
  unsigned char *committed = NULL;
  size_t cap_sz = 0u;
  size_t len = 0u;
  uint32_t err_code = 0u;
  int over = 0;
  int fd = -1;
  struct stat st;
  const Value *coded;

  if (cap <= (uint64_t)SIZE_MAX) {
    cap_sz = (size_t)cap;
    region = world_begin(&r->world, cap_sz);
  }
  if (region == NULL) {
    over = 1;
  } else {
    copy_fs_path(path_val, path, NULL);
    fd = open_retry(path, O_RDONLY | O_CLOEXEC, 0);
    if (fd < 0) {
      err_code = run_fs_code(errno);
    } else if (fstat_retry(fd, &st) < 0) {
      err_code = run_fs_code(errno);
    } else if (S_ISDIR(st.st_mode)) {
      err_code = 4u;
    } else if (!S_ISREG(st.st_mode)) {
      err_code = 1000u + (uint32_t)EINVAL;
    } else {
      while (len < cap_sz) {
        ssize_t n = sh_read(fd, region + len, cap_sz - len);
        if (n < 0) {
          if (errno == EINTR)
            continue;
          err_code = run_fs_code(errno);
          break;
        }
        if (n == 0)
          break;
        len += (size_t)n;
      }
      if (err_code == 0u && len == cap_sz) {
        unsigned char extra = 0u;
        ssize_t n;
        do {
          n = sh_read(fd, &extra, 1u);
        } while (n < 0 && errno == EINTR);
        if (n < 0)
          err_code = run_fs_code(errno);
        else if (n > 0)
          over = 1;
      }
    }
    if (fd >= 0) {
      if (err_code == 0u && !over) {
        if (close_retry(fd) < 0)
          err_code = run_fs_code(errno);
      } else {
        close_quiet(fd);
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

  run_count_command(r);
  run_grant(r);
  if (over) {
    coded = val_make(m, OP_INL, 0, 1, val_nat(m, 0u), NULL, NULL);
  } else if (err_code != 0u) {
    coded = val_make(m, OP_INL, 0, 1, val_nat(m, err_code), NULL, NULL);
  } else {
    const Value *raw = val_bytes(m, committed, len);
    coded = raw == NULL ? NULL : val_make(m, OP_INR, 0, 1, raw, NULL, NULL);
  }
  return coded == NULL ? NULL : run_decode(r, r->def_resp_fs_bytes, coded);
}

static const Value *fs_write_common(RunState *r, const Value *path_val,
                                    const Value *bytes_val, int extra_flags) {
  char path[FS_PATH_MAX_BYTES + 1u];
  uint32_t err_code = 0u;
  int fd;
  copy_fs_path(path_val, path, NULL);
  fd = open_retry(path, O_WRONLY | O_CREAT | O_CLOEXEC | extra_flags, 0666);
  if (fd < 0) {
    err_code = run_fs_code(errno);
  } else {
    int werr = 0;
    if (!write_all(fd, bytes_val->bytes, bytes_val->byte_len, &werr)) {
      err_code = run_fs_code(werr);
      close_quiet(fd);
    } else if (close_retry(fd) < 0) {
      err_code = run_fs_code(errno);
    }
  }
  return finish_fs_unit(r, err_code);
}

const Value *run_cmd_fs_write(RunState *r, const Value *path_val, const Value *bytes_val) {
  return fs_write_common(r, path_val, bytes_val, O_TRUNC);
}

const Value *run_cmd_fs_append(RunState *r, const Value *path_val, const Value *bytes_val) {
  return fs_write_common(r, path_val, bytes_val, O_APPEND);
}

const Value *run_cmd_fs_replace(RunState *r, const Value *path_val, const Value *bytes_val) {
  char path[FS_PATH_MAX_BYTES + 1u];
  unsigned char parent_buf[FS_PATH_MAX_BYTES];
  unsigned char tmp_raw[FS_PATH_MAX_BYTES];
  char suffix[64];
  char tmp_path[FS_PATH_MAX_BYTES + 1u];
  size_t path_len = 0u;
  size_t parent_len;
  size_t suffix_len;
  size_t tmp_len = 0u;
  uint32_t err_code = 0u;
  int fd = -1;
  int created_tmp = 0;
  int n_fmt;

  copy_fs_path(path_val, path, &path_len);
  parent_len = script_fs_path_parent((const unsigned char *)path, path_len, parent_buf);
  fs_replace_seq++;
  n_fmt = snprintf(suffix, sizeof suffix, ".errand-replace-%lu-%llu",
                   (unsigned long)getpid(), (unsigned long long)fs_replace_seq);
  if (n_fmt <= 0 || (size_t)n_fmt >= sizeof suffix) {
    err_code = 9u;
    return finish_fs_unit(r, err_code);
  }
  suffix_len = (size_t)n_fmt;
  if (!script_fs_path_join(parent_buf, parent_len, (const unsigned char *)suffix,
                           suffix_len, tmp_raw, &tmp_len)) {
    err_code = 9u;
    return finish_fs_unit(r, err_code);
  }
  memcpy(tmp_path, tmp_raw, tmp_len);
  tmp_path[tmp_len] = '\0';

  fd = open_retry(tmp_path, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666);
  if (fd < 0) {
    err_code = run_fs_code(errno);
    goto fail;
  }
  created_tmp = 1;
  {
    int werr = 0;
    if (!write_all(fd, bytes_val->bytes, bytes_val->byte_len, &werr)) {
      err_code = run_fs_code(werr);
      goto fail;
    }
  }
  if (fsync_retry(fd) < 0) {
    err_code = run_fs_code(errno);
    goto fail;
  }
  {
    struct stat st;
    if (stat_retry(path, &st) == 0) {
      if (S_ISREG(st.st_mode)) {
        if (fchmod_retry(fd, st.st_mode & 07777) < 0) {
          err_code = run_fs_code(errno);
          goto fail;
        }
      }
    } else if (errno != ENOENT) {
      err_code = run_fs_code(errno);
      goto fail;
    }
  }
  {
    int crc = close_retry(fd);
    fd = -1;
    if (crc < 0) {
      err_code = run_fs_code(errno);
      goto fail;
    }
  }
  if (rename_retry(tmp_path, path) < 0) {
    err_code = run_fs_code(errno);
    goto fail;
  }
  return finish_fs_unit(r, 0u);

fail:
  if (fd >= 0)
    close_quiet(fd);
  if (created_tmp)
    unlink_quiet(tmp_path);
  return finish_fs_unit(r, err_code);
}

const Value *run_cmd_fs_list(RunState *r, const Value *path_val, uint64_t cap) {
  Machine *m = r->m;
  char path[FS_PATH_MAX_BYTES + 1u];
  unsigned char *region = NULL;
  unsigned char *committed = NULL;
  size_t cap_sz = 0u;
  size_t names_used = 0u;
  size_t count = 0u;
  uint32_t err_code = 0u;
  int over = 0;
  const Value *coded;

  if (cap <= (uint64_t)SIZE_MAX) {
    cap_sz = (size_t)cap;
    region = world_begin(&r->world, cap_sz);
  }
  if (region == NULL) {
    over = 1;
  } else {
    int fd;
    DIR *dir = NULL;
    copy_fs_path(path_val, path, NULL);
    fd = open_retry(path, O_RDONLY | O_DIRECTORY | O_CLOEXEC, 0);
    if (fd < 0) {
      err_code = run_fs_code(errno);
    } else {
      dir = fdopendir_retry(fd);
      if (dir == NULL) {
        err_code = run_fs_code(errno);
        close_quiet(fd);
      } else {
        for (;;) {
          struct dirent *ent;
          size_t nlen;
          size_t avail;
          uint64_t slot[2];
          errno = 0;
          ent = sh_readdir(dir);
          if (ent == NULL) {
            if (errno == EINTR)
              continue;
            if (errno != 0)
              err_code = run_fs_code(errno);
            break;
          }
          if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0)
            continue;
          nlen = strlen(ent->d_name);
          avail = cap_sz - names_used - count * 16u;
          if (avail < 16u || nlen > avail - 16u) {
            over = 1;
            break;
          }
          if (nlen > 0u)
            memcpy(region + names_used, ent->d_name, nlen);
          slot[0] = (uint64_t)names_used;
          slot[1] = (uint64_t)nlen;
          memcpy(region + cap_sz - (count + 1u) * 16u, slot, 16u);
          names_used += nlen;
          count++;
        }
        if (err_code == 0u && !over) {
          if (closedir_retry(dir) < 0)
            err_code = run_fs_code(errno);
        } else {
          closedir_quiet(dir);
        }
      }
    }
    if (err_code == 0u && !over) {
      size_t slots_bytes = count * 16u;
      size_t total_bytes = names_used + slots_bytes;
      unsigned char *slots = region + names_used;
      if (slots_bytes > 0u && cap_sz - slots_bytes != names_used)
        memmove(slots, region + (cap_sz - slots_bytes), slots_bytes);
      sort_slots(region, slots, count);
      committed = world_commit(&r->world, total_bytes);
      if (committed == NULL) {
        world_abort(&r->world);
        diag_fail(m->diag, "OOM", r->entry_name, "world commit failed");
        return NULL;
      }
    } else {
      world_abort(&r->world);
    }
  }

  run_count_command(r);
  run_grant(r);
  if (over) {
    coded = val_make(m, OP_INL, 0, 1, val_nat(m, 0u), NULL, NULL);
  } else if (err_code != 0u) {
    coded = val_make(m, OP_INL, 0, 1, val_nat(m, err_code), NULL, NULL);
  } else {
    const Value *list = val_make(m, OP_NIL, 0, 0, NULL, NULL, NULL);
    const unsigned char *slots = committed + names_used;
    size_t idx;
    for (idx = count; idx > 0u && list != NULL; idx--) {
      uint64_t slot[2];
      const Value *item;
      slot_read(slots, idx - 1u, slot);
      item = val_bytes(m, committed + (size_t)slot[0], (size_t)slot[1]);
      list = item == NULL ? NULL : val_make(m, OP_CONS, 0, 2, item, list, NULL);
    }
    coded = list == NULL ? NULL : val_make(m, OP_INR, 0, 1, list, NULL, NULL);
  }
  return coded == NULL ? NULL : run_decode(r, r->def_resp_fs_names, coded);
}

const Value *run_cmd_fs_stat(RunState *r, const Value *path_val, int follow) {
  Machine *m = r->m;
  char path[FS_PATH_MAX_BYTES + 1u];
  struct stat st;
  uint32_t err_code = 0u;
  unsigned char encoded[FS_STAT_BYTES];
  const Value *coded;

  copy_fs_path(path_val, path, NULL);
  if ((follow ? stat_retry(path, &st) : lstat_retry(path, &st)) < 0) {
    err_code = run_fs_code(errno);
  } else {
    uint64_t kind = stat_kind(st.st_mode);
    uint64_t size = st.st_size > 0 ? (uint64_t)st.st_size : 0ULL;
    uint64_t modified = stat_modified_micros(&st);
    uint64_t mode = (uint64_t)(st.st_mode & 07777);
    script_fs_stat_encode(encoded, kind, size, modified, mode);
  }

  run_count_command(r);
  run_grant(r);
  if (err_code != 0u) {
    coded = val_make(m, OP_INL, 0, 1, val_nat(m, err_code), NULL, NULL);
  } else {
    unsigned char *copy = arena_alloc(m->arena, FS_STAT_BYTES);
    const Value *raw;
    const Value *sv;
    if (copy == NULL) {
      diag_fail(m->diag, "OOM", r->entry_name, "the arena limit is reached");
      return NULL;
    }
    memcpy(copy, encoded, FS_STAT_BYTES);
    raw = val_bytes(m, copy, FS_STAT_BYTES);
    sv = raw == NULL ? NULL : val_make(m, OP_FS_STAT_OF, 0, 1, raw, NULL, NULL);
    coded = sv == NULL ? NULL : val_make(m, OP_INR, 0, 1, sv, NULL, NULL);
  }
  return coded == NULL ? NULL : run_decode(r, r->def_resp_fs_stat, coded);
}

const Value *run_cmd_fs_mkdir(RunState *r, const Value *path_val, int parents) {
  char path[FS_PATH_MAX_BYTES + 1u];
  size_t len = 0u;
  uint32_t err_code = 0u;

  copy_fs_path(path_val, path, &len);
  if (!parents) {
    if (mkdir_retry(path, 0777) < 0)
      err_code = run_fs_code(errno);
  } else {
    size_t i;
    for (i = 1u; i < len && err_code == 0u; i++) {
      if (path[i] == '/' && path[i - 1u] != '/') {
        path[i] = '\0';
        if (mkdir_retry(path, 0777) < 0 && errno != EEXIST)
          err_code = run_fs_code(errno);
        path[i] = '/';
      }
    }
    if (err_code == 0u) {
      if (mkdir_retry(path, 0777) < 0) {
        int e = errno;
        if (e == EEXIST) {
          struct stat st;
          if (stat_retry(path, &st) < 0)
            err_code = run_fs_code(errno);
          else if (!S_ISDIR(st.st_mode))
            err_code = 5u;
        } else {
          err_code = run_fs_code(e);
        }
      }
    }
  }
  return finish_fs_unit(r, err_code);
}

const Value *run_cmd_fs_remove(RunState *r, const Value *path_val) {
  char path[FS_PATH_MAX_BYTES + 1u];
  uint32_t err_code = 0u;
  copy_fs_path(path_val, path, NULL);
  if (unlink_retry(path) < 0) {
    int e = errno;
    if (e == EPERM || e == EISDIR) {
      if (rmdir_retry(path) < 0)
        err_code = run_fs_code(errno);
    } else {
      err_code = run_fs_code(e);
    }
  }
  return finish_fs_unit(r, err_code);
}

const Value *run_cmd_fs_copy(RunState *r, const Value *from_val, const Value *to_val) {
  char from_path[FS_PATH_MAX_BYTES + 1u];
  char to_path[FS_PATH_MAX_BYTES + 1u];
  uint32_t err_code = 0u;
  int src_fd = -1;
  int dst_fd = -1;
  struct stat st;

  copy_fs_path(from_val, from_path, NULL);
  copy_fs_path(to_val, to_path, NULL);
  src_fd = open_retry(from_path, O_RDONLY | O_CLOEXEC, 0);
  if (src_fd < 0) {
    err_code = run_fs_code(errno);
  } else if (fstat_retry(src_fd, &st) < 0) {
    err_code = run_fs_code(errno);
  } else if (S_ISDIR(st.st_mode)) {
    err_code = 4u;
  } else if (!S_ISREG(st.st_mode)) {
    err_code = 1000u + (uint32_t)EINVAL;
  } else {
    struct stat dst_st;
    int same_file = 0;
    if (stat_retry(to_path, &dst_st) == 0) {
      if (dst_st.st_dev == st.st_dev && dst_st.st_ino == st.st_ino)
        same_file = 1;
    } else if (errno != ENOENT) {
      err_code = run_fs_code(errno);
    }
    if (err_code == 0u && !same_file) {
      dst_fd = open_retry(to_path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);
      if (dst_fd < 0) {
        err_code = run_fs_code(errno);
      } else {
        for (;;) {
          ssize_t n = sh_read(src_fd, run_io_scratch, sizeof run_io_scratch);
          if (n < 0) {
            if (errno == EINTR)
              continue;
            err_code = run_fs_code(errno);
            break;
          }
          if (n == 0)
            break;
          {
            int werr = 0;
            if (!write_all(dst_fd, run_io_scratch, (size_t)n, &werr)) {
              err_code = run_fs_code(werr);
              break;
            }
          }
        }
        if (err_code == 0u) {
          if (fchmod_retry(dst_fd, st.st_mode & 07777) < 0)
            err_code = run_fs_code(errno);
        }
      }
    }
  }
  if (dst_fd >= 0) {
    if (err_code == 0u) {
      if (close_retry(dst_fd) < 0)
        err_code = run_fs_code(errno);
    } else {
      close_quiet(dst_fd);
    }
  }
  if (src_fd >= 0) {
    if (err_code == 0u) {
      if (close_retry(src_fd) < 0)
        err_code = run_fs_code(errno);
    } else {
      close_quiet(src_fd);
    }
  }
  return finish_fs_unit(r, err_code);
}

const Value *run_cmd_fs_move(RunState *r, const Value *from_val, const Value *to_val) {
  char from_path[FS_PATH_MAX_BYTES + 1u];
  char to_path[FS_PATH_MAX_BYTES + 1u];
  uint32_t err_code = 0u;
  copy_fs_path(from_val, from_path, NULL);
  copy_fs_path(to_val, to_path, NULL);
  if (rename_retry(from_path, to_path) < 0)
    err_code = run_fs_code(errno);
  return finish_fs_unit(r, err_code);
}

const Value *run_cmd_fs_tempdir(RunState *r) {
  Machine *m = r->m;
  char tmpl[FS_PATH_MAX_BYTES + 1u];
  size_t tmpl_len = 0u;
  uint32_t err_code = 0u;
  const Value *coded;

  if (r->tempdir_count >= RUN_TEMPDIRS_MAX) {
    err_code = 11u;
  } else {
    const char *base = getenv("TMPDIR");
    size_t base_len;
    if (base == NULL || base[0] == '\0')
      base = "/tmp";
    base_len = strlen(base);
    while (base_len > 0u && base[base_len - 1u] == '/')
      base_len--;
    tmpl_len = base_len + 14u;
    if (tmpl_len > FS_PATH_MAX_BYTES) {
      err_code = 9u;
    } else {
      if (base_len > 0u)
        memcpy(tmpl, base, base_len);
      memcpy(tmpl + base_len, "/errand.XXXXXX", 15u);
      for (;;) {
        if (sh_mkdtemp(tmpl) != NULL)
          break;
        if (errno == EINTR) {
          memcpy(tmpl + base_len + 8u, "XXXXXX", 6u);
          continue;
        }
        err_code = run_fs_code(errno);
        break;
      }
      if (err_code == 0u) {
        struct stat st;
        if (lstat_retry(tmpl, &st) < 0) {
          err_code = run_fs_code(errno);
          rmdir_quiet(tmpl);
        } else {
          memcpy(fs_tempdirs[r->tempdir_count].path, tmpl, tmpl_len + 1u);
          fs_tempdirs[r->tempdir_count].dev = st.st_dev;
          fs_tempdirs[r->tempdir_count].ino = st.st_ino;
          r->tempdir_count++;
        }
      }
    }
  }

  run_count_command(r);
  run_grant(r);
  if (err_code != 0u) {
    coded = val_make(m, OP_INL, 0, 1, val_nat(m, err_code), NULL, NULL);
  } else {
    unsigned char *copy = arena_alloc(m->arena, tmpl_len + 1u);
    const Value *raw;
    const Value *path;
    if (copy == NULL) {
      diag_fail(m->diag, "OOM", r->entry_name, "the arena limit is reached");
      return NULL;
    }
    memcpy(copy, tmpl, tmpl_len);
    raw = val_bytes(m, copy, tmpl_len);
    path = raw == NULL ? NULL : val_make(m, OP_FS_PATH_OF, 0, 1, raw, NULL, NULL);
    coded = path == NULL ? NULL : val_make(m, OP_INR, 0, 1, path, NULL, NULL);
  }
  return coded == NULL ? NULL : run_decode(r, r->def_resp_fs_path, coded);
}

static int sweep_now_ns(uint64_t *out_ns) {
  struct timespec ts;
  while (sh_clock_gettime(CLOCK_MONOTONIC, &ts) < 0) {
    if (errno == EINTR)
      continue;
    return 0;
  }
  if (ts.tv_sec < 0) {
    *out_ns = 0ULL;
    return 1;
  }
  *out_ns = (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
  return 1;
}

static int sweep_past_deadline(uint64_t deadline_ns) {
  uint64_t now_ns = 0ULL;
  if (!sweep_now_ns(&now_ns))
    return 1;
  return now_ns >= deadline_ns;
}

void run_tempdirs_sweep(RunState *r) {
  uint64_t start_ns = 0ULL;
  uint64_t deadline_ns = 0ULL;
  int clock_ok;
  uint32_t idx;
  uint32_t stayed = 0u;

  if (r->tempdir_count == 0u)
    return;

  r->phase = RUN_SWEEP;
  clock_ok = sweep_now_ns(&start_ns);
  if (clock_ok) {
    uint64_t span = (uint64_t)RUN_SWEEP_WALL_MS * 1000000ULL;
    deadline_ns = start_ns > UINT64_MAX - span ? UINT64_MAX : start_ns + span;
  }

  for (idx = r->tempdir_count; idx > 0u; idx--) {
    const TempdirEntry *entry = &fs_tempdirs[idx - 1u];
    struct stat st;
    uint32_t depth = 0u;
    uint32_t passes = 1u;
    int failed = 0;
    int root_fd;
    DIR *root_dir;

    if (lstat_retry(entry->path, &st) < 0) {
      if (errno != ENOENT)
        stayed++;
      continue;
    }
    if (st.st_dev != entry->dev || st.st_ino != entry->ino || !S_ISDIR(st.st_mode))
      continue;

    if (!clock_ok || sweep_past_deadline(deadline_ns)) {
      stayed++;
      continue;
    }

    root_fd = openat_retry(AT_FDCWD, entry->path,
                           O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC, 0);
    if (root_fd < 0) {
      stayed++;
      continue;
    }
    root_dir = fdopendir_retry(root_fd);
    if (root_dir == NULL) {
      close_quiet(root_fd);
      stayed++;
      continue;
    }
    fs_sweep_stack[0].fd = root_fd;
    fs_sweep_stack[0].dir = root_dir;
    fs_sweep_stack[0].name[0] = '\0';
    depth = 1u;

    while (depth > 0u) {
      SweepLevel *cur = &fs_sweep_stack[depth - 1u];
      struct dirent *ent;

      if (sweep_past_deadline(deadline_ns)) {
        failed = 1;
        break;
      }

      errno = 0;
      ent = sh_readdir(cur->dir);
      if (ent == NULL) {
        int parent_fd;
        const char *rm_name;
        DIR *d;
        if (errno == EINTR)
          continue;
        if (errno != 0) {
          failed = 1;
          break;
        }
        parent_fd = depth > 1u ? fs_sweep_stack[depth - 2u].fd : AT_FDCWD;
        rm_name = depth > 1u ? cur->name : entry->path;
        d = cur->dir;
        cur->dir = NULL;
        cur->fd = -1;
        if (closedir_retry(d) < 0) {
          depth--;
          failed = 1;
          break;
        }
        if (unlinkat_retry(parent_fd, rm_name, AT_REMOVEDIR) == 0) {
          depth--;
          continue;
        }
        if (errno == ENOTEMPTY && passes < SWEEP_PASSES_MAX) {
          int rfd;
          DIR *rdir;
          passes++;
          rfd = openat_retry(parent_fd, rm_name,
                             O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC, 0);
          if (rfd < 0) {
            depth--;
            failed = 1;
            break;
          }
          rdir = fdopendir_retry(rfd);
          if (rdir == NULL) {
            close_quiet(rfd);
            depth--;
            failed = 1;
            break;
          }
          cur->fd = rfd;
          cur->dir = rdir;
          continue;
        }
        depth--;
        failed = 1;
        break;
      }

      if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0)
        continue;

      if (unlinkat_retry(cur->fd, ent->d_name, 0) == 0)
        continue;

      if (errno == EPERM || errno == EISDIR) {
        size_t nlen;
        int cfd;
        DIR *cdir;
        if (depth >= FS_TREE_DEPTH_MAX) {
          failed = 1;
          break;
        }
        nlen = strlen(ent->d_name);
        if (nlen >= SWEEP_NAME_MAX) {
          failed = 1;
          break;
        }
        cfd = openat_retry(cur->fd, ent->d_name,
                           O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC, 0);
        if (cfd < 0) {
          failed = 1;
          break;
        }
        cdir = fdopendir_retry(cfd);
        if (cdir == NULL) {
          close_quiet(cfd);
          failed = 1;
          break;
        }
        fs_sweep_stack[depth].fd = cfd;
        fs_sweep_stack[depth].dir = cdir;
        memcpy(fs_sweep_stack[depth].name, ent->d_name, nlen + 1u);
        depth++;
        continue;
      }

      failed = 1;
      break;
    }

    while (depth > 0u) {
      depth--;
      if (fs_sweep_stack[depth].dir != NULL) {
        closedir_quiet(fs_sweep_stack[depth].dir);
        fs_sweep_stack[depth].dir = NULL;
        fs_sweep_stack[depth].fd = -1;
      }
    }
    if (failed)
      stayed++;
  }

  r->tempdir_count = 0u;
  if (stayed > 0u) {
    fprintf(r->err, "langc: RUN_SWEEP: %s: %u tempdirs stay\n",
            r->entry_name, stayed);
  }
}
