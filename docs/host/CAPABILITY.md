# TinyCC C99 and libtcc host capability

This file holds host facts only. Put the facts of your domain in the
`probe/CAPABILITY.md` of your language. Paths are relative to this
repository. The initial toolchain baseline was recorded on 2026-10-08 on
AArch64 Darwin; slice S6 (2026-12-10) replaced the seeded Wasm writer with
UB-free C99 and libtcc native execution.

## Toolchain

- `$(CC)` links `build/langc` and `build/langc-fault` (`-std=c99 -Wall
  -Wextra -Wswitch-enum -Werror -fno-common`) with `libtcc.a`,
  `build/probe/sqlite3-cc.o` and `build/bearssl-cc/libbearssl.a` (O17,
  Q-S6-2 (a)). TinyCC 0.9.28rc (AArch64 Darwin) builds standalone tools
  (`fronttool`, `pathtool`, `ubtool`, `dbtool`, `mcptool`, `http-fixture`),
  `build/mcp.tcc.o` (compile only), the ELF runtime archives
  (`build/rt/librt.a`, `build/rt/librt-fault.a`) and the `sqlite`, `hash`
  and `tls` probes with `-std=c99 -Wall -Werror` (`Makefile`). `PIN` has
  the exact versions.
- `cc -Wall -Wextra -Wswitch-enum -Werror -fno-common -fsyntax-only` checks
  14 source targets (`make check-clang`, `Makefile:200-214`). Each switch
  on an enum names every case and has no default arm.
- `tcc -run gen/embed.c` turns `domain/domain.lang` into `build/domain.c`
  at build time (`Makefile:56-58`). The domain is part of the executable.
- The compiler uses the C99 `uint64_t` type for `Nat`. Unsigned arithmetic
  in C wraps modulo 2^64, so the evaluator, the IR and emitted C use
  explicit carry tests to find an overflow.
- `src/c99.c` writes UB-free C99 for the first-order IR fast path;
  `src/front/gen_lower.c` writes UB-free Value-model C99 for `langc run`,
  single-entry `langc build` and `--engine native`; `src/native.c` compiles
  and relocates C99 in process or into executables via libtcc. The gate
  scans all emitted C with `build/ubtool` (`test/ubtool.c`) and runs strict
  UBSan (`-std=c99 -fsanitize=undefined,integer
  -fno-sanitize=unsigned-integer-overflow,unsigned-shift-base
  -fno-sanitize-recover=all`) on emitted C plus `src/` runtime.

## Values

- `Nat` is an unsigned 64-bit integer. The lexer refuses a literal larger
  than 18446744073709551615 (`test/parse/nat-range.lang`).
- `natAdd a b w` and `natMul a b w` give a `Nat`. The evidence `w` has the
  type `AddFits a b` or `MulFits a b`. `addFits a b` and `mulFits a b`
  give `none` on overflow. `natSub` stops at 0. `natDiv` and `natMod` take
  a `NonZero Nat` divisor. `docs/host/README.md` gives the no-trap and
  UB-free rules.
- Base types B1 to B11 (`Int`, `Bytes`, `Text`, `Json`, `Pattern`, `Map`,
  `Script`, world carriers) live in the C core or `domain/domain.lang`
  (`SPEC.md` sections 5 and 6).
- On the first-order IR C99 path, each op is total and a value is one
  `uint64_t` word. On the Value-model C99 path, `Nat` and `Flag` inline
  `uint64_t` and heap values share the evaluator `Value` model.

## Overflow tests on C99

- `ADD_CARRY` is `(uint64_t)((uint64_t)(a + b) < a)`, modulo 2^64
  (`src/c99.c`).
- `SUB` is `a >= b ? (uint64_t)(a - b) : 0u`.
- `DIV` and `MOD` guard the divisor (`d == 0u ? 0u : x / d`).
- `test/ir/natops.lang` covers the edge value 18446744073709551615:
  `addOr 18446744073709551615 1` is 0 (`addFits` gives `none`),
  `addOr 18446744073709551615 0` is 18446744073709551615, and
  `pickSecond 18446744073709551615 1` is 1. The gate checks the IR text,
  scans the C99 with `build/ubtool`, builds native executables, runs strict
  UBSan, and compares every differential grid case against `langc eval`.
- `examples/fits.lang` covers the edges of `addFits` and `mulFits`:
  `addOr 18446744073709551615 1` is 7 and `mulOr 4294967296 4294967296`
  is 7 (`test/eval/expect.txt`).

## Limits

- The checker, the evaluator and native Value-model closure calls stop at a
  depth of 2000 (`src/front/check.c`, `src/front/core.h`, Q-S6-5 (a)). The
  parser stops at a nesting of 1000 (`src/front/parser.c`). These limits
  keep the C stack bounded. `test/gate.sh` checks a nesting of 1100
  parentheses and a family fold deeper than 2000 (`deepFold`).
- The evaluator has a fuel of 20000000 steps (`src/front/core.h`). Native
  code charges the same per-command grant (`run_grant`) at closure calls
  and loop iterations (Q-S6-5 (a)). The differential grid uses large values
  only for entries with no loop.
- All memory of `langc` comes from one arena with a limit of 1 GiB
  (`src/main.c`). A run that reaches it stops with `OOM`.
  `langc eval test/ir/spine.lang foldOnes 4294967296` stops with `OOM`.
- `langc run` reserves `budget + (RUN_ARENA_BYTES - A0)` bytes before the
  first effect (`RUN_FIXED_BYTES = 2182820994`, `RUN_TCC_BYTES = 4194304`
  inside `RUN_BASE_BYTES`, `src/run/run.h`).
- First-order IR C99 uses a static fixed-size array `static uint64_t
  nl_heap[W]` where `W` is the largest static heap bound of an entry, at
  least 1 (`src/c99.c`). An entry with no static heap bound refuses
  (`REFUSE_LOWER`, `test/ir/spine.lang`).
- `src/c99.c` stops at a statement nesting of 200 (`C99_DEPTH_MAX`,
  `src/c99.c:40`). The IR printer stops at 4000 (`src/front/lower.c`).
- A loop over a list spine has a fuel of 2^63 steps (`src/front/lower.c`).
  A spine walk whose allocations exceed the static heap limit refuses
  during IR lowering.
- Source files are at most 1 MiB (`src/front/front.h`).

## Measured numbers (S6 and S7)

- S7 U8 full timed gate (`make -j 2 check` outside the sandbox): exit 0,
  `521.231 s` wall, `663.8 MB` peak child RSS (`661.8 MB` polled), 0
  failures, 0 warnings (`check-clang` 14 targets in `3.616 s`). Keeps the
  37 native IR executables (`differential: 2114 cases, 0 mismatches`,
  `ubsan: 37 modules, 0 reports`) and 449 native evals (403 parity, 46 kan,
  0 mismatches, 375 UB and 375 UBSan modules), and checks 252 check
  refusals, 55 arm-table rows (14 codes), 153 run vectors (16 files, 10
  peak; 152 both-engine rows, 151 built executables, 151/151 C99 UB scans,
  151/151 UBSan executables, 0 mismatches), 32/32 DB run/build rows, 27/27
  `serve` checks, 256/256 `mcptool` checks and 42/42 `mcp` checks.
- Start-time medians (S7 U8): `irrun start` 37 files `1169 us`; `run start`
  `test/run/fs.lang fsGlobStar` `5573 us` (cause of difference from S6 U8
  not measured).
- S6 U8 full timed gate (`make check` outside the sandbox, S6 history):
  exit 0, `440.799 s` wall, `663.8 MB` peak child RSS, 0 failures, 0
  warnings. Builds 37 native IR executables (`differential: 2114 cases, 0
  mismatches`, `ubsan: 37 modules, 0 reports`), checks 449 native evals
  (403 parity, 46 kan, 0 mismatches, 375 UB and 375 UBSan modules), checks
  141 run vectors (140 both-engine rows, 139 built executables, 139/139 C99
  UB scans, 139/139 UBSan executables, 0 mismatches), and checks 28/28 DB
  run/build rows.
- Start-time medians (S6 U8): `irrun start` 37 files `1032 us`; `run start`
  `test/run/fs.lang fsGlobStar` `1719 us`.
- Sizes (S6 U7): `build/langc` 2,672,920 B; `build/rt/librt.a` 1,590,054 B;
  `env.lang:hello` exe 818,992 B; `fs.lang:fsGlobStar` exe 873,952 B.

## HOST-LIMIT reasons

The first-order IR (`src/ir.h`, `langc ir`, 2-arg `langc build`) has words,
heap blocks, branches, counted loops and bounded loops, with no calls, no
function values and no stack of its own. Two programs need more than the
first-order IR provides, so IR lowering refuses them with a HOST-LIMIT code
(not defects):

- `REFUSE_RUNTIME_CLOSURE` (`src/front/lower.c`): a function value must
  exist at run time, for example as the result of a `fold`.
  `test/ir/closure.lang` is the gate case.
- `REFUSE_RUNTIME_TREE` (`src/front/lower.c`): a `fold` walks a value of a
  family with two or more recursive fields, and the value exists only at
  run time. `test/ir/tree.lang` is the gate case.

In S6 Value-model C99 (`src/front/gen_lower.c`, used by `langc run`,
single-entry `langc build` and `--engine native`), closures are
defunctionalized (Q-S6-1 (a)) and all folds/unfold compile to loops with an
arena post-order stack (Q-S6-6 (a)). Value-model C99 refuses only a
residual Kan operation on run-time data with `NATIVE_REFUSE_KAN` (Q-S6-11
(a); `--engine eval` still runs it).
