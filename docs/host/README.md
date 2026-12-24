# TinyCC C99 and libtcc host kit (seeded from `tcc-wasm`)

This compiler checks a typed scripting language, evaluates it in a
reference evaluator, and compiles it to UB-free C99 executed in memory or
linked into standalone native executables by libtcc. One C99 program,
`build/langc`, holds the parser, the checker, the evaluator, the first-order
IR and Value-model C99 lowerings, the `Script` runner, the libtcc native
backend and the SQLite codebase database. Slice S6 removed the seeded Wasm
writer (14 paths; Q-S1-9 (a)).

## Files

These files make the compiler and its native C99/libtcc target:

- the front end and lowerings: `src/front/` (including `gen_lower.c`,
  `ops.c`, `pattern_core.c`, `rt_abi.h`), `src/ir.h`, `src/target.h` and
  `src/main.c`
- the `Script` and `Serve` runner and standalone runtime driver: `src/run/`
  (including `run.c`, `world.c`, `state_copy.c`, `shim.c`, `cmd_*.c`,
  `run_host.c`, `rt_main.c`) and `vendor/bearssl/` (BearSSL 0.6 portable C
  subset)
- the codebase database: `src/db/` (SQLite store, Poseidon2 over BN254 Fr,
  Core tree encoder, exporter and query engine) and `vendor/sqlite/`
  (SQLite 3.54.1 amalgamation)
- the MCP JSON-RPC 2.0 server: `src/mcp_proto.c`, `src/mcp.c`, `src/mcp.h`
  (`docs/MCP.md`)
- the target files: `src/c99.c` (IR C99 writer) and `src/native.c` (libtcc
  in-memory and executable driver)
- the domain and its embed tool: `domain/` and `gen/`
- the examples: `examples/`
- the tests: `test/parse/`, `test/check/`, `test/eval/`, `test/ir/`,
  `test/ub/`, `test/native/`, `test/db/`, `test/run/`, `test/mcp/`,
  `test/review.sh`, `test/fronttool.c`, `test/pathtool.c`, `test/ubtool.c`,
  `test/dbtool.c`, `test/mcptool.c`, `test/nativeubsan.c` and
  `test/http-fixture.c`
- the host probes: `probe/` (`probe/libtcc-probe.c`, `probe/sqlite-probe.c`,
  `probe/hash-probe.c`, `probe/tls-probe.c` and `probe/CAPABILITY.md`)
- the differential grid generator: `test/grid.awk` (runs in the gate)
- the build and gate files: `Makefile`, `test/gate.sh` and `PIN`
- the host docs: `docs/host/README.md`, `docs/host/CAPABILITY.md` and
  `formers/tcc-wasm.md`

## Build

From the root of this repository:

```sh
make build
make check
make check-clang
```

`build` runs `tcc -run gen/embed.c` to copy `domain/domain.lang` into
`build/domain.c`, builds `build/probe/sqlite3-cc.o` and
`build/bearssl-cc/libbearssl.a` with `$(CC)` and links `build/langc` and
`build/langc-fault` with `$(CC)` and `libtcc.a` (O17, Q-S6-2 (a)). TinyCC
(`$(TCC)`) builds the standalone tools (`fronttool`, `pathtool`, `ubtool`,
`dbtool`, `mcptool`, `http-fixture`), `build/mcp.tcc.o` (compile only), the
ELF runtime archives (`build/rt/librt.a`, `build/rt/librt-fault.a`) and the
`sqlite`, `hash` and `tls` probes (`libtcc-probe` links with `$(CC)`).
`check-clang` checks 14 targets with `cc -std=c99 -Wall -Wextra
-Wswitch-enum -Werror -fno-common -fsyntax-only`.
`check` runs `build`, the probes, `check-clang`, `check-bearssl-nm` and
`check-rt-nm`, then runs `test/gate.sh`, `test/review.sh`,
`build/fronttool` and `build/pathtool`.
The gate needs `tcc`, `cc`, `sqlite3` and `awk` on the `PATH` (S6 removed
`node`, `wasm-validate`, `wasm-objdump` and `wat2wasm`).
`PIN` records the tool versions. Run `make check` outside a network-blocked
sandbox for loopback TLS and `/usr/bin/time -l` peak checks.

## Source language

A program is a sequence of `def NAME : TYPE := TERM`. A line comment
starts with `--`. Lambdas are `fun (x : A) => t`. There is no text type.

In kit mode, names include types `Nat Flag Prod Sum Option List Path PathP I`, values
`flagYes flagNo pair first second inl inr either none some option nil cons
pure map bind fold unfold filter pack witness payload refl sym trans
transport cong`, Nat operations `natAdd natMul natSub natDiv natMod natEq natLe`,
the fit types `AddFits MulFits` with the evidence `fits` and the tests
`addFits mulFits`,
the divisor type `NonZero Nat` with `nonZero` and `nonZeroValue`, and the
Flag eliminator `flagIf b yes no`. `Type 0 : Type 1` is the universe
chain. `Sigma (x : A) B` and `(x : A) * B` are dependent pairs.
The cubical operations are `hcomp`, `transp` and `transpBack`.
`transp L phi x` moves `x : L i0` to `L i1`, and `transpBack L phi x` moves
`x : L i1` to `L i0`. The line `L` must be constant where `phi` holds, and
there the result is `x`. A guest file can use the two transports.
`FORMERS.md` gives the status of each former.

The compiler enforces these rules:

| Rule | Code | The compiler refuses |
|---|---|---|
| R1 | `REFUSE_DATA` | a `family` declaration in a program |
| R2 | `REFUSE_AXIOM` | an `axiom` declaration |
| R3 | `REFUSE_REC` | `def rec`, or a definition that refers to itself or to a later definition |
| R4 | `REFUSE_NAME` | a core name, a domain name, a reserved name or a repeated name as a new definition |

## CLI

```sh
build/langc [--kit] check PROG
build/langc [--kit] eval PROG NAME [ARGS...]
build/langc run PROG NAME [ARGS...]
build/langc --db PATH run NAME [ARGS...]
build/langc [--kit] ir PROG
build/langc [--kit] abi PROG
build/langc [--kit] build PROG [NAME] -o OUT [--c99]
build/langc [--kit] --db PATH build NAME -o OUT [--c99]
build/langc [--kit] irrun PROG NAME [ARGS...] | --time REPS
build/langc [--kit] [--db PATH] add PROG
build/langc [--db PATH] export DIR
build/langc [--db PATH] rename OLD NEW
build/langc [--kit] [--db PATH] query FORM ARG
build/langc [--db PATH] mcp
```

Prefix flags `--kit`, `--db PATH` and hidden `--engine eval|native` come
before the command (`native` is valid for `eval`, `ir` and `run`, default
for `run` only; `eval` is default otherwise).

- `check` prints `entry NAME budget=N cleanup=N peak=N` for each `Entry`
  and `serve NAME budget=N cleanup=N peak=N` for each `Serve` before `ok`,
  or refuses the program.
- `eval` prints the normal form of `NAME` (`--engine native` runs
  Value-model C99 in memory via libtcc).
- `run` runs a program `Entry` or `Serve` natively in memory via libtcc by
  default (`--engine eval` selects the S5 evaluator runner). `--db PATH
  run` resolves `NAME` by exact `names(namespace='program')` first, else a
  case-insensitive hex prefix of at least 4 hex digits matching 1 `term`
  row in `defs` (Q-S6-15 (a)).
- `ir` prints the first-order IR (`--engine native ir PROG DEF [--time
  REPS]` emits Value-model C99 or prints `start_us N` for REPS 1 to 31).
- `abi` prints the name of each IR entry, one for each line.
- `build`: 2-arg `build PROG -o OUT [--c99]` lowers first-order IR to a
  native executable (or C99 with `--c99`); single-entry `build PROG NAME
  -o OUT [--c99]` and `--db PATH build NAME -o OUT [--c99]` accept only a
  program `Entry` or `Serve` (`RUN_ENTRY` exit 1) and link against
  `build/rt/librt.a` (or `build/rt/librt-fault.a` in `langc-fault`), or
  emit standalone C99 with `--c99` (Q-S6-13 (a), Q-S6-14 (a), Q-S7-3 (a)).
- `irrun` runs a first-order IR entry in memory via libtcc or measures the
  median load time with `--time REPS` (REPS 1 to 31).
- `add` checks `PROG` and stores its definitions in the SQLite database
  (`--db PATH`, default `errand.db`) in one atomic transaction, with
  `PRAGMA foreign_keys = ON` verified on open and outside dependents
  re-checked on repoint.
- `export` opens the database read-only and writes dependency-ordered
  source files into `DIR` (`foldNat` and `foldList` render as `fold`,
  Q-S6-16 (a)).
- `rename` repoints `OLD` to `NEW` in constant time without reading the
  database for validation (`RENAME_NAME_MAX` = 255 bytes; `rename_only_def`
  stays as a second guard).
- `query` opens the database read-only and serves 8 forms: `name`, `hash`,
  `refs`, `callers` (1-hop named callers, name or 64-hex hash), `type`
  (surface type and hashes, name or 64-hex hash), `dependents` (transitive
  named dependents), `find-by-signature` (resolves DB `Type` aliases and
  honors `--kit` through the `defs_type` index) and `history`.
- `mcp` opens the database read-only and serves MCP JSON-RPC 2.0 over stdio
  (`docs/MCP.md`, Q-S7-5 to Q-S7-11 (a)).

The exit status is 0 for success, 1 for a refused program or database fault
and 2 for a usage or IO error. Native `run` start faults and `--db PATH
run` load errors exit 126 with no fallback to the evaluator; runner
internal/limit codes exit 125 (`SPEC.md` section 7). A diagnostic on stderr
has the form `langc: CODE: DEF: message`. A refused database verb
(including parse and check failures on `add`) prints one 6-field JSON fault
line on stdout: `{"fault","hash","name","kind","constraint","hint"}`, where
`name` and `constraint` hold at most 199 bytes (`STORE_TEXT_BYTES` = 200).

## Entries

First-order IR entries (`ir`, `abi`, 2-arg `build`, `irrun`): a top-level
program definition whose declared type is `Nat`, `Flag`, or a first-order
function from `Nat` and `Flag` arguments to a `Nat` or `Flag` result. Each
parameter is a `uint64_t`. An entry with a `Flag` parameter checks each
`Flag` argument: a value of 2 or more sets status 1 (`Refused`) and gives
0.

Script and Serve entries (`run`, single-entry `build`, `--db PATH
run|build`): a top-level program definition of type `Entry` or `Serve`
(`SPEC.md` sections 6.1 and 7).

`Nat` is an unsigned 64-bit integer. `natAdd a b w` and
`natMul a b w` give a `Nat`. The argument `w` is the evidence
`AddFits a b` or `MulFits a b` that the result is at most 2^64 - 1.
`fits` is the evidence of two literals that fit. `addFits a b` and
`mulFits a b` give that evidence as an `Option`: `none` on an overflow. `natSub` stops at 0. The divisor of
`natDiv` and `natMod` is a `NonZero Nat`. `Flag` is 0 or 1.

## Compilation

The compiler has two UB-free C99 lowering paths (Q-S6-9 (a)):

1. First-order IR fast path (`src/front/lower.c` + `src/c99.c`): partial
   evaluation normalizes each IR entry with parameters as free variables;
   types, universes and proofs erase. A lambda stays only as the direct
   argument of an eliminator. First-order IR refuses run-time closures
   (`REFUSE_RUNTIME_CLOSURE`) and run-time tree folds
   (`REFUSE_RUNTIME_TREE`); see `docs/host/CAPABILITY.md`.
2. Value-model C99 path (`src/front/gen_lower.c` + `src/native.c`):
   closure-converts Core over the shared evaluator `Value` heap model
   (defunctionalized closures with one `apply` switch and no function
   pointers, Q-S6-1 (a); loops for all folds/unfold with an arena
   post-order work stack for trees and mutual blocks, Q-S6-6 (a);
   `CLOS_NATIVE` arm in `apply_value`, Q-S6-0 (a)). Types, proofs and
   cubical values erase; residual Kan ops on run-time data give
   `NATIVE_REFUSE_KAN` (Q-S6-11 (a)).

## No traps and UB-free C99

No accepted entry can trap (R1, `docs/PLAN.md` section 2). Each op is
total, `natAdd` and `natMul` require fit evidence, `natDiv` and `natMod`
require a `NonZero Nat` divisor, and `langc eval` and native C99 agree on
every grid case.

`test/ubtool.c` scans all emitted C (`src/c99.c` and
`src/front/gen_lower.c`; Q-S6-8 (a)):

- Fixed-width unsigned types only outside the driver markers (`uint64_t`,
  `uint32_t`); no signed types; no narrow unsigned types (`uint8_t`,
  `uint16_t`) anywhere including inside driver markers.
- Shift counts must be literals in range or masked (`& 63u`, `& 31u`).
- `/` and `%` only in guarded zero-divisor form.
- `u` suffix on integer literals; no pointer casts, `union`, `goto`,
  `malloc` or `setjmp`.

The gate also runs strict UBSan (`-std=c99 -fsanitize=undefined,integer
-fno-sanitize=unsigned-integer-overflow,unsigned-shift-base
-fno-sanitize-recover=all`) on emitted C plus `src/` runtime (excluding
`vendor/`). `EVAL_FUEL` and `EVAL_DEPTH` are host limits, not traps.

Decision record: `docs/PLAN.md` sections 1 and 2.

## C99 and runtime layout

- **First-order IR C99 (`src/c99.c`)**: each value is a `uint64_t`. The
  heap is `static uint64_t nl_heap[W]` where `W` is the largest static heap
  bound of an entry (at least 1). Each entry resets `nl_top = 0`. An entry
  with no static heap bound refuses in `langc ir` and 2-arg `langc build`
  with `REFUSE_LOWER`. A standalone executable includes a stdin driver
  between `/* errand-c99-driver-begin */` and `/* errand-c99-driver-end */`;
  the in-memory library form (`c99_write_lib`) exposes `errand_ir_call`
  under `-nostdlib`.
- **Value-model C99 (`src/front/gen_lower.c`, `src/native.c`)**: `langc
  run` and `--engine native` compile in memory with libtcc
  (`TCC_OUTPUT_MEMORY`, `-nostdlib` + explicit runtime symbol table for
  `rt_*` plus `memcpy`, `memmove`, `memset`) before `run_reserve`.
  Single-entry `langc build` compiles with `TCC_OUTPUT_EXE` and links
  `build/rt/librt.a` (clean) or `build/rt/librt-fault.a` (fault shims,
  `langc-fault` only); `src/run/rt_main.c` verifies `RT_ABI_VERSION 5u`
  (`meta[8]`).

## Domain slot

`domain/domain.lang` holds the families and the operations of the domain.
Only this file can declare a `family` (rule R1). `domain/README.md` tells
how to replace the sample domain.

## Gate

`make check` prints these lines when it is GREEN (`test/gate.sh`, then
`test/review.sh`, `build/fronttool` and `build/pathtool`; S7 U8 counts):

| Line | What the gate does |
|---|---|
| `examples: 34 checked, 0 failed` | `langc check` accepts each `examples/*.lang` file |
| `parse refusals: 32 checked` | each `test/parse` file fails with the code in `test/parse/expect.txt`; one file has 1100 nested parentheses |
| `check refusals: 253 checked` | each `test/check` file fails with the code in `test/check/expect.txt`; the `PATH_END` message shows both normal forms |
| `kit-only refusals: 14 checked` | each `REFUSE_KIT` row refuses a kit item in guest mode only: `langc --kit check` accepts the file |
| `time hint: 1 checked` | a `REFUSE_TIME` refusal names the op-count form (`len r`, an `OpPos`) |
| `evals: 110 checked` | `langc eval` gives each result in `test/eval/expect.txt` |
| `b-group evals: 19 files, 293 vectors, 12 abi checked` | All B-group vectors and ABI checks pass in `langc eval` |
| `native eval: 452 checked, 406 parity, 46 kan, 0 defer, 0 mismatches` | Value-model C99 matches `langc eval` across eval (110), u5 (23), b-group (293), abi (12), spine (10) and u8 red-guards (4), with 46 Kan refusals in `test/native/refuse.txt` |
| `native ub: 378 modules, 0 violations` | `build/ubtool` accepts all 378 native eval C99 modules |
| `native ubsan: 378 modules, 0 reports` | Strict UBSan passes on all 378 native eval modules |
| `builds: 1 checked` | `langc --kit build examples/functions.lang -o OUT` writes a working native executable |
| `ir: 34 lowered` | `langc ir` lowers each `examples/*.lang` file and matches `abi` entries |
| `ir refusals: 48 checked` | `langc --kit ir` refuses each `test/ir/` refusal file with its expected code |
| `ir lowerings: 2 lowered` | `langc --kit ir` text of `test/ir/natops.lang` and `test/ir/block.lang` matches golden `.ir` |
| `ub bad rows: 22 checked` | `build/ubtool` refuses all 22 positive-control bad C files under `test/ub/bad/` |
| `spine evals: 10 checked` | `langc --kit eval` gives each eval of `test/ir/spine.lang` at 4 |
| `native: 37 built` | 2-arg `langc build` builds native executables for all 37 IR grid files |
| `ub modules: 41 checked` | `build/ubtool` accepts all 41 IR C99 modules (37 executable + library forms) |
| `ubsan: 37 modules, 0 reports` | strict UBSan passes on all 37 IR C99 modules across the differential grid |
| `differential: 2114 cases, 0 mismatches` | native IR executables and `langc eval` agree on all 2114 grid cases |
| `irrun smoke: 18 checked, 0 mismatches` | `langc irrun` matches `langc eval` on 18 cases |
| `irrun start: 37 files, median N us` | median libtcc compile/relocate time across the 37 IR files (1169 us in S7 U8; 1032 us in S6 U8) |
| `sqlite:` / `libtcc:` / `hash:` / `tls:` `PROBE OK` | all 4 host capability probes pass (`probe/`) |
| `db rows: 37 checked` | all 37 codebase database gate rows pass (`dbtool`, `add`, `export`, `rename`, 8 `query` forms, faults) |
| `arm table: 55 checked (36 arms, 5 capOver, 14 codes)` | every fault arm, `capOver` and runner code (including `RUN_STATE`) is covered in `test/run/` |
| `run vectors: 162 checked (17 files, 14 peak)` | all 162 `test/run/` vectors pass with 14 peak RSS checks |
| `run engines: 161 both-engine rows, 0 mismatches, 1 eval-only kan rows` | native and eval engines match byte-for-byte on 161 rows (`runStuck` is eval-only, Q-S6-12 (a)) |
| `run built: 160 exes passed, 2 refusals, 0 mismatches (7 peak)` | standalone `langc build` exes pass 160 vectors + 2 build refusals (7 peak checks) |
| `build c99 ub: 160/160 entries passed` | `build/ubtool` accepts all 160 standalone `--c99` outputs |
| `run ubsan: 160/160 exes passed, 0 reports, 0 mismatches` | strict UBSan passes on all 160 standalone run executables |
| `run start: test/run/fs.lang fsGlobStar, median N us` | median `langc run` libtcc compile/relocate time (5573 us in S7 U8; 1719 us in S6 U8) |
| `rt archive: librt.a + librt-fault.a ok` | ELF runtime archives verified (`check-rt-nm` + `langc build` smoke) |
| `db run/build: 32/32 checks passed` | `--db PATH run` and `--db PATH build` (`Entry` and `Serve`, names, >= 4 hex prefixes, unnamed closures, refusals, UB scans) |
| `serve (S7 U4/U5): 27/27 checks passed` | `Serve` streaming frames, per-step reclaim, flat RSS and refusals |
| `mcptool: 294/294 checks passed` | MCP JSON-RPC 2.0 protocol, source tools and framing checks |
| `mcp (S7 U7): 42/42 checks passed` | end-to-end `langc mcp` stdio session, tool parity and fault checks |
| `fmt (S8 U4): 212/212 checks passed` | Canonical text, syntax and Core hashes |
| `check --json (S8 U5): 92/92 checks passed` | Structured diagnostics |
| `skill (S8 U6): 40/40 checks passed` | Agent skill and examples |
| `tokens (S8 U7): 62/62 checks passed` | Piece counts and table checks |
| `ports (S9 U2): 176/176 checks passed` | Saved port results, shadow observer, weekly counts, installers and Write reminder |
| `gate: 0 failures` | the sum of all failures of `test/gate.sh` |
| `review regressions: passed` | `test/review.sh` passes |
| `domain regressions: passed` | `build/fronttool` passes |
| `path regressions: passed` | `build/pathtool` passes |

Run `make ports-diff` separately to compare the ports with the frozen
scripts. See [PORTS](../PORTS.md) for the input groups and limits.

The gate also checks the usage and IO exit codes, `eval` refusals and the
absence of em-dashes and en-dashes outside `design/DESIGN.md`. `langc eval`
prints `Refused` with exit 0 for a Flag of 2 (`pick 2 4 9`), and `EVAL_ARGS`
for a non-number (`pick 2 x 9`).

A bare slice tag in a ported source comment, such as `(S3)` in `src/ir.h`,
names a slice of the source lineage (rampart-lang), not a slice of
`docs/PLAN.md`.

## Known limits

- A `fold` over a bare `nil` cannot infer its type (`TYPE_INFER`). Use a
  definition with a declared `List` type.
- With no expected type, `either`, `map` and `cong` take the result type
  of the function at a fresh variable. A dependent result needs a
  declared type.
- A definition with a `List`, `Prod` or other non-scalar result is not a
  first-order IR entry (`ir` and `abi` skip it); Value-model C99 runs it
  through `--engine native eval`, `langc run` or single-entry `langc build`.
- `langc eval` stops after 20000000 steps (`EVAL_FUEL`) and depth 2000
  (`EVAL_DEPTH`). Native Value-model code charges the same per-command
  `run_grant` and checks `EVAL_DEPTH`; first-order IR executables have no
  step limit, so `test/grid.awk` uses large values only for entries with no
  loop.
- The arena of `langc` stops at 1 GiB. `langc run` reserves
  `budget + (RUN_ARENA_BYTES - A0)` bytes (`RUN_FIXED_BYTES = 2182820994`,
  `RUN_TCC_BYTES = 4194304` inside `RUN_BASE_BYTES`). First-order IR uses a
  static `nl_heap[W]` array and refuses unbounded heap use with
  `REFUSE_LOWER` (`test/ir/spine.lang`).
- Source files are at most 1 MiB. `Nat` literals are at most
  18446744073709551615. `src/c99.c` stops at statement nesting 200
  (`C99_DEPTH_MAX`).
