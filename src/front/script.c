/* Slice S5 pure operations on Script carriers. See script.h. */
#include "front/script.h"

#include <stdio.h>
#include <string.h>

#include <bearssl_pem.h>

int script_fs_path_valid(const unsigned char *bytes, size_t len) {
  if (len == 0u || len > FS_PATH_MAX_BYTES)
    return 0;
  return memchr(bytes, 0, len) == NULL;
}

int script_fs_path_join(const unsigned char *a, size_t alen,
                        const unsigned char *b, size_t blen,
                        unsigned char out[FS_PATH_MAX_BYTES], size_t *out_len) {
  int need_sep;
  size_t total;
  if (blen > 0u && b[0] == '/') {
    if (blen > FS_PATH_MAX_BYTES)
      return 0;
    memcpy(out, b, blen);
    *out_len = blen;
    return 1;
  }
  need_sep = (alen > 0u && a[alen - 1u] != '/') ? 1 : 0;
  if (alen > FS_PATH_MAX_BYTES || blen > FS_PATH_MAX_BYTES)
    return 0;
  total = alen + (size_t)need_sep + blen;
  if (total > FS_PATH_MAX_BYTES)
    return 0;
  if (alen > 0u)
    memcpy(out, a, alen);
  if (need_sep)
    out[alen] = '/';
  if (blen > 0u)
    memcpy(out + alen + (size_t)need_sep, b, blen);
  *out_len = total;
  return 1;
}

size_t script_fs_path_parent(const unsigned char *p, size_t len,
                             unsigned char out[FS_PATH_MAX_BYTES]) {
  size_t end = len;
  while (end > 0u && p[end - 1u] == '/')
    end--;
  if (end == 0u) {
    out[0] = '/';
    return 1u;
  }
  while (end > 0u && p[end - 1u] != '/')
    end--;
  if (end == 0u) {
    out[0] = '.';
    return 1u;
  }
  while (end > 0u && p[end - 1u] == '/')
    end--;
  if (end == 0u) {
    out[0] = '/';
    return 1u;
  }
  if (end > FS_PATH_MAX_BYTES)
    end = FS_PATH_MAX_BYTES;
  memcpy(out, p, end);
  return end;
}

void script_fs_path_name(const unsigned char *p, size_t len,
                         size_t *out_off, size_t *out_len) {
  size_t end = len;
  size_t start;
  while (end > 0u && p[end - 1u] == '/')
    end--;
  if (end == 0u) {
    *out_off = 0u;
    *out_len = 0u;
    return;
  }
  start = end;
  while (start > 0u && p[start - 1u] != '/')
    start--;
  *out_off = start;
  *out_len = end - start;
}

void script_fs_path_ext(const unsigned char *p, size_t len,
                        size_t *out_off, size_t *out_len) {
  size_t name_off = 0u;
  size_t name_len = 0u;
  size_t lead = 0u;
  size_t i;
  script_fs_path_name(p, len, &name_off, &name_len);
  while (lead < name_len && p[name_off + lead] == '.')
    lead++;
  for (i = name_len; i > lead; i--) {
    if (p[name_off + i - 1u] == '.') {
      *out_off = name_off + i - 1u;
      *out_len = name_len - (i - 1u);
      return;
    }
  }
  *out_off = 0u;
  *out_len = 0u;
}

int script_fs_glob_match(const unsigned char *pat, size_t plen,
                         const unsigned char *name, size_t nlen) {
  size_t pi = 0u;
  size_t ni = 0u;
  int have_star = 0;
  size_t star_pi = 0u;
  size_t star_ni = 0u;

  if (nlen > 0u && name[0] == '.' && (plen == 0u || pat[0] != '.'))
    return 0;

  while (ni < nlen) {
    if (pi < plen && pat[pi] == '*') {
      while (pi + 1u < plen && pat[pi + 1u] == '*')
        pi++;
      have_star = 1;
      star_pi = pi;
      star_ni = ni;
      pi++;
      continue;
    }
    if (pi < plen && pat[pi] == '?') {
      pi++;
      ni++;
      continue;
    }
    if (pi < plen && pat[pi] == '[') {
      size_t j = pi + 1u;
      int neg = 0;
      size_t class_start;
      if (j < plen && pat[j] == '!') {
        neg = 1;
        j++;
      }
      class_start = j;
      if (j < plen && pat[j] == ']')
        j++;
      while (j < plen && pat[j] != ']')
        j++;
      if (j < plen) {
        unsigned char ch = name[ni];
        int hit = 0;
        size_t k = class_start;
        while (k < j) {
          unsigned char lo = pat[k];
          if (k + 2u < j && pat[k + 1u] == '-') {
            unsigned char hi = pat[k + 2u];
            if (lo <= ch && ch <= hi)
              hit = 1;
            k += 3u;
          } else {
            if (ch == lo)
              hit = 1;
            k += 1u;
          }
        }
        if (neg ? !hit : hit) {
          pi = j + 1u;
          ni++;
          continue;
        }
      } else if (name[ni] == '[') {
        pi++;
        ni++;
        continue;
      }
    } else if (pi < plen && pat[pi] == name[ni]) {
      pi++;
      ni++;
      continue;
    }
    if (have_star) {
      star_ni++;
      ni = star_ni;
      pi = star_pi + 1u;
      continue;
    }
    return 0;
  }
  while (pi < plen && pat[pi] == '*')
    pi++;
  return pi == plen;
}

static void write_u64le(unsigned char *dst, uint64_t v) {
  unsigned i;
  for (i = 0u; i < 8u; i++) {
    dst[i] = (unsigned char)(v & 0xffULL);
    v >>= 8;
  }
}

static uint64_t read_u64le(const unsigned char *src) {
  uint64_t v = 0u;
  unsigned i;
  for (i = 0u; i < 8u; i++)
    v |= (uint64_t)src[i] << (i * 8u);
  return v;
}

void script_fs_stat_encode(unsigned char out[FS_STAT_BYTES],
                           uint64_t kind, uint64_t size,
                           uint64_t modified, uint64_t mode) {
  write_u64le(out + 0u, kind);
  write_u64le(out + 8u, size);
  write_u64le(out + 16u, modified);
  write_u64le(out + 24u, mode);
}

uint64_t script_fs_stat_field(const unsigned char bytes[FS_STAT_BYTES], unsigned idx) {
  if (idx > 3u)
    return 0u;
  return read_u64le(bytes + (size_t)idx * 8u);
}

static int is_leap_year(int y) {
  return (y % 4 == 0) && (y % 100 != 0 || y % 400 == 0);
}

static int days_in_month(int y, int m) {
  static const int DAYS[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (m < 1 || m > 12)
    return 0;
  if (m == 2 && is_leap_year(y))
    return 29;
  return DAYS[m - 1];
}

/* Proleptic Gregorian civil date from DAYS since 0001-01-01 (day 0). */
static void civil_from_days(uint64_t days, unsigned *year, unsigned *month, unsigned *day) {
  uint64_t z = days + 306ULL;
  uint64_t era = z / 146097ULL;
  uint64_t doe = z - era * 146097ULL;
  uint64_t yoe = (doe - doe / 1460ULL + doe / 36524ULL - doe / 146096ULL) / 365ULL;
  uint64_t y = yoe + era * 400ULL;
  uint64_t doy = doe - (365ULL * yoe + yoe / 4ULL - yoe / 100ULL);
  uint64_t mp = (5ULL * doy + 2ULL) / 153ULL;
  uint64_t d = doy - (153ULL * mp + 2ULL) / 5ULL + 1ULL;
  uint64_t m = mp < 10ULL ? mp + 3ULL : mp - 9ULL;
  if (m <= 2ULL)
    y += 1ULL;
  *year = (unsigned)y;
  *month = (unsigned)m;
  *day = (unsigned)d;
}

/* Signed days since 0001-01-01 (day 0) for any 4-digit year Y >= 0. */
static int64_t days_from_civil(int y, int m, int d) {
  uint64_t y400 = (uint64_t)(y + 400) - (m <= 2 ? 1ULL : 0ULL);
  uint64_t era = y400 / 400ULL;
  uint64_t yoe = y400 - era * 400ULL;
  uint64_t mp = (uint64_t)(m > 2 ? m - 3 : m + 9);
  uint64_t doy = (153ULL * mp + 2ULL) / 5ULL + (uint64_t)d - 1ULL;
  uint64_t doe = 365ULL * yoe + yoe / 4ULL - yoe / 100ULL + doy;
  return (int64_t)(era * 146097ULL + doe) - 146097LL - 306LL;
}

size_t script_format_iso8601(uint64_t micros, char out[ISO8601_FMT_MAX]) {
  uint64_t total_secs;
  unsigned frac;
  uint64_t days;
  unsigned rem;
  unsigned year;
  unsigned month;
  unsigned day;
  unsigned hour;
  unsigned minute;
  unsigned second;
  int n;
  if (micros > UTC_TIME_MAX_MICROS)
    micros = UTC_TIME_MAX_MICROS;
  total_secs = micros / 1000000ULL;
  frac = (unsigned)(micros % 1000000ULL);
  days = total_secs / 86400ULL;
  rem = (unsigned)(total_secs % 86400ULL);
  civil_from_days(days, &year, &month, &day);
  hour = rem / 3600u;
  minute = (rem % 3600u) / 60u;
  second = rem % 60u;
  if (frac == 0u)
    n = snprintf(out, ISO8601_FMT_MAX, "%04u-%02u-%02uT%02u:%02u:%02uZ",
                 year, month, day, hour, minute, second);
  else
    n = snprintf(out, ISO8601_FMT_MAX, "%04u-%02u-%02uT%02u:%02u:%02u.%06uZ",
                 year, month, day, hour, minute, second, frac);
  return n > 0 ? (size_t)n : 0u;
}

static int parse_digits(const unsigned char *p, size_t count, int *out) {
  int val = 0;
  size_t i;
  for (i = 0; i < count; i++) {
    if (p[i] < '0' || p[i] > '9')
      return 0;
    val = val * 10 + (int)(p[i] - '0');
  }
  *out = val;
  return 1;
}

uint32_t script_parse_iso8601(const unsigned char *bytes, size_t len, uint64_t *out_micros) {
  int year = 0;
  int month = 0;
  int day = 0;
  int hour = 0;
  int minute = 0;
  int second = 0;
  uint32_t frac = 0u;
  int off_sign = 0;
  int off_hour = 0;
  int off_min = 0;
  size_t pos;
  int64_t days;
  int64_t local_secs;
  int64_t off_secs;
  int64_t utc_secs;

  if (len < 20u)
    return ISO8601_BAD_SYNTAX;
  if (!parse_digits(bytes, 4u, &year) || bytes[4] != '-' ||
      !parse_digits(bytes + 5, 2u, &month) || bytes[7] != '-' ||
      !parse_digits(bytes + 8, 2u, &day) || bytes[10] != 'T' ||
      !parse_digits(bytes + 11, 2u, &hour) || bytes[13] != ':' ||
      !parse_digits(bytes + 14, 2u, &minute) || bytes[16] != ':' ||
      !parse_digits(bytes + 17, 2u, &second))
    return ISO8601_BAD_SYNTAX;

  pos = 19u;
  if (pos < len && bytes[pos] == '.') {
    size_t digits = 0u;
    pos++;
    while (pos < len && bytes[pos] >= '0' && bytes[pos] <= '9') {
      if (digits >= 6u)
        return ISO8601_BAD_SYNTAX;
      frac = frac * 10u + (uint32_t)(bytes[pos] - '0');
      digits++;
      pos++;
    }
    if (digits == 0u)
      return ISO8601_BAD_SYNTAX;
    while (digits < 6u) {
      frac *= 10u;
      digits++;
    }
  }

  if (pos >= len)
    return ISO8601_BAD_SYNTAX;
  if (bytes[pos] == 'Z') {
    if (pos + 1u != len)
      return ISO8601_BAD_SYNTAX;
  } else if (bytes[pos] == '+' || bytes[pos] == '-') {
    off_sign = bytes[pos] == '+' ? 1 : -1;
    if (pos + 6u != len ||
        !parse_digits(bytes + pos + 1u, 2u, &off_hour) ||
        bytes[pos + 3u] != ':' ||
        !parse_digits(bytes + pos + 4u, 2u, &off_min))
      return ISO8601_BAD_SYNTAX;
  } else {
    return ISO8601_BAD_SYNTAX;
  }

  if (month < 1 || month > 12 ||
      day < 1 || day > days_in_month(year, month) ||
      hour > 23 || minute > 59 || second > 59 ||
      off_hour > 23 || off_min > 59)
    return ISO8601_BAD_FIELD;

  days = days_from_civil(year, month, day);
  local_secs = days * 86400LL + (int64_t)hour * 3600LL + (int64_t)minute * 60LL + (int64_t)second;
  off_secs = (int64_t)off_sign * ((int64_t)off_hour * 3600LL + (int64_t)off_min * 60LL);
  utc_secs = local_secs - off_secs;
  if (utc_secs < 0 || utc_secs > 315537897599LL)
    return ISO8601_OUT_OF_RANGE;

  *out_micros = (uint64_t)utc_secs * 1000000ULL + (uint64_t)frac;
  return ISO8601_OK;
}

static void write_u32le(unsigned char *dst, uint32_t v) {
  dst[0] = (unsigned char)(v & 0xffu);
  dst[1] = (unsigned char)((v >> 8) & 0xffu);
  dst[2] = (unsigned char)((v >> 16) & 0xffu);
  dst[3] = (unsigned char)((v >> 24) & 0xffu);
}

static uint32_t read_u32le(const unsigned char *src) {
  return (uint32_t)src[0] |
         ((uint32_t)src[1] << 8) |
         ((uint32_t)src[2] << 16) |
         ((uint32_t)src[3] << 24);
}

static int cmd_bytes_cmp(const unsigned char *a, size_t alen,
                         const unsigned char *b, size_t blen) {
  size_t m = alen < blen ? alen : blen;
  int c = m == 0u ? 0 : memcmp(a, b, m);
  if (c != 0)
    return c < 0 ? -1 : 1;
  if (alen < blen)
    return -1;
  if (alen > blen)
    return 1;
  return 0;
}

static int cmd_has_byte(const unsigned char *p, size_t len, int ch) {
  return len > 0u && memchr(p, ch, len) != NULL;
}

static int cmd_read_str(const unsigned char *bytes, size_t len, size_t *pos,
                        ScriptBytes *out) {
  uint32_t slen;
  if (*pos > len || len - *pos < 4u)
    return 0;
  slen = read_u32le(bytes + *pos);
  *pos += 4u;
  if (len - *pos < (size_t)slen)
    return 0;
  out->ptr = slen == 0u ? NULL : bytes + *pos;
  out->len = (size_t)slen;
  *pos += (size_t)slen;
  return 1;
}

int script_cmd_spec_next_env(const unsigned char *bytes, size_t len, size_t *pos,
                             ScriptBytes *name, ScriptBytes *val) {
  if (bytes == NULL || pos == NULL || name == NULL || val == NULL)
    return 0;
  return cmd_read_str(bytes, len, pos, name) && cmd_read_str(bytes, len, pos, val);
}

int script_cmd_spec_next_arg(const unsigned char *bytes, size_t len, size_t *pos,
                             ScriptBytes *arg) {
  if (bytes == NULL || pos == NULL || arg == NULL)
    return 0;
  return cmd_read_str(bytes, len, pos, arg);
}

int script_cmd_spec_parse(const unsigned char *bytes, size_t len,
                          ScriptCmdSpecView *out) {
  ScriptCmdSpecView v;
  size_t pos = 0u;
  uint32_t i;
  ScriptBytes prev_name;

  if (len == 0u || len > CMD_SPEC_MAX_BYTES || bytes == NULL)
    return 0;
  if (len < 34u)
    return 0;

  memset(&v, 0, sizeof v);
  v.timeout_nanos = read_u64le(bytes + 0u);
  v.stdout_cap = read_u64le(bytes + 8u);
  v.stderr_cap = read_u64le(bytes + 16u);
  if (v.timeout_nanos == 0ULL)
    return 0;

  v.cwd_flag = bytes[24u];
  pos = 25u;
  if (v.cwd_flag == 1u) {
    if (!cmd_read_str(bytes, len, &pos, &v.cwd))
      return 0;
    if (!script_fs_path_valid(v.cwd.ptr, v.cwd.len))
      return 0;
  } else if (v.cwd_flag != 0u) {
    return 0;
  }

  if (len - pos < 5u)
    return 0;
  v.env_mode = bytes[pos];
  if (v.env_mode > 1u)
    return 0;
  pos += 1u;

  v.env_count = read_u32le(bytes + pos);
  pos += 4u;
  v.env_off = pos;
  if (v.env_count > (len - pos) / 8u)
    return 0;

  prev_name.ptr = NULL;
  prev_name.len = 0u;
  for (i = 0u; i < v.env_count; i++) {
    ScriptBytes nm;
    ScriptBytes vl;
    if (!cmd_read_str(bytes, len, &pos, &nm) || !cmd_read_str(bytes, len, &pos, &vl))
      return 0;
    if (nm.len == 0u || cmd_has_byte(nm.ptr, nm.len, 0) || cmd_has_byte(nm.ptr, nm.len, '='))
      return 0;
    if (cmd_has_byte(vl.ptr, vl.len, 0))
      return 0;
    if (i > 0u && cmd_bytes_cmp(prev_name.ptr, prev_name.len, nm.ptr, nm.len) >= 0)
      return 0;
    prev_name = nm;
  }

  if (len - pos < 4u)
    return 0;
  v.argc = read_u32le(bytes + pos);
  pos += 4u;
  v.argv_off = pos;
  if (v.argc == 0u || v.argc > (len - pos) / 4u)
    return 0;

  for (i = 0u; i < v.argc; i++) {
    ScriptBytes arg;
    if (!cmd_read_str(bytes, len, &pos, &arg))
      return 0;
    if (i == 0u && arg.len == 0u)
      return 0;
    if (cmd_has_byte(arg.ptr, arg.len, 0))
      return 0;
  }

  if (pos != len)
    return 0;

  if (out != NULL)
    *out = v;
  return 1;
}

int script_cmd_spec_valid(const unsigned char *bytes, size_t len) {
  return script_cmd_spec_parse(bytes, len, NULL);
}

int script_cmd_spec_make(const ScriptBytes *argv, size_t argc,
                         uint64_t timeout_nanos, uint64_t stdout_cap, uint64_t stderr_cap,
                         unsigned char *out, size_t out_cap, size_t *out_len) {
  size_t total = 34u;
  size_t i;
  size_t pos;

  if (argc == 0u || argv == NULL || timeout_nanos == 0ULL)
    return 0;
  if (argv[0].len == 0u)
    return 0;

  for (i = 0u; i < argc; i++) {
    if (argv[i].len > CMD_SPEC_MAX_BYTES)
      return 0;
    if (4u + argv[i].len > CMD_SPEC_MAX_BYTES - total)
      return 0;
    total += 4u + argv[i].len;
  }
  for (i = 0u; i < argc; i++) {
    if (argv[i].len > 0u && argv[i].ptr == NULL)
      return 0;
    if (cmd_has_byte(argv[i].ptr, argv[i].len, 0))
      return 0;
  }

  if (out_len != NULL)
    *out_len = total;
  if (out == NULL)
    return 1;
  if (total > out_cap)
    return 0;

  write_u64le(out + 0u, timeout_nanos);
  write_u64le(out + 8u, stdout_cap);
  write_u64le(out + 16u, stderr_cap);
  out[24u] = 0u;
  out[25u] = 0u;
  write_u32le(out + 26u, 0u);
  write_u32le(out + 30u, (uint32_t)argc);
  pos = 34u;
  for (i = 0u; i < argc; i++) {
    write_u32le(out + pos, (uint32_t)argv[i].len);
    pos += 4u;
    if (argv[i].len > 0u) {
      memcpy(out + pos, argv[i].ptr, argv[i].len);
      pos += argv[i].len;
    }
  }
  return 1;
}

int script_cmd_spec_with_cwd(const unsigned char *spec, size_t spec_len,
                             const unsigned char *cwd, size_t cwd_len,
                             unsigned char *out, size_t out_cap, size_t *out_len) {
  ScriptCmdSpecView v;
  size_t tail_off;
  size_t tail_len;
  size_t total;

  if (!script_cmd_spec_parse(spec, spec_len, &v))
    return 0;
  if (cwd == NULL || !script_fs_path_valid(cwd, cwd_len))
    return 0;

  tail_off = v.cwd_flag == 1u ? 29u + v.cwd.len : 25u;
  tail_len = spec_len - tail_off;
  if (cwd_len > CMD_SPEC_MAX_BYTES - 29u || tail_len > CMD_SPEC_MAX_BYTES - (29u + cwd_len))
    return 0;
  total = 29u + cwd_len + tail_len;

  if (out_len != NULL)
    *out_len = total;
  if (out == NULL)
    return 1;
  if (total > out_cap)
    return 0;

  memcpy(out, spec, 24u);
  out[24u] = 1u;
  write_u32le(out + 25u, (uint32_t)cwd_len);
  memcpy(out + 29u, cwd, cwd_len);
  if (tail_len > 0u)
    memcpy(out + 29u + cwd_len, spec + tail_off, tail_len);
  return 1;
}

int script_cmd_spec_with_env(const unsigned char *spec, size_t spec_len,
                             const unsigned char *name, size_t name_len,
                             const unsigned char *val, size_t val_len,
                             unsigned char *out, size_t out_cap, size_t *out_len) {
  ScriptCmdSpecView v;
  size_t pos;
  size_t insert_off;
  size_t after_off;
  size_t pair_bytes;
  size_t suffix_len;
  size_t total;
  uint32_t i;
  int found = 0;

  if (!script_cmd_spec_parse(spec, spec_len, &v))
    return 0;
  if (name_len == 0u || name_len > CMD_SPEC_MAX_BYTES || name == NULL)
    return 0;
  if (val_len > CMD_SPEC_MAX_BYTES || (val_len > 0u && val == NULL))
    return 0;
  if (cmd_has_byte(name, name_len, 0) || cmd_has_byte(name, name_len, '='))
    return 0;
  if (cmd_has_byte(val, val_len, 0))
    return 0;

  pos = v.env_off;
  insert_off = v.env_off;
  after_off = v.env_off;
  for (i = 0u; i < v.env_count; i++) {
    size_t pair_start = pos;
    ScriptBytes en;
    ScriptBytes ev;
    int cmp;
    if (!script_cmd_spec_next_env(spec, spec_len, &pos, &en, &ev))
      return 0;
    cmp = cmd_bytes_cmp(en.ptr, en.len, name, name_len);
    if (cmp < 0) {
      insert_off = pos;
      after_off = pos;
    } else if (cmp == 0) {
      insert_off = pair_start;
      after_off = pos;
      found = 1;
      break;
    } else {
      insert_off = pair_start;
      after_off = pair_start;
      break;
    }
  }

  pair_bytes = 8u + name_len + val_len;
  suffix_len = spec_len - after_off;
  if (pair_bytes > CMD_SPEC_MAX_BYTES || insert_off + suffix_len > CMD_SPEC_MAX_BYTES - pair_bytes)
    return 0;
  total = insert_off + pair_bytes + suffix_len;

  if (out_len != NULL)
    *out_len = total;
  if (out == NULL)
    return 1;
  if (total > out_cap)
    return 0;

  memcpy(out, spec, insert_off);
  write_u32le(out + (v.env_off - 4u), found ? v.env_count : v.env_count + 1u);
  pos = insert_off;
  write_u32le(out + pos, (uint32_t)name_len);
  pos += 4u;
  memcpy(out + pos, name, name_len);
  pos += name_len;
  write_u32le(out + pos, (uint32_t)val_len);
  pos += 4u;
  if (val_len > 0u) {
    memcpy(out + pos, val, val_len);
    pos += val_len;
  }
  if (suffix_len > 0u)
    memcpy(out + pos, spec + after_off, suffix_len);
  return 1;
}

int script_cmd_spec_clear_env(const unsigned char *spec, size_t spec_len,
                              unsigned char *out, size_t out_cap, size_t *out_len) {
  ScriptCmdSpecView v;
  if (!script_cmd_spec_parse(spec, spec_len, &v))
    return 0;
  if (out_len != NULL)
    *out_len = spec_len;
  if (out == NULL)
    return 1;
  if (spec_len > out_cap)
    return 0;
  memcpy(out, spec, spec_len);
  out[v.env_off - 5u] = 1u;
  return 1;
}

static void write_u16le(unsigned char *dst, uint16_t v) {
  dst[0] = (unsigned char)(v & 0xffu);
  dst[1] = (unsigned char)((v >> 8) & 0xffu);
}

static uint16_t read_u16le(const unsigned char *src) {
  return (uint16_t)((uint16_t)src[0] | ((uint16_t)src[1] << 8));
}

static unsigned char ascii_lower(unsigned char c) {
  return (c >= 'A' && c <= 'Z') ? (unsigned char)(c + ('a' - 'A')) : c;
}

static int http_is_lower_host_char(unsigned char c) {
  return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
         c == '-' || c == '.' || c == '_';
}

/* R-U8-1 (a): 1 to 253 bytes of a-z 0-9 - . _, no empty label. */
static int http_host_valid(const unsigned char *p, size_t len, int fold_case) {
  size_t i;
  if (len == 0u || len > HTTP_HOST_MAX_BYTES || p == NULL)
    return 0;
  for (i = 0u; i < len; i++) {
    unsigned char c = fold_case ? ascii_lower(p[i]) : p[i];
    if (!http_is_lower_host_char(c))
      return 0;
    if (c == '.') {
      if (i == 0u || i + 1u == len || p[i - 1u] == '.')
        return 0;
    }
  }
  return 1;
}

/* R-U8-2 (a): starts with '/', each byte 0x21..0x7E and not '#'. */
static int http_target_valid(const unsigned char *p, size_t len) {
  size_t i;
  if (len == 0u || p == NULL || p[0] != '/')
    return 0;
  for (i = 0u; i < len; i++) {
    unsigned char c = p[i];
    if (c < 0x21u || c > 0x7Eu || c == '#')
      return 0;
  }
  return 1;
}

/* Design 1.2: 1 to 16 upper-case ASCII letters, not CONNECT. */
static int http_method_valid(const unsigned char *p, size_t len) {
  size_t i;
  if (len == 0u || len > HTTP_METHOD_MAX_BYTES || p == NULL)
    return 0;
  for (i = 0u; i < len; i++) {
    if (p[i] < 'A' || p[i] > 'Z')
      return 0;
  }
  if (len == 7u && memcmp(p, "CONNECT", 7u) == 0)
    return 0;
  return 1;
}

/* RFC 9110 tchar (lower-case letters only). */
static int http_is_lower_tchar(unsigned char c) {
  if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))
    return 1;
  switch (c) {
  case '!': case '#': case '$': case '%': case '&': case '\'': case '*':
  case '+': case '-': case '.': case '^': case '_': case '`': case '|':
  case '~':
    return 1;
  default:
    return 0;
  }
}

static int http_is_tchar(unsigned char c) {
  return http_is_lower_tchar(ascii_lower(c));
}

static int http_eq_lower_lit(const unsigned char *p, size_t len,
                             const char *lit, size_t lit_len) {
  size_t i;
  if (len != lit_len)
    return 0;
  for (i = 0u; i < len; i++) {
    if (ascii_lower(p[i]) != (unsigned char)lit[i])
      return 0;
  }
  return 1;
}

static int http_header_is_owned(const unsigned char *p, size_t len) {
  return http_eq_lower_lit(p, len, "host", 4u) ||
         http_eq_lower_lit(p, len, "content-length", 14u) ||
         http_eq_lower_lit(p, len, "transfer-encoding", 17u) ||
         http_eq_lower_lit(p, len, "connection", 10u);
}

static int http_req_header_name_valid(const unsigned char *p, size_t len, int fold_case) {
  size_t i;
  if (len == 0u || p == NULL)
    return 0;
  for (i = 0u; i < len; i++) {
    unsigned char c = fold_case ? ascii_lower(p[i]) : p[i];
    if (!http_is_lower_tchar(c))
      return 0;
  }
  return !http_header_is_owned(p, len);
}

static int http_req_header_val_valid(const unsigned char *p, size_t len) {
  size_t i;
  if (len > 0u && p == NULL)
    return 0;
  for (i = 0u; i < len; i++) {
    unsigned char c = p[i];
    if (c == 0u || c == '\r' || c == '\n')
      return 0;
  }
  return 1;
}

int script_http_req_next_header(const unsigned char *bytes, size_t len, size_t *pos,
                                ScriptBytes *name, ScriptBytes *val) {
  if (bytes == NULL || pos == NULL || name == NULL || val == NULL)
    return 0;
  return cmd_read_str(bytes, len, pos, name) && cmd_read_str(bytes, len, pos, val);
}

int script_http_req_parse(const unsigned char *bytes, size_t len,
                          ScriptHttpReqView *out) {
  ScriptHttpReqView v;
  size_t pos;
  uint32_t i;

  if (len < 38u || len > HTTP_REQ_MAX_BYTES || bytes == NULL)
    return 0;

  memset(&v, 0, sizeof v);
  v.timeout_nanos = read_u64le(bytes + 0u);
  v.response_cap = read_u64le(bytes + 8u);
  if (v.timeout_nanos == 0ULL)
    return 0;
  v.scheme = bytes[16u];
  if (v.scheme > 1u)
    return 0;
  v.port = read_u16le(bytes + 17u);
  pos = 19u;

  if (!cmd_read_str(bytes, len, &pos, &v.host) || !http_host_valid(v.host.ptr, v.host.len, 0))
    return 0;
  if (!cmd_read_str(bytes, len, &pos, &v.target) || !http_target_valid(v.target.ptr, v.target.len))
    return 0;
  if (!cmd_read_str(bytes, len, &pos, &v.method) || !http_method_valid(v.method.ptr, v.method.len))
    return 0;

  if (len - pos < 4u)
    return 0;
  v.header_count = read_u32le(bytes + pos);
  pos += 4u;
  v.headers_off = pos;
  if (v.header_count > (len - pos) / 8u)
    return 0;

  for (i = 0u; i < v.header_count; i++) {
    ScriptBytes nm;
    ScriptBytes vl;
    if (!cmd_read_str(bytes, len, &pos, &nm) || !cmd_read_str(bytes, len, &pos, &vl))
      return 0;
    if (!http_req_header_name_valid(nm.ptr, nm.len, 0))
      return 0;
    if (!http_req_header_val_valid(vl.ptr, vl.len))
      return 0;
  }

  if (pos != len)
    return 0;

  if (out != NULL)
    *out = v;
  return 1;
}

int script_http_req_valid(const unsigned char *bytes, size_t len) {
  return script_http_req_parse(bytes, len, NULL);
}

int script_http_req_make(const unsigned char *method, size_t method_len,
                         const unsigned char *url, size_t url_len,
                         uint64_t timeout_nanos, uint64_t response_cap,
                         unsigned char *out, size_t out_cap, size_t *out_len) {
  uint8_t scheme;
  uint16_t port;
  size_t pos;
  size_t auth_end;
  size_t colon;
  const unsigned char *host_ptr;
  size_t host_len;
  int prepend_slash = 0;
  const unsigned char *rest_ptr = NULL;
  size_t rest_len = 0u;
  size_t target_len;
  size_t total;
  size_t i;

  if (timeout_nanos == 0ULL)
    return 0;
  if (!http_method_valid(method, method_len))
    return 0;
  if (url == NULL || url_len == 0u || url_len > HTTP_URL_MAX_BYTES)
    return 0;

  if (url_len >= 7u && memcmp(url, "http://", 7u) == 0) {
    scheme = 0u;
    port = 80u;
    pos = 7u;
  } else if (url_len >= 8u && memcmp(url, "https://", 8u) == 0) {
    scheme = 1u;
    port = 443u;
    pos = 8u;
  } else {
    return 0;
  }

  auth_end = pos;
  colon = url_len;
  while (auth_end < url_len && url[auth_end] != '/' &&
         url[auth_end] != '?' && url[auth_end] != '#') {
    unsigned char c = url[auth_end];
    if (c == '@' || c == '[' || c == ']')
      return 0;
    if (c == ':' && colon == url_len)
      colon = auth_end;
    auth_end++;
  }

  host_ptr = url + pos;
  if (colon < url_len) {
    size_t port_start = colon + 1u;
    size_t port_len = auth_end - port_start;
    uint32_t pval = 0u;
    host_len = colon - pos;
    if (port_len == 0u || port_len > 5u)
      return 0;
    for (i = 0u; i < port_len; i++) {
      unsigned char c = url[port_start + i];
      if (c < '0' || c > '9')
        return 0;
      pval = pval * 10u + (uint32_t)(c - '0');
    }
    if (pval > 65535u)
      return 0;
    port = (uint16_t)pval;
  } else {
    host_len = auth_end - pos;
  }

  if (!http_host_valid(host_ptr, host_len, 1))
    return 0;

  if (auth_end == url_len) {
    prepend_slash = 1;
  } else if (url[auth_end] == '/') {
    rest_ptr = url + auth_end;
    rest_len = url_len - auth_end;
    if (!http_target_valid(rest_ptr, rest_len))
      return 0;
  } else if (url[auth_end] == '?') {
    prepend_slash = 1;
    rest_ptr = url + auth_end;
    rest_len = url_len - auth_end;
    for (i = 0u; i < rest_len; i++) {
      unsigned char c = rest_ptr[i];
      if (c < 0x21u || c > 0x7Eu || c == '#')
        return 0;
    }
  } else {
    return 0;
  }

  target_len = (prepend_slash ? 1u : 0u) + rest_len;
  total = 19u + 4u + host_len + 4u + target_len + 4u + method_len + 4u;
  if (total > HTTP_REQ_MAX_BYTES)
    return 0;

  if (out_len != NULL)
    *out_len = total;
  if (out == NULL)
    return 1;
  if (total > out_cap)
    return 0;

  write_u64le(out + 0u, timeout_nanos);
  write_u64le(out + 8u, response_cap);
  out[16u] = scheme;
  write_u16le(out + 17u, port);
  pos = 19u;

  write_u32le(out + pos, (uint32_t)host_len);
  pos += 4u;
  for (i = 0u; i < host_len; i++)
    out[pos + i] = ascii_lower(host_ptr[i]);
  pos += host_len;

  write_u32le(out + pos, (uint32_t)target_len);
  pos += 4u;
  if (prepend_slash)
    out[pos++] = '/';
  if (rest_len > 0u) {
    memcpy(out + pos, rest_ptr, rest_len);
    pos += rest_len;
  }

  write_u32le(out + pos, (uint32_t)method_len);
  pos += 4u;
  memcpy(out + pos, method, method_len);
  pos += method_len;

  write_u32le(out + pos, 0u);
  return 1;
}

int script_http_req_with_header(const unsigned char *req, size_t req_len,
                                const unsigned char *name, size_t name_len,
                                const unsigned char *val, size_t val_len,
                                unsigned char *out, size_t out_cap, size_t *out_len) {
  ScriptHttpReqView v;
  size_t pair_bytes;
  size_t total;
  size_t pos;
  size_t i;

  if (!script_http_req_parse(req, req_len, &v))
    return 0;
  if (!http_req_header_name_valid(name, name_len, 1))
    return 0;
  if (!http_req_header_val_valid(val, val_len))
    return 0;
  if (name_len > HTTP_REQ_MAX_BYTES || val_len > HTTP_REQ_MAX_BYTES)
    return 0;
  pair_bytes = 8u + name_len + val_len;
  if (pair_bytes > HTTP_REQ_MAX_BYTES || req_len > HTTP_REQ_MAX_BYTES - pair_bytes)
    return 0;
  total = req_len + pair_bytes;

  if (out_len != NULL)
    *out_len = total;
  if (out == NULL)
    return 1;
  if (total > out_cap)
    return 0;

  memcpy(out, req, req_len);
  write_u32le(out + (v.headers_off - 4u), v.header_count + 1u);
  pos = req_len;
  write_u32le(out + pos, (uint32_t)name_len);
  pos += 4u;
  for (i = 0u; i < name_len; i++)
    out[pos + i] = ascii_lower(name[i]);
  pos += name_len;
  write_u32le(out + pos, (uint32_t)val_len);
  pos += 4u;
  if (val_len > 0u)
    memcpy(out + pos, val, val_len);
  return 1;
}

static int http_resp_field_char_valid(unsigned char c) {
  return c == '\t' || (c >= 0x20u && c != 0x7Fu);
}

int script_http_resp_parse(const unsigned char *bytes, size_t len,
                           ScriptHttpRespView *out) {
  ScriptHttpRespView v;
  size_t pos;
  size_t line_end;
  uint16_t status;

  if (bytes == NULL || len < 16u)
    return 0;

  if (memcmp(bytes, "HTTP/1.", 7u) != 0)
    return 0;
  if (bytes[7u] != '0' && bytes[7u] != '1')
    return 0;
  if (bytes[8u] != ' ')
    return 0;
  if (bytes[9u] < '1' || bytes[9u] > '5' ||
      bytes[10u] < '0' || bytes[10u] > '9' ||
      bytes[11u] < '0' || bytes[11u] > '9')
    return 0;
  status = (uint16_t)((bytes[9u] - '0') * 100u +
                      (bytes[10u] - '0') * 10u +
                      (bytes[11u] - '0'));

  pos = 12u;
  if (bytes[pos] == ' ') {
    pos++;
    while (pos < len && bytes[pos] != '\r') {
      if (!http_resp_field_char_valid(bytes[pos]))
        return 0;
      pos++;
    }
  }
  if (pos + 2u > len || bytes[pos] != '\r' || bytes[pos + 1u] != '\n')
    return 0;
  pos += 2u;

  memset(&v, 0, sizeof v);
  v.status = status;
  v.headers_off = pos;

  for (;;) {
    size_t colon;
    size_t i;
    if (pos + 2u > len)
      return 0;
    if (bytes[pos] == '\r' && bytes[pos + 1u] == '\n') {
      v.headers_end = pos;
      v.head_len = pos + 2u;
      if (out != NULL)
        *out = v;
      return 1;
    }
    line_end = pos;
    while (line_end < len && bytes[line_end] != '\r') {
      if (bytes[line_end] == '\n' || bytes[line_end] == 0u)
        return 0;
      line_end++;
    }
    if (line_end + 2u > len || bytes[line_end] != '\r' || bytes[line_end + 1u] != '\n')
      return 0;
    colon = pos;
    while (colon < line_end && bytes[colon] != ':')
      colon++;
    if (colon == pos || colon == line_end)
      return 0;
    for (i = pos; i < colon; i++) {
      if (!http_is_tchar(bytes[i]))
        return 0;
    }
    for (i = colon + 1u; i < line_end; i++) {
      if (!http_resp_field_char_valid(bytes[i]))
        return 0;
    }
    pos = line_end + 2u;
  }
}

int script_http_resp_next_header(const unsigned char *bytes,
                                 const ScriptHttpRespView *view,
                                 size_t *pos,
                                 ScriptBytes *name, ScriptBytes *val) {
  size_t p;
  size_t line_end;
  size_t colon;
  size_t vstart;
  size_t vend;

  if (bytes == NULL || view == NULL || pos == NULL || name == NULL || val == NULL)
    return 0;
  p = *pos;
  if (p < view->headers_off || p >= view->headers_end)
    return 0;

  line_end = p;
  while (line_end < view->headers_end && bytes[line_end] != '\r')
    line_end++;
  if (line_end + 2u > view->headers_end || bytes[line_end] != '\r' || bytes[line_end + 1u] != '\n')
    return 0;

  colon = p;
  while (colon < line_end && bytes[colon] != ':')
    colon++;
  if (colon == p || colon == line_end)
    return 0;

  vstart = colon + 1u;
  vend = line_end;
  while (vstart < vend && (bytes[vstart] == ' ' || bytes[vstart] == '\t'))
    vstart++;
  while (vend > vstart && (bytes[vend - 1u] == ' ' || bytes[vend - 1u] == '\t'))
    vend--;

  name->ptr = bytes + p;
  name->len = colon - p;
  val->ptr = vstart < vend ? bytes + vstart : NULL;
  val->len = vend - vstart;
  *pos = line_end + 2u;
  return 1;
}

static int http_ascii_ieq(const unsigned char *a, size_t alen,
                          const unsigned char *b, size_t blen) {
  size_t i;
  if (alen != blen)
    return 0;
  for (i = 0u; i < alen; i++) {
    if (ascii_lower(a[i]) != ascii_lower(b[i]))
      return 0;
  }
  return 1;
}

int script_http_resp_header(const unsigned char *bytes, size_t len,
                            const unsigned char *name, size_t name_len,
                            ScriptBytes *out) {
  ScriptHttpRespView v;
  size_t pos;
  ScriptBytes hn;
  ScriptBytes hv;

  if (out == NULL)
    return 0;
  if (!script_http_resp_parse(bytes, len, &v))
    return 0;
  if (name_len == 0u || name == NULL)
    return 0;
  pos = v.headers_off;
  while (script_http_resp_next_header(bytes, &v, &pos, &hn, &hv)) {
    if (http_ascii_ieq(hn.ptr, hn.len, name, name_len)) {
      *out = hv;
      return 1;
    }
  }
  return 0;
}

/* TrustAnchors codec (design sections 1.2, 1.3 and 5.1). No malloc: the
   decoder contexts are on the stack (about 1.5 KiB) and the names and keys go
   to the scratch buffer of the caller. */

typedef char script_trust_table_fits[
    (sizeof(br_x509_trust_anchor) * TRUST_MAX_ANCHORS <= TRUST_TABLE_BYTES) ? 1 : -1];

/* The decoded size of the anchors. SCRATCH is NULL when only the size counts. */
typedef struct {
  unsigned char *scratch;
  size_t used;   /* bytes of names and keys, with the name in progress */
  size_t dn_len; /* bytes of the name in progress */
  int over;      /* the name in progress does not fit TRUST_SCRATCH_BYTES */
} TrustDn;

static void trust_dn_append(void *ctx, const void *src, size_t len) {
  TrustDn *dn = (TrustDn *)ctx;
  if (dn->over || len > TRUST_SCRATCH_BYTES - dn->used) {
    dn->over = 1;
    return;
  }
  if (dn->scratch != NULL)
    memcpy(dn->scratch + dn->used, src, len);
  dn->used += len;
  dn->dn_len += len;
}

/* Ends one certificate whose bytes are all in DC. BASE is DN->used before the
   certificate. Returns 0 when the certificate is not a usable anchor, 2 when
   it is one but its name and key do not fit TRUST_SCRATCH_BYTES, else 1 with
   the key counted in DN->used. Fills *TA when TA and the scratch are there. */
static int trust_cert_end(br_x509_decoder_context *dc, TrustDn *dn, size_t base,
                          br_x509_trust_anchor *ta) {
  const br_x509_pkey *pk;
  unsigned char *kdst;
  size_t klen;
  if (br_x509_decoder_last_error(dc) != 0)
    return 0;
  pk = br_x509_decoder_get_pkey(dc);
  if (pk == NULL)
    return 0;
  if (pk->key_type == BR_KEYTYPE_RSA) {
    if (pk->key.rsa.nlen == 0u || pk->key.rsa.elen == 0u)
      return 0;
    klen = pk->key.rsa.nlen + pk->key.rsa.elen;
  } else if (pk->key_type == BR_KEYTYPE_EC) {
    if (pk->key.ec.qlen == 0u)
      return 0;
    klen = pk->key.ec.qlen;
  } else {
    return 0;
  }
  if (dn->over || klen > TRUST_SCRATCH_BYTES - dn->used)
    return 2;
  if (ta != NULL && dn->scratch != NULL) {
    kdst = dn->scratch + dn->used;
    memset(ta, 0, sizeof *ta);
    ta->dn.data = dn->scratch + base;
    ta->dn.len = dn->dn_len;
    ta->flags = br_x509_decoder_isCA(dc) ? (unsigned)BR_X509_TA_CA : 0u;
    ta->pkey.key_type = pk->key_type;
    if (pk->key_type == BR_KEYTYPE_RSA) {
      memcpy(kdst, pk->key.rsa.n, pk->key.rsa.nlen);
      memcpy(kdst + pk->key.rsa.nlen, pk->key.rsa.e, pk->key.rsa.elen);
      ta->pkey.key.rsa.n = kdst;
      ta->pkey.key.rsa.nlen = pk->key.rsa.nlen;
      ta->pkey.key.rsa.e = kdst + pk->key.rsa.nlen;
      ta->pkey.key.rsa.elen = pk->key.rsa.elen;
    } else {
      memcpy(kdst, pk->key.ec.q, pk->key.ec.qlen);
      ta->pkey.key.ec.curve = pk->key.ec.curve;
      ta->pkey.key.ec.q = kdst;
      ta->pkey.key.ec.qlen = pk->key.ec.qlen;
    }
  }
  dn->used += klen;
  return 1;
}

int script_trust_decode_anchors(const unsigned char *bytes, size_t len,
                                br_x509_trust_anchor *anchors,
                                unsigned char *scratch, size_t *count) {
  br_x509_decoder_context dc;
  TrustDn dn;
  size_t pos = 4u;
  uint32_t n;
  uint32_t i;
  if (bytes == NULL || len < 4u || (anchors != NULL && scratch == NULL))
    return 0;
  n = read_u32le(bytes);
  if (n > TRUST_MAX_ANCHORS)
    return 0;
  memset(&dn, 0, sizeof dn);
  dn.scratch = (anchors != NULL) ? scratch : NULL;
  for (i = 0; i < n; i++) {
    size_t base = dn.used;
    uint32_t clen;
    if (len - pos < 4u)
      return 0;
    clen = read_u32le(bytes + pos);
    pos += 4u;
    if (clen == 0u || clen > len - pos)
      return 0;
    dn.dn_len = 0;
    br_x509_decoder_init(&dc, trust_dn_append, &dn);
    br_x509_decoder_push(&dc, bytes + pos, clen);
    if (trust_cert_end(&dc, &dn, base, (anchors != NULL) ? &anchors[i] : NULL) != 1)
      return 0;
    pos += clen;
  }
  if (pos != len)
    return 0;
  if (count != NULL)
    *count = n;
  return 1;
}

int script_trust_valid(const unsigned char *bytes, size_t len) {
  return script_trust_decode_anchors(bytes, len, NULL, NULL, NULL);
}

int script_trust_count(const unsigned char *bytes, size_t len, uint32_t *out) {
  uint32_t n;
  if (bytes == NULL || len < 4u)
    return 0;
  n = read_u32le(bytes);
  if (n > TRUST_MAX_ANCHORS)
    return 0;
  *out = n;
  return 1;
}

/* The state of one PEM scan. The DER bytes of the object in progress go to the
   X.509 decoder and, when OUT is there, to OUT at POS + 4 + CUR. A certificate
   that is not kept leaves POS as it is, so the next one writes on its bytes. */
typedef struct {
  br_x509_decoder_context dc;
  TrustDn dn;
  unsigned char *out;
  size_t out_cap;
  size_t pos; /* length of the kept output */
  size_t cur; /* DER bytes of the object in progress */
  int cur_short;
  int short_out;
} TrustPem;

static void trust_pem_append(void *ctx, const void *src, size_t len) {
  TrustPem *p = (TrustPem *)ctx;
  br_x509_decoder_push(&p->dc, src, len);
  if (p->out != NULL) {
    if (p->cur_short || p->pos > p->out_cap || 4u > p->out_cap - p->pos ||
        p->cur > p->out_cap - p->pos - 4u ||
        len > p->out_cap - p->pos - 4u - p->cur)
      p->cur_short = 1;
    else
      memcpy(p->out + p->pos + 4u + p->cur, src, len);
  }
  p->cur += len;
}

int script_trust_parse_pem_stream(ScriptTrustNext next, void *ctx,
                                  unsigned char *out, size_t out_cap, size_t *out_len) {
  static const unsigned char NL[1] = { '\n' };
  br_pem_decoder_context pc;
  TrustPem p;
  const unsigned char *buf = NL;
  size_t left = 0u;
  int at_end = 0;
  size_t base = 0; /* names and keys of the kept anchors */
  uint32_t count = 0;
  int in_cert = 0;
  int extra_nl = 1;

  memset(&p, 0, sizeof p);
  p.out = out;
  p.out_cap = out_cap;
  p.pos = 4u;
  br_pem_decoder_init(&pc);
  for (;;) {
    size_t used;
    int ev;
    if (left == 0u) {
      int more = at_end ? 0 : next(ctx, &buf, &left);
      if (more < 0)
        return TRUST_ERR_READ;
      if (more > 0)
        continue;
      at_end = 1;
      /* One more newline ends a last line that has none. */
      if (!extra_nl)
        break;
      extra_nl = 0;
      buf = NL;
      left = 1u;
    }
    used = br_pem_decoder_push(&pc, buf, left);
    buf += used;
    left -= used;
    ev = br_pem_decoder_event(&pc);
    if (ev == BR_PEM_BEGIN_OBJ) {
      in_cert = strcmp(br_pem_decoder_name(&pc), "CERTIFICATE") == 0;
      if (in_cert) {
        p.dn.used = base;
        p.dn.dn_len = 0;
        p.dn.over = 0;
        p.cur = 0;
        p.cur_short = 0;
        br_x509_decoder_init(&p.dc, trust_dn_append, &p.dn);
        br_pem_decoder_setdest(&pc, trust_pem_append, &p);
      } else {
        br_pem_decoder_setdest(&pc, 0, 0);
      }
    } else if (ev == BR_PEM_END_OBJ) {
      if (in_cert) {
        int r = (p.cur > 0xFFFFFFFFu) ? 0 : trust_cert_end(&p.dc, &p.dn, base, NULL);
        if (r == 2 || (r == 1 && count == TRUST_MAX_ANCHORS))
          return TRUST_ERR_TOO_MANY;
        if (r == 1) {
          if (p.out != NULL) {
            if (p.cur_short || p.pos > p.out_cap || 4u > p.out_cap - p.pos)
              p.short_out = 1;
            else
              write_u32le(p.out + p.pos, (uint32_t)p.cur);
          }
          p.pos += 4u + p.cur;
          base = p.dn.used;
          count++;
        }
      }
      in_cert = 0;
    } else if (ev == BR_PEM_ERROR) {
      in_cert = 0;
    } else if (used == 0u) {
      break; /* no event and no progress: the decoder contract forbids it */
    }
  }
  if (count == 0u)
    return TRUST_ERR_EMPTY;
  if (out != NULL) {
    if (p.short_out || out_cap < 4u)
      return TRUST_ERR_SPACE;
    write_u32le(out, count);
  }
  *out_len = p.pos;
  return TRUST_OK;
}

/* The source of script_trust_parse_pem: one chunk, then the end. */
typedef struct {
  const unsigned char *bytes;
  size_t len;
} TrustMem;

static int trust_mem_next(void *ctx, const unsigned char **buf, size_t *len) {
  TrustMem *s = (TrustMem *)ctx;
  if (s->len == 0u)
    return 0;
  *buf = s->bytes;
  *len = s->len;
  s->len = 0u;
  return 1;
}

int script_trust_parse_pem(const unsigned char *pem, size_t pem_len,
                           unsigned char *out, size_t out_cap, size_t *out_len) {
  TrustMem s;
  s.bytes = pem;
  s.len = (pem != NULL) ? pem_len : 0u;
  return script_trust_parse_pem_stream(trust_mem_next, &s, out, out_cap, out_len);
}
