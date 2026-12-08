# errand-lang specification

Status: S4 complete (2026-12-07, before milestone S5). `errand-lang` is a
working name.

## 1. Purpose

errand-lang is a scripting language that replaces the Python and Bash
scripts that claude, codex and antigravity agents wrote on this computer
(`design/DESIGN.md` section 1; `docs/PLAN.md` R2; `docs/CORPUS.md`). One
script is a value of the cell monad `Script A`, and one server or stream
filter (`langc mcp`, `langc serve`, stdin line filters) is its cocell dual
(`docs/PLAN.md` section 3).

The compiler `langc` checks each definition. It refuses each definition
that can cause a run-time error (PLAN R1, `docs/PLAN.md` section 2): each
failure of the world (files, processes, decode, signals, database, HTTP)
is a typed sum arm that the program must handle. A codebase is one SQLite
database (`errand.db`) of checked errand-lang definitions, with no
TypeScript in the toolchain (Q-S1-1 (a)). The key of a definition is the
Poseidon2 hash over the BN254 scalar field Fr of its canonical resolved
syntax tree (Q-S1-4 (c); `docs/PLAN.md` section 4). Source text is an
input format and an export view.

The host is TinyCC (`PIN`). Today the seeded kit writes a Wasm MVP module.
S6 removes the Wasm writer and replaces it with native execution in memory
through libtcc (`langc run`) and standalone executables through TinyCC
(`langc build`), keeping the kit evaluator as the differential oracle
(Q-S1-9 (a)).

Its type formers are F1 to F15 of `formers/FORMERS.md`, read as cell
monads (extended to general W-types with strictly positive function
fields, Q-S1-3 (b)) and their duals. Its core data types and core
operations are only the minimum base signature of `design/DESIGN.md`,
confirmed against the 14,106-script agent corpus in `docs/CORPUS.md` and
`docs/PLAN.md` section 5.

## 2. Programs

Today a program is one file: a sequence of definitions with `--` comments.

```
def NAME : TYPE := TERM
```

The compiler refuses these host forms in a program (`formers/tcc-wasm.md`;
`test/check/expect.txt` gives the codes):

| Kit rule | Form | Code |
|---|---|---|
| R1 | a `family` declaration | `REFUSE_DATA` |
| R2 | an `axiom` declaration | `REFUSE_AXIOM` |
| R3 | `def rec`, or a definition that uses itself or a later definition | `REFUSE_REC` |
| R4 | a core name, a domain name, a reserved name or a repeated name | `REFUSE_NAME` |

The kit rules R1 to R4 are not the requirements of `docs/PLAN.md`. In this
file "PLAN R1" is the requirement that no accepted definition can cause a
run-time error. S2 ported the notary-lang S2 kernel and R1 checker
(Q-S1-8 (a), Q-S2-4). The checker gives `REFUSE_TRAP` for an open no-trap
obligation, `REFUSE_PARTIAL` for a divisor that is not `NonZero`, and
`REFUSE_CELL` for a family outside the strict W-type rule (Q-S2-1;
section 3).

S4 adds guest literals (Q-S4-2 (a), Q-S4-3 (a), Q-S4-5 (a)):

- `Int` literals: arbitrary-precision decimal digits; a leading `-` with
  digits is one token (`-5`). Under a `Nat` or `Fin` expected type hint, a
  non-negative literal up to 2^64 - 1 checks as u64 `Nat` (overflow gives
  `NAT_RANGE`).
- `Text` literals: `"..."` checked at lex time. Invalid UTF-8 gives `LEX_UTF8`.
  Unescaped control bytes and unknown escapes give `LEX_STRING`. Escapes are
  `\n`, `\t`, `\r`, `\\`, `\"`, `\{`, and `\u{HEX}` (1 to 6 hex digits for a
  valid Unicode scalar value), plus one interpolation form `"a{e}b"` where
  each `{e}` has type `Text` and desugars to `textConcat`.
- `Bytes` literals: `b"..."` with printable ASCII bytes and escapes `\n`,
  `\t`, `\r`, `\\`, `\"`, and `\xHH` (`LEX_BYTES` on invalid escapes or
  non-ASCII bytes).
- List literals: `[a, b, c]` and `[]` (requiring an expected `List A` type).

In the database, `Int`, `Text`, and `Bytes` literals encode canonically with
`TREE_TAG_INT` (0x13), `TREE_TAG_TEXT` (0x14), and `TREE_TAG_BYTES` (0x15),
while `TREE_TAG_NAT` stays 8 bytes for u64 `Nat`. To preserve stored hashes,
export writes normalized digest and decimal values as `sha256Of` with a
32-byte `Bytes` literal and `jsonDecimalOf` with a `Text` literal containing
a valid JSON number with a fraction or exponent. In `langc eval`, entry
parameters and results support `Nat`, `Flag`, `Int`, `Bool`, and `Text`.
Results also support `Option` of each. A program cannot add an unproved
axiom or general recursion. Recursion comes only from structural `fold` and guarded `unfold`
(F6, F7). The compiler writes the target; a program cannot.

The unit is the codebase database (`errand.db` by default, or `--db PATH`;
`docs/PLAN.md` section 4), not the file. `langc [--kit] [--db PATH] add PROG`
checks and inserts definitions in one atomic SQLite `BEGIN IMMEDIATE`
transaction and re-checks outside dependents on a repoint.
`langc [--db PATH] export DIR` opens the database read-only and writes text
views in dependency order. `langc [--db PATH] rename OLD NEW` repoints one
name in constant time without reading the database for validation
(`RENAME_NAME_MAX` is 255 bytes; `rename_only_def` stays as a second guard).
`langc [--kit] [--db PATH] query FORM ARG` opens the database read-only and
serves 8 forms: `name`, `hash`, `refs`, `callers` (1-hop named callers, name
or 64-hex hash), `type` (surface type and hashes, name or 64-hex hash),
`dependents` (transitive named dependents), `find-by-signature` (resolves
database `Type` aliases and honors `--kit` through the `defs_type` index)
and `history`. Each refused database command (including parse and check
failures on `add`) prints one 6-field JSON fault line on stdout (`fault`,
`hash`, `name`, `kind`, `constraint`, `hint`, where `kind` is `definition`,
`contract`, `type constraint` or `db`). Fixed fault text buffers
(`STORE_TEXT_BYTES` = 200) keep at most 199 bytes of `name` or `constraint`.

`domain/domain.lang` holds the prelude of the S2 port (guest definitions
such as `transport` and `trans` over the Cubical TT kernel, Q-S1-8 (a)),
the prelude families (for example `Size`, `FreeMon` and `Pos`), the IR
test families (`Tree`, `Signal`, `Hop`), the W-type test families `WTree`,
`Ord`, `DepW`, `MiniScript` and `WRec` (section 3.3), and the S4 base
families `Result`, `Utf8Err` and `JsonErr` with `resultPure`, `resultCase`,
`resultMap`, `resultBind`, `bytesDecodeUtf8` and `jsonParse`
(`domain/README.md`).

## 3. Type formers

The type formers are F1 to F15 of `formers/FORMERS.md`. This language
seeds from the tcc-wasm column of the realization matrix.
`formers/tcc-wasm.md` gives the host form of each former.

| ID | Status on tcc-wasm | Effect on this language | Open item |
|---|---|---|---|
| F15 | PARTIAL: only the domain file declares a family (kit rule R1); a family can have indices, and each constructor gives its result index (`family Pos : Size -> Type 0`); the index erases on Wasm | Base types and `Script` are core in C or domain families; a domain family can have strict W-type function fields (RULED Q-S2-1; section 3.3) | O14 |
| F6 | DONE with a host limit: a fold over a run-time tree refuses with `REFUSE_RUNTIME_TREE` | `Script` trees interpret in the S5 runner; pure folds compile to loops in S6 with static stack depth (E-9) | O14 |
| F9 | DONE with a host limit: a function value at run time refuses with `REFUSE_RUNTIME_CLOSURE` | `Script` continuations (`Resp c -> Script A`) and W-type function fields check, fold and eliminate in the checker and in `langc eval`; `langc ir` and `langc build` refuse a family that has a function field until S6 (Q-S2-1) | none (O18 RULED) |
| F12, F13 | DONE on `Path`: the S2 kernel has `I`, `Path`, `PathP`, `hcomp`, `transp` and `Glue`; `Path` replaces `Eq` (RULED Q-S2-3) | `refl`, `sym`, `cong` and `funExt` are builtins; `trans` and `transport` are guest definitions of `domain/domain.lang`; a path erases on Wasm | none (O19 RULED) |

PLAN R4 reads the formers as cell monads and their duals (`docs/PLAN.md`
section 3). Q-S1-3 (b) extends cell families beyond first-order
constructors to general W-types (strictly positive function fields for
`Script` and user families). Q-S2-1 fixes the strict W form (section 3.3).

### 3.1 Kernel (S2)

S2 ported the Cubical TT kernel of notary-lang commit `1bcab14` and three
later kernel fixes (RULED Q-S2-4). The kernel has the interval `I`, `Path`,
`PathP`, `hcomp`, `transp` and `Glue`. `Path` replaces `Eq` (RULED Q-S2-3).
The three fixes:

1. `transp` along a type line of `Fin`, `Map`, `NonZero`, `AddFits` or
   `MulFits` gives the base only when the line is constant. If the line is
   not constant, `transp` stays stuck (`test/check/transp-fin-nonconst.lang`).
2. `first` and `second` check a `pair`, or a `flagIf` of pairs, against the
   expected component type when the argument has no inferable type.
3. `either` and `option` check a scrutinee that has no inferable type
   against the domains of the two branches (`examples/s4-elab.lang`).

### 3.2 R1 checker (S2)

The seed had ten kit trap sites, T-1 to T-10: erased proofs kept trap
flags, `natAdd` and `natMul` trapped on u64 overflow, and eight more. S2
removed each site (E-1; `docs/PLAN.md` section 2 gives the table). No
accepted program gives `trap`. The result is a check refusal or a typed
value.

- `natAdd a b w` and `natMul a b w` take evidence `w` of type `AddFits a b`
  or `MulFits a b`. The literal evidence `fits` checks only when `a` and `b`
  are closed and the result is in the u64 range. If not, the checker gives
  `REFUSE_TRAP` with a fix hint. `addFits a b` and `mulFits a b` give an
  `Option` of the evidence, so a program handles the `none` arm
  (`examples/fits.lang`).
- `natDiv a d` and `natMod a d` take a divisor `d` of type `NonZero Nat`.
  `nonZero k` gives `Option (NonZero Nat)`. The literal 0 is not a value of
  `NonZero Nat`: the checker gives `REFUSE_PARTIAL`.
- A Wasm entry decodes each argument totally. A `Flag` argument of 2 or
  more gives the typed result `Refused` (status 1, value 0), not a trap
  (`docs/host/README.md`).
- The IR has no trap statement and no trap flag words. The Wasm memory is
  fixed (no `memory.grow`), and the writer guards each `i64.div_u` so that
  the divisor is not 0.
- `test/notraptool.c` scans each built module. It refuses `unreachable`,
  `memory.grow`, each opcode outside its list and each `call` outside the
  static depth bound (gate rows `notrap`: 4 modules, 9 bad rows).
- `EVAL_FUEL` (20000000 steps) and `EVAL_DEPTH` (2000) are host tool limits
  of `langc eval` (RULED Q-S2-2). PLAN R1 applies to the checked program
  and its targets.

### 3.3 Strict W-type families (S2, RULED Q-S2-1)

A constructor field of a family `F` can be a function field of the strict
W form, with n at least 1:

```
(b1 : B1) -> ... -> (bn : Bn) -> F params idx
```

No family of the block occurs in a `Bi` or in an index. A `Bi` can name the
parameters and the earlier fields. The codomain is `F` at its own
parameters. "Finitary" means a finite number of constructors and fields;
the branching through `B` can be infinite.

The induction hypothesis of a function field `f` is
`(b1 : B1) -> ... -> (bn : Bn) -> P idx (f b1 .. bn)`. `fold`, `elim`,
conversion with Pi eta, `transp` and `hcomp` work on these families in the
checker and in `langc eval` (`examples/wtype.lang`,
`examples/wtype-kit.lang`). `langc ir` and `langc build` refuse a family
that has a function field with `REFUSE_RUNTIME_CLOSURE` (HOST-LIMIT) until
S6 gives closures. The `Script` continuation `Resp c -> Script A` of S5
uses the same rule.

Each other occurrence of the family gives `REFUSE_CELL` with a fix hint:

| # | Refused form | Example |
|---|---|---|
| N-1 | `F` in a domain | `(F -> B) -> F`, `(x : F) -> F` |
| N-2 | Not strict: `F` in a domain of a domain | `((F -> B) -> B) -> F` |
| N-3 | `F` nested under a different former | `List F`, `Option (B -> F)`, `Prod F F` |
| N-4 | A codomain at other parameters, or a block family in an index | `F` with its two parameters swapped |
| N-5 | A path over a function field | `Path (Flag -> F) ...` in a field type |
| N-6 | A function field in a `state` family | `test/check/wtype-state-fun.lang` |

A program cannot declare a family (kit rule R1, `REFUSE_DATA`), so the rows
N-1 to N-5 are domain rows of `test/fronttool.c`.

## 4. Structures

- **Monad**: `pure`, `map`, `bind` on `Option`, `Sum E` and `List` today;
  `Result` and `Script` join in S4 and S5.
- **Algebra**: `fold` on `Nat`, `List` and the domain families. `unfold`
  into `List`, with a `Nat` step limit.
- **Filterable**: `filter` on `Option` and `List`. `filter` on `Sum`
  refuses with `TYPE_MISMATCH` (`test/check/filter-sum.lang`).

Carriers that the seed host does not give yet: ordered `Map` and `Json`
(S4), the `Script` cell monad (S5), and the cofree cocell duals for stdin
line streams, `langc mcp` and `langc serve` (S7, S10).

## 5. Core types

The design specifies the minimum base signature for agent scripting
(`design/DESIGN.md` section 1). The corpus survey (`docs/CORPUS.md`,
14,106 in-scope scripts) confirms groups B1 to B10 and records B11 network
usage; Q-S1-13 (b) places B11 IN. O14 is RULED for S4 groups B1 to B5 and
B10 (Q-S4-1 (a), Q-S4-8, Q-S4-20 (a)) and remains open for S5 groups B6 to
B9 and B11.

| Group | Types | Meaning (`design/DESIGN.md` section 1; `docs/CORPUS.md`) | Host form and notes |
|---|---|---|---|
| B1 values | `Bool`, `Int`, `Nat`, `Bytes`, `Text`, `Unit`, `Prod`/`Sigma`, `Sum`, `NonZero`, `Utf8Err` | Core values (int in 5,665 Py files, str 5,826, bool 3,621, bytes 970, UTF-8 1,657) | C-core carriers (`Int` is sign + u32 limbs in C, Q-S1-5 (a), Q-S4-2 (a); guest `Nat` is u64 for sizes, indices and fuel; `Text` is valid UTF-8 by construction); `Utf8Err` is a domain family (`domain/domain.lang`). Done in S4. |
| B2 collections | `List A`, `Map K V`, `Option A`, `Result E A` | Ordered collections and typed optional/fallible cells (list 5,230, dict 3,277, None 2,215, try 1,272) | `List`, `Map` and `Option` are C-core (`List` open to guests with `[a, b, c]` literals, Q-S4-5 (a); `Map` admits `Text`, `Bytes`, `Int` and `Nat` keys in total order, Q-S4-4 (a)); `Result E A` is a domain family (`domain/domain.lang`). Done in S4. |
| B3 text | (`Text`, `Int`, `Nat`, `List Text`) | Pure text operations (76,928 Py calls; 70,372 shell text pipeline calls) | Uses B1/B2 C-core types; one interpolation form `"a{e}b"` for `Text` holes (Q-S4-3 (a)). Done in S4. |
| B4 text patterns | `Pattern A`, `Found A`, `Piece A` | Text pattern combinator vocabulary with a denotation: regular languages on code points, a Kleene algebra with tests on text positions, typed results in place of capture groups (`re` in 1,674 Py files; `rg` 23,058 shell calls; `docs/PATTERNS.md`) | C-core types (`Found A` and `Piece A` placed in C core by Q-S4-20 (a) so Rule R1 stays unchanged). No regex syntax and no `RegexErr`; linear-time matching (E-5, E-8, Q-S4-8 to Q-S4-20). Done in S4. |
| B5 JSON | `Json`, `JsonErr` | Strict RFC 8259 JSON interchange (`json` in 1,687 Py files; `jq` 77 shell calls) | `Json` is an opaque C-core carrier (integers as `Int`, fraction/exponent numbers as validated text, depth cap 512, duplicate keys refused, canonical print, Q-S4-7 (a)); `JsonErr` is a 9-arm domain family (`domain/domain.lang`). Done in S4. |
| B6 paths and files | `FsPath`, `FsStat`, `FsErr` | Pure paths and total file system results (`pathlib` 2,431, 50,621 Py FS calls, 19,683 shell FS cmds) | Every read takes a byte cap with an `Over` arm (E-6, E-9, Q-S1-6 (a)). Slice S5. |
| B7 processes | `CmdSpec`, `ProcResult` | Subprocess invocation and two-command pipes (`subprocess` 2,497 Py files; 197,336 shell cmds, 48,469 pipes) | Argument vector only (no shell text), timeout and output caps; result sum `Exited`, `Signaled`, `SpawnFailed`, `TimedOut`, `Over` (E-7). Slice S5. |
| B8 environment | `ExitCode`, `Signal`, `StdinStream` | CLI arguments, env, cwd, stdio and signal arms (`sys` 4,599, `os.environ` 696, `signal` 279; 101,003 redirects) | Raw args and env are `Bytes` with UTF-8 decode sum (E-12). `SIGINT` and `SIGTERM` have typed handler arms (Q-S1-7 (b), O21). `StdinStream` is a cocell (S7). Slices S5, S7. |
| B9 time | `UtcTime`, `Instant`, `Duration` | Wall UTC clock, monotonic clock, bounded sleep, ISO 8601 (`time` 732, `datetime` 149; `date` 1,828, `sleep` 238) | Bounded sleep only (E-8). Slice S5. |
| B10 hashing and encoding | `Sha256Digest` | Script SHA-256, hex and base64 (`hashlib` 1,840 Py files; `shasum` 5,643 shell calls) | Opaque 32-byte C-core carrier (Q-S4-1 (a)), distinct from codebase definition hashing (Poseidon2 over BN254 Fr, Q-S1-4 (c)). Done in S4. |
| B11 network | `HttpReq`, `HttpResp`, `HttpErr` | Native HTTP/HTTPS client (`curl` 40, `gh` 11, `urllib` 15, `http` 3, `socket` 6) | Backed by a TLS library compiled by TinyCC (Q-S1-13 (b), O20); response body takes a byte cap (E-9). Slice S5. |
| Effects and duals (R4) | `Script A`, `Server Req Resp` | Free cell monad for scripts; final coalgebra (Mealy machine) for servers | `Script` continuation `Resp c -> Script A` admitted under Q-S1-3 (b). Slices S5, S7. |

## 6. Core operations

Each group below follows `docs/PLAN.md` section 5 and `docs/CORPUS.md`.
S4 fixes all operations for B1 to B5 and B10 (all refuse Wasm lowering
with `REFUSE_LOWER` until S6 and export as plain names in the database).
Exact function signatures for S5 groups are fixed in S5.

| Group | Operations | Meaning and R1 obligation (`docs/PLAN.md` sections 2 and 5) | Slice |
|---|---|---|---|
| Kit `Nat` | `natAdd`, `natSub`, `natMul`, `natDiv`, `natMod`, `natEq`, `natLe` | Kit u64 arithmetic. `natAdd` and `natMul` take `AddFits` or `MulFits` evidence (`REFUSE_TRAP`); `natDiv` and `natMod` take a `NonZero Nat` divisor (`REFUSE_PARTIAL`) (section 3.2) | S0, S2 |
| B1 values | `Bool`: `true`, `false`, `boolAnd`, `boolOr`, `boolNot`, `boolEq`, `boolIf`; `Int`: `intAdd`, `intSub`, `intMul`, `intNeg`, `intEq`, `intLt`, `intLe`, `intDivMod` (`NonZero Int`), `natToInt`, `intToNat` (`Option Nat`), `nonZero`, `nonZeroValue`; `Bytes`: `bytesLen`, `bytesSlice`, `bytesConcat`, `bytesEq`, `bytesLt`, `textToBytes`, `bytesToText` (`Option Text`), `bytesUtf8Error`, domain `bytesDecodeUtf8` (`Result Utf8Err Text`) | Arbitrary-precision `Int` never overflows; division takes `NonZero Int` (E-3, Q-S1-5 (a), Q-S4-2 (a)); UTF-8 decode gives `Option` or `Result Utf8Err Text` (E-5) | S4 |
| B2 collections | `List`: `nil`, `cons`, `[...]`, `fold`, `map`, `filter`, `pure`, `bind`, `listLen`, `listAppend`, `listGet` (`Option`); `Map`: `mapEmpty`, `mapInsert`, `mapDelete`, `mapLookup` (`Option`), `mapFold`, `mapSize` (`K` in `Text`, `Bytes`, `Int`, `Nat`); `Option`: `none`, `some`, `option`, `pure`, `map`, `bind`; domain `Result`: `resOk`, `resErr`, `resultPure`, `resultCase`, `resultMap`, `resultBind` | No partial head, tail or index; every lookup gives `Option` (E-4, Q-S4-4 (a), Q-S4-5 (a)) | S4 |
| B3 text | `textLen` (code points), `textByteLen` (bytes), `textConcat`, `textEq`, `textLt`, `textSlice` (clamped), `textSplit`, `textJoin`, `textTrim`, `textReplace`, `textFind` (`Option Nat`), `textStartsWith`, `textEndsWith`, `textLines`, `textUpper`, `textLower`, `intToText`, `textToInt` (`Option Int`), `"a{e}b"` interpolation | Total operations; `textToInt` gives `Option Int` (E-5); indices count Unicode scalar values | S4 |
| B4 text patterns | 42 `Pattern` combinators (`nothing`, `empty`, `literal`, `anyChar`, `notNewline`, `digit`, `letter`, `whitespace`, `wordChar`, `oneOf`, `inRange`, `anyCharExcept`, `then`, `thenSkip`, `skipThen`, `or`, greedy and `Fewest` iteration/optional forms, anchors, word boundaries, 4 lookarounds, `ignoreCase`, `patPure`, `patMap`, `matched`, `span`), 10 text functions (`patMatchWhole`, `patMatchPrefix`, `patFind`, `patContains`, `patScan`, `patFindAll`, `patReplaceAll`, `patReplaceFirst`, `patSplit`, `patCount`), `Found`/`Piece` ops (`docs/PATTERNS.md`) | Total pattern values with no pattern text to refuse; `inRange` checks 1-code-point literals at check time (`PAT_RANGE`); linear-time Pike VM guarantees termination (E-4, E-5, E-8, Q-S4-8 to Q-S4-20) | S4 |
| B5 JSON | Constructors `jsonNull`, `jsonBool`, `jsonInt`, `jsonDecimal` (`Option`), `jsonText`, `jsonArray`, `jsonObject`; accessors `jsonIsNull`, `jsonAsBool`, `jsonAsInt`, `jsonAsDecimal`, `jsonAsText`, `jsonAsArray`, `jsonAsObject`, `jsonField` (`Option`), `jsonIndex` (`Option`); `jsonDecode` (`Option`), `jsonError`, domain `jsonParse` (`Result JsonErr Json`), `jsonPrint` (canonical fixed point) | Total strict RFC 8259 parse (`JsonErr`, depth cap 512, duplicate keys refused) and `Option` accessors (E-4, E-5, Q-S4-7 (a)) | S4 |
| B10 hashing and encoding | `sha256` (`Bytes -> Sha256Digest`), `sha256ToBytes`, `hexEncode` (lower case), `hexDecode` (`Option Bytes`), `base64Encode`, `base64Decode` (`Option Bytes`, RFC 4648 standard alphabet) | Total decode sums (E-5); FIPS 180-4 SHA-256 distinct from Poseidon2 DB hashing (Q-S1-4 (c)) | S4 |
| B6 paths and files | path join, parent, name, ext; read (byte cap), write, append, atomic replace, list, glob, stat, mkdir, remove, copy, move, tempdir | Every world fault is an explicit arm; every read enforces a byte cap (E-6, E-9) | S5 |
| B7 processes | `run` (argv, cwd, env, stdin, timeout, stdout/stderr caps), two-command pipeline | No shell string parsing; typed `ProcResult` sum (E-7, E-9) | S5 |
| B8 environment | `argv`, `env` (`Option Bytes`), `cwd`, `exit`, `writeStdout`, `writeStderr`, `stdinLines` (cocell), `SIGINT`/`SIGTERM` handler arm | `SIGPIPE` masked (`Closed` arm); interrupt signals handled by typed arm (E-10, E-12, Q-S1-7 (b)) | S5, S7 |
| B9 time | `utcNow`, `monotonicNow`, `sleepBounded`, `formatIso8601`, `parseIso8601` (sum) | Bounded wait only (E-8) | S5 |
| B11 network | `httpRequest` (method, URL, headers, body, timeout, response byte cap) | Native TLS client compiled by TinyCC; typed `HttpErr` and `Over` arms (Q-S1-13 (b), O20) | S5 |
| Database (R6, R8) | `langc add`, `export`, `rename`, `query` (`name`, `hash`, `refs`, `callers`, `type`, `dependents`, `find-by-signature`, `history`) | Atomic SQLite transactions with `PRAGMA foreign_keys = ON`, Poseidon2 hashes and JSON fault lines (E-11, Q-S1-4 (c), Q-S1-8 (a)) | S3 |

## 7. Target and instance encoding

Today the seeded compiler writes one Wasm MVP module (`docs/host/README.md`;
`probe/CAPABILITY.md` sections 1 and 5). An entry is exported by name; each
`Nat` or `Flag` parameter and result is an i64. Types and universes erase.
S2 removed the trap opcodes and the proof trap flags on Wasm (section 3.2).

In S6, Q-S1-9 (a) removes the Wasm writer and moves to two native run
targets generated from one UB-free C99 lowering (E-2):

| Target | Form | Slice |
|---|---|---|
| Wasm (temporary seed) | Kit Wasm writer; trap-free in S2, removed in S6 (Q-S1-9 (a)) | S0, S2 |
| Native in memory (`langc run`) | Core lowered to C99 (unsigned fixed-width words, static memory reservation per Q-S1-6 (a), UB scan in gate), compiled and relocated in process by libtcc (`TCC_OUTPUT_MEMORY`) | S6 |
| Native executable (`langc build`) | Same C99 lowering compiled to one executable file through TinyCC | S6 |
| Evaluator (`src/front/eval.c`) | Reference oracle for the differential gate (0 mismatches against native) | S0 to S11 |

An instance is a top-level definition whose type is a data type (F14).

| Type | Encoding |
|---|---|
| `Nat` | u64 in an i64 (seed Wasm) / `uint64_t` (S6 C99) |
| `Flag` | 0 or 1 |
| A data type | The heap form of `docs/host/README.md` (S0-S5); static pre-reserved arena in S6 (Q-S1-6 (a)) |
| A definition hash | 32 bytes, big-endian Poseidon2 over BN254 Fr (Q-S1-4 (c)) |
| Base types B1 to B11 and `Script` | Check and eval in S4-S5; UB-free C99 and native runtime in S6 |

## 8. Host and target

The host is TinyCC (`PIN`): tcc 0.9.28rc 2026-09-04 mob@0fb54300 (AArch64
Darwin), node v23.10.0, wasm-validate and wasm-objdump 1.0.39.

Three S1 capability probes (`make probes`, gate rows in `test/gate.sh`,
measurements in `probe/CAPABILITY.md` section 11) verify the host
components:

- **SQLite amalgamation (`probe/sqlite-probe.c`)**: SQLite 3.54.1 in
  `vendor/sqlite/` (same pin as notary-lang, `PIN`). TinyCC compiles
  `sqlite3.c` in one job with `SQLITE_FLAGS` of `Makefile` (0.682 s, 14.0
  MB, 0 warnings). `-DSQLITE_DISABLE_INTRINSIC` is probe-forced on AArch64
  Darwin because TinyCC cannot convert `unsigned long long` to
  `__uint128_t`. The probe prints `PROBE OK sqlite 3.54.1 tables 5 defs 1
  foreign_keys 0` and refuses 31-byte hashes, text hash values and missing
  parent directories.
- **libtcc in memory (`probe/libtcc-probe.c`)**: links
  `/Users/oobi/.local/lib/libtcc.a` (550576 bytes), compiles a C string
  with `TCC_OUTPUT_MEMORY`, binds a host callback via `tcc_add_symbol`,
  relocates, calls the entry and checks refusal of invalid C text (`PROBE
  OK libtcc result 42 control refused`, median start time 4.39 ms over 10
  runs, 2.5 MB peak). Probe-forced linker finding (O17): `libtcc.a` holds
  Mach-O arm64 objects while `tcc -c` writes ELF objects, so `$(CC)` links
  `libtcc-probe` (and will link `build/langc` in S6), while standalone
  tools stay on `$(TCC)`.
- **Poseidon2 hash (`probe/hash-probe.c`)**: TinyCC compiles the BN254 Fr
  Poseidon2 permutation and sponge (width 3, R_F 8, R_P 56, x^5, Grain
  LFSR constants, Q-S1-4 (c)) with `-std=c99 -Wall -Werror` and verifies
  all 3 lanes of the HorizenLabs `permute(0, 1, 2)` KAT (`PROBE OK
  poseidon2-bn254 kat3 0bb61d24daca55ee...`, median 7.63 ms). From S3,
  `probe/hash-probe.c` links directly to `src/db/fr.c` and
  `src/db/poseidon2.c` (Q-S3-1 (a)).

`probe/CAPABILITY.md` sections 1 to 10 record the 89-step host probe
baseline of the seed `build/langc` before S2 (one file per program, u64
overflow traps, `EVAL_FUEL` 20000000, `EVAL_DEPTH` 2000, no `Path`,
domain-only families, no axioms allowed by kit rule R2). Section 3 of this
file gives the S2 changes to that baseline. S3 added `src/db/` (SQLite
codebase store with `PRAGMA foreign_keys = ON`, Poseidon2 over BN254 Fr,
Core tree encoder, exporter and query engine) and `build/dbtool`, with
`build/langc` and `build/dbtool` linking `vendor/sqlite/sqlite3.c` via
TinyCC.

## 9. Open items

O1 to O13 are the S1 questions Q-S1-1 to Q-S1-13 (`docs/PLAN.md` section 1;
verbatim labels in `errand-lang-work/USER-ASK.md` sections 4 and 5). O15,
O18 and O19 are the S2 questions Q-S2-2, Q-S2-1 and Q-S2-3 (section 6). O16
is Q-S3-1 (section 7). O14 is ruled for S4 (B1 to B5, B10) by Q-S4-1 (a),
Q-S4-8 and Q-S4-20 (a) (section 8 and U5 rulings).

- O1. Codebase definitions (Q-S1-1). RULED 2026-12-06 (USER): (a) the
  database holds errand-lang definitions; TypeScript is not part of the
  toolchain.
- O2. Slice order (Q-S1-2). RULED 2026-12-06 (USER): (a) keep the section
  9 slice order (S1 through S11).
- O3. Continuation field `Resp c -> Script A` (Q-S1-3). RULED 2026-12-06
  (USER): (b) admit function fields into the family for user families too
  (general W-types). Slice S2 (see O18).
- O4. Definition hash (Q-S1-4). RULED 2026-12-06 (USER): (c) Poseidon2
  over BN254 Fr, same instance as notary-lang. Probed in S1; Slice S3.
- O5. `Int` representation (Q-S1-5). RULED 2026-12-06 (USER): (a)
  arbitrary-precision `Int`. Probe-forced multi-word in C. Slice S4.
- O6. Memory safety (Q-S1-6). RULED 2026-12-06 (USER): (a) a byte cap in
  each world-sized call, a static peak bound for each entry, and a
  reservation before the first effect. Slices S5, S6.
- O7. Outside faults (Q-S1-7). RULED 2026-12-06 (USER): (b) each script
  declares a handler for `SIGINT` and `SIGTERM` as a typed arm. Slice S5
  (see O21).
- O8. Port source (Q-S1-8). RULED 2026-12-06 (USER): (a) port the
  notary-lang S2 kernel and checker and the S3 database from notary-lang
  HEAD. Slices S2, S3.
- O9. Run targets (Q-S1-9). RULED 2026-12-06 (USER): (a) libtcc in memory
  and a tcc executable, the evaluator as oracle, and the Wasm writer
  removed in S6. Slice S6.
- O10. Corpus scope (Q-S1-10). RULED 2026-12-06 (USER): (a) scripts that
  agents wrote (`*-work`, runners, hooks, skills, `~/.codex`, `~/.gemini`),
  vendored and cloned third-party code out. Completed in S1 (`docs/CORPUS.md`).
- O11. Global agent adoption install (Q-S1-11). RULED 2026-12-06 (USER):
  (b) Claude installs the adoption pieces in S9 with no USER step
  (go-ahead given 2026-12-06). Slice S9.
- O12. Discovery, funding and x402 configuration (Q-S1-12). RULED
  2026-12-06 (USER): (a) account-wide `MavenRain/.github/FUNDING.yml` and
  placeholder values until the USER gives them; the public MCP registry
  listing waits on a USER go-ahead. Slice S10.
- O13. Network base group B11 (Q-S1-13). RULED 2026-12-06 (USER): (b) a
  native HTTP client backed by a TLS library built by TinyCC. Slice S5
  (see O20).
- O14. Host form of each confirmed base type B1 to B11 (core type in C vs
  domain family). RULED for S4 (B1 to B5, B10) 2026-12-07 (USER Q-S4-1 (a),
  Q-S4-8, Q-S4-20 (a)): opaque C-core carriers (`Bool`, `Int`, `Nat`,
  `Bytes`, `Text`, `List`, `Map`, `Option`, `Pattern`, `Found`, `Piece`,
  `Json`, `Sha256Digest`, `NonZero`) with total C operations hashed by name,
  plus small domain families in `domain/domain.lang` (`Result`, `Utf8Err`,
  `JsonErr`). `Found A` and `Piece A` live in the C core under Q-S4-20 (a)
  so Rule R1 (`REFUSE_CELL`) stays unchanged. Open for S5 (B6 to B9, B11).
- O15. Evaluator step limit (`EVAL_FUEL`, 20000000) and depth limit
  (`EVAL_DEPTH`, 2000) under PLAN R1. Probe-forced (`probe/CAPABILITY.md`
  section 3). RULED Q-S2-2 2026-12-06 (USER): "Host tool limit". They are
  host tool limits of `langc eval`. PLAN R1 applies to the checked program
  and its targets.
- O16. SQLite foreign keys. Probe-forced (`probe/sqlite-probe.c` prints
  `foreign_keys 0`). RULED Q-S3-1 2026-12-06 (USER): `db_open` in
  `src/db/db.c` runs `PRAGMA foreign_keys = ON` on each open and reads
  back `PRAGMA foreign_keys`, refusing the open if the value is not 1
  (gate row (4) and mutant m4).
- O17. Host linker for `build/langc` with `libtcc.a`. Probe-forced
  (`probe/CAPABILITY.md` section 11.1): `~/.local/lib/libtcc.a` holds
  Mach-O arm64 objects and `tcc -c` writes ELF objects, so `$(CC)` links
  binaries that embed `libtcc.a` (`build/probe/libtcc-probe` in S1 and
  `build/langc` with `sqlite3-cc.o` in S6), while standalone tools stay on
  `$(TCC)`. Recorded for S6.
- O18. Strict-positivity and finitary-signature rule for user W-type
  families with function fields `B -> F` (from Q-S1-3 (b)). RULED Q-S2-1
  2026-12-06 (USER): "Strict W form". A field can be
  `(b1 : B1) -> ... -> (bn : Bn) -> F params idx`. No block family occurs
  in a `Bi` or in an index. Each other occurrence gives `REFUSE_CELL`. The
  run-time lowering refuses a function field with `REFUSE_RUNTIME_CLOSURE`
  until S6 (section 3.3).
- O19. Relation of `Eq` to `Path` after the S2 Cubical TT kernel port.
  RULED Q-S2-3 2026-12-06 (USER): "Path replaces Eq".
- O20. Choice, pin and TinyCC build probe of the TLS library for the B11
  native HTTP/HTTPS client (`docs/PLAN.md` Q-S5-1, from Q-S1-13 (b)). Open
  (slice S5).
- O21. Signature and bounded cleanup fuel of the `SIGINT` and `SIGTERM`
  typed handler arm (`docs/PLAN.md` Q-S5-2, from Q-S1-7 (b)). Open
  (slice S5).

## 10. Milestones

The slices S0 to S11 of `docs/PLAN.md` section 9 are the milestones.

| Slice | Content |
|---|---|
| S0 | Seed from lang-template `tcc-wasm`; DESIGN, PLAN, README and AGENTS drafts |
| S1 | Q-S1-1 to Q-S1-13 rulings; corpus survey (`docs/CORPUS.md`); libtcc, SQLite and Poseidon2 probes; `SPEC.md` and `probe/CAPABILITY.md` filled |
| S2 | Cubical TT kernel and R1 checker port from notary-lang `1bcab14` with three later kernel fixes (Q-S2-4); strict W-types (Q-S2-1); E-1 to E-4 |
| S3 | Codebase database port from notary-lang HEAD, Poseidon2 over BN254 Fr, `callers`, `type`, `find-by-signature` |
| S4 | Base groups B1 to B5 and B10 (check and eval) |
| S5 | `Script` cell monad, runner, B6 to B9 and B11 native HTTP/TLS client with E-5 to E-10 |
| S6 | Core to UB-free C99, libtcc in memory, `langc run` and `langc build`, Wasm writer removed; E-2 |
| S7 | Dual cocells, stdin streams, `langc mcp` |
| S8 | `fmt`, `check --json`, `SKILL.md`, `AGENTS.md`, README table, `docs/TOKENS.md` |
| S9 | Adoption: top corpus script ports and global agent rules/skill/hook install |
| S10 | Discovery and funding files, OpenAPI description, `langc serve` with x402 |
| S11 | Measure agent traffic, payments and adoption |

Status 2026-12-07 (S4): S4 is complete. The USER ruled Q-S4-0 to Q-S4-20
(`docs/PLAN.md` section 1), ruling O14 for B1 to B5 and B10. S4 implements
guest literals (`Int`, `Nat` under hint, valid UTF-8 `Text` with `"a{e}b"`
interpolation, `Bytes` `b"..."`, list `[a, b, c]`), canonical DB literal
tags (`TREE_TAG_INT`, `TREE_TAG_TEXT`, `TREE_TAG_BYTES`), guest entry ABI
for `Int`, `Bool` and `Text`, arbitrary-precision `Int` (`src/front/bigint.{h,c}`),
`Bool`, guest `Nat`, `Bytes` and UTF-8 decode (`Utf8Err`, `bytesDecodeUtf8`),
guest `List`, ordered `Map K V` (`Text`, `Bytes`, `Int`, `Nat` keys),
`Option` and domain `Result E A`, B3 pure text operations, B4 denotational
text patterns (`src/front/pattern.{h,c}`, `Pattern A`, `Found A`, `Piece A`,
52 ops, `docs/PATTERNS.md`), B5 strict RFC 8259 JSON (`src/front/json.{h,c}`,
`Json`, `JsonErr`, `jsonParse`, canonical `jsonPrint`), and B10 FIPS 180-4
SHA-256, hex and RFC 4648 base64 (`src/front/crypto.{h,c}`, `Sha256Digest`).
All S4 operations refuse Wasm lowering (`REFUSE_LOWER`) until S6 and export
as plain names in the database. A mutation run of 41 targeted semantic
mutants across S4 killed 41 of 41 (0 survived, 0 equivalent, 0 `src/`
defects); mutants `p02` and `p04`, killed by `test/eval/b4-laws.lang
t_derived_laws`, cover the greedy order and lower count bound of `REP_CS`,
while a separate multi-entry check on `REP_CS` remains open (`docs/PLAN.md`
section 9). Open working answers Q-S4-21 (a), Q-S4-22 (a) and Q-S4-23 (a)
are pinned by guest vectors. The gate (`make check`) has 0 failures:
check-clang 8 targets, 34 examples, 32 parse refusals, 214 check refusals,
8 kit-only refusals, 1 time hint, 110 evals, 14 B-group files / 264 vectors
/ 12 ABI checks, 34 IR lowerings, 18 IR refusals, 4 no-trap modules with 9
bad rows, 37 valid Wasm modules, 2114 differential cases with 0 mismatches,
3 `PROBE OK`, 32 DB rows checked, and 0 dash hits.

Status 2026-12-07 (S3): S3 is complete. The USER ruled Q-S3-1 to Q-S3-4
(`docs/PLAN.md` section 1) and three U5 close points, so O16 is RULED. S3
ported the notary-lang `e852583` codebase database and four S4 kernel DB
fixes from `68a7ae7`, linked `probe/hash-probe.c` to `src/db/fr.c` and
`src/db/poseidon2.c`, encoded the family name on `TREE_OP_ELIM` and distinct
names `foldNat` and `foldList` in `src/db/tree.c`, added non-mutual
`EX_OP_FOLD` printing and read-only open to `src/db/export.c`, added
`query` forms `callers`, `type` and `find-by-signature` (using the
`defs_type` index), switched faults to 6-field JSON lines (including parse
and check failures on `add`, with a 199-byte cap on fault text), and made
`rename` constant-time (255-byte name limit). A run of 16 mutants (8
notary-lang replays and 8 new S3 mutants) verified the database checks: 16
of 16 mutants were killed (0 survived, 0 buildfail, 0 miss, 0 dirty). The
gate (`make check`) has 0 failures: 26 DB rows checked, all S2 counts equal,
and the three S1 probes print `PROBE OK`.

Status 2026-12-06 (S2): S2 is complete. The USER ruled Q-S2-1 to Q-S2-4
(`docs/PLAN.md` section 1), so O15, O18 and O19 are RULED. The kernel is
the Cubical TT kernel of notary-lang `1bcab14` with three later kernel
fixes, `Path` replaces `Eq`, and a domain family can have strict W-type
function fields. S2 removed the ten kit trap sites T-1 to T-10 (E-1) and
gave `Nat` arithmetic the E-3 rules (`AddFits`, `MulFits`, `NonZero`). E-2
stays in S6 with the C99 lowering. The `Int` rules of E-3 and the lookup
rules of E-4 come with the base groups in S4. A run of 41 mutants verified
the S2 checks: 40 mutants were killed and 1 is proved equivalent. The gate
(`make check`) has 0 failures: 34 examples, 17 parse refusals, 173 check
refusals, 110 evals, 34 IR lowerings, 10 IR refusals, 4 no-trap modules
with 9 bad rows, 37 valid Wasm modules and 2114 differential cases with 0
mismatches. The three S1 probes print `PROBE OK`.

Status 2026-12-06 (S1): S1 is complete. All 13 S1 questions (O1 to O13) are
ruled by the USER. `docs/CORPUS.md` measures 14,106 in-scope agent scripts
(5,832 `.py` and 8,274 `.sh`) and confirms B1 to B10 with B11 promoted to
IN per Q-S1-13 (b). `probe/CAPABILITY.md` records the 89-step host probe
and the three S1 probes (SQLite 3.54.1, libtcc in memory at 4.39 ms median
start time, Poseidon2 over BN254 Fr HorizenLabs KAT), and `test/gate.sh`
checks all three probes.
