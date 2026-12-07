# TinyCC Wasm realization

Paths below are relative to this host kit, or to the root of a generated
language. The template's `formers/FORMERS.md` gives the host-neutral laws.
`src/front/check.c` lines below 200 are rows of the builtin table; line 3253
is in the check of a `fun` binder. `src/front/lower.c` lines are the
lowering to the IR.

DONE means: `langc check` accepts the former, `langc eval` computes it,
and `langc build` lowers it to Wasm when its value is first-order at run
time. Types, universes and proof contents erase on Wasm. Each op is total; a value is one word.

Status 2026-12-06 (S2): the kernel is the S2 Cubical TT port. `Path`
replaces `Eq`, `Nat` arithmetic takes no-trap evidence, and a domain family
can have strict W-type function fields (`SPEC.md` section 3). The line
references below are those of the S2 tree.

| ID | Former | Status | Where | Evidence |
|---|---|---|---|---|
| F1 | Product | DONE | `src/front/check.c:157`, `src/front/lower.c:626`, `src/front/lower.c:1222` | `examples/formers.lang:3`, `examples/laws.lang:14` |
| F2 | Coproduct | DONE | `src/front/check.c:158`, `src/front/check.c:170`, `src/front/lower.c:1232` | `examples/formers.lang:8`, `examples/laws.lang:15` |
| F3 | Option | DONE | `src/front/check.c:162`, `src/front/check.c:171`, `src/front/lower.c:1234` | `examples/formers.lang:11`, `examples/formers.lang:12` |
| F4 | List | DONE for the kit cons `List`. The cons `List` is kit only (the host ABI): a guest `List` gives `REFUSE_CELL`, and a guest program uses `FreeMon` (`domain/domain.lang:99`) | `src/front/check.c:163`, `src/front/lower.c:919` | `examples/laws.lang:3`, `test/ir/spine.lang:8` |
| F5 | Monad pure/map/bind | DONE over Option, Sum E and List | `src/front/check.c:173`, `src/front/lower.c:1131`, `src/front/lower.c:1146`, `src/front/lower.c:934`, `src/front/lower.c:949` | `examples/monad.lang:4`, `examples/monad.lang:7`, `examples/monad.lang:8`, `examples/laws.lang:10`, `test/ir/spine.lang:10` |
| F6 | Algebra fold | DONE over Nat, List and domain families. HOST-LIMIT: a run-time tree | `src/front/check.c:177`, `src/front/lower.c:1180`, `src/front/lower.c:919`, `src/front/lower.c:1061`, `src/front/lower.c:1081` | `examples/algebra.lang:4`, `examples/algebra.lang:8`, `examples/algebra.lang:6`, `test/ir/spine.lang:19`, `test/ir/tree.lang:3` |
| F7 | Algebra unfold | DONE into List with a Nat step limit | `src/front/check.c:178`, `src/front/lower.c:1007` | `examples/algebra.lang:10`, `examples/algebra.lang:11`, `test/ir/spine.lang:5` |
| F8 | Filter | DONE over Option and List | `src/front/check.c:176`, `src/front/lower.c:1157`, `src/front/lower.c:969` | `examples/monad.lang:12`, `test/ir/spine.lang:11` |
| F9 | Non-dependent Pi | DONE. HOST-LIMIT: a function value at run time | `src/front/check.c:3253`, `src/front/lower.c:1311`, `src/front/lower.c:535` | `examples/functions.lang:2`, `examples/functions.lang:4`, `examples/laws.lang:7`, `test/ir/closure.lang:3` |
| F10 | Dependent Pi | DONE over `Type 0` and over Nat | `src/front/check.c:3253`, `src/front/lower.c:1303` | `examples/functions.lang:8`, `examples/paths.lang:8` |
| F11 | Sigma | DONE | `src/front/check.c:164`, `src/front/check.c:168`, `src/front/lower.c:1223`, `src/front/lower.c:1226` | `examples/sigma.lang:3`, `examples/sigma.lang:5`, `examples/sigma.lang:6` |
| F12 | Eq refl/symm/trans | DONE on `Path`: `refl` and `sym` are builtins; `trans` is a guest def by `hcomp`; a path erases on Wasm | `src/front/check.c:165`, `src/front/check.c:179`, `src/front/check.c:183`, `domain/domain.lang:22`, `src/front/lower.c:1305` | `examples/equality.lang:4`, `examples/equality.lang:5`, `test/check/bad-refl.lang:2` |
| F13 | Eq transport/cong | DONE on `Path`: `transport` is a guest def by `transp`; `cong` is a builtin; `langc eval` reduces `transp`, and only a stuck `transp` gets to the lowering | `src/front/check.c:182`, `domain/domain.lang:9`, `src/front/check.c:180`, `src/front/lower.c:1219`, `src/front/lower.c:1305` | `examples/equality.lang:6` |
| F14 | Universes | DONE for Type 0 and Type 1, without cumulativity | `src/front/lower.c:1302` | `examples/universes.lang:4`, `test/check/universe.lang:1`, `test/check/universe-range.lang:1` |
| F15 | Generic indexed family | PARTIAL: only the domain file declares a family. A family can have indices and strict W-type function fields | `domain/domain.lang:137`, `domain/domain.lang:280` | `examples/bagorbit.lang:7`, `test/check/elim-motive-index.lang:2`, `test/fronttool.c:544` |

F6: a fold over a family with one recursive field (for example `Size`)
lowers to a loop over the spine. A constructor with two or more recursive
fields (for example `Tree`) needs a tree at run time. The lowering refuses
it with `REFUSE_RUNTIME_TREE` when the tree exists only at run time.
A fold over a closed tree works, because normalization folds it at
compile time.

F9: a lambda stays only as the direct function argument of an eliminator.
When a function value must exist at run time, the lowering refuses it
with `REFUSE_RUNTIME_CLOSURE`. Both refusals are HOST-LIMIT reasons, not
defects.

F9 and F15, strict W-types (S2): a constructor field of a domain family
`F` can be a function field of the strict W form
`(b1 : B1) -> ... -> (bn : Bn) -> F params idx` (`SPEC.md` section 3.3).
The families `WTree`, `Ord`, `DepW` and `MiniScript` of
`domain/domain.lang` are examples. `fold`, `elim` and the Kan operations
compute on these families at compile time, in the checker and in
`langc eval` (`examples/wtype.lang`, `examples/wtype-kit.lang`). At run
time a function field is a closure. Thus `langc ir` and `langc build`
refuse a family that has a function field with `REFUSE_RUNTIME_CLOSURE`
until S6: at a constructor (`src/front/lower.c:599`), at a fold
(`src/front/lower.c:1091`) and at a field projection
(`src/front/lower.c:1229`). A family form outside the strict W form gives
`REFUSE_CELL` in the checker.

F15: a domain family can have indices, for example
`family Pos : Size -> Type 0`. Each constructor gives its result index
(`posFirst (firstSize : Size) : Pos (szS firstSize)`). A program cannot
declare a family (rule R1). A field type can refer to an earlier field as
an index (`ixCont : Flag -> IxW ixK` in `test/fronttool.c:544`). The index
erases on Wasm.

The refusal mutants are in `test/check/`: R1 `data.lang`, R2 `axiom.lang`,
R3 `rec.lang`, R4 `core-name.lang`. `test/check/expect.txt` gives the code
for each mutant.

S2 gate (`make check`, 2026-12-06): 0 failures. The gate has 34 examples,
17 parse refusals, 173 check refusals, 11 kit-only refusals, 110 evals,
34 IR lowerings, 10 IR refusals, 4 no-trap modules with 9 bad rows, 37
valid Wasm modules and 2114 differential cases with 0 mismatches. The
three S1 probes (`sqlite`, `libtcc`, `hash`) print `PROBE OK`.
