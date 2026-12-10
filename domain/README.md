# Domain slot

In S2 the domain is the kernel prelude and the IR test families of
rampart-lang b935f1a (which is pontoon-lang a82331d).
`domain/domain.lang` holds the domain. At build time, `tcc -run
gen/embed.c` copies it into `build/domain.c`, so the domain is part of
`build/langc`. `langc` loads the domain first, then the program.

## What the file holds

- `family` declarations. Only this file can declare a family. In a
  program, `family` is refused with `REFUSE_DATA` (rule R1).
- `def` operations, written in the language.
- Line comments that start with `--`.

Each family, constructor, field and definition name in this file becomes
a core name. A program cannot use one of them as a new definition name
(rule R4, `REFUSE_NAME`).

## Family syntax

```
family NAME (param : T)* := ctor (field : T)* | ctor (field : T)* ...
```

- A family with only nullary constructors is an enum.
- A family with one constructor is a record. It gets one projection for
  each field name.
- A field can have the type of its own family. Such a field is recursive.
- A parameter is an index (former F15). A constructor takes the indices
  first.
- A `fold` over a family takes one argument for each constructor, in
  declaration order. A constant constructor takes a value. A constructor
  with fields takes a function. A recursive field arrives folded.

In the first-order IR (`langc ir`, 2-arg `langc build`), a constructor
value is a heap block: word 0 is the constructor index in declaration
order, field K is word 1 + K, each op is total, and a value is one word. A
`fold` over a family with one recursive field lowers to a loop, and a
family with two or more recursive fields refuses with `REFUSE_RUNTIME_TREE`
(`docs/host/CAPABILITY.md`). In S6 Value-model C99 (`langc run`,
single-entry `langc build`, `--engine native`), all folds compile to loops
with an arena post-order work stack (Q-S6-6 (a)).

## The prelude

The prelude comes from permit-lang 3d47120 (S2). The kit
sample (`Color`, `Item`, `Stack`, `Tree`, `Lot`) is not in the domain: it
uses `natMul`, and the kernel has no `natMul`.

| Kind | Names |
|---|---|
| Families | `S1`, `Trunc1`, `Trunc0`, `Size`, `Parity`, `Empty`, `Bag`, `FreeMon`, `Pos`, `SwapWord`, `ChoiceBag`, `OrbitN`, `Charter` |
| Path operations | `transport`, `subst`, `J`, `JRefl`, `trans`, `isProp`, `isSet` |
| Size and word operations | `sExtend`, `sDuplicate`, `sizeFlip`, `sizeEven`, `sizePred`, `OpPos`, `consP`, `swapFront`, `actW` |
| Free monoid operations | `fmCons`, `fmIsSet`, `fmFold`, `fmBind`, `fmMap` |
| Equivalences | `isContr`, `fiber`, `isEquiv`, `Equiv`, `idEquiv`, `isoCap`, `isoPath`, `isoToEquiv`, `ua`, `uaArrow` |

Many kernel rows in `examples/`, `test/check/` and `test/eval/expect.txt`
use these names.

## The IR test families

S3 adds `Tree`, `Signal`, `Window`, `Hop` and `Echo` from permit-lang
18deea2 for the IR rows. `Size` is in the prelude.

| Family | Kind | Use |
|---|---|---|
| `Tree` | two recursive fields, `forkLeft` and `forkRight` | the tree refusal `test/ir/tree.lang` |
| `Size` | one recursive field, `szPred` | `sizeSum` and `sizeTrap`; `test/ir/spine.lang` (the heap refusal and the spine evals) |
| `Signal`, `Window` | a block with no recursive field | the block case split `test/ir/block.lang` |
| `Hop`, `Echo` | a block; each has one recursive field of the other family | the block refusal `test/ir/hop.lang` |

`family Tree` exists only for the tree refusal. The gate row checks that
the lowering refuses a fold over a run-time tree with
`REFUSE_RUNTIME_TREE`. Rule R1 lets only this file declare a family, so
the family must be here. The blocks `Signal` / `Window` and `Hop` /
`Echo` exist only for the block rows.

## The W-type test families

Slice S2 of `errand-lang` adds five families that have a strict W-type
function field (`SPEC.md` section 3.3). `fold` and `elim` compute on them
in the checker, in `langc eval` and in S6 Value-model C99
(`examples/wtype.lang`, `examples/wtype-kit.lang`, Q-S6-1 (a)). The
first-order IR lowering (`langc ir`, 2-arg `langc build`) still refuses
each of them with `REFUSE_RUNTIME_CLOSURE` (Q-S6-9 (a)).

| Family | Function field | Kind |
|---|---|---|
| `WTree` | `wBranch : Sum Unit Unit -> WTree` | two branches |
| `Ord` | `ordSeq : Nat -> Ord` | infinite branching over `Nat` |
| `DepW` | `depStep : (n : Nat) -> Fin n -> DepW` | a dependent domain with two arguments |
| `MiniScript` | `msNext : Sum Unit Unit -> MiniScript A` | a cell monad with a parameter and a continuation field |
| `WRec` | `wRecNext : Sum Unit Unit -> WRec` | one constructor; the field projection refusal of the lowering |

## The S4 base error and result families

Slice S4 adds three small domain families and six total guest operations in
`domain/domain.lang` (O14 RULED for S4 by Q-S4-1 (a)):

| Family | Constructors | Operations | Group |
|---|---|---|---|
| `Result E A` | `resOk (resOkVal : A)`, `resErr (resErrVal : E)` | `resultPure`, `resultCase`, `resultMap`, `resultBind` | B2 collections |
| `Utf8Err` | `utf8InvalidByte (utf8BadOffset : Nat)`, `utf8Truncated (utf8TruncOffset : Nat)` | `bytesDecodeUtf8 : Bytes -> Result Utf8Err Text` | B1 values (E-5) |
| `JsonErr` | `jsonUnexpected`, `jsonTruncated`, `jsonTrailing`, `jsonBadEscape`, `jsonBadSurrogate`, `jsonControlChar`, `jsonBadNumber`, `jsonDuplicateKey`, `jsonTooDeep` (each carries a `Nat` code point offset) | `jsonParse : Text -> Result JsonErr Json` | B5 JSON (E-5, Q-S4-7 (a)) |

`Found A` and `Piece A` (group B4) live in the C core rather than in
`domain/domain.lang` (Q-S4-20 (a)), so Rule R1 (`REFUSE_CELL`) stays
unchanged and `foundStart`, `foundEnd`, and `foundValue` take no explicit
type argument.

## The S5 Script, Entry, sum and decoder families

Slice S5 adds 11 domain families, 2 monad definitions, 29 command and helper
definitions, and 17 response decode definitions in `domain/domain.lang`
(O14 RULED for S5 by Q-S5-3 (a) and Q-S5-9 (a)):

| Family | Constructors | Role and group |
|---|---|---|
| `FsErr` | `fsNotFound`, `fsPermission`, `fsNotDir`, `fsIsDir`, `fsExists`, `fsNotEmpty`, `fsNoSpace`, `fsCrossDevice`, `fsNameTooLong`, `fsIo`, `fsLimit`, `fsOther (fsOtherErrno : Nat)` | B6 file system fault sum (12 arms) |
| `FsKind` | `fsKindFile`, `fsKindDir`, `fsKindLink`, `fsKindOther` | B6 `FsStat` file kind (`fsStatKind`) |
| `StdioErr` | `stdioClosed`, `stdioFailed (stdioFailedErrno : Nat)` | B8 stdio fault sum (2 arms) |
| `ProcResult` | `procExited`, `procSignaled`, `procSpawnFailed`, `procTimedOut`, `procOver` | B7 subprocess result sum (5 arms) |
| `HttpErr` | `httpDns`, `httpConnect`, `httpTls`, `httpCert`, `httpTimedOut`, `httpClosed`, `httpBadResponse`, `httpIo` | B11 HTTP/TLS fault sum (8 arms) |
| `TrustErr` | `trustMissing`, `trustEmpty`, `trustTooMany`, `trustIo` | B11 trust bundle fault sum (4 arms) |
| `Iso8601Err` | `iso8601BadSyntax`, `iso8601BadField`, `iso8601OutOfRange` | B9 ISO 8601 parse fault sum (3 arms) |
| `Interrupt` | `sigInt`, `sigTerm` | B8 signal sum (`SIGINT`/`SIGTERM`, C1) |
| `Capped E A` | `capOk (capOkVal : A)`, `capOver`, `capErr (capErrVal : E)` | Capped world-sized response sum (E-9) |
| `Script A` | 26 constructors on one line (`scPure`, `scExit`, 6 B8, 3 B9, 11 B6, 2 B7, 2 B11; 5 `Capped` commands) | Free cell monad for scripts (`scriptPure`, `scriptMap`; `scriptBind` is C op `OP_SCRIPT_BIND` per Q-S5-9 (a)) |
| `Entry` | `entryOf (entryBudget : Nat) (entryCleanupFuel : Nat) (entryBody : Script ExitCode) (entryOnInterrupt : Interrupt -> Script ExitCode)` | Top-level entry contract for `langc run` and single-entry `langc build` |

Command and helper definitions: `argv`, `env`, `cwd`, `exit`, `writeStdout`,
`writeStderr`, `readStdin`, `utcNow`, `monotonicNow`, `sleepBounded`,
`fsRead`, `fsWrite`, `fsAppend`, `fsReplace`, `fsList`, `fsGlob`, `fsStat`,
`fsMkdir`, `fsRemove`, `fsCopy`, `fsMove`, `fsTempdir`, `procRun`,
`procPipe`, `httpRequest`, `systemTrust`, `fsStatKind`, `parseIso8601`, and
`trustAnchorsOfPem`. Decode definitions: `fsErrOfCode`, `stdioErrOfCode`,
`iso8601ErrOfCode`, `interruptOfCode`, `fsKindOfCode`, `httpErrOfCode`,
`trustErrOfCode`, `respFsPath`, `respFsUnit`, `respFsBytes`, `respFsNames`,
`respFsStat`, `respStdio`, `respStdin`, `procResultOf`, `respHttp`, and
`respTrust`. The 10 S5 world carriers (`FsPath`, `FsStat`, `CmdSpec`,
`UtcTime`, `Instant`, `Duration`, `HttpReq`, `HttpResp`, `ExitCode`,
`TrustAnchors`) live in the C core (`SPEC.md` section 6.1).

## The S7 Serve and stdin frame families

Slice S7 adds 4 domain families in `domain/domain.lang` (Q-S7-0 to Q-S7-3
(a); `SPEC.md` section 6.1):

| Family | Constructors | Purpose |
|---|---|---|
| `Frame` | `frameLines (frameLinesCap : Nat)`, `frameChunks (frameChunksCap : Nat)` | Stdin framing with a byte cap for each frame |
| `StdinFrame` | `stdinLine (stdinLineBytes : Bytes)`, `stdinOver` | The input of one step: one frame, or the mark of a frame above the cap |
| `StdinEnd` | `stdinEof`, `stdinClosed`, `stdinFailed (stdinFailedErrno : Nat)` | The end of the stdin stream (3 arms) |
| `Serve` | `serveOf (serveBudget : Nat) (serveCleanupFuel : Nat) (serveFrame : Frame) (serveStateCap : Nat) (serveSeed : Sigma (S : Type 0) (Prod S (Prod (S -> StdinFrame -> Script (Sum ExitCode S)) (S -> StdinEnd -> Script ExitCode)))) (serveOnInterrupt : Interrupt -> Script ExitCode)` | Top-level server contract for `langc run` and `langc build`: a hidden state type, a seed state, a step function and an end function |

Since S7 the two S5 test entries in `test/run/stdin.lang` have the names
`readStdinOver` and `readStdinClosed` (Q-S7-12 (a)). The rename removes a
rule R4 name collision with the constructors `stdinOver` and `stdinClosed`.

## How to replace the domain

1. Write your families and definitions in `domain/domain.lang`. Keep the
   names apart from the core names in `README.md`.
2. Change the examples and the tests that use the prelude names and the
   IR test families: the kernel rows in `examples/`, `test/check/` and
   `test/eval/`, their lines in the `expect.txt` files, and
   `test/ir/spine.lang`, `test/ir/tree.lang`, `test/ir/block.lang` and
   `test/ir/hop.lang`.
3. Keep a family with two recursive fields for `test/ir/tree.lang`, or
   remove that file and its block in `test/gate.sh`.
4. Run `make check` in the kit directory. The build makes `build/domain.c`
   again when `domain/domain.lang` changes.
