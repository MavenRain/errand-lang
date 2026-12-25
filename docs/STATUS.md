# errand-lang status

Slices S0 to S9 are complete. S10 passed its local acceptance checks
on 2026-12-18. S11 covers weekly counts.
See [PLAN](PLAN.md) for the result of each unit.

## Implemented

- Cubical TT kernel and R1 checker (S2): dependent functions and pairs (`Pi`,
  `Sigma`), universes, inductive families (F1 to F15, general W-types),
  paths, `hcomp`, `transp`, `transpBack`, `Glue`, `unglue`, and totality
  checks (`def rec` is refused).
- Transport in two directions (D2): `transpBack L phi x` moves `x : L i1` to
  `L i0`. No transport rule of the kernel reverses a line. The
  [specification](../SPEC.md) gives the rule for each type former
  (section 3.1). Existing programs may need the following changes.
  - Transport of a function now has `transpBack` on the argument when `transp`
    is on the result. The old form had `transp` along a reversed line. The
    checker refuses a program that states the old form by `refl`. Write
    `transpBack` in such a statement.
  - The second component of `fiber A B f y` now has type `Path B y (f x)`.
    For an existing proof `p : Path B (f x) y`, pass `sym p` when building
    the fiber or calling `isoCap` or `isoPath`. The section argument of
    `isoToEquiv` keeps its original direction.
  - Transport of paths in a universe still leaves the interior stuck.
    A closed `Text` value also stays stuck on an abstract line of types.
    On the constant line `fun (_ : I) => Text`, both transports return it.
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
  `make tokens-twins` parity target for the errand-lang and Python twins.
  The Rust twins are fixed text that no target compiles or runs.
- S9 reclaims arena space in eligible `Entry` and `Serve` folds.
  The MCP server adds `check_json` and `fmt` for inline source text.
- Four Errand ports have saved results in the gate. A separate
  `make ports-diff` target runs the frozen references. The port
  table is in [TOKENS](TOKENS.md). Use `ports/measure.lang` for
  weekly counts of new files.
- The [installation guide](../README.md#install-the-cli-and-skills)
  covers the CLI, agent skills, rules and optional Write reminder.
  The installer tests use temporary homes.
- Errand runs the Bash hook and the guard for Task and Agent.
  All 26 live Bash comparisons matched. The user waived the live
  observation period for the guard after isolated tests. No live
  agent comparison took place. See [PORTS](PORTS.md#live-status-and-rollback)
  for the test results and recovery steps.
- [S10](SERVICE.md) adds discovery files and `langc serve` on IPv4
  loopback. By default HTTP 402 quotes USD 0.02 for each x402 call.
  Preview can check guest source, find definitions by signature in
  an explicit read-only database and port literal output lines from
  Python or Bash. A test fixture covers verification and settlement.
  The CLI has no live payment adapter.

## Remaining work

1. Reproduce weekly counts of agent traffic, payments and adoption (S11).
2. Keep the account-wide `FUNDING.yml` and the placeholder addresses.
   Live payments need a confirmed network, asset and recipient, a
   trusted facilitator and separate approval.
3. Get separate approval for distribution, deployment and publication.
   The [MCP registry draft](../server.json) has no package or remote.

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
  loops and BearSSL TLS. The `check-rt-nm` target forbids host symbols
  for MCP, HTTP service, formatting and JSON checks in both archives.
- The HTTP host is in `src/serve.c` and `src/serve_tools.c`. Its tests
  use `test/servicetool.c`, `test/discovery.c` and `test/service_json.c`.
- Agent tools and offline test harnesses: `src/fmt.c`, `src/check_json.c`,
  `src/mcp.c`, `src/mcp_proto.c`, `test/fmttool.c`, `test/checkjsontool.c`,
  `test/toktool.c`, and `test/mcptool.c`. `test/gate.sh` checks all tables,
  examples, and count pins without invoking `python3` or `rustc`.
