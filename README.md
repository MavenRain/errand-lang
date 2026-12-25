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

Errand runs the Bash hook and the guard for Task and Agent (S9).
The S10 [local HTTP tools](docs/SERVICE.md) and discovery files
passed the local checks.
Each x402 call costs USD 0.02. Payments are disabled. See
[STATUS](docs/STATUS.md) for implemented features and
[PORTS](docs/PORTS.md) for the hook checks, limits and recovery steps.
[PLAN](docs/PLAN.md) gives the plan and the rulings.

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
`make check` also refuses the names of the Rust build tools, in comments also, but does not read `*.md`, `*.rs`, `Cargo.toml` and `Cargo.lock` (`make check-no-rust`). The header of `scripts/no-rust.lang` gives the other limits and the exceptions.

### Optional Warrant check

After the ordinary checks pass, `make check` runs the trusted sibling
`../warrant-gate/build/warrant-advisory errand` if available. It checks
four emitted C helpers and the runtime deadline calculation. A warning
leaves the consumer result unchanged. `make build` has no Warrant dependency.

For `UNAVAILABLE`, use sibling directories named `errand-lang`, `notary-lang`,
`warrant-lang` and `warrant-gate`. Follow the pinned toolchain instructions
in `../warrant-gate/README.md` and run `make build` in `../warrant-gate`.
For `FAILED or INCONCLUSIVE`, run `build/warrant-gate check errand` there
and inspect the first `BLOCK` or host error. This manual command exits
nonzero on failure.

### Required Warrant check for changes

Run `make check-required` here before submitting changes. It runs the
ordinary suite and advisory first, then enforces the
[gate's selection rules](../warrant-gate/README.md#required-checks-for-pending-changes)
across the four sibling Git checkouts. Build changed compilers first.
Shared emitter changes require both producers. The runtime deadline
requires Errand. An unavailable or inconclusive required check fails Make.

Expect a zero exit and a final `VERIFIED working tree` line for affected
changes. `UNAFFECTED` means no proof ran in the required step. Selection
includes staged, unstaged and nonignored untracked changes against each
local `HEAD`. The result covers the working files only. Resolve mixed
staged and unstaged versions of the same file before running the target.

## Running and building scripts

Slice S5 adds the `Script` cell monad, `Entry` contract and runner (B6
files, B7 processes, B8 environment and `SIGINT`/`SIGTERM` handler, B9
time, B11 HTTP/HTTPS over BearSSL 0.6). Slice S6 compiles Core to UB-free
C99, runs `Entry` scripts natively in memory with libtcc by default, and
builds standalone native executables linked with `build/rt/librt.a`.
Slice S7 adds the dual: a `Serve` definition reads stdin frames
(`frameLines` or `frameChunks`) and runs one bounded step for each frame,
and `langc mcp` serves the Model Context Protocol on stdio.
Use `langc serve` for local HTTP requests.

```sh
build/langc check PROG
build/langc run PROG NAME [ARGS...]
build/langc --db PATH run NAME [ARGS...]
build/langc build PROG NAME -o OUT [--c99]
build/langc --db PATH build NAME -o OUT [--c99]
build/langc [--db PATH] mcp
build/langc [--db PATH] serve [--port N] [--once] [--preview]
```

- `check`: checks `PROG` and prints `entry NAME budget=N cleanup=N peak=N`
  for each `Entry` definition and
  `serve NAME budget=N cleanup=N statecap=N peak=N` for each `Serve`
  definition before `ok`.
- `run`: compiles and relocates the C99 module in memory with libtcc
  (`RUN_TCC_BYTES` fits inside `RUN_BASE_BYTES`, so `RUN_FIXED_BYTES` =
  2182820994 and `peak=` do not change), reserves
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
- `mcp` serves the Model Context Protocol on stdio with 11 tools.
  Use the 8 `query` forms, `check`, `check_json` and `fmt`. The source
  tools accept one inline `source` string. Compare the result of
  `fmt` with the input to check the format. See [MCP](docs/MCP.md).
- `serve` listens on `127.0.0.1` and prints the local URL. By default,
  a valid POST returns HTTP 402 with a price and an x402 v2 challenge.
  Use `--preview` to check a script, port literal output lines or query
  a database without payment. Only preview accepts `--db PATH`.
  See [the service guide](docs/SERVICE.md) and [OpenAPI](docs/openapi.yaml).

## Importing definitions

Put imports before the first definition. The [runnable example](examples/imports/main.lang)
uses two definitions from an existing script and every definition from a
small reporting library.

```errand
import "../skill/g1.lang" (sumSquares, onInt)
import "report.lang"

def main : Entry := entryOf 0 0 (printLine (report (sumSquares 3))) onInt
```

Run `build/langc run examples/imports/main.lang main` to print
`Sum of squares = 14`. The original script's `main` stays private.
`sumSquares` can still call its own `step` helper.

Relative paths start in the importing file's directory. Imports only expose
definitions declared in that file. A name imported from two different files
is an error. The checker checks each file once, including definitions outside
the selection. The [program rules](SPEC.md#2-programs) cover nested imports,
size limits, diagnostics and database storage.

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
| A library port, numeric work, or a long-lived service with its own dependencies | C with TinyCC or the `*-lang` language that fits; in an existing project, the language of that project | errand-lang has a small base by design | `g1` numeric loop: `errand` 168 (`python` 110, `rust` 144) |
| A one-off interactive command | the shell | No script is kept | n/a |

The counts use the seven rules in [TOKENS.md](docs/TOKENS.md). They
estimate source size. A model can use a different number of tokens.

The four ports use 126971 pieces in Errand. The frozen files use 12863 in Python and 1443 in sh.
The totals include the laws in each port file. See the
[port pairs](docs/TOKENS.md#port-pairs) for results by file.

`SKILL.md` has the agent loop (`check --json`, `fmt`, `add`, `query`, `run`,
`build`, `mcp`) and 5 graded examples (`examples/skill/g1..g5.lang`).

## Install the CLI and skills

Build the compiler and runtime in the same checkout. Use a physical,
absolute home directory. You can call the two scripts from another
directory. Each launcher locates the repository compiler and starts
an entry in `scripts/install.lang`.

```sh
make build/langc build/rt/librt.a
scripts/install.sh --dry-run
scripts/install.sh
scripts/install-agents.sh --dry-run
scripts/install-agents.sh
```

- The CLI installer links `~/.local/bin/langc` to this checkout's
  `build/langc`. It links `~/.local/bin/errand` to `langc`. Put
  `~/.local/bin` on PATH. A rebuild changes the active compiler.
  Keep the checkout and its runtime in place.
- A regular file at the compiler path stops the install. To retain
  and replace it, check its SHA-256. Use `--dry-run --replace SHA256`
  and then `--replace SHA256` with that lowercase digest. The backup
  is `~/.local/state/errand-lang/langc.previous`. An occupied backup,
  a different link or an unrelated alias stops the change.
- The agent installer copies `SKILL.md` into the `skills/errand-lang`
  directories under `~/.claude` and `~/.codex`. It adds one marked
  line to `~/.codex/AGENTS.md`. It keeps a complete Gemini
  `errand-lang` plugin. On a clean home it puts the skill and an
  `always_on` rule under `~/.gemini/config/plugins/migrated-settings`.
  A partial plugin stops installation. It does not register hooks.
- Run the same script with `--dry-run --uninstall` to inspect removal.
  Then use `--uninstall`. The receipts in `~/.local/state/errand-lang`
  distinguish new files from matching files already on disk. Uninstall
  restores the saved compiler, keeps unrelated Codex text and leaves
  directories in place. If a managed file changed, inspect the file
  and receipt before retrying. The installer will not discard edits.
- The installer checks the plan before it writes. It checks each
  target again and attempts to reverse completed steps on a write
  failure. Exit 1 reports a conflict or a reversed failure. Exit 2
  reports bad arguments. For exit 3 or an interruption, inspect the
  affected paths, backup and `lock` directory before another run.
  Never remove a lock while an installer is active. Input files have
  a 16 MiB limit. Do not run concurrent installers.

### Optional Write reminder

`hooks/suggest.lang` has a `main` entry for Claude Code. Build it as
`~/.claude/hooks/prefer-errand-lang` only after you check that the
path is free. Back up and validate `~/.claude/settings.json`. Register
the absolute command once in the `Write` group of `PreToolUse`.
Keep all existing commands. To undo the change, remove only that command
and the verified binary. Check the settings again.

For a new `.py` or `.sh` path, this hook can supply one context
message per session. It does not deny the write. It keeps an empty
directory named with the session digest under `~/.claude/errand-nudges`.
Set `CLAUDE_ERRAND_LANG_NUDGE_DISABLE=1` to disable the reminder.
On missing data, a file system error or input over 8 MiB it stays
silent. Leave the Codex and Gemini hook configurations unchanged.

## Support

Human sponsorship is the primary way to support the project. We also
welcome support from agents with their operator's approval. The
[funding plan](funding.json) is inactive. The addresses are placeholders.
Do not send funds. See the [agent notice](.well-known/ai-donate.json)
and [discovery links](llms.txt). The [MCP registry file](server.json)
is a draft.

## Files

- `docs/PLAN.md`: rulings, the R1 reading, slices, open questions.
- `design/DESIGN.md`: the USER request, verbatim. It is the only source of
  the rulings.
- `SPEC.md` gives the language and runtime contracts.
- `docs/MCP.md`: the `langc mcp` server (protocol revisions, limits and
  the 11 tools).
- `docs/SERVICE.md` describes the loopback API, payment limits,
  discovery files and validation steps.
- `docs/PORTS.md` describes the four ports, the offline gate,
  `make ports-diff`, hook comparisons, recovery and weekly counts.
- `docs/PATTERNS.md`: B4 text pattern denotation, vocabulary, laws and
  text functions (Q-S4-8).
- `formers/FORMERS.md`, `formers/tcc-wasm.md`: the type formers.
- `probe/CAPABILITY.md`: the host capability probe, S1 probes, BearSSL 0.6
  probe, S5 runtime measurements, S6 native backend measurements and S7
  serve and MCP measurements.
- `docs/CHECK-JSON.md`: the `langc check --json` output (`errand-check-v1`).
- `docs/TOKENS.md`: offline pre-tokenizer piece counts for `test/tokens/g1..g5`
  across errand-lang, Python, and Rust. It also gives the four port
  comparisons.
- `SKILL.md`: the agent skill (frontmatter, the loop, the commands, the
  diagnostics and 5 graded examples in `examples/skill/`).
- `AGENTS.md`: guidance for coding agents.
- `docs/host/README.md`: how to build and test the compiler and gate.

## License

MIT OR Apache-2.0.
