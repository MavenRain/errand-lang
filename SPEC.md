# errand-lang specification

The local S10 checks passed on 2026-12-18. S11 covers measurement.
See [STATUS](docs/STATUS.md), [PORTS](docs/PORTS.md)
and [SERVICE](docs/SERVICE.md).
`errand-lang` is a working name.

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

The host is TinyCC (`PIN`). S6 removed the seeded Wasm writer (Q-S1-9
(a)). The compiler lowers Core to UB-free C99. `langc run` compiles that C99
in memory through libtcc and runs it, and `langc build` writes one
standalone executable through TinyCC (section 7). The kit evaluator stays
as the differential oracle.

Its type formers are F1 to F15 of `formers/FORMERS.md`, read as cell
monads (extended to general W-types with strictly positive function
fields, Q-S1-3 (b)) and their duals. Its core data types and core
operations are only the minimum base signature of `design/DESIGN.md`,
confirmed against the 14,106-script agent corpus in `docs/CORPUS.md` and
`docs/PLAN.md` section 5.

## 2. Programs

A program starts in one file. Each file can start with imports, followed by
definitions. A `--` comment extends to the end of the line.

```
import "path.lang"
import "other.lang" (NAME, NAME)

def NAME : TYPE := TERM
```

An import uses a nonempty Text literal without interpolation or NUL. Supply
the path as written, including any extension. Relative paths resolve from
the directory of the importing file after resolving symlinks. Absolute
paths are allowed. The word `import` still works as an ordinary identifier
in definitions. An optional parenthesized list selects one or more names
separated by commas. Omitting the list brings every definition declared in
that file into scope.

- Each file sees the prelude, its own direct imports and its earlier
  declarations. Imports never re-export another file's names. A selected
  definition keeps its original bindings, including private helpers.
  Importing an `Entry` or `Serve` never runs it. The kernel supplies
  `Orbit` where `act` is visible and the DAO prelude where both `act`
  and `outcomeSet` are visible. These use their original type slots.
- The CLI parses and checks each canonical file once, dependencies first.
  A selection controls visibility. The entire library must check under the
  same rules as the caller. Imported declarations must be definitions.
  Repeated selections of the same definition are harmless. Different
  definitions in one scope cannot share a name (`REFUSE_NAME`).
- A program may span 64 distinct files and 1 MiB of total source, including
  the root. Imported files must be regular files. Cycles, too many files,
  invalid paths and unknown selections produce `IMPORT_CYCLE`,
  `IMPORT_LIMIT`, `IMPORT_PATH` and `IMPORT_NAME`. Missing or unreadable
  files produce `IO`. The size limit produces `IO_SIZE`.
- `fmt` formats just the supplied source and never opens dependencies.
  Inline checks over MCP and HTTP refuse imports with `IMPORT_SOURCE`.
- `add` names only the definitions visible from the root. It stores
  referenced private definitions by hash and skips unrelated definitions.
  An export is self-contained. It assigns fresh `dbHashN` names to
  anonymous dependencies as needed. For a selected `act` or `outcomeSet`,
  it also restores missing type slots from the stored signature. Those
  aliases belong to the exported text and do not add database names.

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
export writes normalized carrier values through canonical literal forms
checked by `RULE_CANONICAL_LITERAL` (`CANONICAL_LITERAL` on invalid payload):
S4 `sha256Of` (32-byte `Bytes` literal) and `jsonDecimalOf` (`Text` literal
with a valid JSON fraction or exponent), and S5 `fsPathOf`, `cmdSpecOf`,
`utcTimeOf`, `durationOf`, `httpReqOf`, `exitCodeOf`, and `trustAnchorsOf`
(section 6.1). In `langc eval`, entry parameters and results support `Nat`,
`Flag`, `Int`, `Bool`, and `Text`. Results also support `Option` of each.
For S5 script entries (`def NAME : Entry := entryOf BUDGET FUEL BODY HANDLER`;
check refusals `ENTRY_FORM` and `ENTRY_BUDGET`), `langc check FILE` prints
one `entry NAME budget=N cleanup=N peak=N` line for each entry in source
order before `ok`, and `langc run FILE NAME [ARG ...]` runs the named entry
on the native engine (section 7; the default since S6) or on the evaluator
runner (`--engine eval`; section 6.2). A program cannot add an unproved
axiom or general recursion. Recursion comes only from structural `fold` and guarded `unfold`
(F6, F7). The compiler writes the target; a program cannot.

The unit is the codebase database (`errand.db` by default, or `--db PATH`;
`docs/PLAN.md` section 4), not the file. `langc [--kit] [--db PATH] add PROG`
checks and inserts definitions in one atomic SQLite `BEGIN IMMEDIATE`
transaction and re-checks outside dependents on a repoint. This includes
named dependents reached through private helpers in imported files.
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
`Ord`, `DepW`, `MiniScript` and `WRec` (section 3.3), the S4 base
families `Result`, `Utf8Err` and `JsonErr` with `resultPure`, `resultCase`,
`resultMap`, `resultBind`, `bytesDecodeUtf8` and `jsonParse`, and the S5
families `FsErr`, `FsKind`, `StdioErr`, `ProcResult`, `HttpErr`, `TrustErr`,
`Iso8601Err`, `Interrupt`, `Capped`, `Script` (26 constructors on one line)
and `Entry` with their monad defs, command defs and response decoders
(`domain/README.md`).

### 2.1 Canonical surface form (`langc fmt`, S8, Q-S8-0 to Q-S8-3 (a))

`langc fmt` (`src/fmt.c`) lexes and parses `PROG` into the surface AST and
prints canonical surface text from the AST and a lexer side table. It runs
no checker, no Core lowering and no database access.

- Comments (Q-S8-1 (a)): the lexer records each `--` comment (to end of
  line) and each blank line in a side table (line, column, text). The token
  stream excludes comments and blank lines. `langc fmt` prints each comment
  block before the import or declaration that follows it. A comment inside a
  declaration moves before that declaration with its text and order kept. A
  comment block after the last declaration stays at the end of the file.
- Blank lines (Q-S8-1 (a), Q-S8-2 (a)): where the source has one or more
  consecutive blank lines between top-level items, canonical output prints
  one blank line. Leading blank lines at the start of the file and trailing
  blank lines at the end of the file are removed. Every non-empty canonical
  file ends with one LF (`0x0a`).
- Declaration layout (Q-S8-2 (a)): each declaration prints on one line
  (`def NAME : TYPE := TERM`, or `[law ]def [rec ]NAME : TYPE := TERM`,
  `axiom NAME : TYPE`, `[sealed ][state ]family ...`, `cofamily ...`, and
  `and` continuations), with no line-width wrapping logic.
- Parentheses, binders, lambdas and `Sigma` (Q-S8-2 (a)): parentheses are
  minimal by operator precedence. A `List` literal `[...]` directly after
  `fun ... =>` or at a constructor boundary is parenthesized so the parser
  does not read `[` as a cubical system. Adjacent binders that share one
  type print as one group `(x y : A)`. Curried `fun` heads merge into one
  head (`fun x y => body`). `Sigma` prints as `Sigma (x : A) B` (never
  `(x : A) * B`).
- Literals (Q-S8-2 (a)): `Nat` and `Int` literals print in decimal with no
  leading zeros (zero prints as `0`). `Text` literals and interpolation
  segments print with the `src/db/export.c` escape rules (`\\`, `\"`, `\n`,
  `\t`, `\r`, `\{`; control bytes below `0x20` and `0x7F` as `\u{HEX}` in
  lowercase hex without leading zeros; printable ASCII `0x20` to `0x7E` and
  valid UTF-8 multibyte sequences directly), with interpolation holes
  printed at term level inside `{...}`. `Bytes` literals print as `b"..."`
  with the `src/db/export.c` escape rules (`\\`, `\"`, `\n`, `\t`, `\r`;
  printable ASCII `0x20` to `0x7E` directly; all other bytes as `\xHH` in
  two lowercase hex digits).
- Fixed-point law (Q-S8-3 (a)): `fmt(x) == x` byte for byte on each file in
  `examples/*.lang` and each SKILL example. On every other `.lang` file that
  parses (using the permissive origin where domain-only forms occur),
  `fmt(fmt(x)) == fmt(x)`, the reparsed AST equals the parsed AST with line
  and column positions ignored, and comment text is kept. Each example gives
  the same Core definition hashes in a fresh database before and after
  `fmt`.

## 3. Type formers

The type formers are F1 to F15 of `formers/FORMERS.md`. This language
seeds from the tcc-wasm column of the realization matrix.
`formers/tcc-wasm.md` gives the host form of each former.

| ID | Status on host (`formers/tcc-wasm.md`) | Effect on this language | Open item |
|---|---|---|---|
| F15 | PARTIAL: only the domain file declares a family (kit rule R1); a family can have indices, and each constructor gives its result index (`family Pos : Size -> Type 0`); the index erases at lowering | Base types and `Script` are core in C or domain families; a domain family can have strict W-type function fields (RULED Q-S2-1; section 3.3) | none (O14 RULED) |
| F6 | DONE in Value-model C99 (Q-S6-6 (a): folds and unfold compile to loops with an arena post-order stack for trees and mutual blocks); first-order IR (`langc ir`, 2-arg `langc build`) still refuses a run-time tree with `REFUSE_RUNTIME_TREE` | `Script` trees run natively in `langc run` and `langc build` (`scriptBind` is C op `OP_SCRIPT_BIND`, Q-S5-9 (a)); pure folds compile to loops with static C stack depth (E-9) | none (O14 RULED) |
| F9 | DONE in Value-model C99 (Q-S6-1 (a): defunctionalized closures with one `apply` switch, no function pointers); first-order IR (`langc ir`, 2-arg `langc build`) still refuses a run-time closure with `REFUSE_RUNTIME_CLOSURE` | `Script` continuations (`Resp c -> Script A`) and W-type function fields check, fold, eliminate and run natively in `langc eval`, `langc run` and single-entry `langc build`; `langc ir` and 2-arg `langc build` keep `REFUSE_RUNTIME_CLOSURE` (Q-S2-1, Q-S6-9 (a)) | none (O18 RULED) |
| F12, F13 | DONE on `Path`: the S2 kernel has `I`, `Path`, `PathP`, `hcomp`, `transp` and `Glue`, and D2 adds `transpBack` (section 3.1); `Path` replaces `Eq` (RULED Q-S2-3) | `refl`, `sym`, `cong` and `funExt` are builtins; `trans` and `transport` are guest definitions of `domain/domain.lang`; a path erases at lowering and a residual Kan operation on run-time data gives `NATIVE_REFUSE_KAN` (Q-S6-11 (a)) | none (O19 RULED) |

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

#### Transport from `i1` to `i0` (D2)

`transp L phi x` goes from `i0` to `i1`. `transpBack L phi x` goes from `i1`
to `i0`. It is a builtin, and a guest file can use it like `transp`.

- `L : I -> Type` is the line, and `x` has the type `L i1`. The result has the
  type `L i0`.
- The line must be constant where `phi` holds. There the result is `x`. The
  checker makes the same checks as for `transp`, with the two ends exchanged.
- If a type former has no rule for the line, `transpBack` stays stuck. Fix 1
  above also applies to `transpBack`.

The kernel has one set of rules for the two directions. No transport rule
reverses a line: a reversed variable occurs only in a face. The builtin `sym`
and a `~` in a program can still reverse a path.

| Type former | Result of `transpBack` |
|---|---|
| `Pi` | The argument goes forward with `transp`, and the function result goes back. |
| `Sigma` | The first part goes back. The second part goes back along its type at the fill of the first part. |
| `Prod`, `Sum`, `Option`, `List` | The constructor stays the same, and each part goes back. |
| A family with parameters | For a supported constructor, the point fields go back and the interval fields stay fixed. Each dependent field uses the fills of its predecessors. |
| `Path`, `PathP` | Each point goes back by composition. The ends are the ends of the type at `i0`. At a universe the interior stays stuck. |
| `Glue` | The base goes back. The equivalence at `i0` then gives the part on the face. |
| A base type such as `Nat` or `Text`, or a universe | The value stays the same, as with `transp`. |

Outside the face, both transports stay stuck on indexed families and
mutually defined families. Other families with no parameters return the
input. For a family with parameters, a path constructor reduces only when
its boundary branches select recursive fields. A formal `hcomp` transports
its tubes and base.

A constant line can still have an abstract type. For a variable
`A : Type 0` and `x : A`, `transpBack (fun (_ : I) => A) i0 x` stays stuck.
At `i1` in place of `i0`, the face rule returns `x`.

The fill of `transpBack` at `r` is
`transpBack (fun j => L (r \/ j)) (phi \/ r) x`. At `r = i1` it is `x`, and at
`r = i0` it is `transpBack L phi x`.

`hcomp` in a universe uses `transpBack` to make an equivalence from each tube
`A`. It moves `idEquiv (A i1)` from `i1` to `i0` along the line
`fun j => Equiv (A i1) (A j)`.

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
- The IR has no trap statement and no trap flag words. S6 removed the Wasm
  writer, its no-trap scanner `test/notraptool.c` and its 9 bad rows.
- `test/ubtool.c` scans each C99 module that the writer `src/c99.c` emits
  (section 7). Outside the driver markers it refuses an unmasked shift, a
  signed type, a narrow unsigned type (Q-S6-8 (a)), a `/` or `%` outside
  the guard form `d == 0u ? 0u : x / d`, an integer literal without a `u`
  suffix, a pointer cast, `union`, `goto`, `malloc` and `setjmp`.
  The gate tests 22 bad rows. It checks 41 IR modules and 378 native
  modules for violations. The C99 build scan covers 160 executables.
  The UBSan rows (`native ubsan`,
  `ubsan`, `run ubsan`) give 0 reports.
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
conversion with Pi eta, `transp`, `transpBack` and `hcomp` work on these
families in the checker and in `langc eval` (`examples/wtype.lang`,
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

- **Monad**: `pure`, `map`, `bind` builtins apply to `Option`, `Sum E` and
  `List` only. `Result` and `Script` do not use those builtins (C5 resolved):
  `Result` uses its domain functions `resultPure`, `resultCase`, `resultMap`
  and `resultBind`, and `Script` uses domain `scriptPure` and `scriptMap`
  plus C op `scriptBind` (`OP_SCRIPT_BIND`, Q-S5-3 (a), Q-S5-9 (a)).
- **Algebra**: `fold` on `Nat`, `List` and the domain families. `unfold`
  into `List`, with a `Nat` step limit.
- **Filterable**: `filter` on `Option` and `List`. `filter` on `Sum`
  refuses with `TYPE_MISMATCH` (`test/check/filter-sum.lang`).

S7 gives the stdin duals (the `Frame`, `StdinFrame`, `StdinEnd` and `Serve`
domain families, section 6.1) and `langc mcp`. S10 adds the host command
`langc serve`. It accepts one HTTP request per loopback connection.
The guest `Serve` family and its stdin protocol do not change.

## 5. Core types

The design specifies the minimum base signature for agent scripting
(`design/DESIGN.md` section 1). The corpus survey (`docs/CORPUS.md`,
14,106 in-scope scripts) confirms groups B1 to B10 and records B11 network
usage; Q-S1-13 (b) places B11 IN. O14 is RULED for all base groups B1 to B11
(S4: Q-S4-1 (a), Q-S4-8, Q-S4-20 (a); S5: Q-S5-3 (a), Q-S5-9 (a)).

| Group | Types | Meaning (`design/DESIGN.md` section 1; `docs/CORPUS.md`) | Host form and notes |
|---|---|---|---|
| B1 values | `Bool`, `Int`, `Nat`, `Bytes`, `Text`, `Unit`, `Prod`/`Sigma`, `Sum`, `NonZero`, `Utf8Err` | Core values (int in 5,665 Py files, str 5,826, bool 3,621, bytes 970, UTF-8 1,657) | C-core carriers (`Int` is sign + u32 limbs in C, Q-S1-5 (a), Q-S4-2 (a); guest `Nat` is u64 for sizes, indices and fuel; `Text` is valid UTF-8 by construction); `Utf8Err` is a domain family (`domain/domain.lang`). Done in S4. |
| B2 collections | `List A`, `Map K V`, `Option A`, `Result E A` | Ordered collections and typed optional/fallible cells (list 5,230, dict 3,277, None 2,215, try 1,272) | `List`, `Map` and `Option` are C-core (`List` open to guests with `[a, b, c]` literals, Q-S4-5 (a); `Map` admits `Text`, `Bytes`, `Int` and `Nat` keys in total order, Q-S4-4 (a)); `Result E A` is a domain family (`domain/domain.lang`). Done in S4. |
| B3 text | (`Text`, `Int`, `Nat`, `List Text`) | Pure text operations (76,928 Py calls; 70,372 shell text pipeline calls) | Uses B1/B2 C-core types; one interpolation form `"a{e}b"` for `Text` holes (Q-S4-3 (a)). Done in S4. |
| B4 text patterns | `Pattern A`, `Found A`, `Piece A` | Text pattern combinator vocabulary with a denotation: regular languages on code points, a Kleene algebra with tests on text positions, typed results in place of capture groups (`re` in 1,674 Py files; `rg` 23,058 shell calls; `docs/PATTERNS.md`) | C-core types (`Found A` and `Piece A` placed in C core by Q-S4-20 (a) so Rule R1 stays unchanged). No regex syntax and no `RegexErr`; linear-time matching (E-5, E-8, Q-S4-8 to Q-S4-20). Done in S4. |
| B5 JSON | `Json`, `JsonErr` | Strict RFC 8259 JSON interchange (`json` in 1,687 Py files; `jq` 77 shell calls) | `Json` is an opaque C-core carrier (integers as `Int`, fraction/exponent numbers as validated text, depth cap 512, duplicate keys refused, canonical print, Q-S4-7 (a)); `JsonErr` is a 9-arm domain family (`domain/domain.lang`). Done in S4. |
| B6 paths and files | `FsPath`, `FsStat`, `FsKind`, `FsErr`, `Capped E A` | Pure paths and total file system results (`pathlib` 2,431, 50,621 Py FS calls, 19,683 shell FS cmds) | `FsPath` (`fsPathOf` guest) and `FsStat` (`fsStatOf` internal) are opaque C-core carriers; `FsKind`, `FsErr` (12 arms) and `Capped E A` (`capOk`, `capOver`, `capErr`) are domain families (Q-S5-3 (a)). Every read and list takes a byte cap with `capOver` (E-6, E-9, Q-S1-6 (a), Q-S5-4 (a)). Done in S5. |
| B7 processes | `CmdSpec`, `ProcResult` | Subprocess invocation and two-command pipes (`subprocess` 2,497 Py files; 197,336 shell cmds, 48,469 pipes) | `CmdSpec` (`cmdSpecOf` guest) is an opaque C-core carrier; `ProcResult` is a 5-arm domain family (`procExited`, `procSignaled`, `procSpawnFailed`, `procTimedOut`, `procOver`). Argument vector only (no shell text), timeout and output caps (E-7, E-9, Q-S5-3 (a), Q-S5-8 (a)). Done in S5. |
| B8 environment | `ExitCode`, `StdioErr`, `Interrupt`, `Entry`; `Frame`, `StdinFrame`, `StdinEnd`, `Serve` (S7) | CLI arguments, env, cwd, stdio and interrupt handler arm (`sys` 4,599, `os.environ` 696, `signal` 279; 101,003 redirects) | `ExitCode` (`exitCodeOf` guest, 0 to 255) is an opaque C-core carrier; `StdioErr` (`stdioClosed`, `stdioFailed`), `Interrupt` (`sigInt`, `sigTerm`; replaces `Signal` per C1) and `Entry` are domain families. Raw args and env are `Bytes` with UTF-8 decode sum (E-12). S5 provides capped `readStdin` (Q-S5-6 (a), C3, C4); the S7 stdin duals are the domain families `Frame`, `StdinFrame`, `StdinEnd` and `Serve` (Q-S7-0 to Q-S7-3 (a)). `SIGINT` and `SIGTERM` dispatch to `entryOnInterrupt` under cleanup fuel (Q-S5-2 (a), O21, C2). Done in S5; the stdin duals are done in S7. |
| B9 time | `UtcTime`, `Instant`, `Duration`, `Iso8601Err` | Wall UTC clock, monotonic clock, bounded sleep, ISO 8601 (`time` 732, `datetime` 149; `date` 1,828, `sleep` 238) | `UtcTime` (`utcTimeOf` guest), `Instant` (`instantOf` internal) and `Duration` (`durationOf` guest) are opaque C-core carriers; `Iso8601Err` (3 arms) is a domain family (Q-S5-3 (a)). Bounded sleep only (`RUN_SLEEP_MAX_MS = 3600000`, E-8). Done in S5. |
| B10 hashing and encoding | `Sha256Digest` | Script SHA-256, hex and base64 (`hashlib` 1,840 Py files; `shasum` 5,643 shell calls) | Opaque 32-byte C-core carrier (Q-S4-1 (a)), distinct from codebase definition hashing (Poseidon2 over BN254 Fr, Q-S1-4 (c)). Done in S4. |
| B11 network | `HttpReq`, `HttpResp`, `HttpErr`, `TrustAnchors`, `TrustErr` | Native HTTP/HTTPS client (`curl` 40, `gh` 11, `urllib` 15, `http` 3, `socket` 6) | `HttpReq` (`httpReqOf` guest), `HttpResp` (`httpRespOf` internal) and `TrustAnchors` (`trustAnchorsOf` guest) are opaque C-core carriers; `HttpErr` (8 arms) and `TrustErr` (4 arms) are domain families. Backed by vendored BearSSL 0.6 built by TinyCC with 0 OS calls in runtime objects (Q-S1-13 (b), Q-S5-1 (a), Q-S5-7 (a), O20); response and trust bundle loads take byte caps (`Capped`, E-9, C3). Done in S5. |
| Effects and duals (R4) | `Script A`, `Entry`, `Server Req Resp` | Free cell monad for scripts; entry contract; final coalgebra (Mealy machine) for servers | `Script A` is an unsealed 26-constructor domain family (`scriptPure` and `scriptMap` domain defs, `scriptBind` C op `OP_SCRIPT_BIND` per Q-S5-3 (a), Q-S5-9 (a)); `Entry` declares budget, cleanup fuel, body and `Interrupt` handler (Q-S5-2 (a), Q-S5-4 (a)). `Script` and `Entry` done in S5. The S7 dual is the closed domain family `Serve`, which the runner drives one step for each stdin frame (Q-S7-0 (a), section 6.1). S10 adds the separate `langc serve` HTTP host. |

## 6. Core operations

Each group below follows `docs/PLAN.md` section 5 and `docs/CORPUS.md`.
S4 fixes all operations for B1 to B5 and B10, and S5 fixes all operations and
exact function signatures for B6 to B9, B11, `Script`, `Entry`, `Capped`,
`Interrupt` and response decoders (section 6.1). In S4 and S5 these C ops
refused Wasm lowering (`REFUSE_LOWER`), and `Script` and `Entry` definitions
refused with `REFUSE_RUNTIME_CLOSURE`. S6 runs them on the native engine
(section 7): the gate runs 290 B-group vectors and 140 `Script` entry rows
natively with 0 mismatches against the evaluator. All guest ops export as
plain names in the database, but `foldNat` and `foldList` export as `fold`
(Q-S6-16 (a)).

| Group | Operations | Meaning and R1 obligation (`docs/PLAN.md` sections 2 and 5) | Slice |
|---|---|---|---|
| Kit `Nat` | `natAdd`, `natSub`, `natMul`, `natDiv`, `natMod`, `natEq`, `natLe` | Kit u64 arithmetic. `natAdd` and `natMul` take `AddFits` or `MulFits` evidence (`REFUSE_TRAP`); `natDiv` and `natMod` take a `NonZero Nat` divisor (`REFUSE_PARTIAL`) (section 3.2) | S0, S2 |
| B1 values | `Bool`: `true`, `false`, `boolAnd`, `boolOr`, `boolNot`, `boolEq`, `boolIf`; `Int`: `intAdd`, `intSub`, `intMul`, `intNeg`, `intEq`, `intLt`, `intLe`, `intDivMod` (`NonZero Int`), `natToInt`, `intToNat` (`Option Nat`), `nonZero`, `nonZeroValue`; `Bytes`: `bytesLen`, `bytesSlice`, `bytesConcat`, `bytesEq`, `bytesLt`, `bytesDotI16` (`Option Int`, packed little-endian signed i16 dot product), `textToBytes`, `bytesToText` (`Option Text`), `bytesUtf8Error`, domain `bytesDecodeUtf8` (`Result Utf8Err Text`) | Arbitrary-precision `Int` never overflows; division takes `NonZero Int` (E-3, Q-S1-5 (a), Q-S4-2 (a)); UTF-8 decode gives `Option` or `Result Utf8Err Text` (E-5); `bytesDotI16` returns `none` on mismatched or odd lengths | S4 |
| B2 collections | `List`: `nil`, `cons`, `[...]`, `fold`, `map`, `filter`, `pure`, `bind`, `listLen`, `listAppend`, `listGet` (`Option`); `Map`: `mapEmpty`, `mapInsert`, `mapDelete`, `mapLookup` (`Option`), `mapFold`, `mapSize` (`K` in `Text`, `Bytes`, `Int`, `Nat`); `Option`: `none`, `some`, `option`, `pure`, `map`, `bind`; domain `Result`: `resOk`, `resErr`, `resultPure`, `resultCase`, `resultMap`, `resultBind` | No partial head, tail or index; every lookup gives `Option` (E-4, Q-S4-4 (a), Q-S4-5 (a)) | S4 |
| B3 text | `textLen` (code points), `textByteLen` (bytes), `textConcat`, `textEq`, `textLt`, `textSlice` (clamped), `textSplit`, `textJoin`, `textTrim`, `textReplace`, `textFind` (`Option Nat`), `textStartsWith`, `textEndsWith`, `textLines`, `textUpper`, `textLower`, `intToText`, `textToInt` (`Option Int`), `"a{e}b"` interpolation | Total operations; `textToInt` gives `Option Int` (E-5); indices count Unicode scalar values | S4 |
| B4 text patterns | 42 `Pattern` combinators (`nothing`, `empty`, `literal`, `anyChar`, `notNewline`, `digit`, `letter`, `whitespace`, `wordChar`, `oneOf`, `inRange`, `anyCharExcept`, `then`, `thenSkip`, `skipThen`, `or`, greedy and `Fewest` iteration/optional forms, anchors, word boundaries, 4 lookarounds, `ignoreCase`, `patPure`, `patMap`, `matched`, `span`), 10 text functions (`patMatchWhole`, `patMatchPrefix`, `patFind`, `patContains`, `patScan`, `patFindAll`, `patReplaceAll`, `patReplaceFirst`, `patSplit`, `patCount`), `Found`/`Piece` ops (`docs/PATTERNS.md`) | Total pattern values with no pattern text to refuse; `inRange` checks 1-code-point literals at check time (`PAT_RANGE`); linear-time Pike VM guarantees termination (E-4, E-5, E-8, Q-S4-8 to Q-S4-20) | S4 |
| B5 JSON | Constructors `jsonNull`, `jsonBool`, `jsonInt`, `jsonDecimal` (`Option`), `jsonText`, `jsonArray`, `jsonObject`; accessors `jsonIsNull`, `jsonAsBool`, `jsonAsInt`, `jsonAsDecimal`, `jsonAsText`, `jsonAsArray`, `jsonAsObject`, `jsonField` (`Option`), `jsonIndex` (`Option`); `jsonDecode` (`Option`), `jsonError`, domain `jsonParse` (`Result JsonErr Json`), `jsonPrint` (canonical fixed point) | Total strict RFC 8259 parse (`JsonErr`, depth cap 512, duplicate keys refused) and `Option` accessors (E-4, E-5, Q-S4-7 (a)) | S4 |
| B10 hashing and encoding | `sha256` (`Bytes -> Sha256Digest`), `sha256ToBytes`, `hexEncode` (lower case), `hexDecode` (`Option Bytes`), `base64Encode`, `base64Decode` (`Option Bytes`, RFC 4648 standard alphabet) | Total decode sums (E-5); FIPS 180-4 SHA-256 distinct from Poseidon2 DB hashing (Q-S1-4 (c)) | S4 |
| B6 paths and files | Pure: `fsPath`, `fsPathBytes`, `fsPathJoin`, `fsPathParent`, `fsPathName`, `fsPathExt`, `fsGlobMatch`, `fsStatKind`, `fsStatSize`, `fsStatModified`, `fsStatMode`; commands: `fsRead`, `fsWrite`, `fsAppend`, `fsReplace`, `fsList`, `fsGlob`, `fsStat`, `fsMkdir`, `fsRemove`, `fsCopy`, `fsMove`, `fsTempdir` | Every world fault is an explicit `FsErr` arm; `fsRead`, `fsList` and `fsGlob` enforce byte caps with `capOver` (E-6, E-9, Q-S5-10 (a)) | S5 |
| B7 processes | Pure: `cmdSpec`, `cmdWithCwd`, `cmdWithEnv`, `cmdClearEnv`; commands: `procRun`, `procPipe` (renamed from `run` per Q-S5-8 (a)) | No shell string parsing; stdin is guest `Bytes` (C3); typed `ProcResult` sum (`procExited`, `procSignaled`, `procSpawnFailed`, `procTimedOut`, `procOver`) (E-7, E-9) | S5 |
| B8 environment | Pure: `exitCodeClamp`, `exitCodeNat`; commands: `argv`, `env` (`Option Bytes`), `cwd`, `exit`, `writeStdout`, `writeStderr`, `readStdin` (S5, Q-S5-6 (a)); `entryOnInterrupt : Interrupt -> Script ExitCode`; a `Serve` definition reads `Frame` (`StdinFrame` / `StdinEnd`) frames directly (S7, C4, Q-S7-0 to Q-S7-3 (a), Q-S7-12 (a)) | `SIGPIPE` masked (`stdioClosed` arm); `SIGINT` and `SIGTERM` dispatch to `entryOnInterrupt` under cleanup fuel (E-10, E-12, Q-S5-2 (a), C1, C2, C3, C4) | S5, S7 |
| B9 time | Pure: `utcTimeMicros`, `utcTimeOfMicros`, `formatIso8601`, `parseIso8601` (`Result Iso8601Err UtcTime`), `instantSince`, `durationOfNanos`, `durationNanos`; commands: `utcNow`, `monotonicNow`, `sleepBounded` | Bounded wait only (`RUN_SLEEP_MAX_MS = 3600000`, E-8); strict ISO 8601 decode sum (E-5) | S5 |
| B11 network | Pure: `httpReq`, `httpWithHeader`, `httpRespStatus`, `httpRespHeader`, `httpRespBody`, `trustAnchorsOfPem`, `trustAnchorsCount`; commands: `httpRequest`, `systemTrust` | Native BearSSL 0.6 TLS client built by TinyCC with 0 OS calls in runtime objects; client request body is guest `Bytes` (C3); response and trust bundle loads return `Capped` with `HttpErr`/`TrustErr` and `capOver` (Q-S1-13 (b), Q-S5-1 (a), Q-S5-7 (a), O20) | S5 |
| Database (R6, R8) | `langc add`, `export`, `rename`, `query` (`name`, `hash`, `refs`, `callers`, `type`, `dependents`, `find-by-signature`, `history`) | Atomic SQLite transactions with `PRAGMA foreign_keys = ON`, Poseidon2 hashes and JSON fault lines (E-11, Q-S1-4 (c), Q-S1-8 (a)) | S3 |

### 6.1 S5 exact signatures (`Script`, `Entry`, `Capped`, `Interrupt`, B6 to B9, B11, decoders)

S5 adds 10 C-core carriers (`FsPath`, `FsStat`, `CmdSpec`, `UtcTime`,
`Instant`, `Duration`, `HttpReq`, `HttpResp`, `ExitCode`, `TrustAnchors`),
52 C-core ops (10 types, 10 value forms, 32 pure ops including `scriptBind`
per Q-S5-9 (a)), and 11 domain families in `domain/domain.lang` (Q-S5-3 (a)).

Domain families:

```
family FsErr := fsNotFound | fsPermission | fsNotDir | fsIsDir | fsExists | fsNotEmpty | fsNoSpace | fsCrossDevice | fsNameTooLong | fsIo | fsLimit | fsOther (fsOtherErrno : Nat)
family FsKind := fsKindFile | fsKindDir | fsKindLink | fsKindOther
family StdioErr := stdioClosed | stdioFailed (stdioFailedErrno : Nat)
family ProcResult := procExited (procExitedCode : Nat) (procExitedOut : Bytes) (procExitedErr : Bytes) | procSignaled (procSignaledSig : Nat) (procSignaledOut : Bytes) (procSignaledErr : Bytes) | procSpawnFailed (procSpawnFailedCause : FsErr) | procTimedOut (procTimedOutOut : Bytes) (procTimedOutErr : Bytes) | procOver
family HttpErr := httpDns | httpConnect | httpTls (httpTlsCode : Nat) | httpCert (httpCertCode : Nat) | httpTimedOut | httpClosed | httpBadResponse | httpIo (httpIoErrno : Nat)
family TrustErr := trustMissing | trustEmpty | trustTooMany | trustIo (trustIoErrno : Nat)
family Iso8601Err := iso8601BadSyntax | iso8601BadField | iso8601OutOfRange
family Interrupt := sigInt | sigTerm
family Capped (E : Type 0) (A : Type 0) := capOk (capOkVal : A) | capOver | capErr (capErrVal : E)
family Entry := entryOf (entryBudget : Nat) (entryCleanupFuel : Nat) (entryBody : Script ExitCode) (entryOnInterrupt : Interrupt -> Script ExitCode)
```

`Script` cell monad (26 constructors declared on one line in
`domain/domain.lang`, with 5 `Capped` command constructors: `scReadStdin`,
`scFsRead`, `scFsList`, `scHttpRequest`, `scSystemTrust`):

- Ends (2): `scPure (scPureVal : A)`, `scExit (scExitCode : ExitCode)`.
- B8 (6): `scArgv (scArgvNext : List Bytes -> Script A)`,
  `scEnv (scEnvName : Bytes) (scEnvNext : Option Bytes -> Script A)`,
  `scCwd (scCwdNext : Result FsErr FsPath -> Script A)`,
  `scWriteStdout (scWriteStdoutBytes : Bytes) (scWriteStdoutNext : Result StdioErr Unit -> Script A)`,
  `scWriteStderr (scWriteStderrBytes : Bytes) (scWriteStderrNext : Result StdioErr Unit -> Script A)`,
  `scReadStdin (scReadStdinCap : Nat) (scReadStdinNext : Capped StdioErr Bytes -> Script A)`.
- B9 (3): `scUtcNow (scUtcNowNext : UtcTime -> Script A)`,
  `scMonotonicNow (scMonotonicNowNext : Instant -> Script A)`,
  `scSleep (scSleepFor : Duration) (scSleepNext : Unit -> Script A)`.
- B6 (11): `scFsRead (scFsReadPath : FsPath) (scFsReadCap : Nat) (scFsReadNext : Capped FsErr Bytes -> Script A)`,
  `scFsWrite (scFsWritePath : FsPath) (scFsWriteBytes : Bytes) (scFsWriteNext : Result FsErr Unit -> Script A)`,
  `scFsAppend (scFsAppendPath : FsPath) (scFsAppendBytes : Bytes) (scFsAppendNext : Result FsErr Unit -> Script A)`,
  `scFsReplace (scFsReplacePath : FsPath) (scFsReplaceBytes : Bytes) (scFsReplaceNext : Result FsErr Unit -> Script A)`,
  `scFsList (scFsListPath : FsPath) (scFsListCap : Nat) (scFsListNext : Capped FsErr (List Bytes) -> Script A)`,
  `scFsStat (scFsStatPath : FsPath) (scFsStatFollow : Bool) (scFsStatNext : Result FsErr FsStat -> Script A)`,
  `scFsMkdir (scFsMkdirPath : FsPath) (scFsMkdirParents : Bool) (scFsMkdirNext : Result FsErr Unit -> Script A)`,
  `scFsRemove (scFsRemovePath : FsPath) (scFsRemoveNext : Result FsErr Unit -> Script A)`,
  `scFsCopy (scFsCopyFrom : FsPath) (scFsCopyTo : FsPath) (scFsCopyNext : Result FsErr Unit -> Script A)`,
  `scFsMove (scFsMoveFrom : FsPath) (scFsMoveTo : FsPath) (scFsMoveNext : Result FsErr Unit -> Script A)`,
  `scFsTempdir (scFsTempdirNext : Result FsErr FsPath -> Script A)`.
- B7 (2): `scProcRun (scProcRunSpec : CmdSpec) (scProcRunStdin : Bytes) (scProcRunNext : ProcResult -> Script A)`,
  `scProcPipe (scProcPipeFirst : CmdSpec) (scProcPipeStdin : Bytes) (scProcPipeSecond : CmdSpec) (scProcPipeNext : Prod ProcResult ProcResult -> Script A)`.
- B11 (2): `scHttpRequest (scHttpRequestReq : HttpReq) (scHttpRequestBody : Bytes) (scHttpRequestTrust : TrustAnchors) (scHttpRequestNext : Capped HttpErr HttpResp -> Script A)`,
  `scSystemTrust (scSystemTrustCap : Nat) (scSystemTrustNext : Capped TrustErr TrustAnchors -> Script A)`.

Monad operations:

- `scriptPure : (A : Type 0) -> A -> Script A` (domain def)
- `scriptMap : (A : Type 0) -> (B : Type 0) -> (A -> B) -> Script A -> Script B` (domain def)
- `scriptBind : (A : Type 0) -> (B : Type 0) -> Script A -> (A -> Script B) -> Script B` (C op `OP_SCRIPT_BIND` with flat continuation queue `CLOS_SCRIPT_BIND`, Q-S5-9 (a); O(1) depth and amortized O(1) fuel on left-nested and right-nested chains)

Canonical literal readback forms (`VIS_GUEST`, checked by
`RULE_CANONICAL_LITERAL`, `CANONICAL_LITERAL` on invalid literal) and internal
carrier ops (`VIS_INTERNAL`, refused in guest mode with `REFUSE_KIT`):

- Guest canonical forms: `fsPathOf : Bytes -> FsPath` (1 to 1023 bytes, no
  NUL), `cmdSpecOf : Bytes -> CmdSpec` (canonical encoding, at most 65536
  bytes), `utcTimeOf : Nat -> UtcTime` (at most 315537897599999999),
  `durationOf : Nat -> Duration`, `httpReqOf : Bytes -> HttpReq` (canonical
  encoding, at most 16384 bytes), `exitCodeOf : Nat -> ExitCode` (0 to 255),
  `trustAnchorsOf : Bytes -> TrustAnchors` (canonical DER encoding, at most
  256 anchors fitting `TRUST_SCRATCH_BYTES` = 262144).
- Internal ops (`VIS_INTERNAL`): `fsStatOf : Bytes -> FsStat`,
  `instantOf : Nat -> Instant`, `httpRespOf : Bytes -> HttpResp`,
  `fsStatKindCode : FsStat -> Nat`, `iso8601Parse : Text -> Sum Nat UtcTime`,
  `trustPemParse : Bytes -> Sum Nat TrustAnchors`.

B6 paths and files:

- Pure C ops: `fsPath : Bytes -> Option FsPath`, `fsPathBytes : FsPath -> Bytes`,
  `fsPathJoin : FsPath -> FsPath -> Option FsPath`, `fsPathParent : FsPath -> FsPath`,
  `fsPathName : FsPath -> Bytes`, `fsPathExt : FsPath -> Bytes`,
  `fsGlobMatch : Bytes -> Bytes -> Bool`, `fsStatSize : FsStat -> Nat`,
  `fsStatModified : FsStat -> UtcTime`, `fsStatMode : FsStat -> Nat`.
- Domain defs and commands: `fsStatKind : FsStat -> FsKind`,
  `fsRead : FsPath -> Nat -> Script (Capped FsErr Bytes)`,
  `fsWrite : FsPath -> Bytes -> Script (Result FsErr Unit)`,
  `fsAppend : FsPath -> Bytes -> Script (Result FsErr Unit)`,
  `fsReplace : FsPath -> Bytes -> Script (Result FsErr Unit)`,
  `fsList : FsPath -> Nat -> Script (Capped FsErr (List Bytes))`,
  `fsGlob : FsPath -> Bytes -> Nat -> Script (Capped FsErr (List Bytes))`,
  `fsStat : FsPath -> Bool -> Script (Result FsErr FsStat)`,
  `fsMkdir : FsPath -> Bool -> Script (Result FsErr Unit)`,
  `fsRemove : FsPath -> Script (Result FsErr Unit)`,
  `fsCopy : FsPath -> FsPath -> Script (Result FsErr Unit)` (self-copy returns
  `resOk FsErr Unit unit` without truncating per Q-S5-10 (a)),
  `fsMove : FsPath -> FsPath -> Script (Result FsErr Unit)`,
  `fsTempdir : Script (Result FsErr FsPath)`.

B7 processes (Q-S5-8 (a)):

- Pure C ops: `cmdSpec : List Bytes -> Duration -> Nat -> Nat -> Option CmdSpec`,
  `cmdWithCwd : FsPath -> CmdSpec -> Option CmdSpec`,
  `cmdWithEnv : Bytes -> Bytes -> CmdSpec -> Option CmdSpec`,
  `cmdClearEnv : CmdSpec -> CmdSpec`.
- Commands: `procRun : CmdSpec -> Bytes -> Script ProcResult`,
  `procPipe : CmdSpec -> Bytes -> CmdSpec -> Script (Prod ProcResult ProcResult)`.

B8 environment:

- Pure C ops: `exitCodeClamp : Nat -> ExitCode`, `exitCodeNat : ExitCode -> Nat`.
- Commands and domain defs: `argv : Script (List Bytes)`,
  `env : Bytes -> Script (Option Bytes)`,
  `cwd : Script (Result FsErr FsPath)`,
  `exit : (A : Type 0) -> ExitCode -> Script A`,
  `writeStdout : Bytes -> Script (Result StdioErr Unit)`,
  `writeStderr : Bytes -> Script (Result StdioErr Unit)`,
  `readStdin : Nat -> Script (Capped StdioErr Bytes)` (Q-S5-6 (a); S7 adds
  the stdin frames `Frame`, `StdinFrame` and `StdinEnd` under `Serve`).

B9 time:

- Pure C ops: `utcTimeMicros : UtcTime -> Nat`,
  `utcTimeOfMicros : Nat -> Option UtcTime`, `formatIso8601 : UtcTime -> Text`,
  `instantSince : Instant -> Instant -> Duration`,
  `durationOfNanos : Nat -> Duration`, `durationNanos : Duration -> Nat`.
- Domain defs and commands: `parseIso8601 : Text -> Result Iso8601Err UtcTime`,
  `utcNow : Script UtcTime`, `monotonicNow : Script Instant`,
  `sleepBounded : Duration -> Script Unit`.

B11 network:

- Pure C ops: `httpReq : Bytes -> Bytes -> Duration -> Nat -> Option HttpReq`,
  `httpWithHeader : Bytes -> Bytes -> HttpReq -> Option HttpReq`,
  `httpRespStatus : HttpResp -> Nat`,
  `httpRespHeader : Bytes -> HttpResp -> Option Bytes`,
  `httpRespBody : HttpResp -> Bytes`,
  `trustAnchorsCount : TrustAnchors -> Nat`.
- Domain defs and commands:
  `trustAnchorsOfPem : Bytes -> Result TrustErr TrustAnchors`,
  `httpRequest : HttpReq -> Bytes -> TrustAnchors -> Script (Capped HttpErr HttpResp)`,
  `systemTrust : Nat -> Script (Capped TrustErr TrustAnchors)`.

Response decode definitions (`domain/domain.lang`, 17 defs):

- `fsErrOfCode : Nat -> FsErr`, `stdioErrOfCode : Nat -> StdioErr`,
  `iso8601ErrOfCode : Nat -> Iso8601Err`, `interruptOfCode : Nat -> Interrupt`,
  `fsKindOfCode : Nat -> FsKind`, `httpErrOfCode : Nat -> Nat -> HttpErr`,
  `trustErrOfCode : Nat -> TrustErr`.
- `respFsPath : Sum Nat FsPath -> Result FsErr FsPath`,
  `respFsUnit : Sum Nat Unit -> Result FsErr Unit`,
  `respFsBytes : Sum Nat Bytes -> Capped FsErr Bytes`,
  `respFsNames : Sum Nat (List Bytes) -> Capped FsErr (List Bytes)`,
  `respFsStat : Sum Nat FsStat -> Result FsErr FsStat`,
  `respStdio : Sum Nat Unit -> Result StdioErr Unit`,
  `respStdin : Sum Nat Bytes -> Capped StdioErr Bytes`,
  `procResultOf : Nat -> Nat -> Bytes -> Bytes -> ProcResult`,
  `respHttp : Sum (Prod Nat Nat) HttpResp -> Capped HttpErr HttpResp`,
  `respTrust : Sum Nat TrustAnchors -> Capped TrustErr TrustAnchors`.

S7 cocell and stdin stream domain families (`domain/domain.lang`, Q-S7-0 to
Q-S7-3 (a), Q-S7-6 (a); field names keep a constructor prefix under rule R4):

```
family Frame := frameLines (frameLinesCap : Nat) | frameChunks (frameChunksCap : Nat)
family StdinFrame := stdinLine (stdinLineBytes : Bytes) | stdinOver
family StdinEnd := stdinEof | stdinClosed | stdinFailed (stdinFailedErrno : Nat)
family Serve := serveOf (serveBudget : Nat) (serveCleanupFuel : Nat) (serveFrame : Frame) (serveStateCap : Nat) (serveSeed : Sigma (S : Type 0) (Prod S (Prod (S -> StdinFrame -> Script (Sum ExitCode S)) (S -> StdinEnd -> Script ExitCode)))) (serveOnInterrupt : Interrupt -> Script ExitCode)
```

`Serve` is a closed domain family on the `Entry` pattern. The runner drives
the loop over stdin frames, so guardedness holds by construction: each step
returns a finite `Script` W-tree, and `onEnd` returns `Script ExitCode` so
EOF stops the server. No new kernel former, syntactic guardedness checker or
lazy `Value` tag is added (Q-S7-0 (a)). Because `serveSeed` quantifies over
`S : Type 0`, `Serve` rises to `Type 1`. U3 kept `Sigma`: no downstream
refusal was found, so the fallback to fixed first-order state `S = Json`
was not used (Q-S7-2 (a)).

Unpacking `serveSeed` gives three parts (Q-S7-1 (a)):

- Initial state: `init : S`.
- Step arm: `step : S -> StdinFrame -> Script (Sum ExitCode S)`. Returning
  `inl code` stops the server with `exitCodeNat code` (0 to 255). Returning
  `inr nextState` continues to the next frame with `nextState`. Steps write
  output with `writeStdout`.
- End arm: `onEnd : S -> StdinEnd -> Script ExitCode`. Runs once when stdin
  ends (`stdinEof` at clean EOF, `stdinClosed` when stdin is closed, or
  `stdinFailed errno` on an OS read error) and stops the server with the
  returned `ExitCode`.

Framing contract (`Frame` and `StdinFrame`, Q-S7-3 (a)):

- `frameLines cap`: splits stdin at `LF` (`0x0A`), removes the `LF`, keeps
  `CR` (`0x0D`), and delivers a final non-empty line without `LF` before
  `stdinEof`. A line longer than `cap` bytes delivers `stdinOver`, and the
  runner drops remaining bytes up to and including the next `LF` (read in
  bounded pieces).
- `frameChunks cap`: delivers chunks of exact length `cap`
  (`stdinLine bytes`), except the last non-empty chunk before EOF can be
  shorter than `cap`.

### 6.2 S5 runner, peak bound, Darwin `mmap` limit and cleanup bound

An entry definition has the syntactic form
`def NAME : Entry := entryOf BUDGET FUEL BODY HANDLER` where `BUDGET` and
`FUEL` are `Nat` numerals and `BUDGET <= RUN_BUDGET_MAX` (1073741824). Other
shapes refuse with `ENTRY_FORM`; budgets above the maximum refuse with
`ENTRY_BUDGET`. `langc check FILE` prints
`entry NAME budget=N cleanup=N peak=N` for each entry before `ok`, with
`cleanup = min(FUEL, RUN_CLEANUP_FUEL_MAX)` and
`peak = budget + RUN_FIXED_BYTES`.

Peak bound constants (`src/run/run.h`, verified in U7 under Q-S5-4 (a) and
Q-S5-11 (a); arena raised to 2 GiB 2026-12-23):

- `RUN_FIXED_BYTES = 2182820994` = `RUN_BASE_BYTES` (33554432) +
  `RUN_ARGS_BYTES` (1048576) + `RUN_ARENA_BYTES` (2147483648) +
  `RUN_STATIC_BYTES` (734338).
- `RUN_STATIC_BYTES` = `RUN_TLS_BYTES` (40066) + `TRUST_SCRATCH_BYTES`
  (262144) + `TRUST_TABLE_BYTES` (16384) + `RUN_IO_SCRATCH_BYTES` (65536) +
  `RUN_PATH_SCRATCH_BYTES` (4096) + `RUN_TEMPDIR_TABLE_BYTES` (66560) +
  `RUN_SWEEP_STACK_BYTES` (17408) + `RUN_SPAWN_SCRATCH_BYTES` (262144).

Before the first effect, `langc run FILE NAME [ARG ...]` makes one
`sh_mmap(NULL, budget + (RUN_ARENA_BYTES - A0), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0)`
reservation (failure stops with `RUN_RESERVE` and exit 126 with no effect).
World-sized commands check `cap <= budget - ledger_used` before the OS call
(returning `capOver` or `procOver` with no side effect when short) and commit
kept bytes into the world region; kept bytes remain debited for the run.
On the native engine, libtcc compiles and relocates the C99 module before
the reservation. `RUN_TCC_BYTES` (4194304) is a part of `RUN_BASE_BYTES`
(`RUN_PROC_BYTES` + `RUN_TCC_BYTES`), thus `RUN_FIXED_BYTES` and each
`peak=` line do not change (Q-S6-4 (a)). The measured delta for the largest
`test/run` entry (`fs.lang` `fsGlobStar`, 88,899 bytes of C) is
approximately 1.8 MB.

Darwin anonymous `mmap` reservation limit: on Darwin, anonymous `mmap`
reserves virtual address space and the OS faults physical pages on first
write. The reservation enforces `peak` as a hard upper bound on what the
runner can allocate, bounds peak RSS below
`budget + RUN_FIXED_BYTES = budget + 2182820994`, and refuses a run when
address space or a resource limit cannot hold the bound. It is not an OS
promise that every physical page stays available later. S5 does not touch
the pages at start, because touching them would make the resident set equal
to the full bound for every run.

Interrupt handler and cleanup bound (O21, Q-S5-2 (a), C1, C2): `SIGINT` and
`SIGTERM` stop the body at the safe point and dispatch `sigInt` or `sigTerm`
to `entryOnInterrupt` under cleanup fuel `min(entryCleanupFuel, RUN_CLEANUP_FUEL_MAX)`
(`RUN_CLEANUP_FUEL_MAX = 256`), cleanup wall deadline
`RUN_CLEANUP_WALL_MS = 5000` ms, and handler evaluator grant
`RUN_CLEANUP_EVAL_STEPS = 2000000` (body grant 20000000,
`RUN_COMMANDS_MAX = 1000000`, `RUN_TEMPDIRS_MAX = 64`,
`RUN_SWEEP_WALL_MS = 2000` ms). A bound end or second signal prints
`RUN_BOUND` and exits `128 + sig`; a third signal calls `_exit(128 + sig)`.
The runner sweeps all temporary directories made by `fsTempdir` at exit
(emitting `RUN_SWEEP` without changing the exit code if removal fails).
Runner codes (`src/run/codes.h`, 13 codes in S5, 14 codes in S7):
`RUN_ENTRY`, `RUN_FAULT_SPEC`, `RUN_RESERVE`, `RUN_START` (exit 126);
`RUN_STUCK`, `RUN_COMMANDS`, `RUN_FUEL`, `RUN_DEPTH`, `RUN_OOM`,
`RUN_CLOCK`, `RUN_STATE`, `RUN_INTERNAL` (exit 125); `RUN_BOUND`
(exit `128 + sig`); `RUN_SWEEP` (warning, exit unchanged).
Guest exits via `scPure` or `scExit` return `exitCodeNat c` (0 to 255).

S7 `Serve` entries, world budget, per-step reclaim and `RUN_STATE` (Q-S7-3
to Q-S7-6 (a), Q-S7-11 (a)):

- A `Serve` definition has the syntactic form
  `def NAME : Serve := serveOf BUDGET FUEL FRAME STATECAP SEED HANDLER`,
  where `BUDGET`, `FUEL` and `STATECAP` are `Nat` numerals and `FRAME` is
  `frameLines CAP` or `frameChunks CAP` with `CAP` a `Nat` numeral. Other
  shapes refuse with `SERVE_FORM`.
- Budget and cap rules (`SERVE_BUDGET`): `CAP >= 1`,
  `BUDGET <= RUN_BUDGET_MAX` (1073741824), and
  `2 * CAP + STATECAP <= BUDGET` (checked without unsigned overflow). Any
  violation refuses with `SERVE_BUDGET`.
- `langc check FILE` prints
  `serve NAME budget=N cleanup=N statecap=N peak=N` for each `Serve`
  definition in source order (interleaved with `entry` lines) before `ok`,
  with `cleanup = min(FUEL, RUN_CLEANUP_FUEL_MAX)` and
  `peak = budget + RUN_FIXED_BYTES` (`budget + 2182820994`).
- Frame and state buffers in the world budget: the runner allocates the
  frame buffer (`CAP` bytes), the carry-over buffer (`CAP` bytes) and the
  state copy region (`STATECAP` bytes) inside the declared world `budget`
  within the single `sh_mmap` reservation. Commands inside a step debit
  against the remaining world ledger (`budget - 2 * CAP - STATECAP`).
  `RUN_FIXED_BYTES` (`2182820994`) and every existing `Entry` `peak=` line do
  not change.
- Per-step memory reclaim and `RUN_STATE`: before the first step, the runner
  marks the arena and the world ledger one time. After a step returns
  `inr nextState`, the runner deep-copies `nextState` (preserving sharing
  through a forwarding table, copying closures as `[id, env]`, with Core
  terms below the mark; any `Value` referencing Core terms above the mark
  stops the run with `RUN_INTERNAL`, exit 125) into the `STATECAP`-byte
  state region, clears the memoized definition values above the mark, then
  rewinds both the arena and the world ledger to that mark. If the copied
  state exceeds `STATECAP` bytes, the runner stops with `RUN_STATE` (exit
  125).
- Per-step execution bounds (Q-S7-5 (a)): each step receives fresh per-run
  bounds (`RUN_COMMANDS_MAX = 1000000`, per-command evaluator fuel grant
  `20000000` and `EVAL_DEPTH`). A step that hits any bound stops the server
  with that runner code class (exit 125).
- Signals (Q-S7-6 (a)): same E-10 contract as `Entry`. `SIGINT` or `SIGTERM`
  at a safe point (between commands or inside the blocking `poll` frame read
  through the wake pipe) drops any partial frame and dispatches `sigInt` or
  `sigTerm` to `serveOnInterrupt` under `min(serveCleanupFuel,
  RUN_CLEANUP_FUEL_MAX)`, `RUN_CLEANUP_WALL_MS = 5000` ms and
  `RUN_CLEANUP_EVAL_STEPS = 2000000`.
- Fold arena reclamation (S9 U3, Q-S9-12 (b)): during `Entry` and `Serve`
  execution in a reserved-slice arena, `fold` on `Nat`, `fold` on `List`, and
  `mapFold` mark the arena after loop set-up and check arena growth at each
  step boundary (after the accumulator update). When growth since the mark
  reaches the current threshold (minimum 1 MiB, then `live + max(1 MiB, live)`
  after compaction), the runner compacts the live fold graph (the accumulator
  and any memoized definition values allocated after the mark) into one
  contiguous block at the mark with a two-pass DAG-preserving copy
  (`run_fold_compact`), clears cached `pat_prog` pointers on pre-mark
  `Pattern` values logged in `pat_log`, and zeroes the reclaimed bytes.
  Compaction is not visible to programs: no fuel is charged, DAG sharing is
  kept, memoized definitions are updated rather than cleared, and eval,
  native, and standalone executable results stay identical. Check-time
  evaluation, calloc-mode arenas, folds that create `Glue` records, live
  graphs that hold a run-time `Core` term or name, and compactions whose live
  block does not fit below the pass 1 buffer soft-skip without error (keeping
  the old accumulator and doubling the threshold).

For E-9 (C3, C4), `readStdin` provides the single-read cap (Q-S5-6 (a)).
`Serve` and `Frame` provide stdin frames (Q-S7-3 (a)). The B11 client
request body and the stdin for `procRun` and `procPipe` are guest
`Bytes` values with no ledger debit.

The S10 host limits HTTP headers to 8192 bytes. Before allocation,
it checks the declared body size against the selected route cap.
The [policy](service/policy.lang) gives `capOver` above 1048576 bytes
for a check, 1024 bytes for a signature or 16384 bytes for a port.
The host returns HTTP 413 in that case. Each step has finite socket
fuel and separate read and write deadlines. The tool output cap is 1 MiB.

By default a valid POST gets HTTP 402. Each tool quotes USD 0.02
per call. The Base64 x402 v2 challenge in `PAYMENT-REQUIRED` gives
the amount as `"20000"` in units of 0.000001 USDC. Only an explicit
local preview without payment headers runs a tool. A check uses guest
mode. A query needs a database selected with `--db`. A port must match
the [literal subset](service/port.lang) and pass the checker. The CLI has
no facilitator. See [SERVICE](docs/SERVICE.md) for the wire contract
and the limits of the simulated payment tests.

## 7. Target and instance encoding

S6 removed the seeded Wasm writer and its tools (`src/wasm.c`,
`src/wasmop.h`, `test/notraptool.c`, `test/run-wasm.mjs` and
`test/notrap/bad/`; Q-S1-9 (a)). Types and universes erase. One UB-free
C99 lowering (E-2; writer `src/c99.c`, Value-model writer
`src/front/gen_lower.c`) feeds two native run targets:

| Target | Form | Slice |
|---|---|---|
| Wasm (seed, removed) | Kit Wasm writer; trap-free in S2, removed in S6 (Q-S1-9 (a)) | S0 to S5 |
| Evaluator runner (`langc --engine eval run`) | S5 `Script` runner (`src/run/`) on the evaluator with BearSSL 0.6 and OS shim table (`build/langc-fault` with `-DERRAND_FAULT_SHIM=1`) | S5 |
| Native in memory (`langc run`, default engine) | Core lowered to C99 (unsigned fixed-width words, static memory reservation per Q-S1-6 (a), UB scan in gate), compiled and relocated in process by libtcc (`TCC_OUTPUT_MEMORY`) | S6 |
| Native executable (`langc build`) | Same C99 lowering, linked with the runtime archive `build/rt/librt.a` (or `build/rt/librt-fault.a`, with the fault shims) into one executable; `src/run/rt_main.c` checks `RT_ABI_VERSION 5u` (`3u` in S6, `4u` in S7, `5u` since S9 U3) | S6 |
| Evaluator (`src/front/eval.c`) | Reference oracle for the differential gate (0 mismatches against native) | S0 to S11 |

The CLI accepts the following forms. See the usage text in `src/main.c`.

| Form | Effect | Exit on a fault |
|---|---|---|
| `langc [--kit] check PROG` | Parses and checks PROG; prints `entry NAME budget=N cleanup=N peak=N` and `serve NAME budget=N cleanup=N statecap=N peak=N` in source order before `ok` (Q-S7-11 (a)) | 1 (parse or check refusal) or 2 (usage, file I/O) |
| `langc [--kit] check --json PROG` | Parses and checks PROG and writes one single-line UTF-8 JSON object (`errand-check-v1`) plus LF to stdout; `--json` must follow `check` directly (`docs/CHECK-JSON.md`, Q-S8-4 to Q-S8-8 (a)); plain `check` text bytes and MCP `check` output do not change | 0 (ok); 1 (lex, parse, check or OOM refusal: JSON line on stdout plus `langc:` line on stderr); 2 (I/O fault: JSON line with zero counts on stdout plus stderr; usage fault: empty stdout, `langc: USAGE:` and usage text on stderr) |
| `langc fmt [--check] PROG` | Lexes, parses and prints the canonical surface form of PROG to stdout (section 2.1, Q-S8-0 to Q-S8-2 (a)); `--check` must follow `fmt` directly, writes nothing to stdout and exits 0 when PROG is byte-equal to its canonical form; no `--kit`, `--db`, stdin `-` or in-place write flag | 0 (ok); 1 (`FMT_DIFF` when `--check` sees a difference, or lex, parse or OOM refusal: empty stdout plus `langc:` line on stderr); 2 (usage error, including misplaced or duplicate `--check`, or file I/O fault) |
| `langc run PROG NAME [ARGS...]` | Runs program `Entry` or `Serve` definition NAME of PROG on the native engine (Q-S7-11 (a)) | 126 (start fault, no fallback to evaluator) or 125 (run bound or `RUN_STATE`) |
| `langc --db PATH run NAME [ARGS...]` | Exports `Entry` or `Serve` definition NAME from the database, then runs it as in file mode | 126 (also for a database name fault) or 125 (run bound or `RUN_STATE`) |
| `langc [--kit] build PROG -o OUT [--c99]` | 2-arg IR form, kept (Q-S6-13 (a)) | 1 or 2 |
| `langc [--kit] build PROG NAME -o OUT [--c99]` | Single-entry standalone executable; NAME must be a program `Entry` or `Serve` definition (Q-S7-11 (a)) | 1 (`RUN_ENTRY`) |
| `langc [--kit] --db PATH build NAME -o OUT [--c99]` | Single-entry build of `Entry` or `Serve` definition NAME from the database | 2 (database open) or 1 (name resolve, export, `RUN_ENTRY`) |
| `langc [--db PATH] mcp` | Runs the stdio JSON-RPC 2.0 MCP server. The default database is `errand.db` in the current directory. See `docs/MCP.md`, Q-S7-7 to Q-S7-10 and Q-S9-6 to Q-S9-7. | 0 on stdin EOF, 2 on a usage error or fatal stdout write error. The server reports protocol and tool faults in JSON-RPC. |

`--c99` emits the standalone C99 source in place of the executable. In
`--db PATH` mode, NAME is the exact definition name first; otherwise it is
a hex prefix of 4 or more digits that matches exactly 1 `term` row
(Q-S6-15 (a)). The export takes the transitive closure of NAME, with fresh
`dbHashN` names where needed. `--db PATH run` releases the database handle
before the run (measured footprint: `probe/CAPABILITY.md`).

Two hidden flags support the gate. `--engine eval|native` selects the
engine: `native` is valid for `eval`, `ir` and `run`, and it is the default
for `run` only (Q-S6-7 (a)). `--time REPS` (REPS from 1 to 31) gives a
median start time: `langc irrun PROG --time REPS`, and `langc --engine
native ir PROG DEF --time REPS` (prints `start_us N`). A bad count gives
`USAGE` (exit 2).

An instance is a top-level definition whose type is a data type (F14).

| Type | Encoding |
|---|---|
| `Nat` | `uint64_t` (C99); u64 in an i64 in the S0 to S5 Wasm seed |
| `Flag` | 0 or 1 |
| A data type | Static pre-reserved arena (Q-S1-6 (a)); the heap form of `docs/host/README.md` in S0 to S5 |
| A definition hash | 32 bytes, big-endian Poseidon2 over BN254 Fr (Q-S1-4 (c)) |
| Base types B1 to B11 and `Script` | Check and eval (S4), evaluator runner (S5), UB-free C99 and native runtime (S6) |

## 8. Host and target

The host is TinyCC (`PIN`): tcc 0.9.28rc 2026-09-04 mob@0fb54300 (AArch64
Darwin). S6 removed the node, wasm-validate and wasm-objdump tools from the
gate together with the Wasm writer.

Four capability probes (`make probes`, gate rows in `test/gate.sh`,
measurements in `probe/CAPABILITY.md` sections 11 and 12) verify the host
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
  the TinyCC-built ELF archive `libtcc-tiny.a` (see `PIN`), compiles a C string
  with `TCC_OUTPUT_MEMORY`, binds a host callback via `tcc_add_symbol`,
  relocates, calls the entry and checks refusal of invalid C text (`PROBE
  OK libtcc result 42 control refused`). Section 11.1 of
  `probe/CAPABILITY.md` records the original S1 measurements and the
  change of archive for O17.
- **Poseidon2 hash (`probe/hash-probe.c`)**: TinyCC compiles the BN254 Fr
  Poseidon2 permutation and sponge (width 3, R_F 8, R_P 56, x^5, Grain
  LFSR constants, Q-S1-4 (c)) with `-std=c99 -Wall -Werror` and verifies
  all 3 lanes of the HorizenLabs `permute(0, 1, 2)` KAT (`PROBE OK
  poseidon2-bn254 kat3 0bb61d24daca55ee...`, median 7.63 ms). From S3,
  `probe/hash-probe.c` links directly to `src/db/fr.c` and
  `src/db/poseidon2.c` (Q-S3-1 (a)).
- **BearSSL 0.6 TLS (`probe/tls-probe.c`, S5 U2, Q-S5-1 (a), O20)**:
  BearSSL 0.6 portable C subset (255 `.c` files, 15 `.h`, `LICENSE.txt`, 0
  source patches) vendored in `vendor/bearssl/` with SHA3-256 and SHA-256
  pins in `PIN`. Both `tcc` and `cc` build all 255 files with 0 warnings;
  BearSSL self-tests pass under TinyCC; the probe runs in-memory and
  loopback TLS 1.2 handshakes plus 2 negative controls (`PROBE OK tls
  bearssl-0.6 mem ok loopback ok ctrl-ta 62 ctrl-host 56`). For `langc`
  and the test tools, `build/bearssl-run/libbearssl.a` compiles the 255
  files with `-DBR_USE_URANDOM=0 -DBR_USE_UNIX_TIME=0` so the runtime
  objects make 0 direct OS calls (verified via `nm`; the runner supplies
  entropy and time).

`probe/CAPABILITY.md` sections 1 to 10 record the 89-step host probe
baseline of the seed `build/langc` before S2 (one file per program, u64
overflow traps, `EVAL_FUEL` 20000000, `EVAL_DEPTH` 2000, no `Path`,
domain-only families, no axioms allowed by kit rule R2). Section 3 of this
file gives the S2 changes to that baseline. S3 added `src/db/` (SQLite
codebase store with `PRAGMA foreign_keys = ON`, Poseidon2 over BN254 Fr,
Core tree encoder, exporter and query engine) and `build/dbtool`, with
`build/langc` and `build/dbtool` linking `vendor/sqlite/sqlite3.c` via
TinyCC. S5 added `src/run/` (the `Script` runner, OS shim table, world
ledger and B6 to B9 and B11 commands), `src/front/script.{h,c}`,
`build/langc-fault` (`-DERRAND_FAULT_SHIM=1`) and `build/test/http-fixture`,
with `build/langc`, `build/langc-fault`, `build/fronttool`, `build/pathtool`
and `build/dbtool` linking `build/bearssl-run/libbearssl.a`.

## 9. Open items

See `docs/PLAN.md` section 1 for the decisions. O1 to O13 correspond to
Q-S1-1 to Q-S1-13. O15, O18 and O19 correspond to Q-S2-2, Q-S2-1 and
Q-S2-3, respectively. O16 is Q-S3-1. O14 covers all groups B1 to B11 (S4:
Q-S4-1 (a), Q-S4-8, Q-S4-20 (a); S5: Q-S5-3 (a), Q-S5-9 (a)). O20 and O21
are ruled in S5 (Q-S5-1 (a), Q-S5-2 (a)). All items O1 to O21 are closed
(see O17 for the change to the S6 host link).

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
- O11. Global agent installation (Q-S1-11, option b, 2026-12-06).
  The later S9 rules require approval before a live installation,
  a settings change or each hook switch. See Q-S9-4 and Q-S9-8 to
  Q-S9-10 in `docs/PLAN.md`.
- O12. Discovery, funding and x402 configuration (Q-S1-12). RULED
  2026-12-06 (USER): (a) account-wide `MavenRain/.github/FUNDING.yml` and
  placeholder values until the USER gives them; the public MCP registry
  listing waits on a USER go-ahead. Slice S10.
- O13. Network base group B11 (Q-S1-13). RULED 2026-12-06 (USER): (b) a
  native HTTP client backed by a TLS library built by TinyCC. Slice S5
  (see O20).
- O14. Host form of each confirmed base type B1 to B11 (core type in C vs
  domain family). RULED for all groups B1 to B11:
  - S4 (B1 to B5, B10; 2026-12-07, USER Q-S4-1 (a), Q-S4-8, Q-S4-20 (a)):
    opaque C-core carriers (`Bool`, `Int`, `Nat`, `Bytes`, `Text`, `List`,
    `Map`, `Option`, `Pattern`, `Found`, `Piece`, `Json`, `Sha256Digest`,
    `NonZero`) with total C operations hashed by name, plus small domain
    families in `domain/domain.lang` (`Result`, `Utf8Err`, `JsonErr`).
    `Found A` and `Piece A` live in the C core under Q-S4-20 (a) so Rule R1
    (`REFUSE_CELL`) stays unchanged.
  - S5 (B6 to B9, B11, `Script`, `Entry`; 2026-12-07 and 2026-12-08, USER
    Q-S5-1 to Q-S5-7, Q-S5-9 (a)): opaque C-core carriers (`FsPath`,
    `FsStat`, `CmdSpec`, `UtcTime`, `Instant`, `Duration`, `HttpReq`,
    `HttpResp`, `ExitCode`, `TrustAnchors`) with 52 new C ops (including
    `scriptBind` per Q-S5-9 (a)), plus domain families in
    `domain/domain.lang` (`FsErr`, `FsKind`, `StdioErr`, `ProcResult`,
    `HttpErr`, `TrustErr`, `Iso8601Err`, `Interrupt`, `Capped`,
    26-constructor `Script A` and `Entry`) with response decoders (section
    6.1).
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
- O17. TinyCC links `build/langc`, `build/langc-fault` and
  `build/probe/libtcc-probe` with the ELF archive `libtcc-tiny.a`.
  Both hosts use `build/probe/sqlite3.o` and
  `build/bearssl-run/libbearssl.a`. This supersedes the S6 host link,
  which used the Mach-O archive (`probe/CAPABILITY.md` section 11.1).
  Clang is used only for validation.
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
  native HTTP/HTTPS client (`docs/PLAN.md` Q-S5-1, from Q-S1-13 (b)). RULED
  2026-12-07 (USER Q-S5-1 (a)): BearSSL 0.6 portable C subset (255 `.c`, 15
  `.h`, `LICENSE.txt`, 0 source patches) vendored in `vendor/bearssl/` with
  SHA3-256 and SHA-256 pins in `PIN`, built by TinyCC and `cc` with 0
  warnings. `probe/tls-probe.c` passes in-memory and loopback handshakes
  plus 2 negative controls (`PROBE OK tls bearssl-0.6 ...`). Runtime object
  set `build/bearssl-run/libbearssl.a` compiles with `-DBR_USE_URANDOM=0
  -DBR_USE_UNIX_TIME=0` and makes 0 direct OS calls (verified via `nm`).
  TLS 1.2 max (no TLS 1.3), zero `malloc` (`RUN_TLS_BYTES = 40066`).
- O21. Signature and bounded cleanup fuel of the `SIGINT` and `SIGTERM`
  typed handler arm (`docs/PLAN.md` Q-S5-2, from Q-S1-7 (b)). RULED
  2026-12-07 (USER Q-S5-2 (a)): `Entry` carries
  `entryOnInterrupt : Interrupt -> Script ExitCode` (`Interrupt := sigInt |
  sigTerm`, replacing `Signal` per C1) and `entryCleanupFuel : Nat`
  ("cleanup fuel", C2). On a signal, the runner stops the body at the safe
  point and runs the handler under `min(entryCleanupFuel,
  RUN_CLEANUP_FUEL_MAX)` (`RUN_CLEANUP_FUEL_MAX = 256`), wall deadline
  `RUN_CLEANUP_WALL_MS = 5000` ms, and per-step evaluator grant
  `RUN_CLEANUP_EVAL_STEPS = 2000000`. Bound end or second signal exits
  `128 + sig` with `RUN_BOUND`; third signal calls `_exit(128 + sig)`;
  tempdirs are swept at exit (`RUN_SWEEP_WALL_MS = 2000` ms).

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
| S6 | Core to UB-free C99, libtcc in memory, `langc run` and `langc build`, Wasm writer removed; E-2 (DONE, committed at `b648347`) |
| S7 | Dual cocells (`Frame`, `StdinFrame`, `StdinEnd`, `Serve`), stdin streams, `langc mcp` (DONE, staged 2026-12-10) |
| S8 | `fmt`, `check --json`, `SKILL.md`, `AGENTS.md`, README table, `docs/TOKENS.md` |
| S9 | Fold reclamation, four ports, MCP source tools, measurements, installers and agent hooks |
| S10 | Discovery files, inactive funding plan, OpenAPI description, `langc serve` with local x402 quotes and preview, MCP registry draft |
| S11 | Measure agent traffic, payments and adoption |

S9 adds `check_json` and `fmt` as tools 10 and 11 in the MCP server.
Each takes one inline `source` string of at most 1 MiB. The first
returns the CLI `errand-check-v1` line as text. The second returns
canonical source text on success. The client compares the text with
its input. Neither tool accepts a path or writes a file. See
`docs/MCP.md` for errors and limits. See `docs/PORTS.md` for the
four ports, the two hook contracts and the limits of the comparisons.

Status 2026-12-10 (S7): S7 is complete (staged, pending commit). The USER
ruled Q-S7-0 to Q-S7-12 (all (a); `docs/PLAN.md` section 1). S7 adds the
`Frame`, `StdinFrame`, `StdinEnd` and `Serve` domain families, `Serve`
support in `check`, `run`, `build` and `--db PATH run|build`, per-step arena
and world reclaim with state deep copy (`src/run/state_copy.c`,
`RT_ABI_VERSION 4u` in S7 and `5u` since S9 U3, `RUN_STATE` exit 125), and the `langc [--db PATH] mcp`
JSON-RPC 2.0 server (`src/mcp_proto.c`, `src/mcp.c`, `docs/MCP.md`).
Verification: 26 of 26 U8 mutants killed (0 survivors), flat RSS across
100 / 1,000 / 10,000 lines (`serveLongRss`), 200-step MCP session under
`ulimit -n 32`, and the U8 timed full gate (`make -j 2 check` outside the
sandbox) exits 0 with 0 failures and 0 warnings in 521.2 s at a 663.8 MB
peak (252 check refusals, 55 arm-table rows with 14 codes, 153 run vectors,
152 both-engine rows, 151 built exes, 151/151 C99 UB scans, 151/151 UBSan
exes, 32/32 DB run/build checks, 27/27 serve checks, 256/256 `mcptool`
checks, 42/42 `mcp` checks, 4 `PROBE OK`, 3 regression suites passed).

Status 2026-12-10 (S6): S6 is complete (staged, pending commit). The USER
ruled Q-S6-0 to Q-S6-20 (all (a); `docs/PLAN.md` section 1). S6 removes the
Wasm writer (14 paths) and adds the C99 writer `src/c99.c`, the Value-model
writer `src/front/gen_lower.c`, the libtcc engine `src/native.c`, the
runtime archives `build/rt/librt.a` and `build/rt/librt-fault.a`
(`RT_ABI_VERSION 3u`), the CLI forms of section 7 and the UB scanner
`test/ubtool.c`. `langc run` uses the native engine by default (Q-S6-7
(a)). Open items: `test/ubtool.c` named function pointer declarators (U5
r3b gap), the `REP_CS` multi-entry check, Q-S4-21 to Q-S4-23 and R-U8-15.
Verification: 24 of 24 U8 mutants killed (0 survivors), and the U8 timed
full gate (`make check` outside the sandbox) exits 0 with 0 failures and 0
warnings in 440.8 s at a 663.8 MB peak (34 examples, 32 parse refusals, 240
check refusals, 14 kit-only refusals, 110 evals, 19 B-group files / 290
vectors / 12 ABI checks, 449 native evals with 403 parity rows, 46 kan rows
and 0 mismatches, 375 native modules with 0 UB violations and 0 UBSan
reports, 22 UB bad rows, 41 UB modules, 2114 differential cases with 0
mismatches, 37 DB rows, 54 arm-table rows, 141 run vectors, 140
both-engine rows with 0 mismatches, 139 built executables with 0
mismatches, 139/139 C99 UB scans, 139/139 UBSan executables with 0 reports,
28/28 DB run/build checks, 4 `PROBE OK`, 3 regression suites passed).

Status 2026-12-08 (S5): S5 is complete (staged, pending commit). The USER
ruled Q-S5-0 to Q-S5-11 (all (a); `docs/PLAN.md` section 1), closing O14
for B6 to B9 and B11, O20 and O21, and resolving doc contradictions C1 to
C6 (`Interrupt` replacing `Signal`, "cleanup fuel", E-9 byte caps scope,
`readStdin` in S5 vs `StdinStream` in S7, `Result`/`Script` own monad
names, `procRun`/`procPipe` for B7). S5 vendors BearSSL 0.6 (255 portable
C files, 0 warnings on `tcc` and `cc`, 0 source patches, 0 OS calls in
`build/bearssl-run/libbearssl.a` verified via `nm`), adds 10 C-core
carriers, 52 C-core ops (including `OP_SCRIPT_BIND` per Q-S5-9 (a)), 11
domain families (including 26-constructor `Script A` and `Entry`), 17
decode defs, the `langc run` evaluator runner (`src/run/`, 34-call OS shim
table, `build/langc-fault` with `-DERRAND_FAULT_SHIM=1`, `sh_mmap` peak
reservation with `RUN_FIXED_BYTES = 2182820994`, world ledger, `SIGINT` and
`SIGTERM` handler dispatch, tempdir sweep), and loopback HTTP/TLS fixture
`build/test/http-fixture`. Recorded U8 choices R-U8-1 to R-U8-15 are built
as (a), with R-U8-15 (fixture route `/redirect`) awaiting USER
confirmation; S4 open items (`REP_CS` multi-entry check and working answers
Q-S4-21 (a), Q-S4-22 (a), Q-S4-23 (a)) stay open. Verification: 7 of 7
arm-table red controls OK, 37 of 37 S5 mutants killed (0 survivors, 0
buildfail, 0 miss), U10 scratch red control OK, and the timed full gate
(`make check` outside the sandbox) exits 0 with 0 failures and 0 warnings
(34 examples, 32 parse refusals, 240 check refusals, 14 kit-only refusals,
1 time hint, 110 evals, 19 B-group files / 290 vectors / 12 ABI checks,
34 IR lowerings, 48 IR refusals, 4 no-trap modules with 9 bad rows, 37
valid Wasm modules, 2114 differential cases with 0 mismatches, 4 `PROBE OK`,
37 DB rows checked, 54 arm-table rows checked covering 36 arms + 5
`capOver` + 13 runner codes, 141 run vectors across 15 files with 4 peak
RSS checks, 3 regression suites passed, 0 dash hits, peak RSS below 4 GB).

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
