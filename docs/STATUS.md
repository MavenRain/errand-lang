# errand-lang status

Slices S0 to S8 are complete. S9 is in progress. See
[PORTS](PORTS.md) for the current hook status and [PLAN](PLAN.md)
for each unit. S10 and S11 remain open.

## Implemented

- Cubical TT kernel and R1 checker (S2): dependent functions and pairs (`Pi`,
  `Sigma`), universes, inductive families (F1 to F15, general W-types),
  paths, `hcomp`, `transp`, `Glue`, `unglue`, and totality checks (`def rec`
  is refused).
- Content-addressed SQLite codebase (S3): Poseidon2 over BN254 Fr, atomic
  `add`, read-only `export`, constant-time `rename`, and 8 `query` forms
  (`name`, `hash`, `refs`, `callers`, `type`, `dependents`,
  `find-by-signature`, `history`).
- Base groups and `Script` cell monad (S4, S5): B1 values, B2 collections,
  B3 text, B4 text patterns, B5 JSON, B6 paths and files, B7 processes, B8
  environment and signals, B9 time, B10 crypto, and B11 HTTP/HTTPS over
  BearSSL 0.6; `Entry` runner with declared memory budget and cleanup bound.
- UB-free C99 backend and native execution (S6): Core to C99 lowering,
  in-memory libtcc `langc run`, standalone `langc build` linked with
  `build/rt/librt.a` (`RT_ABI_VERSION 5u`), and `--c99` output.
- Streaming `Serve` cocell and MCP server (S7): `Frame`, `StdinFrame`,
  `StdinEnd`, and `Serve` with per-step arena and world reclaim plus state
  deep copy. The JSON-RPC 2.0 server `langc [--db PATH] mcp` started
  with 9 tools. It has 11 in S9 (`docs/MCP.md`).
- Canonical formatter (S8): `langc fmt` and `langc fmt --check` (`src/fmt.c`)
  with a lexer comment side table, structural AST equality, Core hash parity,
  and `FMT_DIFF` exit 1.
- Structured check diagnostics (S8): `langc [--kit] check --json`
  (`src/check_json.c`, schema `errand-check-v1` in `docs/CHECK-JSON.md`) with
  line and column positions, a 62-code sorted hint table pinned by sha256,
  and a fallback hint.
- Agent skill and examples (S8): `SKILL.md` with 5 graded runnable examples
  (`examples/skill/g1..g5.lang`), `AGENTS.md`, and the `README.md`
  when-to-use table.
- Offline token efficiency table (S8): `docs/TOKENS.md` with 15 pinned twin
  files (`test/tokens/g1..g5.{lang,py,rs}`), deterministic 7-rule
  pre-tokenizer `build/toktool` (`test/toktool.c`), and the on-demand
  `make tokens-twins` parity target.
- S9 reclaims arena space in eligible `Entry` and `Serve` folds.
  The MCP server adds `check_json` and `fmt` for inline source text.
- Four Errand ports have saved results in the gate. A separate
  `make ports-diff` target runs the frozen references. The port
  table is in [TOKENS](TOKENS.md). Use `ports/measure.lang` for
  weekly counts of new files.
- The [installation guide](../README.md#install-the-cli-and-skills)
  covers the CLI, agent skills, rules and optional Write reminder.
  The installer tests use temporary homes.

## Remaining work

1. Finish the S9 live checks. The Bash hook now runs in Errand.
   The agent hook still runs in Python. Keep its command until
   its own shadow passes and the user approves the change.
   See [PORTS](PORTS.md) for recovery steps.
2. Slice S10 (discovery and funding): add `FUNDING.yml`, `funding.json`,
   `llms.txt`, OpenAPI description, `langc serve` with x402, and registry
   entry (listing waits on the USER).
3. Slice S11 (measurement): reproducible weekly agent traffic, payments, and
   adoption counts.

## Known limits

- The runner checks arena growth after each `Nat` or `List` fold step
  and each `mapFold` step. It can compact live values at the growth
  threshold. A large live graph can still exceed the memory budget.
  See the fold reclamation rules in `SPEC.md`.
- Pre-tokenizer counts: `docs/TOKENS.md` and the `README.md` table report
  offline 7-rule pre-tokenizer piece counts, not BPE model tokens.
- MCP `check` keeps its plain text output. Use `check_json` for
  structured diagnostics and compare the output of `fmt` with the
  input on the client.
- Carried open items awaiting USER ruling: `test/ubtool.c` named function
  pointer declarators, `REP_CS` multi-entry check, Q-S4-21 to Q-S4-23,
  R-U8-15 (`/redirect`), and S7 U9 SPEC finding 6 (exit 126 vs 125).
- Host and toolchain limits: TinyCC `tcc_error` `exit(1)` paths inside
  `langc build` are not in the gate; Darwin UBSan standalone link emits an
  alignment warning on `__DATA,__common`.
- Fail-closed S8 U8 audit notes: `src/main.c` ignores the `check_json_write`
  return value on the file-fault path (exit stays 1 or 2); the read loop in
  `test/checkjsontool.c` has no `ferror` check (a read error becomes a schema
  failure).

## Internal boundaries

- Front end (`src/front/`): lexer with trivia side table, parser, evaluator,
  checker, pattern compiler, and C99 lowerer. Guest programs cannot use
  kit-only primitives or `def rec`.
- Codebase database (`src/db/`): SQLite storage, Poseidon2 hashing, atomic
  `add`, `export`, `rename`, and `query`.
- Runtime (`src/run/`, `build/rt/librt.a`, `build/rt/librt-fault.a`): host
  OS wrappers, arena and world reclaim, state deep copy, `Entry` and `Serve`
  loops, and BearSSL TLS. `Makefile` target `check-rt-nm` forbids MCP,
  formatter, and check-JSON symbols in both runtime archives.
- Agent tools and offline test harnesses: `src/fmt.c`, `src/check_json.c`,
  `src/mcp.c`, `src/mcp_proto.c`, `test/fmttool.c`, `test/checkjsontool.c`,
  `test/toktool.c`, and `test/mcptool.c`. `test/gate.sh` checks all tables,
  examples, and count pins without invoking `python3` or `rustc`.
