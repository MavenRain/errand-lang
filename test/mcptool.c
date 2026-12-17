/* MCP protocol, framing and CLI parity checks. */
#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE
#include "mcp_proto.h"
#include "front/json.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static int g_total = 0;
static int g_passed = 0;

static void chk_fail(const char *name, const char *detail) {
  fprintf(stderr, "FAIL mcptool [%s]: %s\n", name, detail);
}

static void chk_true(const char *name, int cond) {
  g_total++;
  if (cond)
    g_passed++;
  else
    chk_fail(name, "condition false");
}

static void chk_eq_str(const char *name, const char *got, size_t got_len,
                       const char *want) {
  size_t want_len = strlen(want);
  g_total++;
  if (got_len == want_len &&
      (want_len == 0u || memcmp(got, want, want_len) == 0)) {
    g_passed++;
  } else {
    fprintf(stderr, "FAIL mcptool [%s]:\n  want (%lu): %s\n  got  (%lu): %.*s\n",
            name, (unsigned long)want_len, want, (unsigned long)got_len,
            (int)(got_len > 200u ? 200u : got_len), got);
  }
}

/* Minimal JSON validator sink to confirm server responses are valid JSON
   without duplicate keys. */
static char g_v_tok = 0;
static void *v_null(void *c) { (void)c; return &g_v_tok; }
static void *v_bool(void *c, int b) { (void)c; (void)b; return &g_v_tok; }
static void *v_num(void *c, const char *s, size_t n) { (void)c; (void)s; (void)n; return &g_v_tok; }
static void *v_txt(void *c, const char *s, size_t n) { (void)c; (void)s; (void)n; return &g_v_tok; }
static void *v_arr_new(void *c) { (void)c; return &g_v_tok; }
static void *v_arr_push(void *c, void *a, void *x) { (void)c; (void)x; return a; }
static void *v_arr_end(void *c, void *a) { (void)c; return a; }
static void *v_obj_new(void *c) { (void)c; return &g_v_tok; }
static void *v_obj_key(void *c, void *o, const char *s, size_t n, int *d) {
  (void)c; (void)o; (void)s; (void)n; *d = 0; return &g_v_tok;
}
static void *v_obj_put(void *c, void *o, void *k, void *x) { (void)c; (void)k; (void)x; return o; }
static void *v_obj_end(void *c, void *o) { (void)c; return o; }

static int is_valid_json(const char *text, size_t len) {
  JsonSink sink;
  JsonError err;
  char *scratch;
  void *res;
  if (len == 0u)
    return 0;
  scratch = (char *)malloc(len);
  if (scratch == NULL)
    return 0;
  sink.ctx = NULL;
  sink.null_value = v_null;
  sink.bool_value = v_bool;
  sink.int_value = v_num;
  sink.decimal_value = v_num;
  sink.text_value = v_txt;
  sink.array_new = v_arr_new;
  sink.array_push = v_arr_push;
  sink.array_end = v_arr_end;
  sink.object_new = v_obj_new;
  sink.object_key = v_obj_key;
  sink.object_put = v_obj_put;
  sink.object_end = v_obj_end;
  res = json_parse(text, len, scratch, &sink, &err);
  free(scratch);
  return res != NULL;
}

/* Fake tool callback driving success, faults, escaping, UTF-8, and caps. */
typedef struct FakeCtx {
  int calls;
  int last_tool;
  int nul_ok;
} FakeCtx;

static int fake_tool(void *ctx, int tool, const char *arg, size_t arg_len,
                     McpText *out) {
  FakeCtx *fc = (FakeCtx *)ctx;
  fc->calls++;
  fc->last_tool = tool;
  fc->nul_ok = (arg != NULL && arg[arg_len] == '\0');

  if (arg_len == 5u && memcmp(arg, "FAULT", 5u) == 0) {
    (void)mcp_text_put(out, "{\"error\":\"no name\"}", 19u);
    return 1;
  }
  if (arg_len == 5u && memcmp(arg, "EMPTY", 5u) == 0) {
    return 0;
  }
  if (arg_len == 6u && memcmp(arg, "ESCAPE", 6u) == 0) {
    const char sample[] = {
      '"', '\\', '\b', '\f', '\n', '\r', '\t',
      0x00, 0x01, 0x1F,
      (char)0xC3, (char)0xA9,
      (char)0xE2, (char)0x82, (char)0xAC,
      (char)0xF0, (char)0x9F, (char)0x98, (char)0x80
    };
    (void)mcp_text_put(out, sample, sizeof(sample));
    return 0;
  }
  if (arg_len == 7u && memcmp(arg, "BADUTF8", 7u) == 0) {
    const char bad[] = { 'o', 'k', (char)0xFF };
    (void)mcp_text_put(out, bad, sizeof(bad));
    return 0;
  }
  if (arg_len == 9u && memcmp(arg, "SURROGATE", 9u) == 0) {
    const char bad[] = { (char)0xED, (char)0xA0, (char)0x80 };
    (void)mcp_text_put(out, bad, sizeof(bad));
    return 0;
  }
  if (arg_len == 8u && memcmp(arg, "EXACT8MB", 8u) == 0) {
    char block[4096];
    size_t left = MCP_RESPONSE_MAX;
    memset(block, 'a', sizeof(block));
    while (left > 0u) {
      size_t step = left > sizeof(block) ? sizeof(block) : left;
      if (mcp_text_put(out, block, step) != 0)
        return 1;
      left -= step;
    }
    return 0;
  }
  if (arg_len == 7u && memcmp(arg, "OVER8MB", 7u) == 0) {
    char block[4096];
    size_t left = MCP_RESPONSE_MAX;
    memset(block, 'b', sizeof(block));
    while (left > 0u) {
      size_t step = left > sizeof(block) ? sizeof(block) : left;
      (void)mcp_text_put(out, block, step);
      left -= step;
    }
    /* One byte over the 8 MiB limit, plus a later put that must be ignored. */
    (void)mcp_text_put(out, "X", 1u);
    (void)mcp_text_put(out, "ignored", 7u);
    return 0;
  }
  if (arg_len == 12u && memcmp(arg, "OVER8MB_ONCE", 12u) == 0) {
    size_t big = (size_t)MCP_RESPONSE_MAX + 1u;
    char *buf = (char *)malloc(big);
    if (buf != NULL) {
      memset(buf, 'c', big);
      (void)mcp_text_put(out, buf, big);
      free(buf);
    }
    return 0;
  }
  {
    char head[32];
    int n = snprintf(head, sizeof(head), "tool=%d:", tool);
    if (n > 0)
      (void)mcp_text_put(out, head, (size_t)n);
    (void)mcp_text_put(out, arg, arg_len);
  }
  return 0;
}

static void chk_handle(McpServer *s, const char *name, const char *in,
                       const char *want) {
  int has = mcp_handle(s, in, strlen(in));
  chk_true(name, has == 1 && mcp_arena_live(s) == 0u);
  chk_eq_str(name, mcp_resp_data(s), mcp_resp_len(s), want);
}

static void chk_handle_bytes(McpServer *s, const char *name, const char *in,
                             size_t in_len, const char *want) {
  int has = mcp_handle(s, in, in_len);
  chk_true(name, has == 1 && mcp_arena_live(s) == 0u);
  chk_eq_str(name, mcp_resp_data(s), mcp_resp_len(s), want);
}

static void chk_notify(McpServer *s, const char *name, const char *in) {
  int has = mcp_handle(s, in, strlen(in));
  chk_true(name, has == 0 && mcp_resp_len(s) == 0u && mcp_arena_live(s) == 0u);
}

static const char *ERR_PARSE =
  "{\"jsonrpc\":\"2.0\",\"id\":null,\"error\":{\"code\":-32700,\"message\":\"Parse error\"}}";
static const char *ERR_REQ_NULL =
  "{\"jsonrpc\":\"2.0\",\"id\":null,\"error\":{\"code\":-32600,\"message\":\"Invalid Request\"}}";

static void test_parse_errors(McpServer *s) {
  /* Empty, whitespace, syntax, trailing, control char, bad surrogate. */
  chk_handle_bytes(s, "parse_empty", "", 0u, ERR_PARSE);
  chk_handle(s, "parse_ws", "   \t ", ERR_PARSE);
  chk_handle(s, "parse_trunc", "{", ERR_PARSE);
  chk_handle(s, "parse_bad_key", "{1:2}", ERR_PARSE);
  chk_handle(s, "parse_trailing", "{\"jsonrpc\":\"2.0\"}{\"x\":1}", ERR_PARSE);
  chk_handle(s, "parse_ctrl", "{\"a\":\"\x01\"}", ERR_PARSE);
  chk_handle(s, "parse_lone_surr", "{\"a\":\"\\uD800\"}", ERR_PARSE);

  /* Strict UTF-8 checks: lone cont, overlongs, surrogates, > U+10FFFF, trunc. */
  {
    const char b1[] = {'"', (char)0x80, '"'};
    const char b2[] = {'"', (char)0xC0, (char)0x80, '"'};
    const char b3[] = {'"', (char)0xC1, (char)0xBF, '"'};
    const char b4[] = {'"', (char)0xE0, (char)0x9F, (char)0xBF, '"'};
    const char b5[] = {'"', (char)0xED, (char)0xA0, (char)0x80, '"'};
    const char b6[] = {'"', (char)0xED, (char)0xBF, (char)0xBF, '"'};
    const char b7[] = {'"', (char)0xF0, (char)0x8F, (char)0xBF, (char)0xBF, '"'};
    const char b8[] = {'"', (char)0xF4, (char)0x90, (char)0x80, (char)0x80, '"'};
    const char b9[] = {'"', (char)0xF5, (char)0x80, (char)0x80, (char)0x80, '"'};
    const char b10[] = {'"', (char)0xE2, (char)0x82};
    chk_handle_bytes(s, "utf8_cont", b1, sizeof(b1), ERR_PARSE);
    chk_handle_bytes(s, "utf8_overlong2_c0", b2, sizeof(b2), ERR_PARSE);
    chk_handle_bytes(s, "utf8_overlong2_c1", b3, sizeof(b3), ERR_PARSE);
    chk_handle_bytes(s, "utf8_overlong3", b4, sizeof(b4), ERR_PARSE);
    chk_handle_bytes(s, "utf8_surr_lo", b5, sizeof(b5), ERR_PARSE);
    chk_handle_bytes(s, "utf8_surr_hi", b6, sizeof(b6), ERR_PARSE);
    chk_handle_bytes(s, "utf8_overlong4", b7, sizeof(b7), ERR_PARSE);
    chk_handle_bytes(s, "utf8_gt_max_f4", b8, sizeof(b8), ERR_PARSE);
    chk_handle_bytes(s, "utf8_gt_max_f5", b9, sizeof(b9), ERR_PARSE);
    chk_handle_bytes(s, "utf8_trunc", b10, sizeof(b10), ERR_PARSE);
  }

  /* Duplicate keys: top, nested, escape-equivalent, embedded NUL, sibling ok. */
  chk_handle(s, "dup_top",
             "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\",\"id\":2}",
             ERR_PARSE);
  chk_handle(s, "dup_nested",
             "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\",\"params\":{\"a\":1,\"a\":2}}",
             ERR_PARSE);
  chk_handle(s, "dup_escape",
             "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\",\"params\":{\"a\":1,\"\\u0061\":2}}",
             ERR_PARSE);
  chk_handle(s, "dup_nul",
             "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\",\"params\":{\"a\\u0000b\":1,\"a\\u0000b\":2}}",
             ERR_PARSE);
  chk_handle(s, "sibling_same_key_ok",
             "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\",\"params\":{\"x\":{\"a\":1},\"y\":{\"a\":2}}}",
             "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":{}}");
  chk_handle(s, "distinct_nul_keys_ok",
             "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\",\"params\":{\"a\\u0000b\":1,\"a\\u0000c\":2}}",
             "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":{}}");

  /* Scale test: 10,000 keys (hash set must handle in O(n) time). */
  {
    size_t cap = 262144u;
    char *buf = (char *)malloc(cap);
    size_t pos = 0u;
    int i;
    chk_true("many_keys_alloc", buf != NULL);
    if (buf != NULL) {
      pos += (size_t)snprintf(buf + pos, cap - pos,
                              "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\",\"params\":{");
      for (i = 0; i < 10000; i++) {
        pos += (size_t)snprintf(buf + pos, cap - pos, "%s\"k%d\":%d",
                                i > 0 ? "," : "", i, i);
      }
      pos += (size_t)snprintf(buf + pos, cap - pos, "}}");
      chk_handle_bytes(s, "many_keys_unique", buf, pos,
                       "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":{}}");

      /* Append duplicate of k0 at the end. */
      pos -= 2u;
      pos += (size_t)snprintf(buf + pos, cap - pos, ",\"k0\":9}}");
      chk_handle_bytes(s, "many_keys_dup", buf, pos, ERR_PARSE);
      free(buf);
    }
  }

  /* Nesting bound: 512 succeeds, 513 returns -32700. */
  {
    const char *pre = "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\",\"params\":{\"a\":";
    size_t pre_len = strlen(pre);
    /* Outer object (1) + params (2) + 510 arrays = 512 open containers. */
    size_t depth_ok = 510u;
    size_t depth_bad = 511u;
    char *buf = (char *)malloc(pre_len + 2u * depth_bad + 16u);
    chk_true("nest_alloc", buf != NULL);
    if (buf != NULL) {
      size_t pos = 0u;
      memcpy(buf + pos, pre, pre_len); pos += pre_len;
      memset(buf + pos, '[', depth_ok); pos += depth_ok;
      buf[pos++] = '0';
      memset(buf + pos, ']', depth_ok); pos += depth_ok;
      buf[pos++] = '}'; buf[pos++] = '}';
      chk_handle_bytes(s, "nest_512_ok", buf, pos,
                       "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":{}}");

      pos = 0u;
      memcpy(buf + pos, pre, pre_len); pos += pre_len;
      memset(buf + pos, '[', depth_bad); pos += depth_bad;
      buf[pos++] = '0';
      memset(buf + pos, ']', depth_bad); pos += depth_bad;
      buf[pos++] = '}'; buf[pos++] = '}';
      chk_handle_bytes(s, "nest_513_err", buf, pos, ERR_PARSE);
      free(buf);
    }
  }
}

static void test_invalid_requests(McpServer *s) {
  /* Batch arrays and top-level non-objects. */
  chk_handle(s, "batch_empty", "[]", ERR_REQ_NULL);
  chk_handle(s, "batch_nonempty",
             "[{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\"}]",
             ERR_REQ_NULL);
  chk_handle(s, "top_null", "null", ERR_REQ_NULL);
  chk_handle(s, "top_true", "true", ERR_REQ_NULL);
  chk_handle(s, "top_false", "false", ERR_REQ_NULL);
  chk_handle(s, "top_int", "42", ERR_REQ_NULL);
  chk_handle(s, "top_dec", "3.14", ERR_REQ_NULL);
  chk_handle(s, "top_str", "\"hi\"", ERR_REQ_NULL);

  /* Invalid id types -> -32600 with id null. */
  chk_handle(s, "id_null",
             "{\"jsonrpc\":\"2.0\",\"id\":null,\"method\":\"ping\"}",
             ERR_REQ_NULL);
  chk_handle(s, "id_true",
             "{\"jsonrpc\":\"2.0\",\"id\":true,\"method\":\"ping\"}",
             ERR_REQ_NULL);
  chk_handle(s, "id_false",
             "{\"jsonrpc\":\"2.0\",\"id\":false,\"method\":\"ping\"}",
             ERR_REQ_NULL);
  chk_handle(s, "id_float",
             "{\"jsonrpc\":\"2.0\",\"id\":1.5,\"method\":\"ping\"}",
             ERR_REQ_NULL);
  chk_handle(s, "id_float_zero",
             "{\"jsonrpc\":\"2.0\",\"id\":1.0,\"method\":\"ping\"}",
             ERR_REQ_NULL);
  chk_handle(s, "id_exp",
             "{\"jsonrpc\":\"2.0\",\"id\":1e2,\"method\":\"ping\"}",
             ERR_REQ_NULL);
  chk_handle(s, "id_arr",
             "{\"jsonrpc\":\"2.0\",\"id\":[],\"method\":\"ping\"}",
             ERR_REQ_NULL);
  chk_handle(s, "id_obj",
             "{\"jsonrpc\":\"2.0\",\"id\":{},\"method\":\"ping\"}",
             ERR_REQ_NULL);

  /* Missing/bad jsonrpc and method preserve valid id, or null if absent. */
  chk_handle(s, "no_jsonrpc_id",
             "{\"id\":7,\"method\":\"ping\"}",
             "{\"jsonrpc\":\"2.0\",\"id\":7,\"error\":{\"code\":-32600,\"message\":\"Invalid Request\"}}");
  chk_handle(s, "bad_jsonrpc_str_id",
             "{\"jsonrpc\":\"1.0\",\"id\":\"r1\",\"method\":\"ping\"}",
             "{\"jsonrpc\":\"2.0\",\"id\":\"r1\",\"error\":{\"code\":-32600,\"message\":\"Invalid Request\"}}");
  chk_handle(s, "bad_jsonrpc_no_id",
             "{\"jsonrpc\":2,\"method\":\"ping\"}",
             ERR_REQ_NULL);
  chk_handle(s, "no_method_id",
             "{\"jsonrpc\":\"2.0\",\"id\":9}",
             "{\"jsonrpc\":\"2.0\",\"id\":9,\"error\":{\"code\":-32600,\"message\":\"Invalid Request\"}}");
  chk_handle(s, "bad_method_id",
             "{\"jsonrpc\":\"2.0\",\"id\":\"m1\",\"method\":42}",
             "{\"jsonrpc\":\"2.0\",\"id\":\"m1\",\"error\":{\"code\":-32600,\"message\":\"Invalid Request\"}}");
  chk_handle(s, "no_method_no_id",
             "{\"jsonrpc\":\"2.0\"}",
             ERR_REQ_NULL);

  /* Direct mcp_handle over MCP_LINE_MAX. */
  {
    int has = mcp_handle(s, "{}", (size_t)MCP_LINE_MAX + 1u);
    chk_true("handle_over_cap", has == 1);
    chk_eq_str("handle_over_cap_body", mcp_resp_data(s), mcp_resp_len(s), ERR_REQ_NULL);
  }
}

static void test_notifications_and_ids(McpServer *s) {
  chk_notify(s, "notify_init",
             "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}");
  chk_notify(s, "notify_init_params",
             "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\",\"params\":{}}");
  chk_notify(s, "notify_unknown",
             "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/cancelled\",\"params\":{\"requestId\":1}}");
  chk_notify(s, "notify_ping",
             "{\"jsonrpc\":\"2.0\",\"method\":\"ping\"}");
  chk_notify(s, "notify_bad_params_ignored",
             "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\",\"params\":123}");
  chk_handle(s, "notify_with_id_is_32601",
             "{\"jsonrpc\":\"2.0\",\"id\":5,\"method\":\"notifications/initialized\"}",
             "{\"jsonrpc\":\"2.0\",\"id\":5,\"error\":{\"code\":-32601,\"message\":\"Method not found\"}}");

  /* ID echoing edge cases. */
  chk_handle(s, "id_zero",
             "{\"jsonrpc\":\"2.0\",\"id\":0,\"method\":\"ping\"}",
             "{\"jsonrpc\":\"2.0\",\"id\":0,\"result\":{}}");
  chk_handle(s, "id_neg",
             "{\"jsonrpc\":\"2.0\",\"id\":-7,\"method\":\"ping\"}",
             "{\"jsonrpc\":\"2.0\",\"id\":-7,\"result\":{}}");
  chk_handle(s, "id_bigint",
             "{\"jsonrpc\":\"2.0\",\"id\":999999999999999999999999999999,\"method\":\"ping\"}",
             "{\"jsonrpc\":\"2.0\",\"id\":999999999999999999999999999999,\"result\":{}}");
  chk_handle(s, "id_empty_str",
             "{\"jsonrpc\":\"2.0\",\"id\":\"\",\"method\":\"ping\"}",
             "{\"jsonrpc\":\"2.0\",\"id\":\"\",\"result\":{}}");
  chk_handle(s, "id_escaped_str",
             "{\"jsonrpc\":\"2.0\",\"id\":\"a\\\"b\\\\c\\n\\u0001\",\"method\":\"ping\"}",
             "{\"jsonrpc\":\"2.0\",\"id\":\"a\\\"b\\\\c\\n\\u0001\",\"result\":{}}");
}

static void test_methods_and_tools(McpServer *s, FakeCtx *fc) {
  /* Pre-initialize statelessness: ping, tools/list, tools/call work before initialize. */
  chk_handle(s, "pre_init_ping",
             "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\"}",
             "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":{}}");
  chk_handle(s, "pre_init_call",
             "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/call\",\"params\":{\"name\":\"name\",\"arguments\":{\"name\":\"main\"}}}",
             "{\"jsonrpc\":\"2.0\",\"id\":2,\"result\":{\"content\":[{\"type\":\"text\",\"text\":\"tool=0:main\"}]}}");

  /* initialize: supported revisions, unknown revisions, extra keys, bad params. */
  chk_handle(s, "init_2025_11_25",
             "{\"jsonrpc\":\"2.0\",\"id\":10,\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2025-11-25\",\"capabilities\":{},\"clientInfo\":{\"name\":\"cli\",\"version\":\"1.0\"}}}",
             "{\"jsonrpc\":\"2.0\",\"id\":10,\"result\":{\"protocolVersion\":\"2025-11-25\",\"capabilities\":{\"tools\":{}},\"serverInfo\":{\"name\":\"langc\",\"version\":\"0.7.0-test\"}}}");
  chk_handle(s, "init_2025_06_18",
             "{\"jsonrpc\":\"2.0\",\"id\":11,\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2025-06-18\",\"capabilities\":{\"roots\":{}},\"clientInfo\":{\"name\":\"cli\",\"version\":\"1.0\",\"title\":\"Test\"},\"_meta\":{\"k\":1}}}",
             "{\"jsonrpc\":\"2.0\",\"id\":11,\"result\":{\"protocolVersion\":\"2025-06-18\",\"capabilities\":{\"tools\":{}},\"serverInfo\":{\"name\":\"langc\",\"version\":\"0.7.0-test\"}}}");
  chk_handle(s, "init_unknown_2026",
             "{\"jsonrpc\":\"2.0\",\"id\":12,\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2026-07-28\",\"capabilities\":{},\"clientInfo\":{\"name\":\"cli\",\"version\":\"1.0\"}}}",
             "{\"jsonrpc\":\"2.0\",\"id\":12,\"result\":{\"protocolVersion\":\"2025-11-25\",\"capabilities\":{\"tools\":{}},\"serverInfo\":{\"name\":\"langc\",\"version\":\"0.7.0-test\"}}}");
  chk_handle(s, "init_unknown_2025_03_26",
             "{\"jsonrpc\":\"2.0\",\"id\":13,\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2025-03-26\",\"capabilities\":{},\"clientInfo\":{\"name\":\"cli\",\"version\":\"1.0\"}}}",
             "{\"jsonrpc\":\"2.0\",\"id\":13,\"result\":{\"protocolVersion\":\"2025-11-25\",\"capabilities\":{\"tools\":{}},\"serverInfo\":{\"name\":\"langc\",\"version\":\"0.7.0-test\"}}}");

  chk_handle(s, "init_no_params",
             "{\"jsonrpc\":\"2.0\",\"id\":14,\"method\":\"initialize\"}",
             "{\"jsonrpc\":\"2.0\",\"id\":14,\"error\":{\"code\":-32602,\"message\":\"Invalid params\"}}");
  chk_handle(s, "init_arr_params",
             "{\"jsonrpc\":\"2.0\",\"id\":15,\"method\":\"initialize\",\"params\":[]}",
             "{\"jsonrpc\":\"2.0\",\"id\":15,\"error\":{\"code\":-32602,\"message\":\"Invalid params\"}}");
  chk_handle(s, "init_no_pv",
             "{\"jsonrpc\":\"2.0\",\"id\":16,\"method\":\"initialize\",\"params\":{\"capabilities\":{},\"clientInfo\":{\"name\":\"c\",\"version\":\"1\"}}}",
             "{\"jsonrpc\":\"2.0\",\"id\":16,\"error\":{\"code\":-32602,\"message\":\"Invalid params\"}}");
  chk_handle(s, "init_bad_pv",
             "{\"jsonrpc\":\"2.0\",\"id\":17,\"method\":\"initialize\",\"params\":{\"protocolVersion\":123,\"capabilities\":{},\"clientInfo\":{\"name\":\"c\",\"version\":\"1\"}}}",
             "{\"jsonrpc\":\"2.0\",\"id\":17,\"error\":{\"code\":-32602,\"message\":\"Invalid params\"}}");
  chk_handle(s, "init_bad_caps",
             "{\"jsonrpc\":\"2.0\",\"id\":18,\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2025-11-25\",\"capabilities\":[],\"clientInfo\":{\"name\":\"c\",\"version\":\"1\"}}}",
             "{\"jsonrpc\":\"2.0\",\"id\":18,\"error\":{\"code\":-32602,\"message\":\"Invalid params\"}}");
  chk_handle(s, "init_no_cinfo",
             "{\"jsonrpc\":\"2.0\",\"id\":19,\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2025-11-25\",\"capabilities\":{}}}",
             "{\"jsonrpc\":\"2.0\",\"id\":19,\"error\":{\"code\":-32602,\"message\":\"Invalid params\"}}");
  chk_handle(s, "init_bad_cname",
             "{\"jsonrpc\":\"2.0\",\"id\":20,\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2025-11-25\",\"capabilities\":{},\"clientInfo\":{\"name\":1,\"version\":\"1\"}}}",
             "{\"jsonrpc\":\"2.0\",\"id\":20,\"error\":{\"code\":-32602,\"message\":\"Invalid params\"}}");
  chk_handle(s, "init_bad_cver",
             "{\"jsonrpc\":\"2.0\",\"id\":21,\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2025-11-25\",\"capabilities\":{},\"clientInfo\":{\"name\":\"c\",\"version\":null}}}",
             "{\"jsonrpc\":\"2.0\",\"id\":21,\"error\":{\"code\":-32602,\"message\":\"Invalid params\"}}");

  /* ping params checks. */
  chk_handle(s, "ping_obj_params",
             "{\"jsonrpc\":\"2.0\",\"id\":22,\"method\":\"ping\",\"params\":{\"_meta\":{\"t\":1}}}",
             "{\"jsonrpc\":\"2.0\",\"id\":22,\"result\":{}}");
  chk_handle(s, "ping_null_params",
             "{\"jsonrpc\":\"2.0\",\"id\":23,\"method\":\"ping\",\"params\":null}",
             "{\"jsonrpc\":\"2.0\",\"id\":23,\"error\":{\"code\":-32602,\"message\":\"Invalid params\"}}");
  chk_handle(s, "ping_arr_params",
             "{\"jsonrpc\":\"2.0\",\"id\":24,\"method\":\"ping\",\"params\":[]}",
             "{\"jsonrpc\":\"2.0\",\"id\":24,\"error\":{\"code\":-32602,\"message\":\"Invalid params\"}}");

  /* tools/list exact output, order, schemas, and bad params. */
  {
    const char *want_list =
      "{\"jsonrpc\":\"2.0\",\"id\":30,\"result\":{\"tools\":["
      "{\"name\":\"name\",\"description\":\"Look up a definition by name in namespace `program`.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\"}},\"required\":[\"name\"],\"additionalProperties\":false}},"
      "{\"name\":\"hash\",\"description\":\"Look up a definition row by its 64-character hex hash.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"hash\":{\"type\":\"string\"}},\"required\":[\"hash\"],\"additionalProperties\":false}},"
      "{\"name\":\"refs\",\"description\":\"List direct references from the 64-character hex hash.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"hash\":{\"type\":\"string\"}},\"required\":[\"hash\"],\"additionalProperties\":false}},"
      "{\"name\":\"dependents\",\"description\":\"List transitive named dependents of the 64-character hex hash.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"hash\":{\"type\":\"string\"}},\"required\":[\"hash\"],\"additionalProperties\":false}},"
      "{\"name\":\"history\",\"description\":\"List `txlog` rows mentioning a definition name, oldest first.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\"}},\"required\":[\"name\"],\"additionalProperties\":false}},"
      "{\"name\":\"callers\",\"description\":\"List direct 1-hop named callers of a definition (name or 64-character hex hash).\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"target\":{\"type\":\"string\"}},\"required\":[\"target\"],\"additionalProperties\":false}},"
      "{\"name\":\"type\",\"description\":\"Print the type and type hash of a definition (name or 64-character hex hash).\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"target\":{\"type\":\"string\"}},\"required\":[\"target\"],\"additionalProperties\":false}},"
      "{\"name\":\"find_by_signature\",\"description\":\"Find named term definitions whose normalized type hash matches an errand-lang type expression.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"signature\":{\"type\":\"string\"}},\"required\":[\"signature\"],\"additionalProperties\":false}},"
      "{\"name\":\"check\",\"description\":\"Parse and type-check an errand-lang program and report entry and serve bounds.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"source\":{\"type\":\"string\"}},\"required\":[\"source\"],\"additionalProperties\":false}},"
      "{\"name\":\"check_json\",\"description\":\"Check an errand-lang program and return one errand-check-v1 JSON line.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"source\":{\"type\":\"string\"}},\"required\":[\"source\"],\"additionalProperties\":false}},"
      "{\"name\":\"fmt\",\"description\":\"Return the canonical text of an errand-lang program.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"source\":{\"type\":\"string\"}},\"required\":[\"source\"],\"additionalProperties\":false}}"
      "]}}";
    chk_handle(s, "tools_list_exact",
               "{\"jsonrpc\":\"2.0\",\"id\":30,\"method\":\"tools/list\"}",
               want_list);
    chk_true("tools_list_valid_json",
             is_valid_json(mcp_resp_data(s), mcp_resp_len(s)));
    chk_handle(s, "tools_list_with_cursor",
               "{\"jsonrpc\":\"2.0\",\"id\":30,\"method\":\"tools/list\",\"params\":{\"cursor\":\"abc\"}}",
               want_list);
    chk_handle(s, "tools_list_bad_params",
               "{\"jsonrpc\":\"2.0\",\"id\":31,\"method\":\"tools/list\",\"params\":\"bad\"}",
               "{\"jsonrpc\":\"2.0\",\"id\":31,\"error\":{\"code\":-32602,\"message\":\"Invalid params\"}}");
  }

  /* Only the first eight tools may index the table of query forms. */
  chk_true("query_dispatch_bounds",
           !mcp_tool_is_query(-1) && mcp_tool_is_query(MCP_TOOL_NAME) &&
           mcp_tool_is_query(MCP_TOOL_FIND_BY_SIGNATURE) &&
           !mcp_tool_is_query(MCP_TOOL_CHECK) &&
           !mcp_tool_is_query(MCP_TOOL_CHECK_JSON) &&
           !mcp_tool_is_query(MCP_TOOL_FMT) &&
           !mcp_tool_is_query(MCP_TOOL_COUNT));
  /* Every tool with one valid argument. */
  {
    static const struct {
      int idx;
      const char *tool;
      const char *arg;
      const char *val;
    } cases[MCP_TOOL_COUNT] = {
      {MCP_TOOL_NAME, "name", "name", "foo"},
      {MCP_TOOL_HASH, "hash", "hash", "abcd"},
      {MCP_TOOL_REFS, "refs", "hash", "0123"},
      {MCP_TOOL_DEPENDENTS, "dependents", "hash", "4567"},
      {MCP_TOOL_HISTORY, "history", "name", "bar"},
      {MCP_TOOL_CALLERS, "callers", "target", "baz"},
      {MCP_TOOL_TYPE, "type", "target", "qux"},
      {MCP_TOOL_FIND_BY_SIGNATURE, "find_by_signature", "signature", "Nat -> Nat"},
      {MCP_TOOL_CHECK, "check", "source", "def x : Nat := 1"},
      {MCP_TOOL_CHECK_JSON, "check_json", "source", "def y : Nat := 2"},
      {MCP_TOOL_FMT, "fmt", "source", "def z : Nat := 3"}
    };
    int i;
    for (i = 0; i < MCP_TOOL_COUNT; i++) {
      char req[256];
      char want[256];
      char label[64];
      snprintf(req, sizeof(req),
               "{\"jsonrpc\":\"2.0\",\"id\":%d,\"method\":\"tools/call\",\"params\":{\"name\":\"%s\",\"arguments\":{\"%s\":\"%s\"},\"_meta\":{\"ok\":true}}}",
               40 + i, cases[i].tool, cases[i].arg, cases[i].val);
      snprintf(want, sizeof(want),
               "{\"jsonrpc\":\"2.0\",\"id\":%d,\"result\":{\"content\":[{\"type\":\"text\",\"text\":\"tool=%d:%s\"}]}}",
               40 + i, cases[i].idx, cases[i].val);
      snprintf(label, sizeof(label), "tool_call_%s", cases[i].tool);
      chk_handle(s, label, req, want);
      chk_true(label, fc->last_tool == cases[i].idx && fc->nul_ok);
    }
  }

  /* tools/call invalid params rows (-32602). */
  chk_handle(s, "call_no_params",
             "{\"jsonrpc\":\"2.0\",\"id\":60,\"method\":\"tools/call\"}",
             "{\"jsonrpc\":\"2.0\",\"id\":60,\"error\":{\"code\":-32602,\"message\":\"Invalid params\"}}");
  chk_handle(s, "call_arr_params",
             "{\"jsonrpc\":\"2.0\",\"id\":61,\"method\":\"tools/call\",\"params\":[]}",
             "{\"jsonrpc\":\"2.0\",\"id\":61,\"error\":{\"code\":-32602,\"message\":\"Invalid params\"}}");
  chk_handle(s, "call_no_name",
             "{\"jsonrpc\":\"2.0\",\"id\":62,\"method\":\"tools/call\",\"params\":{\"arguments\":{\"name\":\"x\"}}}",
             "{\"jsonrpc\":\"2.0\",\"id\":62,\"error\":{\"code\":-32602,\"message\":\"Invalid params\"}}");
  chk_handle(s, "call_bad_name_type",
             "{\"jsonrpc\":\"2.0\",\"id\":63,\"method\":\"tools/call\",\"params\":{\"name\":1,\"arguments\":{\"name\":\"x\"}}}",
             "{\"jsonrpc\":\"2.0\",\"id\":63,\"error\":{\"code\":-32602,\"message\":\"Invalid params\"}}");
  chk_handle(s, "call_unknown_tool",
             "{\"jsonrpc\":\"2.0\",\"id\":64,\"method\":\"tools/call\",\"params\":{\"name\":\"uses\",\"arguments\":{\"name\":\"x\"}}}",
             "{\"jsonrpc\":\"2.0\",\"id\":64,\"error\":{\"code\":-32602,\"message\":\"Invalid params\"}}");
  chk_handle(s, "call_nul_tool_name",
             "{\"jsonrpc\":\"2.0\",\"id\":65,\"method\":\"tools/call\",\"params\":{\"name\":\"name\\u0000\",\"arguments\":{\"name\":\"x\"}}}",
             "{\"jsonrpc\":\"2.0\",\"id\":65,\"error\":{\"code\":-32602,\"message\":\"Invalid params\"}}");
  chk_handle(s, "call_omitted_args",
             "{\"jsonrpc\":\"2.0\",\"id\":66,\"method\":\"tools/call\",\"params\":{\"name\":\"name\"}}",
             "{\"jsonrpc\":\"2.0\",\"id\":66,\"error\":{\"code\":-32602,\"message\":\"Invalid params\"}}");
  chk_handle(s, "call_null_args",
             "{\"jsonrpc\":\"2.0\",\"id\":67,\"method\":\"tools/call\",\"params\":{\"name\":\"name\",\"arguments\":null}}",
             "{\"jsonrpc\":\"2.0\",\"id\":67,\"error\":{\"code\":-32602,\"message\":\"Invalid params\"}}");
  chk_handle(s, "call_arr_args",
             "{\"jsonrpc\":\"2.0\",\"id\":68,\"method\":\"tools/call\",\"params\":{\"name\":\"name\",\"arguments\":[\"x\"]}}",
             "{\"jsonrpc\":\"2.0\",\"id\":68,\"error\":{\"code\":-32602,\"message\":\"Invalid params\"}}");
  chk_handle(s, "call_empty_args",
             "{\"jsonrpc\":\"2.0\",\"id\":69,\"method\":\"tools/call\",\"params\":{\"name\":\"name\",\"arguments\":{}}}",
             "{\"jsonrpc\":\"2.0\",\"id\":69,\"error\":{\"code\":-32602,\"message\":\"Invalid params\"}}");
  chk_handle(s, "call_check_json_path",
             "{\"jsonrpc\":\"2.0\",\"id\":110,\"method\":\"tools/call\",\"params\":{\"name\":\"check_json\",\"arguments\":{\"path\":\"a.lang\"}}}",
             "{\"jsonrpc\":\"2.0\",\"id\":110,\"error\":{\"code\":-32602,\"message\":\"Invalid params\"}}");
  chk_handle(s, "call_check_json_type",
             "{\"jsonrpc\":\"2.0\",\"id\":111,\"method\":\"tools/call\",\"params\":{\"name\":\"check_json\",\"arguments\":{\"source\":123}}}",
             "{\"jsonrpc\":\"2.0\",\"id\":111,\"error\":{\"code\":-32602,\"message\":\"Invalid params\"}}");
  chk_handle(s, "call_fmt_extra",
             "{\"jsonrpc\":\"2.0\",\"id\":112,\"method\":\"tools/call\",\"params\":{\"name\":\"fmt\",\"arguments\":{\"source\":\"\",\"check\":true}}}",
             "{\"jsonrpc\":\"2.0\",\"id\":112,\"error\":{\"code\":-32602,\"message\":\"Invalid params\"}}");
  chk_handle(s, "call_fmt_type",
             "{\"jsonrpc\":\"2.0\",\"id\":113,\"method\":\"tools/call\",\"params\":{\"name\":\"fmt\",\"arguments\":{\"source\":null}}}",
             "{\"jsonrpc\":\"2.0\",\"id\":113,\"error\":{\"code\":-32602,\"message\":\"Invalid params\"}}");
  chk_handle(s, "call_fmt_check",
             "{\"jsonrpc\":\"2.0\",\"id\":114,\"method\":\"tools/call\",\"params\":{\"name\":\"fmt_check\",\"arguments\":{\"source\":\"\"}}}",
             "{\"jsonrpc\":\"2.0\",\"id\":114,\"error\":{\"code\":-32602,\"message\":\"Invalid params\"}}");
  chk_handle(s, "call_wrong_arg_key",
             "{\"jsonrpc\":\"2.0\",\"id\":70,\"method\":\"tools/call\",\"params\":{\"name\":\"refs\",\"arguments\":{\"name\":\"abcd\"}}}",
             "{\"jsonrpc\":\"2.0\",\"id\":70,\"error\":{\"code\":-32602,\"message\":\"Invalid params\"}}");
  chk_handle(s, "call_wrong_arg_type_int",
             "{\"jsonrpc\":\"2.0\",\"id\":71,\"method\":\"tools/call\",\"params\":{\"name\":\"name\",\"arguments\":{\"name\":123}}}",
             "{\"jsonrpc\":\"2.0\",\"id\":71,\"error\":{\"code\":-32602,\"message\":\"Invalid params\"}}");
  chk_handle(s, "call_wrong_arg_type_null",
             "{\"jsonrpc\":\"2.0\",\"id\":72,\"method\":\"tools/call\",\"params\":{\"name\":\"name\",\"arguments\":{\"name\":null}}}",
             "{\"jsonrpc\":\"2.0\",\"id\":72,\"error\":{\"code\":-32602,\"message\":\"Invalid params\"}}");
  chk_handle(s, "call_extra_arg",
             "{\"jsonrpc\":\"2.0\",\"id\":73,\"method\":\"tools/call\",\"params\":{\"name\":\"name\",\"arguments\":{\"name\":\"ok\",\"extra\":\"no\"}}}",
             "{\"jsonrpc\":\"2.0\",\"id\":73,\"error\":{\"code\":-32602,\"message\":\"Invalid params\"}}");
  chk_handle(s, "call_extra_arg_first",
             "{\"jsonrpc\":\"2.0\",\"id\":74,\"method\":\"tools/call\",\"params\":{\"name\":\"check\",\"arguments\":{\"extra\":1,\"source\":\"x\"}}}",
             "{\"jsonrpc\":\"2.0\",\"id\":74,\"error\":{\"code\":-32602,\"message\":\"Invalid params\"}}");

  /* Tool faults, empty text, escaping, invalid UTF-8, exact 8 MiB, > 8 MiB. */
  chk_handle(s, "call_fault",
             "{\"jsonrpc\":\"2.0\",\"id\":80,\"method\":\"tools/call\",\"params\":{\"name\":\"name\",\"arguments\":{\"name\":\"FAULT\"}}}",
             "{\"jsonrpc\":\"2.0\",\"id\":80,\"result\":{\"content\":[{\"type\":\"text\",\"text\":\"{\\\"error\\\":\\\"no name\\\"}\"}],\"isError\":true}}");
  chk_handle(s, "call_empty_out",
             "{\"jsonrpc\":\"2.0\",\"id\":81,\"method\":\"tools/call\",\"params\":{\"name\":\"name\",\"arguments\":{\"name\":\"EMPTY\"}}}",
             "{\"jsonrpc\":\"2.0\",\"id\":81,\"result\":{\"content\":[{\"type\":\"text\",\"text\":\"\"}]}}");
  chk_handle(s, "call_nul_in_arg",
             "{\"jsonrpc\":\"2.0\",\"id\":811,\"method\":\"tools/call\",\"params\":{\"name\":\"name\",\"arguments\":{\"name\":\"a\\u0000b\"}}}",
             "{\"jsonrpc\":\"2.0\",\"id\":811,\"result\":{\"content\":[{\"type\":\"text\",\"text\":\"tool=0:a\\u0000b\"}]}}");
  chk_handle(s, "call_escape_utf8",
             "{\"jsonrpc\":\"2.0\",\"id\":82,\"method\":\"tools/call\",\"params\":{\"name\":\"check\",\"arguments\":{\"source\":\"ESCAPE\"}}}",
             "{\"jsonrpc\":\"2.0\",\"id\":82,\"result\":{\"content\":[{\"type\":\"text\",\"text\":\"\\\"\\\\\\b\\f\\n\\r\\t\\u0000\\u0001\\u001f\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80\"}]}}");
  chk_true("call_escape_valid_json",
           is_valid_json(mcp_resp_data(s), mcp_resp_len(s)));

  chk_handle(s, "call_bad_utf8",
             "{\"jsonrpc\":\"2.0\",\"id\":83,\"method\":\"tools/call\",\"params\":{\"name\":\"name\",\"arguments\":{\"name\":\"BADUTF8\"}}}",
             "{\"jsonrpc\":\"2.0\",\"id\":83,\"result\":{\"content\":[{\"type\":\"text\",\"text\":\"tool output is not valid UTF-8\"}],\"isError\":true}}");
  chk_handle(s, "call_surrogate_utf8",
             "{\"jsonrpc\":\"2.0\",\"id\":84,\"method\":\"tools/call\",\"params\":{\"name\":\"name\",\"arguments\":{\"name\":\"SURROGATE\"}}}",
             "{\"jsonrpc\":\"2.0\",\"id\":84,\"result\":{\"content\":[{\"type\":\"text\",\"text\":\"tool output is not valid UTF-8\"}],\"isError\":true}}");

  /* Exact 8 MiB succeeds; 8 MiB + 1 returns isError: true with overflow hint. */
  {
    const char *req_exact =
      "{\"jsonrpc\":\"2.0\",\"id\":85,\"method\":\"tools/call\",\"params\":{\"name\":\"check\",\"arguments\":{\"source\":\"EXACT8MB\"}}}";
    const char *head = "{\"jsonrpc\":\"2.0\",\"id\":85,\"result\":{\"content\":[{\"type\":\"text\",\"text\":\"";
    const char *tail = "\"}]}}";
    size_t hlen = strlen(head);
    size_t tlen = strlen(tail);
    int has = mcp_handle(s, req_exact, strlen(req_exact));
    const char *d = mcp_resp_data(s);
    size_t n = mcp_resp_len(s);
    chk_true("call_exact_8mb_ok",
             has == 1 &&
             n == hlen + (size_t)MCP_RESPONSE_MAX + tlen &&
             memcmp(d, head, hlen) == 0 &&
             d[hlen] == 'a' &&
             d[hlen + (size_t)MCP_RESPONSE_MAX - 1u] == 'a' &&
             memcmp(d + hlen + (size_t)MCP_RESPONSE_MAX, tail, tlen) == 0 &&
             mcp_arena_live(s) == 0u);
  }
  chk_handle(s, "call_over_8mb_chunked",
             "{\"jsonrpc\":\"2.0\",\"id\":86,\"method\":\"tools/call\",\"params\":{\"name\":\"check\",\"arguments\":{\"source\":\"OVER8MB\"}}}",
             "{\"jsonrpc\":\"2.0\",\"id\":86,\"result\":{\"content\":[{\"type\":\"text\",\"text\":\"response exceeds the 8 MiB limit (MCP_RESPONSE_MAX = 8388608 bytes)\"}],\"isError\":true}}");
  chk_true("resp_cap_reclaimed_after_8mb", mcp_resp_cap(s) <= 65536u);
  chk_handle(s, "call_over_8mb_once",
             "{\"jsonrpc\":\"2.0\",\"id\":87,\"method\":\"tools/call\",\"params\":{\"name\":\"check\",\"arguments\":{\"source\":\"OVER8MB_ONCE\"}}}",
             "{\"jsonrpc\":\"2.0\",\"id\":87,\"result\":{\"content\":[{\"type\":\"text\",\"text\":\"response exceeds the 8 MiB limit (MCP_RESPONSE_MAX = 8388608 bytes)\"}],\"isError\":true}}");

  /* Unknown request methods -> -32601. */
  chk_handle(s, "unknown_resources",
             "{\"jsonrpc\":\"2.0\",\"id\":90,\"method\":\"resources/list\"}",
             "{\"jsonrpc\":\"2.0\",\"id\":90,\"error\":{\"code\":-32601,\"message\":\"Method not found\"}}");
  chk_handle(s, "unknown_empty_method",
             "{\"jsonrpc\":\"2.0\",\"id\":\"u1\",\"method\":\"\"}",
             "{\"jsonrpc\":\"2.0\",\"id\":\"u1\",\"error\":{\"code\":-32601,\"message\":\"Method not found\"}}");
}

static char *read_stream_all(FILE *f, size_t *out_len) {
  long sz;
  char *buf;
  size_t n;
  if (fflush(f) != 0 || fseek(f, 0L, SEEK_END) != 0)
    return NULL;
  sz = ftell(f);
  if (sz < 0)
    return NULL;
  rewind(f);
  buf = (char *)malloc((size_t)sz + 1u);
  if (buf == NULL)
    return NULL;
  n = sz > 0 ? fread(buf, 1u, (size_t)sz, f) : 0u;
  buf[n] = '\0';
  *out_len = n;
  return buf;
}

static void test_framing(McpServer *s) {
  /* 1. Empty stdin EOF -> rc 0, 0 bytes out. */
  {
    FILE *in = tmpfile();
    FILE *out = tmpfile();
    int rc;
    size_t n = 0u;
    char *got;
    chk_true("frame_empty_files", in != NULL && out != NULL);
    if (in != NULL && out != NULL) {
      rc = mcp_serve(s, in, out);
      got = read_stream_all(out, &n);
      chk_true("frame_empty_eof", rc == 0 && got != NULL && n == 0u);
      free(got);
    }
    if (in != NULL) fclose(in);
    if (out != NULL) fclose(out);
  }

  /* 2. LF, CRLF, notification (silent), empty line, CRLF empty, embedded NUL,
        and non-empty final line without LF at EOF. */
  {
    FILE *in = tmpfile();
    FILE *out = tmpfile();
    const char *p1 = "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\"}\n";
    const char *p2 = "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"ping\"}\r\n";
    const char *p3 = "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}\n";
    const char *p4 = "\n";
    const char *p5 = "\r\n";
    const char p6[] = {'{', '"', 'a', '"', ':', '"', 0, '"', '}', '\n'};
    const char *p7 = "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"ping\"}";
    const char *want =
      "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":{}}\n"
      "{\"jsonrpc\":\"2.0\",\"id\":2,\"result\":{}}\n"
      "{\"jsonrpc\":\"2.0\",\"id\":null,\"error\":{\"code\":-32700,\"message\":\"Parse error\"}}\n"
      "{\"jsonrpc\":\"2.0\",\"id\":null,\"error\":{\"code\":-32700,\"message\":\"Parse error\"}}\n"
      "{\"jsonrpc\":\"2.0\",\"id\":null,\"error\":{\"code\":-32700,\"message\":\"Parse error\"}}\n"
      "{\"jsonrpc\":\"2.0\",\"id\":3,\"result\":{}}\n";
    chk_true("frame_mix_files", in != NULL && out != NULL);
    if (in != NULL && out != NULL) {
      int rc;
      size_t n = 0u;
      char *got;
      fwrite(p1, 1u, strlen(p1), in);
      fwrite(p2, 1u, strlen(p2), in);
      fwrite(p3, 1u, strlen(p3), in);
      fwrite(p4, 1u, strlen(p4), in);
      fwrite(p5, 1u, strlen(p5), in);
      fwrite(p6, 1u, sizeof(p6), in);
      fwrite(p7, 1u, strlen(p7), in);
      rewind(in);
      rc = mcp_serve(s, in, out);
      got = read_stream_all(out, &n);
      chk_true("frame_mix_rc", rc == 0 && got != NULL);
      if (got != NULL)
        chk_eq_str("frame_mix_out", got, n, want);
      free(got);
    }
    if (in != NULL) fclose(in);
    if (out != NULL) fclose(out);
  }

  /* 3. Exact MCP_LINE_MAX (LF and CRLF inside cap), MCP_LINE_MAX + CR (over),
        big over-cap line + recovery on next line, and over-cap at EOF. */
  {
    FILE *in = tmpfile();
    FILE *out = tmpfile();
    const char *ping1 = "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\"}";
    const char *ping2 = "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"ping\"}";
    const char *ping3 = "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"ping\"}\n";
    size_t p1len = strlen(ping1);
    size_t p2len = strlen(ping2);
    char spaces[4096];
    memset(spaces, ' ', sizeof(spaces));
    chk_true("frame_cap_files", in != NULL && out != NULL);
    if (in != NULL && out != NULL) {
      size_t left;
      int rc;
      size_t n = 0u;
      char *got;
      const char *want =
        "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":{}}\n"
        "{\"jsonrpc\":\"2.0\",\"id\":2,\"result\":{}}\n"
        "{\"jsonrpc\":\"2.0\",\"id\":null,\"error\":{\"code\":-32600,\"message\":\"Invalid Request\"}}\n"
        "{\"jsonrpc\":\"2.0\",\"id\":null,\"error\":{\"code\":-32600,\"message\":\"Invalid Request\"}}\n"
        "{\"jsonrpc\":\"2.0\",\"id\":3,\"result\":{}}\n"
        "{\"jsonrpc\":\"2.0\",\"id\":null,\"error\":{\"code\":-32600,\"message\":\"Invalid Request\"}}\n";

      /* Line 1: exact MCP_LINE_MAX bytes + LF -> ok. */
      left = (size_t)MCP_LINE_MAX - p1len;
      while (left > 0u) {
        size_t step = left > sizeof(spaces) ? sizeof(spaces) : left;
        fwrite(spaces, 1u, step, in);
        left -= step;
      }
      fwrite(ping1, 1u, p1len, in);
      fputc('\n', in);

      /* Line 2: MCP_LINE_MAX - 1 bytes + CR + LF (total MCP_LINE_MAX) -> ok. */
      left = (size_t)MCP_LINE_MAX - 1u - p2len;
      while (left > 0u) {
        size_t step = left > sizeof(spaces) ? sizeof(spaces) : left;
        fwrite(spaces, 1u, step, in);
        left -= step;
      }
      fwrite(ping2, 1u, p2len, in);
      fwrite("\r\n", 1u, 2u, in);

      /* Line 3: MCP_LINE_MAX bytes + CR + LF (total MCP_LINE_MAX + 1) -> -32600. */
      left = (size_t)MCP_LINE_MAX;
      while (left > 0u) {
        size_t step = left > sizeof(spaces) ? sizeof(spaces) : left;
        fwrite(spaces, 1u, step, in);
        left -= step;
      }
      fwrite("\r\n", 1u, 2u, in);

      /* Line 4: MCP_LINE_MAX spaces + valid JSON ping + LF -> -32600 and tail discarded. */
      left = (size_t)MCP_LINE_MAX;
      while (left > 0u) {
        size_t step = left > sizeof(spaces) ? sizeof(spaces) : left;
        fwrite(spaces, 1u, step, in);
        left -= step;
      }
      {
        const char *poison = "{\"jsonrpc\":\"2.0\",\"id\":999,\"method\":\"ping\"}\n";
        fwrite(poison, 1u, strlen(poison), in);
      }

      /* Line 5: normal ping after discard -> ok. */
      fwrite(ping3, 1u, strlen(ping3), in);

      /* Line 6: MCP_LINE_MAX + 100 bytes at EOF (no LF) -> -32600, rc 0. */
      left = (size_t)MCP_LINE_MAX + 100u;
      while (left > 0u) {
        size_t step = left > sizeof(spaces) ? sizeof(spaces) : left;
        fwrite(spaces, 1u, step, in);
        left -= step;
      }

      rewind(in);
      rc = mcp_serve(s, in, out);
      got = read_stream_all(out, &n);
      chk_true("frame_cap_rc", rc == 0 && got != NULL);
      if (got != NULL)
        chk_eq_str("frame_cap_out", got, n, want);
      free(got);
    }
    if (in != NULL) fclose(in);
    if (out != NULL) fclose(out);
  }

  /* 4. Write error on read-only output stream -> returns 2. */
  {
    FILE *in = tmpfile();
    FILE *ro = fopen("/dev/null", "rb");
    const char *p = "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\"}\n";
    chk_true("frame_write_err_files", in != NULL && ro != NULL);
    if (in != NULL && ro != NULL) {
      int rc;
      fwrite(p, 1u, strlen(p), in);
      rewind(in);
      rc = mcp_serve(s, in, ro);
      chk_true("frame_write_err_rc2", rc == 2);
    }
    if (in != NULL) fclose(in);
    if (ro != NULL) fclose(ro);
  }

  /* 5. Notification on read-only output stream writes nothing -> returns 0. */
  {
    FILE *in = tmpfile();
    FILE *ro = fopen("/dev/null", "rb");
    const char *p = "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}\n";
    chk_true("frame_notify_ro_files", in != NULL && ro != NULL);
    if (in != NULL && ro != NULL) {
      int rc;
      fwrite(p, 1u, strlen(p), in);
      rewind(in);
      rc = mcp_serve(s, in, ro);
      chk_true("frame_notify_ro_rc0", rc == 0);
    }
    if (in != NULL) fclose(in);
    if (ro != NULL) fclose(ro);
  }
}

static void test_long_sequence(void) {
  FakeCtx fc;
  McpConfig cfg;
  McpServer srv;
  int i;
  int all_ok = 1;
  static const char *const reqs[6] = {
    "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2025-11-25\",\"capabilities\":{},\"clientInfo\":{\"name\":\"loop\",\"version\":\"1\"}}}",
    "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}",
    "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"ping\"}",
    "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"tools/list\"}",
    "{\"jsonrpc\":\"2.0\",\"id\":4,\"method\":\"tools/call\",\"params\":{\"name\":\"name\",\"arguments\":{\"name\":\"loop\"}}}",
    "not json"
  };

  memset(&fc, 0, sizeof(fc));
  cfg.tool = fake_tool;
  cfg.tool_ctx = &fc;
  cfg.version = "0.7.0-loop";
  mcp_server_init(&srv, &cfg);

  for (i = 0; i < 10000; i++) {
    const char *line = reqs[i % 6];
    int has = mcp_handle(&srv, line, strlen(line));
    int expect_has = (i % 6) != 1;
    if (has != expect_has || mcp_arena_live(&srv) != 0u) {
      all_ok = 0;
      break;
    }
  }
  chk_true("long_seq_10k_ok", all_ok);
  chk_true("long_seq_arena_live_0", mcp_arena_live(&srv) == 0u);
  chk_true("long_seq_arena_peak_bounded",
           mcp_arena_peak(&srv) > 0u && mcp_arena_peak(&srv) <= 262144u);
  chk_true("long_seq_resp_cap_bounded", mcp_resp_cap(&srv) <= 65536u);
  mcp_server_free(&srv);
}

/* Run the real CLI in a fresh directory. Give both commands the same
   name for the source. The MCP server must not open a database. */
static int source_run(const char *langc, const char *dir, const char *tool,
                      FILE *in, FILE *out, FILE *err) {
  pid_t child, done;
  int status = 0;
  if (fflush(in) != 0 || fseek(in, 0L, SEEK_SET) != 0) return -1;
  child = fork();
  if (child == 0) {
    if (chdir(dir) != 0 ||
        dup2(fileno(in), STDIN_FILENO) < 0 ||
        dup2(fileno(out), STDOUT_FILENO) < 0 ||
        dup2(fileno(err), STDERR_FILENO) < 0) _exit(127);
    if (tool == NULL)
      execl(langc, "langc", "--db", "missing.db", "mcp", (char *)NULL);
    else if (strcmp(tool, "check_json") == 0)
      execl(langc, "langc", "check", "--json", "source.lang", (char *)NULL);
    else
      execl(langc, "langc", "fmt", "source.lang", (char *)NULL);
    _exit(127);
  }
  if (child < 0) return -1;
  do {
    done = waitpid(child, &status, 0);
  } while (done < 0 && errno == EINTR);
  return done == child && WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

static int source_quote(FILE *f, const char *text, size_t len) {
  size_t n = json_quoted_len(text, len);
  char *quoted = (char *)malloc(n);
  int ok;
  if (quoted == NULL) return 0;
  json_quote(text, len, quoted);
  ok = fwrite(quoted, 1u, n, f) == n;
  free(quoted);
  return ok;
}

/* Compare a complete response, including LF and the absence of extra
   fields. For fmt errors the CLI writes the diagnostic to stderr. */
static int source_case(const char *langc, const char *dir, const char *file,
                       const char *tool, const char *src, size_t len, int expected) {
  FILE *input = tmpfile(), *out = tmpfile(), *err = tmpfile();
  FILE *want = tmpfile(), *reply = tmpfile(), *noise = tmpfile();
  FILE *f = NULL;
  char *data = NULL, *actual = NULL, *text = NULL, *source = NULL;
  size_t n = 0u, size = 0u, bytes = 0u, after = 0u;
  int rc, ok = 0;
  if (!input || !out || !err || !want || !reply || !noise) goto done;
  f = fopen(file, "wb");
  if (!f || fwrite(src, 1u, len, f) != len) goto done;
  rc = fclose(f);
  f = NULL;
  if (rc != 0) goto done;
  rc = source_run(langc, dir, tool, input, out, err);
  if (rc != expected) goto done;
  text = read_stream_all(rc && strcmp(tool, "fmt") == 0 ? err : out, &n);
  if (!text || (rc && n == 0u)) goto done;
  if (fprintf(input, "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\","
              "\"params\":{\"name\":\"%s\",\"arguments\":{\"source\":", tool) < 0 ||
      !source_quote(input, src, len) || fputs("}}}\n", input) < 0) goto done;
  if (fputs("{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":{\"content\":["
            "{\"type\":\"text\",\"text\":", want) < 0 ||
      !source_quote(want, text, n) ||
      fputs(rc ? "}],\"isError\":true}}\n" : "}]}}\n", want) < 0) goto done;
  if (source_run(langc, dir, NULL, input, reply, noise) != 0 ||
      fseek(noise, 0L, SEEK_END) != 0 || ftell(noise) != 0L) goto done;
  data = read_stream_all(want, &size);
  actual = read_stream_all(reply, &bytes);
  f = fopen(file, "rb");
  if (!f) goto done;
  source = read_stream_all(f, &after);
  ok = source && after == len && memcmp(source, src, len) == 0 &&
       data && actual && size == bytes && memcmp(data, actual, size) == 0;
done:
  free(data);
  free(actual);
  free(text);
  free(source);
  if (f) fclose(f);
  if (input) fclose(input);
  if (out) fclose(out);
  if (err) fclose(err);
  if (want) fclose(want);
  if (reply) fclose(reply);
  if (noise) fclose(noise);
  return ok;
}

static void test_inline(const char *temp) {
  static const char *const tools[] = {"check_json", "fmt"};
  static const struct {
    const char *label;
    const char *src;
    size_t len;
    int rc[2];
  } cases[] = {
    {"empty", "", 0u, {0, 0}},
    {"spacing", "def  x : Nat  := 1\n", 0u, {0, 0}},
    {"name", "def x : Nat := absent\n", 0u, {1, 0}},
    {"type", "def x : Nat := true\n", 0u, {1, 0}},
    {"parse", "def x : Nat :=\n", 0u, {1, 1}},
    {"nul", "\0abc", 4u, {1, 1}},
    {"quote", "def q : Text := \"\\\"\\n\"\n", 0u, {0, 0}}
  };
  static const char start[] = "def x : Text := \"\xc3\xa9\"\n";
  size_t cap = 1048576u, i, j;
  char cwd[4096], langc[4128], dir[4096], file[4128], label[80];
  char *big;
  int n = snprintf(dir, sizeof(dir), "%s/mcp-src.XXXXXX", temp);
  int ready = n > 0 && (size_t)n < sizeof(dir) &&
              getcwd(cwd, sizeof(cwd)) != NULL && mkdtemp(dir) != NULL;
  chk_true("source_dir", ready);
  if (!ready) return;
  snprintf(langc, sizeof(langc), "%s/build/langc", cwd);
  snprintf(file, sizeof(file), "%s/source.lang", dir);
  big = (char *)malloc(cap + 1u);
  chk_true("source_alloc", big != NULL);
  if (big) {
    memset(big, ' ', cap + 1u);
    memcpy(big, start, sizeof(start) - 1u);
  }
  for (i = 0u; i < sizeof(tools) / sizeof(tools[0]); i++) {
    for (j = 0u; j < sizeof(cases) / sizeof(cases[0]); j++) {
      size_t len = cases[j].len ? cases[j].len : strlen(cases[j].src);
      snprintf(label, sizeof(label), "%s_cli_%s", tools[i], cases[j].label);
      chk_true(label, source_case(langc, dir, file, tools[i], cases[j].src,
                                  len, cases[j].rc[i]));
    }
    snprintf(label, sizeof(label), "%s_cli_exact", tools[i]);
    chk_true(label, big && source_case(langc, dir, file, tools[i], big, cap, 0));
    snprintf(label, sizeof(label), "%s_cli_over", tools[i]);
    chk_true(label, big && source_case(langc, dir, file, tools[i], big, cap + 1u, 2));
  }
  free(big);
  /* Any database or other file prevents removal of this directory. */
  chk_true("source_no_db", unlink(file) == 0 && rmdir(dir) == 0);
}

int main(int argc, char **argv) {
  FakeCtx fc;
  McpConfig cfg;
  McpServer srv;
  int inline_run = argc == 3 && strcmp(argv[1], "--inline") == 0;

  if (argc != 1 && !inline_run) {
    fprintf(stderr, "usage: mcptool [--inline FILE]\n");
    return 2;
  }

  memset(&fc, 0, sizeof(fc));
  cfg.tool = fake_tool;
  cfg.tool_ctx = &fc;
  cfg.version = "0.7.0-test";
  mcp_server_init(&srv, &cfg);

  test_methods_and_tools(&srv, &fc);
  test_parse_errors(&srv);
  test_invalid_requests(&srv);
  test_notifications_and_ids(&srv);
  test_framing(&srv);
  mcp_server_free(&srv);

  test_long_sequence();
  if (inline_run)
    test_inline(argv[2]);

  printf("mcptool: %d/%d checks passed\n", g_passed, g_total);
  return g_passed == g_total ? 0 : 1;
}
