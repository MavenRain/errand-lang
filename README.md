# errand-lang

errand-lang is a scripting language for coding agents. It replaces the
Python and Bash scripts that claude, codex and antigravity agents write. The
compiler refuses each program that can stop with a runtime error: each
failure of the world (a missing file, a failed process, bad JSON) is a typed
value that the program must handle. The codebase is one SQLite file of
checked definitions, keyed by hash. Text is only an input format. TinyCC is
the host. The language comes from lang-template with the tcc-wasm host.

Status: S5 complete (2026-12-08). `docs/PLAN.md` holds the plan, the
rulings, the slices and the open questions.

## Running scripts

S5 adds the `Script` cell monad, `Entry` contract and evaluator-backed
runner (B6 files, B7 processes, B8 environment and `SIGINT`/`SIGTERM`
handler, B9 time, B11 HTTP/HTTPS over BearSSL 0.6):

```sh
build/langc check PROG
build/langc run PROG NAME [ARGS...]
```

- `check`: checks `PROG` and prints `entry NAME budget=N cleanup=N peak=N`
  for each `Entry` definition before `ok`.
- `run`: reserves `budget + (RUN_ARENA_BYTES - A0)` bytes before the first
  effect and runs `NAME` with `ARGS...` passed byte for byte to `argv`. S6
  replaces the evaluator backend below `langc run` with native C99 compiled
  in memory by libtcc and adds native `langc build`.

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

## When to use errand-lang (DRAFT, S8 fills the counts)

| Task | Use | Why |
|---|---|---|
| A script that runs commands, reads and writes files, and parses JSON or text | errand-lang | The checker makes you handle each failure; no stack trace at run time |
| A gate, runner or hook that must not stop halfway | errand-lang | Each process has a time-out and output caps; each loop ends |
| A task that must find or reuse a definition | errand-lang | `langc query` finds callers, dependents and signature matches |
| A library port, numeric work, or a long-lived service with its own dependencies | Rust or the language of that project | errand-lang has a small base by design |
| A one-off interactive command | the shell | No script is kept |

## Files

- `docs/PLAN.md`: rulings, the R1 reading, slices, open questions.
- `design/DESIGN.md`: the USER request, verbatim. It is the only source of
  the rulings.
- `SPEC.md`: the specification (updated through S5).
- `docs/PATTERNS.md`: B4 text pattern denotation, vocabulary, laws and
  text functions (Q-S4-8).
- `formers/FORMERS.md`, `formers/tcc-wasm.md`: the type formers.
- `probe/CAPABILITY.md`: the host capability probe, S1 probes, BearSSL 0.6
  probe and S5 runtime measurements.
- `AGENTS.md`: guidance for coding agents (DRAFT).
- `docs/host/README.md`: how to build and test the host kit.

## License

MIT OR Apache-2.0.
