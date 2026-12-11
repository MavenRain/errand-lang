/* toktool: deterministic ASCII pre-tokenizer counter and table verifier for
   docs/TOKENS.md and test/tokens/ (errand-lang S8 U7). Pure C99, TinyCC clean. */
#define _POSIX_C_SOURCE 200809L
#include <dirent.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#define TASK_COUNT 5u
#define LANG_COUNT 3u
#define MAX_FILE_BYTES 1048576u
#define TABLE_BUF_BYTES 8192u

typedef struct {
  unsigned long pieces;
  unsigned long bytes;
  unsigned long lines;
} TokStats;

static unsigned char g_in_buf[MAX_FILE_BYTES + 2u];
static char g_doc_buf[MAX_FILE_BYTES + 2u];
static char g_table_buf[TABLE_BUF_BYTES];

static const char *const TASKS[TASK_COUNT] = {
    "g1",
    "g2",
    "g3",
    "g4",
    "g5",
};

static const char *const EXTS[LANG_COUNT] = {"lang", "py", "rs"};
static const char *const LANGS[LANG_COUNT] = {"errand", "python", "rust"};

static int is_L(unsigned char c) {
  return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

static int is_N(unsigned char c) {
  return c >= '0' && c <= '9';
}

static int is_NL(unsigned char c) {
  return c == '\n' || c == '\r';
}

static int is_S(unsigned char c) {
  return c == ' ' || c == '\t' || c == '\n' || c == '\v' || c == '\f' ||
         c == '\r';
}

static int is_P(unsigned char c) {
  return !is_L(c) && !is_N(c) && !is_S(c);
}

static unsigned char to_lower_ascii(unsigned char c) {
  if (c >= 'A' && c <= 'Z') {
    return (unsigned char)(c - 'A' + 'a');
  }
  return c;
}

/* Returns the byte length (>= 1) of the next pre-tokenizer piece at pos < len,
   applying the 7 ordered rules of docs/TOKENS.md. */
static size_t next_piece_len(const unsigned char *buf, size_t len, size_t pos) {
  unsigned char c = buf[pos];

  /* Rule 1: '\'' followed by s, t, m, d, re, ve, or ll (ASCII case-insensitive). */
  if (c == '\'' && pos + 1u < len) {
    unsigned char c1 = to_lower_ascii(buf[pos + 1u]);
    if (c1 == 's' || c1 == 't' || c1 == 'm' || c1 == 'd') {
      return 2u;
    }
    if (pos + 2u < len) {
      unsigned char c2 = to_lower_ascii(buf[pos + 2u]);
      if ((c1 == 'r' && c2 == 'e') || (c1 == 'v' && c2 == 'e') ||
          (c1 == 'l' && c2 == 'l')) {
        return 3u;
      }
    }
  }

  /* Rule 2: optional 1 byte not NL/L/N, then 1 or more L. */
  if (is_L(c)) {
    size_t k = 1u;
    while (pos + k < len && is_L(buf[pos + k])) {
      k++;
    }
    return k;
  }
  if (!is_NL(c) && !is_N(c) && pos + 1u < len && is_L(buf[pos + 1u])) {
    size_t k = 2u;
    while (pos + k < len && is_L(buf[pos + k])) {
      k++;
    }
    return k;
  }

  /* Rule 3: 1 to 3 N. */
  if (is_N(c)) {
    size_t k = 1u;
    while (k < 3u && pos + k < len && is_N(buf[pos + k])) {
      k++;
    }
    return k;
  }

  /* Rule 4: optional 1 space, then 1 or more P, then 0 or more NL. */
  if (is_P(c)) {
    size_t k = 1u;
    while (pos + k < len && is_P(buf[pos + k])) {
      k++;
    }
    while (pos + k < len && is_NL(buf[pos + k])) {
      k++;
    }
    return k;
  }
  if (c == ' ' && pos + 1u < len && is_P(buf[pos + 1u])) {
    size_t k = 2u;
    while (pos + k < len && is_P(buf[pos + k])) {
      k++;
    }
    while (pos + k < len && is_NL(buf[pos + k])) {
      k++;
    }
    return k;
  }

  /* Rules 5, 6, 7: S runs (c is guaranteed to be in S here). */
  {
    size_t k = 1u;
    size_t last_nl = 0u;
    int has_nl = 0;
    if (is_NL(c)) {
      has_nl = 1;
      last_nl = 0u;
    }
    while (pos + k < len && is_S(buf[pos + k])) {
      if (is_NL(buf[pos + k])) {
        has_nl = 1;
        last_nl = k;
      }
      k++;
    }
    /* Rule 5: S run cut after its last NL (only when the run has an NL). */
    if (has_nl) {
      return last_nl + 1u;
    }
    /* Rule 6: S run of length k: all at EOF; k - 1 when k >= 2 before non-S. */
    if (pos + k == len) {
      return k;
    }
    if (k >= 2u) {
      return k - 1u;
    }
    /* Rule 7: single S before non-S. */
    return 1u;
  }
}

static int count_buf(const unsigned char *buf, size_t n, TokStats *out) {
  size_t i;
  size_t pos;
  int has_non_s = 0;

  out->pieces = 0ul;
  out->bytes = 0ul;
  out->lines = 0ul;

  for (i = 0u; i < n; i++) {
    unsigned char b = buf[i];
    if (b == 0u || b >= 0x80u) {
      return 1;
    }
    if (b == '\n') {
      if (has_non_s) {
        out->lines++;
      }
      has_non_s = 0;
    } else if (!is_S(b)) {
      has_non_s = 1;
    }
  }
  if (has_non_s) {
    out->lines++;
  }

  pos = 0u;
  while (pos < n) {
    size_t step = next_piece_len(buf, n, pos);
    pos += step;
    out->pieces++;
  }
  out->bytes = (unsigned long)n;
  return 0;
}

static int count_file(const char *path, TokStats *out) {
  FILE *f = fopen(path, "rb");
  size_t n;
  int err;

  out->pieces = 0ul;
  out->bytes = 0ul;
  out->lines = 0ul;

  if (f == NULL) {
    fprintf(stderr, "FAIL toktool: cannot open: %s\n", path);
    return 1;
  }
  n = fread(g_in_buf, 1u, MAX_FILE_BYTES + 1u, f);
  err = ferror(f);
  if (fclose(f) != 0 || err) {
    fprintf(stderr, "FAIL toktool: read error: %s\n", path);
    return 1;
  }
  if (n == 0u) {
    fprintf(stderr, "FAIL toktool: empty file: %s\n", path);
    return 1;
  }
  if (n > MAX_FILE_BYTES) {
    fprintf(stderr, "FAIL toktool: file exceeds 1 MiB: %s\n", path);
    return 1;
  }
  if (count_buf(g_in_buf, n, out) != 0) {
    fprintf(stderr, "FAIL toktool: not ASCII: %s\n", path);
    return 1;
  }
  return 0;
}

static int is_expected_name(const char *name) {
  unsigned t;
  unsigned l;
  char expected[64];
  for (t = 0u; t < TASK_COUNT; t++) {
    for (l = 0u; l < LANG_COUNT; l++) {
      int n = snprintf(expected, sizeof expected, "%s.%s", TASKS[t], EXTS[l]);
      if (n > 0 && (size_t)n < sizeof expected && strcmp(name, expected) == 0) {
        return 1;
      }
    }
  }
  return 0;
}

static int check_dir_entries(const char *dir) {
  DIR *d = opendir(dir);
  struct dirent *ent;
  if (d == NULL) {
    fprintf(stderr, "FAIL toktool: cannot open dir: %s\n", dir);
    return 1;
  }
  while ((ent = readdir(d)) != NULL) {
    if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
      continue;
    }
    if (!is_expected_name(ent->d_name)) {
      fprintf(stderr, "FAIL toktool: unexpected file: %s/%s\n", dir,
              ent->d_name);
      closedir(d);
      return 1;
    }
  }
  if (closedir(d) != 0) {
    fprintf(stderr, "FAIL toktool: dir close error: %s\n", dir);
    return 1;
  }
  return 0;
}

static int append_line(char *buf, size_t cap, size_t *used, const char *line) {
  size_t l = strlen(line);
  if (l >= cap - *used) {
    return 1;
  }
  memcpy(buf + *used, line, l);
  *used += l;
  buf[*used] = '\0';
  return 0;
}

static int build_table(const char *dir, char *out_buf, size_t cap) {
  TokStats totals[LANG_COUNT];
  size_t used = 0u;
  unsigned t;
  unsigned l;

  if (check_dir_entries(dir) != 0) {
    return 1;
  }

  for (l = 0u; l < LANG_COUNT; l++) {
    totals[l].pieces = 0ul;
    totals[l].bytes = 0ul;
    totals[l].lines = 0ul;
  }
  out_buf[0] = '\0';

  if (append_line(out_buf, cap, &used,
                  "| Task | Language | pieces (pre-tokenizer estimate, not model tokens) | Bytes | Lines |\n") != 0 ||
      append_line(out_buf, cap, &used, "|---|---|---:|---:|---:|\n") != 0) {
    fprintf(stderr, "FAIL toktool: table buffer overflow\n");
    return 1;
  }

  for (t = 0u; t < TASK_COUNT; t++) {
    for (l = 0u; l < LANG_COUNT; l++) {
      char path[320];
      char row[160];
      TokStats st;
      int pn = snprintf(path, sizeof path, "%s/%s.%s", dir, TASKS[t], EXTS[l]);
      int rn;
      if (pn < 0 || (size_t)pn >= sizeof path) {
        fprintf(stderr, "FAIL toktool: path too long: %s\n", dir);
        return 1;
      }
      if (count_file(path, &st) != 0) {
        return 1;
      }
      totals[l].pieces += st.pieces;
      totals[l].bytes += st.bytes;
      totals[l].lines += st.lines;
      rn = snprintf(row, sizeof row, "| %s | %s | %lu | %lu | %lu |\n",
                    TASKS[t], LANGS[l], st.pieces, st.bytes, st.lines);
      if (rn < 0 || (size_t)rn >= sizeof row ||
          append_line(out_buf, cap, &used, row) != 0) {
        fprintf(stderr, "FAIL toktool: table buffer overflow\n");
        return 1;
      }
    }
  }

  for (l = 0u; l < LANG_COUNT; l++) {
    char row[160];
    int rn = snprintf(row, sizeof row, "| total | %s | %lu | %lu | %lu |\n",
                      LANGS[l], totals[l].pieces, totals[l].bytes,
                      totals[l].lines);
    if (rn < 0 || (size_t)rn >= sizeof row ||
        append_line(out_buf, cap, &used, row) != 0) {
      fprintf(stderr, "FAIL toktool: table buffer overflow\n");
      return 1;
    }
  }
  return 0;
}

static size_t count_sub(const char *hay, const char *needle) {
  size_t count = 0u;
  size_t nlen = strlen(needle);
  const char *p = hay;
  if (nlen == 0u) {
    return 0u;
  }
  while ((p = strstr(p, needle)) != NULL) {
    count++;
    p += nlen;
  }
  return count;
}

static int verify_doc(const char *doc_path, const char *table) {
  FILE *f = fopen(doc_path, "rb");
  size_t n;
  int err;
  if (f == NULL) {
    fprintf(stderr, "FAIL toktool: cannot open: %s\n", doc_path);
    return 1;
  }
  n = fread(g_doc_buf, 1u, MAX_FILE_BYTES + 1u, f);
  err = ferror(f);
  if (fclose(f) != 0 || err) {
    fprintf(stderr, "FAIL toktool: read error: %s\n", doc_path);
    return 1;
  }
  if (n == 0u || n > MAX_FILE_BYTES || memchr(g_doc_buf, 0, n) != NULL) {
    fprintf(stderr, "FAIL toktool: invalid doc: %s\n", doc_path);
    return 1;
  }
  g_doc_buf[n] = '\0';
  if (count_sub(g_doc_buf, table) != 1u) {
    fprintf(stderr, "FAIL toktool: table drift in %s\n", doc_path);
    return 1;
  }
  return 0;
}

static int run_unit(void) {
  const unsigned char rules[] =
      "a1234++\n's't'm'd're've'll'S'RE abc \n  ++\n   9  ";
  const unsigned char bad_hi[] = {'a', 0x80u};
  const unsigned char bad_nul[] = {'a', 0x00u};
  TokStats st;

  if (count_buf(rules, sizeof rules - 1u, &st) != 0 || st.pieces != 21ul ||
      st.bytes != 47ul || st.lines != 4ul) {
    fprintf(stderr, "FAIL toktool unit: rules got %lu/%lu/%lu\n", st.pieces,
            st.bytes, st.lines);
    return 1;
  }
  if (count_buf(bad_hi, sizeof bad_hi, &st) == 0 ||
      count_buf(bad_nul, sizeof bad_nul, &st) == 0) {
    fprintf(stderr, "FAIL toktool unit: accepted non-ASCII or NUL\n");
    return 1;
  }
  if (count_sub("ab ab", "ab") != 2u || count_sub("ab", "cd") != 0u ||
      count_sub("ab", "") != 0u) {
    fprintf(stderr, "FAIL toktool unit: count_sub mismatch\n");
    return 1;
  }
  printf("toktool unit: ok\n");
  return 0;
}

int main(int argc, char **argv) {
  if (argc == 2 && strcmp(argv[1], "--unit") == 0) {
    return run_unit();
  }
  if (argc == 2 && argv[1][0] != '-') {
    if (build_table(argv[1], g_table_buf, sizeof g_table_buf) != 0) {
      return 1;
    }
    fputs(g_table_buf, stdout);
    return 0;
  }
  if (argc == 4 && strcmp(argv[1], "--verify") == 0) {
    if (build_table(argv[3], g_table_buf, sizeof g_table_buf) != 0) {
      return 1;
    }
    if (verify_doc(argv[2], g_table_buf) != 0) {
      return 1;
    }
    printf("tokens: 5 tasks x 3 langs verified (0 drift)\n");
    return 0;
  }
  fprintf(stderr,
          "usage: toktool --unit | toktool DIR | toktool --verify DOC DIR\n");
  return 2;
}
