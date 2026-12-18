/* The optional local preview. Inputs are data. Never execute a submission
   or open an implicit database, and never return a partially written reply. */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include "check_json.h"
#include "db/query.h"
#include "fmt.h"
#include "front/front.h"
#include "serve.h"

#define PREVIEW_ARENA ((size_t)1 << 30)

/* The accepted language is service/port.lang. Encode every output byte
   before it enters the fixed Entry template. */
static int port_lines(FmtBuf *out, const char *s, size_t len) {
  static const char hex[] = "0123456789abcdef";
  static const char py[] = "#!/usr/bin/env python3\n";
  static const char bash[] = "#!/bin/bash\n";
  static const char env_bash[] = "#!/usr/bin/env bash\n";
  static const char format[] = "printf '%s\\n' '";
  int python = 0;
  size_t pos = 0;
  if (len >= sizeof py - 1 && !memcmp(s, py, sizeof py - 1)) {
    pos = sizeof py - 1;
    python = 1;
  } else if (len >= sizeof bash - 1 && !memcmp(s, bash, sizeof bash - 1)) {
    pos = sizeof bash - 1;
  } else if (len >= sizeof env_bash - 1 && !memcmp(s, env_bash, sizeof env_bash - 1)) {
    pos = sizeof env_bash - 1;
  } else {
    python = len >= 6 && memcmp(s, "print(", 6) == 0;
  }
  if (pos == len) return 0;
  while (pos < len) {
    const char *line = s + pos;
    const char *end = memchr(line, '\n', len - pos);
    size_t n = end ? (size_t)(end - line) : len - pos;
    size_t i, stop;
    char quote;
    if (python) {
      if (n < 9 || memcmp(line, "print(", 6) || line[n - 1] != ')') return 0;
      quote = line[6];
      if (quote != '"' && quote != '\'') return 0;
      i = 7;
      stop = n - 2;
    } else if (n >= sizeof format && memcmp(line, format, sizeof format - 1) == 0) {
      quote = '\'';
      i = sizeof format - 1;
      stop = n - 1;
    } else {
      if (n < 7 || memcmp(line, "echo '", 6) || line[6] == '-') return 0;
      quote = '\'';
      i = 6;
      stop = n - 1;
    }
    if (line[stop] != quote) return 0;
    for (; i < stop; ++i) {
      unsigned char c = (unsigned char)line[i];
      char escaped[4] = {'\\', 'x', hex[c >> 4], hex[c & 15]};
      if (c < 32 || c == 127 || c == '\\' || c == (unsigned char)quote) return 0;
      fmt_buf_put(out, escaped, sizeof escaped);
    }
    fmt_buf_puts(out, "\\n");
    pos += n + (end != NULL);
  }
  return 1;
}

static int port_checked(Arena *arena, const char *body, size_t len, FILE *out, Diag *diag) {
  FmtBuf raw, source;
  fmt_buf_init(&raw, arena);
  fmt_buf_puts(&raw,
    "def onInt : Interrupt -> Script ExitCode := fun (_ : Interrupt) => exit ExitCode (exitCodeOf 130)\n\n"
    "def main : Entry := entryOf 0 0 (scriptBind (Result StdioErr Unit) ExitCode (writeStdout b\"");
  if (!port_lines(&raw, body, len)) return 422;
  fmt_buf_puts(&raw,
    "\") (fun (r : Result StdioErr Unit) => scriptPure ExitCode (resultCase StdioErr Unit ExitCode "
    "(fun (_ : StdioErr) => exitCodeOf 1) (fun (_ : Unit) => exitCodeOf 0) r))) onInt\n");
  if (raw.failed || !fmt_source(arena, "port.lang", ORIGIN_PROGRAM, raw.data, raw.len, &source, diag))
    return 500;
  if (fputs("{\"source\":", out) == EOF || !check_json_put_string_n(out, source.data, source.len)
      || fputs(",\"check\":", out) == EOF) return 500;
  if (check_json_run(arena, CHECK_GUEST, "port.lang", source.data, source.len, out, diag) != 0)
    return 500;
  return fputs("}\n", out) == EOF ? 500 : 200;
}

/* The existing query emits one object per line. Its only raw LF bytes
   are record separators. Transform them only after a complete write. */
static int preview_query(Arena *arena, const char *db, const char *sig, FILE *out, Diag *diag) {
  int rc;
  if (!db) return 503;
  if (fputs("{\"matches\":[", out) == EOF) return 500;
  rc = query_guest(db, arena, "find-by-signature", sig, diag, out);
  if (rc != 0) return rc == 2 ? 503 : 422;
  return fputs("]}", out) == EOF ? 500 : 200;
}

int serve_tool(ServiceTool tool, const char *db, const char *body, size_t len,
               char *out, size_t cap, size_t *used) {
  Arena arena;
  Diag diag;
  FILE *stream;
  int status = 500;
  long end;
  if (memchr(body, 0, len) || !utf8_valid((const unsigned char *)body, len)) return 422;
  stream = fmemopen(out, cap, "w");
  if (!stream) return 500;
  arena_init(&arena, PREVIEW_ARENA);
  diag_init(&diag);
  switch (tool) {
    case SERVICE_CHECK:
      status = check_json_run(&arena, CHECK_GUEST, "source.lang", body, len, stream, &diag) == 2
        ? 500 : 200;
      break;
    case SERVICE_FIND:
      status = preview_query(&arena, db, body, stream, &diag);
      break;
    case SERVICE_PORT:
      status = port_checked(&arena, body, len, stream, &diag);
      break;
  }
  arena_release(&arena);
  if (fflush(stream) || ferror(stream)) status = 500;
  end = ftell(stream);
  if (fclose(stream) || end <= 0 || (size_t)end >= cap) return status == 200 ? 500 : status;
  if (status != 200) return status;
  *used = (size_t)end;
  if (tool == SERVICE_FIND) {
    size_t i;
    for (i = 0; i < *used; ++i)
      if (out[i] == '\n') out[i] = i + 3 == *used ? ' ' : ',';
  }
  return 200;
}
