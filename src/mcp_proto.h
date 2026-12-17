/* Slice S7: pure MCP stdio JSON-RPC 2.0 protocol layer.
   Depends only on C99 standard headers and front/json.h. */
#ifndef LANG_MCP_PROTO_H
#define LANG_MCP_PROTO_H

#include <stddef.h>
#include <stdio.h>

#define MCP_LINE_MAX 4194304u
#define MCP_RESPONSE_MAX 8388608u
#define MCP_TOOL_COUNT 11

/* Use this tool order for tools/list and tools/call. */
enum {
  MCP_TOOL_NAME = 0,
  MCP_TOOL_HASH,
  MCP_TOOL_REFS,
  MCP_TOOL_DEPENDENTS,
  MCP_TOOL_HISTORY,
  MCP_TOOL_CALLERS,
  MCP_TOOL_TYPE,
  MCP_TOOL_FIND_BY_SIGNATURE,
  MCP_TOOL_CHECK,
  MCP_TOOL_CHECK_JSON,
  MCP_TOOL_FMT
};

/* Only these tools have a query form and need a database. */
int mcp_tool_is_query(int tool);

/* Growable tool output buffer capped at MCP_RESPONSE_MAX bytes.
   On overflow, data is freed and over is set to 1; later puts are ignored.
   On allocation failure, data is freed and oom is set to 1. */
typedef struct McpText {
  char *data;
  size_t len;
  size_t cap;
  int over;
  int oom;
} McpText;

/* Appends LEN bytes to T. Returns 0 on success, -1 on overflow or OOM. */
int mcp_text_put(McpText *t, const char *bytes, size_t len);

/* Tool handler callback. TOOL is one of MCP_TOOL_* (0..MCP_TOOL_COUNT-1).
   ARG[0, ARG_LEN) is the single required UTF-8 string argument (also NUL
   terminated at ARG[ARG_LEN]). Returns 0 on success, nonzero on tool fault
   (reported with isError: true). */
typedef int (*McpToolFn)(void *ctx, int tool, const char *arg, size_t arg_len, McpText *out);

typedef struct McpConfig {
  McpToolFn tool;
  void *tool_ctx;
  const char *version;
} McpConfig;

struct McpChunk;

typedef struct McpServer {
  McpConfig cfg;
  struct McpChunk *chunks;
  size_t arena_live;
  size_t arena_peak;
  char *resp;
  size_t resp_len;
  size_t resp_cap;
  const char *static_resp;
  size_t static_len;
  int use_static;
} McpServer;

void mcp_server_init(McpServer *s, const McpConfig *cfg);
void mcp_server_free(McpServer *s);

/* Runs one isolated protocol step on LINE[0, LEN) (UTF-8, without trailing LF).
   Returns 1 when a response is ready (see mcp_resp_data / mcp_resp_len),
   or 0 for a notification (no output). */
int mcp_handle(McpServer *s, const char *line, size_t len);

/* Runs the LF-delimited stdio server loop on IN and OUT.
   Returns 0 on EOF, or 2 on a write or flush error on OUT. */
int mcp_serve(McpServer *s, FILE *in, FILE *out);

/* Response and memory accessors. */
const char *mcp_resp_data(const McpServer *s);
size_t mcp_resp_len(const McpServer *s);
size_t mcp_arena_live(const McpServer *s);
size_t mcp_arena_peak(const McpServer *s);
size_t mcp_resp_cap(const McpServer *s);

#endif
