/* errand-lang S7 U7: the tool glue of `langc [--db PATH] mcp`.
   Each tools/call is one isolated step (docs/MCP.md section 7): a new Arena,
   a new domain Machine, a new read-only database handle for a query tool,
   and a memory stream that holds the exact CLI bytes (section 6). */
#define _POSIX_C_SOURCE 200809L /* open_memstream */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "check_json.h"
#include "db/query.h"
#include "fmt.h"
#include "front/check.h"
#include "front/front.h"
#include "mcp.h"
#include "mcp_proto.h"
#include "run/run.h"

/* The arena limit of `langc check` and `langc query` (main.c). */
#define MCP_ARENA_BYTES ((size_t)1 << 30)

/* The query form of each tool MCP_TOOL_NAME .. MCP_TOOL_FIND_BY_SIGNATURE. */
static const char *const MCP_QUERY_FORM[MCP_TOOL_FIND_BY_SIGNATURE + 1] = {
  "name", "hash", "refs", "dependents", "history", "callers", "type", "find-by-signature",
};

typedef struct {
  const char *db_path;
} McpCtx;

void check_summary_print(const Machine *m, FILE *out) {
  uint32_t i;
  for (i = 0u; i < m->def_count; i++) {
    uint64_t budget = 0u;
    uint64_t cleanup = 0u;
    ServeInfo si;
    if (script_entry_info(m, i, &budget, &cleanup)) {
      uint64_t cleanup_cap = cleanup > RUN_CLEANUP_FUEL_MAX ? RUN_CLEANUP_FUEL_MAX : cleanup;
      uint64_t peak = budget + RUN_FIXED_BYTES;
      fprintf(out, "entry %s budget=%llu cleanup=%llu peak=%llu\n",
              m->defs[i].name,
              (unsigned long long)budget,
              (unsigned long long)cleanup_cap,
              (unsigned long long)peak);
    }
    if (serve_entry_info(m, i, &si)) {
      uint64_t cleanup_cap = si.cleanup > RUN_CLEANUP_FUEL_MAX ? RUN_CLEANUP_FUEL_MAX : si.cleanup;
      uint64_t peak = si.budget + RUN_FIXED_BYTES;
      fprintf(out, "serve %s budget=%llu cleanup=%llu statecap=%llu peak=%llu\n",
              m->defs[i].name,
              (unsigned long long)si.budget,
              (unsigned long long)cleanup_cap,
              (unsigned long long)si.state_cap,
              (unsigned long long)peak);
    }
  }
  fputs("ok\n", out);
}

/* `langc --db DB_PATH query FORM ARG`: loads the domain, then opens the
   database read-only. Gives the exit code of the CLI. */
static int mcp_query(const char *db_path, Arena *arena, const char *form, const char *arg, Diag *diag, FILE *out) {
  DeclList decls;
  Machine m;
  sqlite3 *db = NULL;
  DbStatus status;
  int rc;
  if (!front_load(arena, form, "", 0u, &decls, diag) || !check_program(arena, &decls, &m, diag, CHECK_GUEST)) return 1;
  status = db_open(&db, db_path, DB_OPEN_READ);
  if (status != DB_OK) return diag_fail(diag, "DB", NULL, "%s: %s", db_path, db_status_text(status)) + 2;
  rc = query_run(db, &m, arena, CHECK_GUEST, form, arg, out);
  db_close(db);
  return rc;
}

/* The source tools use the CLI functions on the decoded bytes. The
   check_json result includes the diagnostic, also for a size error. */
static int mcp_source(Arena *arena, int tool, const char *text, size_t len, Diag *diag, FILE *out) {
  DeclList decls;
  Machine m;
  if (len > SOURCE_MAX_BYTES) {
    diag_fail(diag, "IO_SIZE", NULL, "%s is larger than %zu bytes", MCP_CHECK_SOURCE, SOURCE_MAX_BYTES);
    if (tool == MCP_TOOL_CHECK_JSON) check_json_write(out, 0, NULL, NULL, diag);
    return 2;
  }
  if (tool == MCP_TOOL_CHECK_JSON) {
    return check_json_run(arena, CHECK_GUEST, MCP_CHECK_SOURCE, text, len, out, diag);
  }
  if (tool == MCP_TOOL_FMT) {
    FmtBuf fmt;
    if (!fmt_source(arena, MCP_CHECK_SOURCE, ORIGIN_PROGRAM, text, len, &fmt, diag)) return 1;
    if (fmt.len > 0u && fwrite(fmt.data, 1u, fmt.len, out) != fmt.len) {
      diag_fail(diag, "IO", NULL, "cannot write formatted output");
      return 2;
    }
    return 0;
  }
  if (tool != MCP_TOOL_CHECK) return diag_fail(diag, "USAGE", NULL, "unknown tool %d", tool) + 2;
  if (!front_load(arena, MCP_CHECK_SOURCE, text, len, &decls, diag) || !check_program(arena, &decls, &m, diag, CHECK_GUEST)) return 1;
  check_summary_print(&m, out);
  return 0;
}

/* The McpToolFn of langc. A query form takes a C string, so an argument
   with a NUL byte is a tool fault, not a shorter argument. */
static int mcp_tool(void *ctx, int tool, const char *arg, size_t arg_len, McpText *text) {
  const McpCtx *c = ctx;
  char *buf = NULL;
  size_t len = 0u;
  Diag diag;
  Arena arena;
  FILE *mem;
  int rc;
  int closed;
  int put;
  diag_init(&diag);
  if (tool < MCP_TOOL_NAME || tool >= MCP_TOOL_COUNT) diag_fail(&diag, "USAGE", NULL, "unknown tool %d", tool);
  /* Preserve the argument rules of the first nine tools. The two new
     tools use the same explicit byte count as their CLI commands. */
  if (!diag.set && tool <= MCP_TOOL_CHECK && memchr(arg, '\0', arg_len) != NULL)
    diag_fail(&diag, "USAGE", NULL, "the argument holds a NUL byte");
  mem = open_memstream(&buf, &len);
  if (mem == NULL) return mcp_text_put(text, "langc: OOM: -: no memory for the tool output\n", 45u), 1;
  arena_init(&arena, MCP_ARENA_BYTES);
  if (diag.set) rc = 2;
  else if (mcp_tool_is_query(tool)) rc = mcp_query(c->db_path, &arena, MCP_QUERY_FORM[tool], arg, &diag, mem);
  else rc = mcp_source(&arena, tool, arg, arg_len, &diag, mem);
  if (rc != 0 && diag.set && tool != MCP_TOOL_CHECK_JSON) diag_print(&diag, mem);
  arena_release(&arena);
  closed = fclose(mem) == 0;
  put = closed && len > 0u ? mcp_text_put(text, buf, len) : 0;
  free(buf);
  return closed && put == 0 ? rc : 1;
}

int mcp_run(const char *db_path, FILE *in, FILE *out) {
  McpCtx ctx;
  McpConfig cfg;
  McpServer srv;
  int rc;
  ctx.db_path = db_path != NULL ? db_path : "errand.db";
  cfg.tool = mcp_tool;
  cfg.tool_ctx = &ctx;
  cfg.version = MCP_SERVER_VERSION;
  mcp_server_init(&srv, &cfg);
  rc = mcp_serve(&srv, in, out);
  mcp_server_free(&srv);
  return rc;
}
