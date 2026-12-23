# TinyCC C99 and libtcc realization (seeded from `tcc-wasm`)

Paths below are relative to this repository. The file name
`formers/tcc-wasm.md` stays unchanged from the lang-template seed. The
template's `formers/FORMERS.md` gives the host-neutral laws.
`src/front/check.c` lines below 200 are rows of the builtin table; line 3253
is in the check of a `fun` binder (S2 baseline line numbers).
`src/front/lower.c` lines are the first-order IR lowering.

DONE means: `langc check` accepts the former, `langc eval` computes it,
and native C99 lowers and runs it (`src/front/lower.c` + `src/c99.c` for
first-order IR entries; `src/front/gen_lower.c` + `src/native.c` for the
Value-model C99 path used by `langc run`, single-entry `langc build` and
`--engine native`). Types, universes, proof contents, indices and paths
erase at lowering. Each op is total.

Status 2026-12-10 (S7): S7 added the `Serve` streaming cocell (`Frame`,
`StdinFrame`, `StdinEnd`, `Serve` in `domain/domain.lang`), per-step arena
and world reclaim with state deep copy (`src/run/state_copy.c`,
`RT_ABI_VERSION 4u`, `RUN_STATE` exit 125), and the `langc [--db PATH] mcp`
JSON-RPC 2.0 server (`src/mcp_proto.c`, `src/mcp.c`, `docs/MCP.md`), with
no new type formers.

Status 2026-12-10 (S6): S6 removed the seeded Wasm writer (14 paths;
Q-S1-9 (a)) and replaced it with UB-free C99 (`src/c99.c`,
`src/front/gen_lower.c`), libtcc execution (`src/native.c`), ELF runtime
archives (`build/rt/librt.a`, `build/rt/librt-fault.a`,
`RT_ABI_VERSION 3u`) and `test/ubtool.c` plus strict UBSan. Value-model C99
lifts the F6 run-time tree fold limit (arena post-order stack, Q-S6-6 (a))
and the F9 run-time closure and W-type limit (defunctionalized closures
with one `apply` switch, Q-S6-1 (a)); the first-order IR path (`langc ir`,
2-arg `langc build`) stays as the fast path and keeps
`REFUSE_RUNTIME_TREE` and `REFUSE_RUNTIME_CLOSURE` (Q-S6-9 (a)). A residual
Kan operation on run-time data gives `NATIVE_REFUSE_KAN` (Q-S6-11 (a)).

Status 2026-12-06 (S2): the kernel is the S2 Cubical TT port. `Path`
replaces `Eq`, `Nat` arithmetic takes no-trap evidence, and a domain family
can have strict W-type function fields (`SPEC.md` section 3). The line
references in the table below are those of the S2 baseline tree.

| ID | Former | Status | Where | Evidence |
|---|---|---|---|---|
| F1 | Product | DONE | `src/front/check.c:157`, `src/front/lower.c:626`, `src/front/lower.c:1222` | `examples/formers.lang:3`, `examples/laws.lang:14` |
| F2 | Coproduct | DONE | `src/front/check.c:158`, `src/front/check.c:170`, `src/front/lower.c:1232` | `examples/formers.lang:8`, `examples/laws.lang:15` |
| F3 | Option | DONE | `src/front/check.c:162`, `src/front/check.c:171`, `src/front/lower.c:1234` | `examples/formers.lang:11`, `examples/formers.lang:12` |
| F4 | List | DONE for the C-core `List` (opened to guests in S4 per Q-S4-5 (a)); `FreeMon` stays in `domain/domain.lang` | `src/front/check.c:163`, `src/front/lower.c:919` | `examples/laws.lang:3`, `test/ir/spine.lang:8` |
| F5 | Monad pure/map/bind | DONE over Option, Sum E and List (`Result` and `Script` have own monad defs in `domain/domain.lang`) | `src/front/check.c:173`, `src/front/lower.c:1131`, `src/front/lower.c:1146`, `src/front/lower.c:934`, `src/front/lower.c:949` | `examples/monad.lang:4`, `examples/monad.lang:7`, `examples/monad.lang:8`, `examples/laws.lang:10`, `test/ir/spine.lang:10` |
| F6 | Algebra fold | DONE over Nat, List and domain families in Value-model C99 (loops with arena post-order stack, Q-S6-6 (a)). First-order IR HOST-LIMIT: a run-time tree (`REFUSE_RUNTIME_TREE`) | `src/front/check.c:177`, `src/front/lower.c:1180`, `src/front/gen_lower.c` | `examples/algebra.lang:4`, `examples/algebra.lang:8`, `examples/algebra.lang:6`, `test/ir/spine.lang:19`, `test/ir/tree.lang:3`, `test/native/red-guards.lang` |
| F7 | Algebra unfold | DONE into List with a Nat step limit | `src/front/check.c:178`, `src/front/lower.c:1007`, `src/front/gen_lower.c` | `examples/algebra.lang:10`, `examples/algebra.lang:11`, `test/ir/spine.lang:5` |
| F8 | Filter | DONE over Option and List | `src/front/check.c:176`, `src/front/lower.c:1157`, `src/front/lower.c:969` | `examples/monad.lang:12`, `test/ir/spine.lang:11` |
| F9 | Non-dependent Pi | DONE in Value-model C99 (defunctionalized closures + `apply` switch, Q-S6-1 (a)). First-order IR HOST-LIMIT: a function value at run time (`REFUSE_RUNTIME_CLOSURE`) | `src/front/check.c:3253`, `src/front/lower.c:1311`, `src/front/gen_lower.c` | `examples/functions.lang:2`, `examples/functions.lang:4`, `examples/laws.lang:7`, `test/ir/closure.lang:3`, `examples/wtype.lang` |
| F10 | Dependent Pi | DONE over `Type 0` and over Nat | `src/front/check.c:3253`, `src/front/lower.c:1303` | `examples/functions.lang:8`, `examples/paths.lang:8` |
| F11 | Sigma | DONE | `src/front/check.c:164`, `src/front/check.c:168`, `src/front/lower.c:1223`, `src/front/lower.c:1226` | `examples/sigma.lang:3`, `examples/sigma.lang:5`, `examples/sigma.lang:6` |
| F12 | Eq refl/symm/trans | DONE on `Path`: `refl` and `sym` are builtins; `trans` is a guest def by `hcomp`; a path erases at lowering | `src/front/check.c:165`, `src/front/check.c:179`, `src/front/check.c:183`, `domain/domain.lang:22`, `src/front/lower.c:1305` | `examples/equality.lang:4`, `examples/equality.lang:5`, `test/check/bad-refl.lang:2` |
| F13 | Eq transport/cong | DONE on `Path`: `transport` is a guest def by `transp`; `cong` is a builtin; `langc eval` reduces `transp` and `transpBack`, and a residual Kan op on run-time data gives `NATIVE_REFUSE_KAN` | `src/front/check.c:182`, `domain/domain.lang:9`, `src/front/check.c:180`, `src/front/lower.c:1219`, `src/front/lower.c:1305` | `examples/equality.lang:6`, `test/native/refuse.txt` |
| F14 | Universes | DONE for Type 0 and Type 1, without cumulativity | `src/front/lower.c:1302` | `examples/universes.lang:4`, `test/check/universe.lang:1`, `test/check/universe-range.lang:1` |
| F15 | Generic indexed family | PARTIAL: only the domain file declares a family. A family can have indices and strict W-type function fields | `domain/domain.lang:137`, `domain/domain.lang:280` | `examples/bagorbit.lang:7`, `test/check/elim-motive-index.lang:2`, `test/fronttool.c:544` |

F6: in first-order IR (`langc ir`, 2-arg `langc build`), a fold over a
family with one recursive field (for example `Size`) lowers to a loop over
the spine, while a constructor with two or more recursive fields (for
example `Tree`) refuses with `REFUSE_RUNTIME_TREE` when the tree exists
only at run time (a closed tree folds at compile time). In Value-model C99
(`src/front/gen_lower.c`, Q-S6-6 (a)), all folds and unfold compile to
loops with an explicit post-order work stack in the arena for trees and
mutual blocks.

F9: in first-order IR, a lambda stays only as the direct function argument
of an eliminator, and a run-time function value refuses with
`REFUSE_RUNTIME_CLOSURE`. Both IR refusals are HOST-LIMIT reasons, not
defects. In Value-model C99 (Q-S6-1 (a)), closures are defunctionalized
`Value` records `[lambda id, free vars]` dispatched by one generated
`apply` switch with no C function pointers.

F9 and F15, strict W-types (S2, native in S6): a constructor field of a
domain family `F` can be a function field of the strict W form
`(b1 : B1) -> ... -> (bn : Bn) -> F params idx` (`SPEC.md` section 3.3).
The families `WTree`, `Ord`, `DepW` and `MiniScript` of
`domain/domain.lang` are examples. `fold`, `elim` and the Kan operations
compute on these families at compile time, in the checker and in
`langc eval` (`examples/wtype.lang`, `examples/wtype-kit.lang`), and S6
Value-model C99 runs them natively (`native eval` parity rows). First-order
IR (`langc ir` and 2-arg `langc build`) still refuses a family that has a
function field with `REFUSE_RUNTIME_CLOSURE` at a constructor, fold or
field projection (Q-S6-9 (a)). A family form outside the strict W form
gives `REFUSE_CELL` in the checker.

F15: a domain family can have indices, for example
`family Pos : Size -> Type 0`. Each constructor gives its result index
(`posFirst (firstSize : Size) : Pos (szS firstSize)`). A program cannot
declare a family (rule R1). A field type can refer to an earlier field as
an index (`ixCont : Flag -> IxW ixK` in `test/fronttool.c:544`). The index
erases at lowering.

The refusal mutants are in `test/check/`: R1 `data.lang`, R2 `axiom.lang`,
R3 `rec.lang`, R4 `core-name.lang`. `test/check/expect.txt` gives the code
for each mutant.

S7 U8 gate (`make -j 2 check`, 2026-12-10): 0 failures, 0 warnings, 521.2 s
wall, 663.8 MB peak child RSS. The gate has 34 examples, 32 parse refusals,
252 check refusals, 14 kit-only refusals, 1 time hint, 110 evals, 19
B-group files (290 vectors, 12 ABI), 449 native evals (403 parity, 46 kan,
0 defer, 0 mismatches), 375 native UB/UBSan modules (0 violations, 0
reports), 34 IR lowerings, 48 IR refusals, 22 UB bad rows, 41 UB modules,
37 native IR executables (37 UBSan modules, 0 reports), 2114 differential
cases with 0 mismatches, 4 `PROBE OK`, 37 DB rows, 55 arm-table rows (14
codes), 153 run vectors (152 both-engine rows, 151 built exes, 151/151 C99
UB scans, 151/151 UBSan exes), 32/32 DB run/build checks, 27/27 `serve`
checks, 256/256 `mcptool` checks, 42/42 `mcp` checks, and 3 regression
suites passed.

S6 U8 gate (`make check`, 2026-12-10): 0 failures, 0 warnings, 440.8 s
wall, 663.8 MB peak child RSS. The gate has 34 examples, 32 parse refusals,
240 check refusals, 14 kit-only refusals, 1 time hint, 110 evals, 19
B-group files (290 vectors, 12 ABI), 449 native evals (403 parity, 46 kan,
0 defer, 0 mismatches), 375 native UB/UBSan modules (0 violations, 0
reports), 34 IR lowerings, 48 IR refusals, 22 UB bad rows, 41 UB modules,
37 native IR executables (37 UBSan modules, 0 reports), 2114 differential
cases with 0 mismatches, 4 `PROBE OK`, 37 DB rows, 54 arm-table rows, 141
run vectors (140 both-engine rows, 139 built exes, 139/139 C99 UB scans,
139/139 UBSan exes), 28/28 DB run/build checks, and 3 regression suites
passed. (S2 baseline gate on 2026-12-06 had 34 examples, 17 parse refusals,
173 check refusals, 11 kit-only refusals, 110 evals, 34 IR lowerings, 10 IR
refusals, 37 Wasm modules and 2114 differential cases.)
