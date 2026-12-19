# MCP server (`langc mcp`)

`langc [--db PATH] mcp` runs a stdio Model Context Protocol (MCP) server in
C (Q-S7-7 to Q-S7-10 (a)). Each incoming JSON-RPC 2.0 request is one bounded
cocell step. When `--db PATH` is omitted, the database path defaults to
`errand.db` in the current working directory (same as `langc query`).

[server.json](../server.json) is the registry draft for this stdio
server. Its version matches `serverInfo.version`. The local command is
`langc mcp`. The draft has no package or remote transport. The
[HTTP service](SERVICE.md) has a separate API. It does not serve MCP.
Publication needs the user's approval.

Implementation placement (Q-S7-7 (a)):

- `src/mcp_proto.c`: line framing, host `JsonSink` over `json_parse`,
  JSON-RPC 2.0 dispatch and JSON writer. It depends on `src/front/json.c`
  only: it does not depend on SQLite, the parser or the checker.
  `test/mcptool.c` tests it under strict UBSan.
- `src/mcp.c` selects the query, checker or formatter. Only a query
  can index the table of query forms. The source tools use the same
  checker and formatter functions as the CLI.
  The query tools and the HTTP preview use the same read-only
  `query_guest` function in `src/db/query.c`.
- TinyCC builds `build/langc` and `build/langc-fault`. The
  `check-clang` target also checks both MCP source files.

## 1. Protocol revision (pinned in S7 U6)

The user pinned these revisions on 2026-12-10 in S7 U6. See
[PLAN](PLAN.md), Q-S7-8 and section 9.

- Supported `protocolVersion` strings, latest first: `2025-11-25`,
  `2025-06-18`. The server's latest revision is `2025-11-25`.
- The server does not claim `2026-07-28`. U1 and U6 could not read the
  `2026-07-28` lifecycle pages (both reads were stopped by safeguards). The
  server does not claim `2025-03-26` or `2024-11-05`, because `2025-03-26`
  has JSON-RPC batches and this server refuses batches (section 2).
- Negotiation: when the client sends a supported string, the result echoes
  that string. When the client sends any other string, the result gives the
  server's latest revision (`2025-11-25`). The server does not return an
  error for an unknown revision string. The client decides to continue or
  to disconnect.
- Required `initialize` params: an object with `protocolVersion` (string),
  `capabilities` (object) and `clientInfo` (object with string `name` and
  string `version`). A missing or wrong-type field returns `-32602`. Other
  keys (for example `_meta` or `clientInfo.title`) are accepted and ignored.
- Pre-initialization gating: none. The server keeps no session state
  (Q-S7-10 (a): one request is one step). It answers `ping`, `tools/list`
  and `tools/call` before or after `initialize`. The specification tells
  the client not to send requests other than `ping` before the `initialize`
  answer; the server does not enforce this.

## 2. Transport and framing

- Transport: MCP stdio over JSON-RPC 2.0 (Q-S7-8 (a)).
- Framing: one JSON-RPC 2.0 message per LF-delimited (`0x0A`) UTF-8 line on
  stdin. A trailing `CR` (`0x0D`) before `LF` is stripped. Embedded
  unescaped newlines are not valid inside a message. If non-empty bytes
  precede EOF without a trailing `LF`, the server processes that final
  message and then exits 0 on EOF.
- Output discipline: stdout carries protocol JSON-RPC responses only, one
  compact single-line JSON object terminated by `LF` and flushed after each
  response. Stderr stays empty during normal operation.
- Exit codes:
  - `0`: clean shutdown on stdin EOF.
  - `2`: CLI usage error before entering the server loop (bad or repeated
    prefix flag, or extra arguments; `diag_print` and `usage` print to
    stderr), or a fatal host write error on stdout. `langc mcp` keeps the
    default `SIGPIPE` action: when stdout is a closed pipe, the write stops
    the process with `SIGPIPE` (shell status 141), unless the parent
    process ignores that signal.
  - Protocol errors and tool execution faults do not stop the server and do
    not change the exit code.
- Line size bound: `MCP_LINE_MAX = 4194304` bytes (4 MiB, excluding the
  terminating `LF`). If a line exceeds `MCP_LINE_MAX`, the server discards
  the remaining bytes up to and including the next `LF` (or EOF) in bounded
  pieces, writes a `-32600` (`Invalid Request`) error with `"id": null`, and
  continues to the next line.
- JSON nesting bound: `512` levels (enforced by `json_parse`). Deeper
  nesting, invalid UTF-8, duplicate object keys or malformed JSON returns
  `-32700` (`Parse error`) with `"id": null`.
- Batch requests: a top-level JSON array returns `-32600` (`Invalid
  Request`) with `"id": null` (Q-S7-8 (a)). Any other top-level non-object
  value also returns `-32600` with `"id": null`.
- Envelope fields: `"jsonrpc"` must be `"2.0"` and `"method"` must be a
  string. When `"id"` is present, it must be a string or an integer number
  (requests with `"id": null` or other `"id"` types return `-32600` with
  `"id": null`). Omitting `"id"` marks a notification.

## 3. Methods

The server exposes tools only (`"capabilities": {"tools": {}}`). It does not
implement resources, prompts, logging or sampling (Q-S7-8 (a)).

| Method | Kind | Params | Result |
|---|---|---|---|
| `initialize` | Request | Object with `protocolVersion`, `capabilities` and `clientInfo` (section 1) | `{"protocolVersion": "<negotiated, section 1>", "capabilities": {"tools": {}}, "serverInfo": {"name": "langc", "version": "<version>"}}` |
| `notifications/initialized` | Notification | Omitted or object | No response |
| `ping` | Request | Omitted or object | `{}` |
| `tools/list` | Request | Omitted or object | `{"tools": [...]}` (the 11 tools in fixed order, section 5) |
| `tools/call` | Request | `{"name": "<tool>", "arguments": {...}}` (`arguments` optional, defaults to `{}`) | `{"content": [{"type": "text", "text": "..."}]}` plus `"isError": true` on refusal or fault |

Additional dispatch rules:

- Any notification (no `"id"` field), including `notifications/initialized`
  and unknown notifications, produces no output on stdout. One exception:
  a message without `"id"` that fails the `jsonrpc` or `method` check gets
  `-32600` with `"id": null` (the `-32600` row in section 4).
- Any request (with `"id"`) naming a method outside the table returns
  `-32601` (`Method not found`).
- In the `initialize` result, `serverInfo.version` is `"0.9.0"`.

## 4. Error codes

Protocol errors return `{"jsonrpc":"2.0","id":<id>,"error":{"code":<N>,"message":"<text>"}}`:

| Code | Name | Trigger | `id` in response |
|---|---|---|---|
| `-32700` | Parse error | Malformed JSON, invalid UTF-8, duplicate keys or nesting > 512 | `null` |
| `-32600` | Invalid Request | Line > `MCP_LINE_MAX`, top-level array (batch), top-level non-object, missing or non-`"2.0"` `jsonrpc`, missing or non-string `method`, invalid `id` type | `null` (or request `id` if valid) |
| `-32601` | Method not found | Unknown `method` on a request | Request `id` |
| `-32602` | Invalid params | Wrong `params` type for a method, unknown tool `name` in `tools/call`, non-object `arguments`, missing required argument, wrong argument type or unexpected extra argument key | Request `id` |
| `-32603` | Internal error | Host out of memory in the protocol layer | `null` |

Tool execution faults are not JSON-RPC errors. Missing database files,
query faults (`no name`, `bad hash`, `no def`, `bad signature`), source
refusals, a NUL in a tool 1 to 9 argument (`USAGE`), source larger
than `SOURCE_MAX_BYTES` (1 MiB, `IO_SIZE`), tool
output that is not valid UTF-8, a tool output memory stream that cannot be
opened (`OOM`) and `MCP_RESPONSE_MAX` overflow return a normal JSON-RPC
`"result"` with `"isError": true` (section 6).

## 5. Tools and input schemas

`tools/list` returns 11 tools in a fixed order. Tools 1 to 8 correspond
to `QUERY_FORMS` in `src/db/query.c`. Tools 9 to 11 take one `source`
string. The limit is 1,048,576 bytes after JSON decoding. The tools
use the name `source.lang` for diagnostics. They accept no path and
write no file. Every schema sets `"additionalProperties": false`.

### 5.1 `name`

- CLI parity: `langc [--db PATH] query name <name>`
- Description: Look up a definition by name in namespace `program`.
- Input schema:

```json
{
  "type": "object",
  "properties": {
    "name": { "type": "string" }
  },
  "required": ["name"],
  "additionalProperties": false
}
```

### 5.2 `hash`

- CLI parity: `langc [--db PATH] query hash <hash>`
- Description: Look up a definition row by its 64-character hex hash.
- Input schema:

```json
{
  "type": "object",
  "properties": {
    "hash": { "type": "string" }
  },
  "required": ["hash"],
  "additionalProperties": false
}
```

### 5.3 `refs`

- CLI parity: `langc [--db PATH] query refs <hash>`
- Description: List direct references from the 64-character hex hash.
- Input schema:

```json
{
  "type": "object",
  "properties": {
    "hash": { "type": "string" }
  },
  "required": ["hash"],
  "additionalProperties": false
}
```

### 5.4 `dependents`

- CLI parity: `langc [--db PATH] query dependents <hash>`
- Description: List transitive named dependents of the 64-character hex hash.
- Input schema:

```json
{
  "type": "object",
  "properties": {
    "hash": { "type": "string" }
  },
  "required": ["hash"],
  "additionalProperties": false
}
```

### 5.5 `history`

- CLI parity: `langc [--db PATH] query history <name>`
- Description: List `txlog` rows mentioning a definition name, oldest first.
- Input schema:

```json
{
  "type": "object",
  "properties": {
    "name": { "type": "string" }
  },
  "required": ["name"],
  "additionalProperties": false
}
```

### 5.6 `callers`

- CLI parity: `langc [--db PATH] query callers <target>`
- Description: List direct 1-hop named callers of a definition (name or
  64-character hex hash).
- Input schema:

```json
{
  "type": "object",
  "properties": {
    "target": { "type": "string" }
  },
  "required": ["target"],
  "additionalProperties": false
}
```

### 5.7 `type`

- CLI parity: `langc [--db PATH] query type <target>`
- Description: Print the type and type hash of a definition (name or
  64-character hex hash).
- Input schema:

```json
{
  "type": "object",
  "properties": {
    "target": { "type": "string" }
  },
  "required": ["target"],
  "additionalProperties": false
}
```

### 5.8 `find_by_signature`

- CLI parity: `langc [--db PATH] query find-by-signature <signature>`
- Description: Find named term definitions whose normalized type hash
  matches an errand-lang type expression.
- Input schema:

```json
{
  "type": "object",
  "properties": {
    "signature": { "type": "string" }
  },
  "required": ["signature"],
  "additionalProperties": false
}
```

### 5.9 `check`

Both `check` and `check_json` require self-contained source. They refuse
file imports with `IMPORT_SOURCE`. Use the CLI to check a local file graph.
The `fmt` tool formats import statements without opening any files.

- CLI parity: `langc check <file>` (on in-memory source text; guest mode;
  does not open the database)
- Description: Parse and type-check an errand-lang program and report entry
  and serve bounds.
- A check parse diagnostic names the source `source.lang`.
- Input schema:

```json
{
  "type": "object",
  "properties": {
    "source": { "type": "string" }
  },
  "required": ["source"],
  "additionalProperties": false
}
```

### 5.10 `check_json`

Use the schema in section 5.9. The server checks the program in guest
mode, as for `langc check --json source.lang`. The text contains the
single [errand-check-v1](CHECK-JSON.md) JSON line, including the final
LF. This rule also applies to a refusal and to `IO_SIZE`. Decode the
text as JSON to read the counts, entries and diagnostics.

### 5.11 `fmt`

Use the schema in section 5.9. The server formats the program as for
`langc fmt source.lang`. For example, the arguments
`{"source":"def  x : Nat  := 1\n"}` give the text
`"def x : Nat := 1\n"`. Compare this text with the input to check
the format. There is no `fmt_check` tool or `check` argument.

## 6. Output bytes rule

Every `tools/call` response uses text content only (no `structuredContent`,
Q-S7-9 (a)):

- Success (`rc == 0`):
  `{"content": [{"type": "text", "text": "<bytes>"}]}`
- Refusal, query fault, database open failure, argument refusal, tool
  output fault or response overflow:
  `{"content": [{"type": "text", "text": "<bytes>"}], "isError": true}`

Exact CLI parity rules:

- Query tools 1 to 8 on exit 0: `text` holds the exact stdout bytes printed
  by `langc [--db PATH] query FORM ARG` (zero or more JSONL lines).
- Query tools 1 to 8 on exit 1 (query fault): `isError` is `true` and
  `text` holds the exact JSON fault line printed to stdout by `langc query`.
- Query tools 1 to 8 on exit 2 (database open error): `isError` is `true`
  and `text` holds the exact `diag_print` diagnostic line (`langc: DB: ...`).
- `check` on exit 0: `text` holds the exact stdout bytes printed by
  `langc check FILE` (`entry ...` and `serve ...` summary lines in source
  order followed by `ok\n`).
- `check` on exit 1 (parse or check refusal): `isError` is `true` and `text`
  holds the exact `diag_print` refusal text.
- `check` on exit 2 (source larger than `SOURCE_MAX_BYTES`, 1 MiB):
  `isError` is `true` and `text` holds the `diag_print` line
  (`langc: IO_SIZE: ...`).
- Tools 1 to 9 refuse an argument that holds a NUL byte before the tool
  runs: `isError` is `true` and `text` holds the line
  `langc: USAGE: -: the argument holds a NUL byte`.
- `check_json` returns the exact CLI stdout line. It never appends a
  second diagnostic. `fmt` returns the canonical CLI stdout on success
  and the CLI diagnostic on failure. Both tools set `isError` to `true`
  on a nonzero CLI status. Both use the decoded length, including
  embedded NUL bytes, as for a file with the same content.

Tool output is captured into a memory stream (`open_memstream`, verified
under `$(TCC)` in `src/db/export.c`) and JSON-escaped into `text`.

## 7. Step isolation and bounds

Each incoming request line runs as one isolated step (Q-S7-10 (a)):

- Input line cap: `MCP_LINE_MAX = 4194304` bytes (4 MiB). Excess bytes are
  discarded up to the next `LF`, the server answers `-32600` (`id: null`),
  and the next line starts cleanly.
- Per-step memory: each `tools/call` initializes a fresh `Arena` (reloading
  the domain `Machine` as needed; a full check reload takes approximately
  0.02 s) and calls `arena_release` before returning to the read loop.
- Per-step database handle: each query `tools/call` opens the database
  read-only (`DB_OPEN_READ`), runs the query, and calls `db_close` before
  returning the answer. The three source tools do not open the database.
- Response cap: `MCP_RESPONSE_MAX = 8388608` bytes (8 MiB) on the captured
  tool output text. If tool output exceeds `MCP_RESPONSE_MAX`, the server
  releases the buffer and returns `isError: true` with a short text hint
  stating that the response exceeded the 8 MiB limit.
- Termination: stdin EOF exits 0 with zero leaked arenas or database
  handles.
