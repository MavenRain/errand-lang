# Host capability probe: tcc-wasm

Date: 2026-12-06. Host tree: `/Users/oobi/Documents/errand-lang` at e207023
(tree 0e35dadb), read only; the S1 edit to `docs/PLAN.md`, the S1 probe
sources and `vendor/sqlite/` were not committed. Driver: `build/langc`
(built 2026-12-06; `make -q build/langc` gave 0). Other work loaded the
machine (load average 23.28 at the start, 21.05 at the end), so each wall
time is an upper bound.

Status 2026-12-07 (S3 complete): S3 added the SQLite codebase database
(`src/db/`, `add`, `export`, `rename` and 8 `query` forms; `db_open` sets
and verifies `PRAGMA foreign_keys = ON`, resolving O16), linked
`probe/hash-probe.c` to `src/db/fr.c` and `src/db/poseidon2.c`, and added
26 DB gate rows (`make check` 0 failures, 16/16 mutants killed). The three
S1 capability probes of section 11 continue to print `PROBE OK`.

Status 2026-12-06 (S2 complete): this file records the S1 probe of the
seed host before slice S2. Its tables and measurements are the S1 baseline
and stay as measured. S2 changed the host (`SPEC.md` section 3): the kernel
is the Cubical TT port and `Path` replaces `Eq`; `natAdd` and `natMul` take
no-trap evidence, and no accepted program gives `trap`; `EVAL_FUEL` and
`EVAL_DEPTH` are host tool limits of `langc eval` (RULED Q-S2-2). The three
S1 capability probes of section 11 print `PROBE OK` in the S2 gate.

To run the host probe again: `zsh -f /Users/oobi/Documents/errand-lang-work/s1/probe/probe.sh`
(outside the repo; the log is `probe.log` next to it, cited below as `Ln`).
The script is the notary-lang S1 probe with the paths changed, because the
two languages have the same kit pin. Each step runs under `probe/guard.py
--rss-mb 4096 --timeout 120`, which stops a command above 4096 MB resident
memory or above 120 s. The probe writes only below
`errand-lang-work/s1/probe`. The host probe used at most 599.0 MB (the
`eval-fuel` step); without that step, at most 41.9 MB (`run1000`).

`PIN` lines 1 and 3 to 5 give the host tools: tcc 0.9.28rc 2026-09-04
mob@0fb54300, node v23.10.0, wasm-validate and wasm-objdump 1.0.39 (L11-14).
The three slice S1 capability probes (`probe/libtcc-probe.c`,
`probe/sqlite-probe.c`, `probe/hash-probe.c`; `make probes`) are separate
programs recorded in section 11.

## Questions

Each host must answer these questions. Each answer is one numbered section
below. An answer sets the status of a former in `formers/tcc-wasm.md`.

| Question | Section | Formers |
|---|---|---|
| Which commands check a file, print a normal form, build and run? | 1 | all |
| Does the host take several files, or must the driver join them? | 2 | all |
| Which recursion does the host accept, and how does it refuse the rest? | 3 | F6, F7 |
| Which `Nat` primitives exist? Does `Nat` have an eliminator? | 4 | F6, F7 |
| How does a result leave the host? | 5 | target |
| What do check and build cost (time and resident memory) at N = 100 and N = 1000? | 6 | all |
| Can a family take a parameter? Can a constructor of such a family appear in a term? | 7 | F4, F12, F15 |
| Can a program project a Sigma? Does the kernel accept Sigma eta? | 8 | F11 |
| How does a program use equality: transport, cong, an index type? | 9 | F12, F13 |
| How does the host report an axiom? | 10 | R2 |

## 1. Commands

| Step | Command | Result |
|---|---|---|
| Check | `build/langc check FILE` | `ok` and exit 0 (L26; each of the 10 examples, L30-66); a refusal is exit 1 and `langc: CODE: ...` |
| Print normal form | `build/langc eval FILE NAME [ARGS]` | the value, exit 0 (`square 7` gives 49, L70); a missing argument is `EVAL_ARGS`, exit 2 (L79) |
| Build | `build/langc build FILE -o OUT [--runtime]` | a Wasm module, exit 0 (1366 bytes for `examples/entries.lang`, L95, L411); `--runtime` gives the same bytes (L107-110) |
| Run | `node test/run-wasm.mjs WASM NAME ARGS` | the result of the export (`square 7` gives 49, L113) |

- `build/langc ir FILE` prints the lowered functions (L83). `build/langc
  abi FILE` prints one entry name on each line (L89).
- No arguments: `USAGE`, exit 2; the usage lists only `check`, `eval`,
  `ir`, `abi` and `build` (L17-24). It has no `add`, `export`, `rename`,
  `query`, `run`, `fmt`, `mcp` or `serve` verb.
- Not in this host (each `USAGE`, exit 2): `check --json` (L140), `--kit`
  (L149), `explain` (L158), `sim` (L167).

## 2. Several files

No. Two files give `USAGE` `too many arguments` (L176). `import domain`
gives `PARSE_EXPECT` (L185). The domain names need no import (`def c :
Color := red` checks, L193). A driver must join the parts into one file.

## 3. Recursion and totality

Only `fold` and `unfold` recurse. A plain check refuses the rest with
`REFUSE_REC` (kit rule R3): `def rec` (L197), a use of the definition
itself (L201) and a use of a later definition (L205). `fold` over `Nat`
works (L251). The evaluator stops at 20000000 steps (`EVAL_FUEL`, exit 1,
L209, 0.877 s, 599.0 MB) and at a depth of 2000 (`EVAL_DEPTH`, exit 1,
L402).

## 4. Nat

`Nat` is a core type: u64. The primitives are `natAdd`, `natSub`,
`natMul` (`Nat -> Nat -> Nat`), `natEq` and `natLe` (`-> Flag`).

- `natSub 4 9` gives 0 (L213). The literal 2^64 - 1 evaluates (L217); 2^64
  is `LEX_NAT_RANGE` (L267).
- `natAdd` and `natMul` trap on u64 overflow: `eval` prints `trap` on
  stdout, `langc: EVAL_OVERFLOW: NAME: ...` on stderr, and exits 0
  (L225, L238). `def sum : Option Nat := natAdd 2 3` is `TYPE_MISMATCH`
  (L230). The edge 4294967295 * 4294967297 = 2^64 - 1 does not trap
  (L243).
- Traps are lazy: `flagIf flagYes 1 (natAdd max 1)` gives 1 (L247).
- The eliminator is `fold` (L251). `natDiv`, `natMod` and `natRec` are
  `NAME_UNKNOWN` (L255-263).
- On Wasm an overflow also traps (`addPrice` at the maximum, L117;
  `pick 2 4 9`, L125).

## 5. How a result leaves the host

As printed text (`eval`, `ir`, `abi`) or as one Wasm module (`build -o`).
`wasm-validate` accepts the module (L98) and node runs it through
`test/run-wasm.mjs` (L113-125). There is no JSON output, no database
output and no native in-memory runner.

## 6. Cost

The input is a chain of `def dI : Nat := natAdd dJ 1`. Each cell is the wall
time and the peak resident memory.

| Step | N = 100 | N = 1000 |
|---|---|---|
| Check | 0.030 s, 2.2 MB (L374) | 0.027 s, 5.5 MB (L392) |
| Build | 0.027 s, 2.5 MB (L378) | 0.076 s, 6.9 MB (L396) |
| Run | eval 0.027 s, 2.2 MB, 100 (L384); node 0.053 s, 41.1 MB, 100 (L388) | eval `EVAL_DEPTH`, 0.027 s, 7.0 MB (L402); node 0.068 s, 41.9 MB, 1000 (L406) |

The chain definitions are `Nat` entries, so each is exported: the module
grows from 1366 bytes (L411) to 3820 bytes (L414) to 28994 bytes (L415).
A command takes at least about 0.022 s under `probe/guard.py`.

## 7. Parametric families

A program cannot declare a family (`REFUSE_DATA`, L271, L275). The domain
file can. The shipped domain has one index, `family Lot (size : Nat)`:
`eval lot` gives `makeLot 3 250` (L279), `makeLot 250` is `TYPE_ARITY`
(L283), `Lot 4 := makeLot 3 250` is `TYPE_MISMATCH` (L287), and `(n : Nat)
-> (l : Lot n) -> Nat` checks (L291). No shipped family takes a type
parameter (`Wrap` is `NAME_UNKNOWN`, L295). A kit copy with `family Wrap
(A : Type 0) := wrap (unwrap : A)` builds, `wrap Nat 3` checks and
evaluates, and `wrap 3` is `TYPE_ARITY` (L299-317): the constructor takes
the type first.

## 8. Sigma projection and eta

`witness` and `payload` of a `pack` check (L329); `eval` of the witness
gives 1200 (L333). `.1` and the pattern `(n, p)` are `LEX_CHAR` (L337,
L341). The kernel identifies `pack (witness s) (payload s)` with `s` by
`refl` (L345).

## 9. Equality

`Eq`, `refl`, `symm`, `trans`, `transport` and `cong` are core names.
`examples/equality.lang` checks (L38). `refl` at `Eq Flag`, `Eq Color` and
`Eq Item` checks (L353): one `Eq` serves each index type. `Path` is
`NAME_UNKNOWN` (L357).

## 10. Axiom detection

No command lists the axioms. A program cannot declare one:
`test/check/axiom.lang` is `REFUSE_AXIOM` `magic: an axiom has no proof
(rule R2)`, exit 1 (L361). A file with no axiom gives `ok` (L189).

## 11. Slice S1 probes (libtcc, SQLite and Poseidon2)

### 11.1 libtcc in-memory probe (`probe/libtcc-probe.c`, `make probe-libtcc`)

Goal: link `~/.local/lib/libtcc.a`, compile a C string in memory, bind a
host callback via `tcc_add_symbol`, relocate, call the entry and verify
both the result (`42`) and refusal of invalid C text.

Probe-forced linker finding on AArch64 Darwin:

- `~/.local/lib/libtcc.a` (550576 bytes) contains `Mach-O 64-bit object
  arm64` members (`libtcc.o` and 10 other objects).
- `tcc -c` on AArch64 Darwin writes `ELF 64-bit LSB relocatable, ARM
  aarch64` objects.
- Direct TinyCC link failed:
  `tcc -std=c99 -Wall -Werror -I~/.local/include -DTCC_LIB_DIR='"~/.local/lib/tcc"' -o build/probe/libtcc-probe probe/libtcc-probe.c ~/.local/lib/libtcc.a`
  (and `-L~/.local/lib -ltcc`) exited 1 with `unresolved reference to
  '_tcc_add_symbol'` (and the other `_tcc_*` symbols).
- Mixed `tcc -c` plus `cc` link failed with `ld: unknown file type in
  'build/probe/libtcc-probe.o'`.
- Working build line (`Makefile`):
  `cc -std=c99 -Wall -Wextra -Werror -I"$HOME/.local/include" -DTCC_LIB_DIR='"'"$HOME/.local/lib/tcc"'"' -o build/probe/libtcc-probe probe/libtcc-probe.c "$HOME/.local/lib/libtcc.a"`
  (exit 0, 0 warnings).
- Run line: `build/probe/libtcc-probe` -> exit 0,
  `PROBE OK libtcc result 42 control refused`.
- Start time (10 standalone runs, including process start, in-memory C
  compile, host symbol bind, relocate, call and bad-C control): min 3.80 ms,
  median 4.39 ms, max 12.85 ms. Peak resident memory under `probe/guard.py`:
  2.5 MB.

### 11.2 SQLite amalgamation probe (`probe/sqlite-probe.c`, `make probe-sqlite`)

Same pin as notary-lang (`PIN`): SQLite 3.54.1 amalgamation in
`vendor/sqlite/`.

- Object build line:
  `tcc -DSQLITE_THREADSAFE=0 -DSQLITE_OMIT_LOAD_EXTENSION -DSQLITE_DQS=0 -DSQLITE_DEFAULT_MEMSTATUS=0 -DSQLITE_DISABLE_INTRINSIC -c -o build/probe/sqlite3.o vendor/sqlite/sqlite3.c`
  (exit 0, 0 warnings, 0.682 s, 14.0 MB peak under `probe/guard.py`,
  `sqlite3.o` 2135817 bytes). `-DSQLITE_DISABLE_INTRINSIC` is probe-forced
  on AArch64 Darwin because TinyCC cannot convert `unsigned long long` to
  `__uint128_t` (notary-lang S1 finding).
- Probe link line:
  `tcc -std=c99 -Wall -Werror -Ivendor/sqlite -o build/probe/sqlite-probe probe/sqlite-probe.c build/probe/sqlite3.o`
- Run line: `build/probe/sqlite-probe "$tmp/errand.db"` -> exit 0,
  `PROBE OK sqlite 3.54.1 tables 5 defs 1 foreign_keys 0` (4.8 MB peak
  under `probe/guard.py`). The probe verifies the 5 schema tables, one
  `BEGIN IMMEDIATE` transaction with a definition and its log entry. It
  reads the definition back and rejects 31-byte hashes and text values in
  `hash` and `type_hash`.
- Negative control: `build/probe/sqlite-probe "$tmp/missing/errand.db"` ->
  exit 1, `PROBE FAIL create-file 2`.

### 11.3 Poseidon2 hash probe (`probe/hash-probe.c`, `make probe-hash`, Q-S1-4 (c))

Implements Poseidon2 over the BN254 scalar field Fr (width 3, R_F 8, R_P 56,
S-box x^5, Grain LFSR round constants, rate-2 sponge), matching notary-lang.

- Build line:
  `tcc -std=c99 -Wall -Werror -o build/probe/hash-probe probe/hash-probe.c`
  (exit 0, 0 warnings).
- Run line: `build/probe/hash-probe` -> exit 0,
  `PROBE OK poseidon2-bn254 kat3 0bb61d24daca55eebcb1929a82650f328134334da98ea4f847f760054f4a3033 sponge 26a09208877fc01c`.
- Checks all 3 lanes of the HorizenLabs `permute(0, 1, 2)` reference vector,
  a non-collision control on `permute(0, 1, 3)`, modulus rejection in
  `fr_from_be32`, and sponge determinism and input sensitivity.
- Standalone time (5 runs): min 7.11 ms, median 7.63 ms, max 12.49 ms; peak
  resident memory under `probe/guard.py`: 1.5 MB.

## Consequences for M0

1. A program is one file, and the driver takes one path (section 2). From
   S3 the unit is the codebase database (`docs/PLAN.md` section 4);
   `langc add FILE` keeps the one-file input form.
2. `natAdd`, `natMul` and the lazy trap flags are trap sites (section 4).
   PLAN R1 removes them in S2 via the notary-lang S2 port (Q-S1-8 (a)).
3. The evaluator has a step limit (`EVAL_FUEL`, 20000000) and a depth limit
   (`EVAL_DEPTH`, 2000) (section 3). S2 carries the notary-lang reading of
   these host tool limits (`SPEC.md` O15).
4. The host has no `Path` (section 9). The Cubical TT kernel port of S2
   adds `Path` and extends cell families with strictly positive function
   fields for general W-types (Q-S1-3 (b), Q-S1-8 (a)).
5. A program cannot declare a family, and only the domain file can
   (section 7). Base types are core in C or domain families (`SPEC.md`
   O14).
6. `Nat` is u64 (section 4). Arbitrary-precision `Int` (Q-S1-5 (a)) and
   BN254 field elements (Q-S1-4 (c)) need multi-word representations in C.
7. The S1 seed had no `add`, `export`, `rename`, `query`, `run`, `fmt`,
   `mcp` or `serve` verb (section 1). S3 added `add`, `export`, `rename`
   and `query` (8 forms). Slices S6, S7, S8 and S10 add `run`, `fmt`,
   `mcp` and `serve`.
8. SQLite reports `foreign_keys 0` by default (section 11.2). Resolved in
   S3 (`SPEC.md` O16 RULED Q-S3-1): `db_open` in `src/db/db.c` runs
   `PRAGMA foreign_keys = ON` on every open and verifies it reads back 1
   (gate row (4) and mutant m4).
9. `libtcc.a` holds Mach-O arm64 objects and TinyCC cannot link it directly
   (section 11.1). When `build/langc` links `libtcc.a` in S6 for `langc run`,
   `$(CC)` links `build/langc` with `libtcc.a` and a `$(CC)`-compiled
   `sqlite3.o` (as notary-lang S5), while standalone tools stay on TinyCC
   (`SPEC.md` O17).
10. Q-S1-13 (b) admits a native HTTP/HTTPS client backed by a TLS library
    compiled by TinyCC. S5 must pin and probe that TLS library with TinyCC
    before implementing B11 (`docs/PLAN.md` Q-S5-1).
