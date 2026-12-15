# errand-lang

errand-lang is a scripting language for coding agents. It replaces the
Python and Bash scripts that claude, codex and antigravity agents write. The
compiler refuses each program that can stop with a runtime error: each
failure of the world (a missing file, a failed process, bad JSON) is a typed
value that the program must handle. The codebase is one SQLite file of
checked definitions, keyed by hash. Text is only an input format. TinyCC is
the host. The language started from lang-template (`tcc-wasm`); slice S6
replaced the seeded Wasm writer with UB-free C99 and libtcc native
execution.

Status: S8 complete (2026-12-11, staged). `docs/PLAN.md` holds the plan,
the rulings, the slices and the open questions.

## Building the compiler

`make build` uses TinyCC for the compiler, SQLite and all tools. Use the
`tcc` revision in [PIN](PIN) on your PATH with its header and runtime
installed under `$HOME/.local` (override with `TCC_HOME`).

On Apple Silicon, TinyCC links ELF objects into a native executable.
It needs a matching ELF archive of libtcc. To build it once, start in a
clean checkout of the pinned TinyCC revision and run

```sh
./configure --cc=tcc --prefix="$HOME/.local"
make GITHASH=no ONE_SOURCE=yes libtcc.a
cp -n libtcc.a "$HOME/.local/lib/libtcc-tiny.a"
```

This leaves any existing Mach-O `libtcc.a` in place. To use a different
ELF archive, run `make -B build TCC_LIB=/absolute/path/to/libtcc.a` in
this project and keep `TCC_LIB` set for subsequent builds.

`make check-tcc` checks that the build recipes do not use `CC`.
`make check` also runs the independent Clang syntax, symbol and UBSan checks.

## Running and building scripts

Slice S5 adds the `Script` cell monad, `Entry` contract and runner (B6
files, B7 processes, B8 environment and `SIGINT`/`SIGTERM` handler, B9
time, B11 HTTP/HTTPS over BearSSL 0.6). Slice S6 compiles Core to UB-free
C99, runs `Entry` scripts natively in memory with libtcc by default, and
builds standalone native executables linked with `build/rt/librt.a`.
Slice S7 adds the dual: a `Serve` definition reads stdin frames
(`frameLines` or `frameChunks`) and runs one bounded step for each frame,
and `langc mcp` is a Model Context Protocol server (`docs/MCP.md`):

```sh
build/langc check PROG
build/langc run PROG NAME [ARGS...]
build/langc --db PATH run NAME [ARGS...]
build/langc build PROG NAME -o OUT [--c99]
build/langc --db PATH build NAME -o OUT [--c99]
build/langc [--db PATH] mcp
```

- `check`: checks `PROG` and prints `entry NAME budget=N cleanup=N peak=N`
  for each `Entry` definition and
  `serve NAME budget=N cleanup=N statecap=N peak=N` for each `Serve`
  definition before `ok`.
- `run`: compiles and relocates the C99 module in memory with libtcc
  (`RUN_TCC_BYTES` fits inside `RUN_BASE_BYTES`, so `RUN_FIXED_BYTES` =
  572208258 and `peak=` do not change), reserves
  `budget + (RUN_ARENA_BYTES - A0)` bytes before the first effect, and runs
  `NAME` with `ARGS...` passed byte for byte to `argv`. Pass
  `--engine eval` before `run` to select the S5 evaluator runner.
- `run` and `build` accept an `Entry` definition or a `Serve` definition
  as `NAME`.
- `build`: compiles a program `Entry` to a standalone native executable
  linked with `build/rt/librt.a` (`RT_ABI_VERSION 4u`), or writes
  standalone C99 with `--c99`. The 2-arg form `build PROG -o OUT [--c99]`
  stays for the first-order IR grid.
- `--db PATH run` and `--db PATH build`: resolve `NAME` by exact name in
  `names(namespace='program')` first, else by a case-insensitive hex prefix
  of at least 4 hex digits matching one `term` row in `defs`. DB load
  errors exit 126 on `run`, and exit 2 (open) or 1 (resolve/export) on
  `build`.
- `mcp`: serves the Model Context Protocol on stdio with 9 tools (the 8
  `query` forms and `check`). `docs/MCP.md` gives the protocol revisions,
  the limits and the tools.

## Codebase verbs

`build/langc` stores checked definitions in one SQLite database (`--db PATH`,
default `errand.db`), hashed with Poseidon2 over BN254 Fr and opened with
`PRAGMA foreign_keys = ON` verified on each open:

```sh
build/langc [--kit] [--db PATH] add PROG
build/langc [--db PATH] export DIR
build/langc [--db PATH] rename OLD NEW
build/langc [--kit] [--db PATH] query FORM ARG
```

- `add`: checks `PROG` and writes definitions, types, refs, names, checks
  and one `txlog` row in one atomic transaction, re-checking outside
  dependents on repoint.
- `export`: opens the database read-only and writes dependency-ordered text
  views to `DIR`.
- `rename`: repoints `OLD` to `NEW` in constant time without reading the
  database for validation (`RENAME_NAME_MAX` = 255 bytes).
- `query`: opens read-only and serves 8 forms: `name`, `hash`, `refs`,
  `callers` (1-hop named callers, name or 64-hex hash), `type` (surface
  type and hashes, name or 64-hex hash), `dependents` (transitive named
  dependents), `find-by-signature` (resolves DB `Type` aliases and honors
  `--kit` through the `defs_type` index) and `history`.
- Faults: each refused database verb (including parse and check failures on
  `add`) prints one 6-field JSON fault line on stdout (`fault`, `hash`,
  `name`, `kind`, `constraint`, `hint`; `name` and `constraint` keep at most
  199 bytes) and exits 1.

## When to use errand-lang

| Task | Use | Why | Pieces (pre-tokenizer estimate, see `docs/TOKENS.md`) |
|---|---|---|---|
| A script that runs commands, reads and writes files, and parses JSON or text | errand-lang | The checker makes you handle each failure; no stack trace at run time | `g2`..`g4`: 264 to 317 (`python` 203 to 705, `rust` 341 to 1889) |
| A gate, runner or hook that must not stop halfway | errand-lang | Each process has a time-out and output caps; each loop ends | `g4` 317 / `g5` 344 (`python` 705 / 312, `rust` 1042 / 583) |
| A task that must find or reuse a definition | errand-lang | `langc query` finds callers, dependents and signature matches | `g1`..`g5` total: 1391 (`python` 1541, `rust` 3999) |
| A library port, numeric work, or a long-lived service with its own dependencies | Rust or the language of that project | errand-lang has a small base by design | `g1` numeric loop: `errand` 168 (`python` 110, `rust` 144) |
| A one-off interactive command | the shell | No script is kept | n/a |

Piece counts in the table are offline 7-rule pre-tokenizer pieces (not BPE
model tokens) from `docs/TOKENS.md`; S9 adds real corpus ports.

`SKILL.md` has the agent loop (`check --json`, `fmt`, `add`, `query`, `run`,
`build`, `mcp`) and 5 graded examples (`examples/skill/g1..g5.lang`).

## Files

- `docs/PLAN.md`: rulings, the R1 reading, slices, open questions.
- `design/DESIGN.md`: the USER request, verbatim. It is the only source of
  the rulings.
- `SPEC.md`: the specification (updated through S8).
- `docs/MCP.md`: the `langc mcp` server (protocol revisions, limits and
  the 9 tools).
- `docs/PATTERNS.md`: B4 text pattern denotation, vocabulary, laws and
  text functions (Q-S4-8).
- `formers/FORMERS.md`, `formers/tcc-wasm.md`: the type formers.
- `probe/CAPABILITY.md`: the host capability probe, S1 probes, BearSSL 0.6
  probe, S5 runtime measurements, S6 native backend measurements and S7
  serve and MCP measurements.
- `docs/CHECK-JSON.md`: the `langc check --json` output (`errand-check-v1`).
- `docs/TOKENS.md`: offline pre-tokenizer piece counts for `test/tokens/g1..g5`
  across errand-lang, Python, and Rust.
- `SKILL.md`: the agent skill (frontmatter, the loop, the commands, the
  diagnostics and 5 graded examples in `examples/skill/`).
- `AGENTS.md`: guidance for coding agents.
- `docs/host/README.md`: how to build and test the compiler and gate.

## License

MIT OR Apache-2.0.
