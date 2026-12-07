# errand-lang plan

This file holds the rulings, the reading of the no-runtime-error rule for a
scripting language, the reading of the type-former rule, the codebase
database, the base signature, the run targets, the agent surface, the
adoption plan, the slices and the open questions. `design/DESIGN.md` is the
only source of the rulings. Each row that says "reading" is not ruled. S1
rules it.

## 1. Rulings

- R1 (no runtime error). "The compiler should not accept anything that can
  cause a runtime error, period." (DESIGN.md, section 1.)
- R2 (purpose). errand-lang replaces all of the Python and Bash scripting
  that claude, codex and antigravity agents did on this computer.
  (DESIGN.md, section 1.)
- R3 (host). TinyCC. PIN: tcc 0.9.28rc 2026-09-04 mob@0fb54300. Kit:
  lang-template `hosts/tcc-wasm` at 5265a2a.
- R4 (type formers). Only cell monads and their duals, as Cubical Type
  Theory represents them computationally. (DESIGN.md, section 1.)
- R5 (base types). Only the minimum that replaces Python and Bash as the
  scripting language of those agents. (DESIGN.md, section 1.)
- R6 (codebase database). A codebase is a database of typed, resolved,
  checked definitions in one portable file (like Turso). The key of a
  definition is the hash of its syntax tree, with each reference replaced
  by the hash of its target and each inferred type resolved and stored.
  Names are metadata: a namespace maps names to hashes. The definition at a
  hash never changes. A rename repoints one name in constant time. The
  definitions are errand-lang definitions; TypeScript is not part of the
  toolchain (Q-S1-1 (a)).
- R7 (text is input). The implementer writes text, as in Unison scratch
  files. The compiler parses and checks the text once. When the text
  passes, its definitions go into the database. (DESIGN.md, section 1.)
- R8 (transactions). A change adds a new definition and repoints its name.
  Same type: the dependents are rehashed without a new type check, and the
  affected tests, contracts and proofs must pass before the commit. New
  type (an inferred return type that shifts too): the commit waits until
  each affected dependent is updated and checked. No reader sees a state
  between two commits. A failed transaction names the exact definition,
  contract or type constraint at fault. Agents query callers, types,
  dependents and definitions with a matching signature, and do not read
  files again. (DESIGN.md, section 2.)
- A1 (agent criteria). The items of DESIGN.md section 3 are deliverables.
  Sections 7 and 8 place each one.
- T1. The name is errand-lang (my choice; the USER can rename it before the
  repo goes public).
- T2 (database engine). The SQLite amalgamation, built by TinyCC, as in
  notary-lang T4 (Q-S1-8 (a)). Turso reads the SQLite file format. The
  Turso engine is Rust, so the TinyCC host cannot build it.
- T3 (run targets). Native through libtcc in memory (`langc run`) and one
  executable file through tcc (`langc build`). The kit evaluator is the
  reference for the differential grid, and S6 removes the kit Wasm writer
  (Q-S1-9 (a)).

The S1 rulings (USER 2026-12-06; the labels are verbatim in
`errand-lang-work/USER-ASK.md` sections 4 and 5):

- Q-S1-1. (a): the database holds errand-lang definitions. TypeScript is
  not part of the toolchain.
- Q-S1-2. "(Recommended) (a) Keep the section 9 slice order (S1 through S11
  as listed)". (a): the slices run in the order of section 9.
- Q-S1-3. "(b) Admit function fields into the family for user families too
  (general W-types)". (b): cell families admit strictly positive function
  fields for both `Script` and user families (general W-types). Q-S2-1
  fixes the strict-positivity check in S2.
- Q-S1-4. "(c) Poseidon2 over BN254, as notary-lang". (c): the definition
  hash is Poseidon2 over the BN254 scalar field Fr, the same instance as
  notary-lang (width 3, R_F 8, R_P 56, S-box x^5, Grain LFSR constants,
  rate-2 sponge with version element 1, byte count and 31-byte big-endian
  chunks).
- Q-S1-5. "(Recommended) (a) Arbitrary precision". (a): `Int` has
  arbitrary precision, so integer arithmetic does not overflow.
- Q-S1-6. "(Recommended) (a) A cap in each call that the world sizes, a
  static peak bound for each entry, and a reservation before the first
  effect". (a): each world-sized call takes a byte cap, the checker
  computes a static peak bound for each entry, and the runner reserves it
  before the first effect.
- Q-S1-7. "(b) Each script declares a handler for SIGINT and SIGTERM as a
  typed arm". (b): `SIGINT` and `SIGTERM` are inside the script contract as
  typed handler arms. Q-S5-2 fixes the arm signature and bounded cleanup
  budget in S5.
- Q-S1-8. "(Recommended) (a) The notary-lang S2 kernel and checker and the
  S3 database at notary-lang HEAD". (a): S2 ports the notary-lang Cubical
  TT kernel and R1 checker, and S3 ports the notary-lang codebase database,
  from notary-lang HEAD.
- Q-S1-9. "(Recommended) (a) libtcc in memory and a tcc executable, the
  evaluator as oracle, the Wasm writer removed in S6". (a): the run targets
  are libtcc in memory (`langc run`) and a native executable (`langc build`),
  the evaluator is the differential oracle, and S6 removes the kit Wasm
  writer.
- Q-S1-10. "(Recommended) (a) Scripts that agents wrote: the *-work
  directories, runners, hooks, skills, ~/.codex, ~/.gemini; vendored and
  cloned third-party code out". (a): the S1 corpus survey counts only
  agent-authored Python and Bash scripts under those roots, with vendored
  and cloned third-party code removed (`docs/CORPUS.md`).
- Q-S1-11. (b), go-ahead given: Claude installs the adoption pieces in S9
  (the skill, the claude, codex and antigravity rules, and the suggestion
  hook) with no USER step, after `langc run` works (S6) and the top corpus
  scripts are ported.
- Q-S1-12. "(Recommended) (a) The account-wide MavenRain/.github/FUNDING.yml
  and placeholder values until the USER gives them; the registry listing
  waits on a USER go-ahead". (a): S10 uses the account-wide `FUNDING.yml`
  and placeholder payment values until the USER supplies them; the public
  MCP registry listing waits on a USER go-ahead.
- Q-S1-13. "(b) A native HTTP client (a TLS library built by tcc)". (b):
  group B11 admits a native HTTP/HTTPS client backed by a TLS library that
  TinyCC compiles. Q-S5-1 pins the TLS library and probes its tcc build
  before S5 implements B11.

The S2 rulings (USER 2026-12-06; the labels are verbatim in
`errand-lang-work/USER-ASK.md` section 6):

- Q-S2-1 (R4, from Q-S1-3 (b)). "Strict W form". A field of a family `F`
  can be `(b1 : B1) -> ... -> (bn : Bn) -> F params idx`. No block family
  occurs in a `Bi`, and a `Bi` can name the parameters and the earlier
  fields. The induction hypothesis is
  `(b1 : B1) -> ... -> P idx (f b1 .. bn)`. Each other occurrence gives
  `REFUSE_CELL` with a hint: `F` in a domain, `F` under `List`, `Option` or
  `Prod`, `F` at other parameters, a path over a function field. The Wasm
  lowering gives `REFUSE_RUNTIME_CLOSURE` until S6. "Finitary" means finite
  constructors and fields; the branching through `B` can be infinite.
- Q-S2-2 (R1). "Host tool limit". `EVAL_FUEL` (20000000) and `EVAL_DEPTH`
  (2000) are host tool limits of `langc eval`. R1 applies to the checked
  program and its targets.
- Q-S2-3 (R4). "Path replaces Eq". The kernel has `Path` and no `Eq`.
- Q-S2-4 (Q-S1-8 (a)). "1bcab14 + 3 S4 fixes". S2 ports the whole
  notary-lang `1bcab14` diff and the kernel parts of three later
  notary-lang fixes (`transp` on an indexed type line that is not constant;
  `first` and `second` on a `pair` with an expected type; `either` and
  `option` on a scrutinee with no inferable type). The later base-signature
  changes of notary-lang stay out. The 3 S1 probes stay.

The S3 rulings (USER 2026-12-06; verbatim in `errand-lang-work/USER-ASK.md`
section 7):

- Q-S3-1 (Q-S1-8 (a), O16). "(a) Port e852583 + 4 S4 kernel fixes + O16".
  S3 ports the notary-lang `e852583` codebase database and four S4 kernel
  database fixes from `68a7ae7` (NULL guard in `tree.c`, type readiness and
  typed-term printing in `export.c`, S2 kernel ops in `EX_PLAIN_OK`,
  `type-order.lang`), sets and verifies `PRAGMA foreign_keys = ON` on each
  database open, and links `probe/hash-probe.c` to `src/db/fr.c` and
  `src/db/poseidon2.c`. No notary-lang S4/S7 base-signature hunks enter.
- Q-S3-2 (Q-S2-1). "(a) Tree family on elim, foldNat/foldList, non-mutual
  EX_OP_FOLD". `src/db/tree.c` encodes the family name on `TREE_OP_ELIM` and
  uses distinct names `foldNat` and `foldList` (the `base.lang` hash pin
  stays unchanged). `src/db/export.c` prints non-mutual `EX_OP_FOLD` and
  opens the database read-only.
- Q-S3-3 (R8). "(a) callers, type (name or hash), find-by-signature with
  aliases". `query callers` returns 1-hop named callers and `query type`
  returns the surface type and hashes; both accept a name or a 64-hex hash.
  `query find-by-signature` resolves database `Type` aliases, honors `--kit`
  and queries `defs` through the `defs_type` index.
- Q-S3-4 (R6, R8). "(a) 6-field JSON faults and O(1) rename". All database
  faults (including `add` parse and check failures) print one 6-field JSON
  line (`fault`, `hash`, `name`, `kind`, `constraint`, `hint`). `rename`
  validates the new name in constant time via synthetic
  `def <NEW> : Unit := unit` without reading the database.
- U5 close rulings (USER 2026-12-07): tighten `rename_name_plain` from
  `n <= RENAME_NAME_MAX` to `n < RENAME_NAME_MAX` so the limit matches 255
  bytes and pin 255 accepted / 256 refused in gate Row (24); keep the fixed
  `STORE_TEXT_BYTES = 200` fault buffers (199-byte text cap) and document
  it; keep `rename_only_def` as a defense-in-depth second guard with no
  extra gate row.

## 2. The reading of R1 for a scripting language

A script touches the world, and the world fails. R1 does not forbid that.
R1 forbids a program that the compiler accepts and that then stops with an
error. So each failure of the world is a typed value, and the checker
refuses a program that does not handle each arm (ruled in S1):

| # | Runtime error class | Removal |
|---|---|---|
| E-1 | The ten trap sites of the kit (T-1 to T-10 of bylaw-lang and notary-lang `docs/PLAN.md` section 2) | The notary-lang S2 removal, ported (Q-S1-8 (a)). Done in S2: the T-1 to T-10 table below |
| E-2 | Undefined behavior in the emitted C (signed overflow, shifts out of range, aliasing) | Fixed-width unsigned types only; each shift count is a literal or masked; a UB scan of the emitted C is a gate row |
| E-3 | Integer overflow, division by zero | `Int` has arbitrary precision (Q-S1-5 (a)). Division takes a `NonZero` divisor, or the program handles the `Option` result |
| E-4 | Index out of range, key not found, head of an empty list | Each lookup is total and gives `Option`. There is no partial `head`, `tail` or index |
| E-5 | Decode failure (UTF-8, JSON, number text, a regex built at run time) | Each decode gives a sum. A regex literal compiles at check time. A regex from run-time text gives a sum |
| E-6 | File system faults (missing, permission, not a directory, disk full, a race with another process) | Each file command gives a sum with one arm for each fault. The checker refuses a match that does not handle each arm |
| E-7 | Process faults (spawn failure, nonzero exit, signal, time-out, output too large) | `run` takes an argument vector (no shell text, so no quoting errors and no injection), a time-out and output caps. It gives a sum: `Exited`, `Signaled`, `SpawnFailed`, `TimedOut`, `Over` |
| E-8 | Divergence | Recursion is structural only. Each loop is a fold over finite data or over a `Nat` fuel. A poll loop has a fuel and a deadline. The regex engine is linear in time (a Pike VM, no backtracking), so each match ends. A server is a cocell (section 3): each step ends |
| E-9 | Out of memory, stack overflow | Each input whose size the world sets (a file read, process output, stdin, a request body) has a byte cap in the call and an `Over` arm. The checker computes a peak bound for each entry, and the runner reserves it before the first effect (Q-S1-6 (a)). Folds compile to loops, so the stack depth is static |
| E-10 | Faults from outside the process (`SIGINT`, `SIGTERM`, `SIGKILL`, power loss, a full machine) | Each script declares a handler for `SIGINT` and `SIGTERM` as a typed arm (Q-S1-7 (b)); the runner installs signal handlers and dispatches those signals to that arm (Q-S5-2). `SIGKILL`, power loss and a full machine stay outside R1. The runner masks `SIGPIPE`, so a write to a closed pipe gives the `Closed` arm |
| E-11 | Database faults (busy, full, corrupt) | Each database call gives a sum (`Ok`, `Busy`, `Full`, `Corrupt`), as notary-lang E-3 |
| E-12 | Missing environment variable, text that is not UTF-8 in arguments or the environment | `env` gives `Option`. Arguments and environment values are `Bytes`, with a decode sum to `Text` |

S2 removed the ten kit trap sites of E-1 (Q-S2-4). Each old trap test now
refuses or gives a typed result. The table gives the guard for each site
and the mutants of the S2 mutation run that verify the guard. The run had
41 mutants: 40 KILLED and 1 EQUIVALENT (U4-a2, with a proof). The mutant
IDs are those of `errand-lang-work/s2/u4-results.md`.

| Site | Trap in the seed | Removal in S2 | Guard | Mutants |
|---|---|---|---|---|
| T-1 | `natAdd`, `natMul` u64 overflow | `AddFits` and `MulFits` evidence; a `NonZero` divisor for `natDiv` and `natMod` | Checker: `REFUSE_TRAP` with a hint (`rule_fits`), `REFUSE_PARTIAL`. Evaluator: `fits_of`, `nat_fits`. Lowering: `add_fits_of`, `mul_fits_of` | M1, M2, M3, M9 (checker); M4, M5, U4-a, U4-b, U4-c (evaluator); M6, U4-c2, U4-d, U4-d2 (lowering); U4-a2 EQUIVALENT |
| T-2 | Lazy trap flags in values | The IR has no flag words. `test/ir/lazy.lang` gives `REFUSE_LOWER` (no static heap bound) | Lowering; gate rows `ir refusals` | No dedicated mutant; the gate rows are the check |
| T-3 | `IR_STMT_TRAP` to `unreachable` | The IR has no `IR_STMT_TRAP` | `test/notraptool.c` opcode scan; `notrap bad unreachable` row | M8a |
| T-4 | Failed `memory.grow` to `unreachable` | Fixed memory, no `memory.grow` | `test/notraptool.c`; `notrap bad memory-grow` row | M8b |
| T-5 | `Flag` argument above 1 | Total decode; the typed result `Refused` | `flag_check` in `src/wasm.c`; gate row `pick 2 4 9` gives `Refused` | M7 |
| T-6 | `br_table` tag out of range | The same total decode | `src/wasm.c`; differential grid | No dedicated mutant; the differential grid (2114 cases, 0 mismatches) is the check |
| T-7 | Filler `unreachable` | Typed blocks | `test/notraptool.c`; `notrap bad unreachable` row | M8a |
| T-8 | `i64.div_u` in the `natMul` test | The writer makes each divisor nonzero (`b \| (b == 0)`) | `divisor` in `src/wasm.c`; `test/notraptool.c` (`notrap bad div-no-guard` and `rem-no-guard` rows) | No dedicated mutant; the U4-a2 proof and its two-build probe (14 of 14 Wasm cases equal) use this guard |
| T-9 | Engine stack depth | Static call depth bound 2 | `test/notraptool.c` refuses each other `call` | M10 |
| T-10 | `langc eval` prints `trap` | No `trap` result: a check refusal or a typed result | `test/eval/expect.txt`, `test/run-wasm.mjs` | No dedicated mutant; the `evals` gate rows are the check |

The other mutants of the run verify the structural recursion refusal
`REFUSE_REC` (M11), the three ported kernel fixes of Q-S2-4 (S4-1, S4-2a,
S4-2b, S4-3, S4-4a, S4-4b) and the strict W-type rule of Q-S2-1 (W-1,
W-2a, W-2b, W-3a, W-3b, W-3c, W-4a, W-4b, W-5, W-6a, W-6b, W-6c, W-7,
W-7a, W-7b, W-7c).

## 3. The reading of R4: scripts are a cell monad, servers are its dual

Data. The cell reading of restrict-lang and notary-lang carries over,
extended by Q-S1-3 (b) to general W-types: a `family` with a type parameter
may contain closed base data, the family at its own parameters, a path in
it, or a strictly positive function field `B -> F` whose domain `B` does
not refer to `F` (Q-S2-1 fixes the exact check; else `REFUSE_CELL`).
Finitary signatures only, as notary-lang Q-S1-3. `List`, `Option`, `Result`,
`Map` and `Json` are cells.

Effects. A script of type `Script A` is the free monad over the command
signature (section 5): a cell monad. Each command has a finite argument
record and a response type. The continuation field of a command node has
the type `Resp c -> Script A`, admitted under the general W-type rule of
Q-S1-3 (b). The runner reads the tree: it does the command, gets the typed
response and gives it to the continuation. The tree is inductive and each
continuation is total, so each script ends after a finite number of
commands.

Duals. A server is a cocell: the final coalgebra of
`Req -> Script (Resp, Server)`, a Mealy machine whose step is a finite
script. A line filter on stdin is a cofree stream. `langc mcp`, a watch
loop and the x402 endpoint are cocells. Corecursion must be guarded, so
each step ends (E-8). The program never diverges between two inputs.

Paths. The Cubical TT kernel gives paths, transport and Glue. Laws (for
example `fmt` is a fixed point, or a parser inverts a printer) are paths.
`langc check --json` counts the laws that it discharges.

## 4. The codebase database

Ruled in S1 (Q-S1-8 (a), Q-S1-4 (c)) and S3 (Q-S3-1 to Q-S3-4). S3 ported
the notary-lang `e852583` codebase database (`src/db/`, schema, `add`,
`export`, `rename`, `query`, `txlog`, the busy fault, the 8 notary-lang
mutants) plus four S4 kernel database fixes from `68a7ae7`. The file is one
SQLite database (`errand.db` by default, or `--db PATH`). `db_open` sets
and verifies `PRAGMA foreign_keys = ON` on each open (O16 RULED Q-S3-1).
`export` and `query` open the database read-only.

| Table | Rows |
|---|---|
| `defs` | `hash` (key), `kind` (term, type, test, contract, proof), the canonical binary Core tree, the resolved type hash |
| `refs` | `from_hash`, `to_hash`: one row for each reference |
| `names` | `namespace`, `name`, `hash`: the only mutable table except `checks` |
| `checks` | `hash`, `kind` (typed, test, contract, law), the verdict and the cost |
| `txlog` | one row for each commit: the verb, the names, the repointed names, the new hashes, the counts |

Changes from notary-lang (built and verified in S3):

- The hash function is Poseidon2 over the BN254 scalar field Fr (Q-S1-4
  (c)), the same instance as notary-lang (width 3, R_F 8, R_P 56, S-box
  x^5, Grain LFSR round constants, rate-2 sponge with version element 1,
  byte count and 31-byte big-endian chunks). `probe/hash-probe.c` links
  `src/db/fr.c` and `src/db/poseidon2.c` directly (Q-S3-1 (a)). The hash
  input is the canonical binary Core tree (node tags, de Bruijn indices,
  the 32-byte hash of each reference, no names, no comments; `TREE_OP_ELIM`
  encodes the family name and `foldNat` and `foldList` have distinct op
  names per Q-S3-2 (a)), then the 32-byte type hash. `export` prints
  non-mutual `EX_OP_FOLD` terms.
- R8 names `callers`, `type` and `find-by-signature`, so S3 added them to
  `langc query` alongside `name`, `hash`, `refs`, `dependents` and
  `history` (8 forms total, Q-S3-3 (a)). `callers` (1-hop named callers)
  and `type` (surface type and hashes) accept a name or a 64-hex hash.
  `find-by-signature` resolves database `Type` aliases, honors `--kit` and
  uses the `defs_type` index on the normalized type hash.
- Every refused database command (including parse and check failures on
  `add`) prints one 6-field JSON fault line on stdout: `fault`, `hash`,
  `name`, `kind` (`definition`, `contract`, `type constraint` or `db`),
  `constraint` and `hint` (Q-S3-4 (a)). Fixed fault text buffers
  (`STORE_TEXT_BYTES = 200`) keep at most 199 bytes of `name` or
  `constraint`.
- `langc rename OLD NEW` validates the new name in constant time without
  reading the database (`RENAME_NAME_MAX = 255` bytes; `rename_only_def`
  stays as a second guard; Q-S3-4 (a)).
- Verified by 26 DB gate rows in `test/gate.sh` and 16 mutants (8
  notary-lang replays and 8 new S3 mutants; 16/16 KILLED).

## 5. The base signature

R5 says "the minimum". S1 measured it (`docs/CORPUS.md`, Q-S1-10 (a)).
Across the four roots (`~/Documents`, `~/.claude`, `~/.codex`, `~/.gemini`),
an unrestricted `fd -H -I` finds 117,369 `.py` files and 44,066 `.sh` files
(161,435 total; the 2026-12-06 two-root baseline on `~/Documents` and
`~/.claude` was 91,894 `.py` and 42,773 `.sh`). Removing 147,329 excluded
files (vendored code, build/cache directories, 200 cloned third-party
repos, 65 duplicate worktrees, archives and tool internals) leaves 14,106
in-scope agent scripts: 5,832 `.py` files (5,830 parsed cleanly by Python 3
`ast.parse`) and 8,274 `.sh` files.

An operation goes into the base only when the corpus uses it and no
composition of other base operations replaces it. Zero third-party PyPI
packages appear in the top 30 Python modules (100% stdlib). `signal` (279
files) and `resource` (258 files) validate Q-S1-7 (b) and Q-S1-6 (a); no
other non-base module warrants adding a B-group under R5.

Confirmed groups (`docs/CORPUS.md` section 4):

| Group | Status | Contents | Corpus counts |
|---|---|---|---|
| B1 values | IN | `Bool`, `Int` (arbitrary precision, Q-S1-5 (a)), `Nat`, `Bytes`, `Text` (valid UTF-8 by construction), `Unit`, records, sums | Py: int 5,665/5,830 files, str 5,826, bool 3,621, bytes 970, UTF-8 1,657; Sh: integer test ops 13,945 |
| B2 collections | IN | `List`, `Map` (ordered by key), `Option`, `Result` (all cells) | Py: list 5,230 files, dict 3,277, set 836, None/Option 2,215, try/except 1,272 |
| B3 text | IN | length, total slice, split, join, trim, replace, find, prefix and suffix tests, lines, ASCII case, one interpolation form, `Int` to and from text | Py: text ops in 5,262 files (76,928 calls), f-strings 2,057 (18,629), slice 4,218; Sh: text pipelines 70,372 |
| B4 regex | IN | literal regex, linear-time match, find all, captures, replace | Py: `re` in 1,674 files (9,632 calls); Sh: `rg` 23,058 (4,907 files), `sed`/`sd` 1,997 |
| B5 JSON | IN | parse (a sum), canonical print, typed field access (`Option`) | Py: `json` in 1,687 files (4,419 calls); Sh: `jq` 77 (25 files) |
| B6 paths and files | IN | pure path join, parent, name and extension; read (with a cap), write, append, atomic replace, list, glob, stat, make directories, remove, copy, move, temporary directory | Py: `pathlib` 2,431, `os` 2,363, `shutil` 1,364, `tempfile` 645, 50,621 FS calls in 5,318 files; Sh: 19,683 FS cmds, 5,363 file tests |
| B7 processes | IN | `run` with argument vector, directory, environment, stdin, time-out and caps; a pipe of two commands is one command | Py: `subprocess` in 2,497 files (4,350 calls); Sh: 197,336 external cmds, 48,469 pipes, 73,990 `$(...)` |
| B8 environment | IN | arguments, `env`, current directory, exit code, stdout, stderr, stdin lines (a cocell), `SIGINT`/`SIGTERM` handler arm (Q-S1-7 (b)) | Py: `sys` 4,599 files, `os.environ` 696, `argparse` 557, `signal` 279; Sh: 101,003 redirects, 101,662 echo/printf/print, 7,394 exit |
| B9 time | IN | UTC now, monotonic clock, bounded sleep, ISO 8601 text | Py: `time` 732 files, `datetime` 149 (2,722 calls); Sh: `date` 1,828, `sleep` 238 |
| B10 hashing and encoding | IN | SHA-256 (script hashing, distinct from Poseidon2 DB def hashes per Q-S1-4 (c)), hex, base64 | Py: `hashlib` 1,840 files (`sha256` 2,353), `base64` 24; Sh: `shasum` 5,643 (1,571 files) |
| B11 network | CHANGED (IN) | Native HTTP/HTTPS client via a TLS library built by TinyCC (Q-S1-13 (b); library pin open in Q-S5-1). The HTTP server of the x402 endpoint is S10 | Py: `urllib` 15, `http` 3, `socket` 6 (38 calls in 22 files); Sh: `curl` 40 (19 files), `gh` 11 (5 files) |

## 6. Run targets and the runner

Ruled (Q-S1-9 (a)):

- `langc run FILE|NAME [ARGS]` checks the text (or loads the definition by
  name or hash), lowers Core to C, compiles the C in memory with libtcc,
  and runs the entry under the script runner of section 3. S6 measures the
  start time.
- `langc build NAME -o FILE` writes one executable file through tcc.
- The kit evaluator (`src/front/eval.c`) is the oracle. The gate runs each
  grid case on the evaluator and on the native code: 0 mismatches.
- The kit Wasm writer stays until S6, and S6 removes it (Q-S1-9 (a)).

## 7. The agent surface

| Item | Place |
|---|---|
| One canonical form for each operation, `langc fmt` | `src/fmt.c`; `fmt` is a fixed point on each example; the hash input comes from the same Core |
| `langc check --json` with fix hints and counts (parsed, typed, laws discharged) | `src/main.c`, `docs/CHECK-JSON.md` |
| Database queries (callers, types, dependents, signature match) | `langc query`, also as MCP tools |
| `SKILL.md` with 3 to 5 graded examples (name and description frontmatter) | `SKILL.md` |
| `langc mcp`, an MCP server in C built by TinyCC | `src/mcp.c` (stdio JSON-RPC, a cocell) |
| `AGENTS.md` and the README table of when to use the language | `AGENTS.md`, `README.md` (drafts in S0) |
| Token-count comparison against Python and Rust | `docs/TOKENS.md`: the same scripts from the corpus in errand-lang, Python and Rust, counted with one tokenizer |
| MCP registry entry, OpenAPI description, the price in the 402 response | `server.json`, `docs/openapi.yaml`, the x402 endpoint |
| Paid tools ($0.01 to $0.20 for each call): check a script for R1, port a Python or Bash script and check it, find a definition by signature in a shared codebase | x402 endpoint, `langc serve` (Q-S1-12) |
| `FUNDING.yml`, `funding.json`, `llms.txt`, `.well-known/ai-donate.json` | the repo root and `.github/` (Q-S1-12) |
| AgentFund milestones, human channels | USER accounts; the repo lists them |

## 8. Adoption: how agents come to prefer errand-lang

R2 is met only when agents use the language. The plan (S9):

1. Port the most used scripts of the corpus (S1 ranks them) and keep the
   old ones until the port passes a differential run on the same inputs.
2. `AGENTS.md` and `SKILL.md` in the repo. Claude installs a skill for
   `~/.claude/skills`, a rule for codex (`~/.codex`) and a rule for
   antigravity (`~/.gemini`) in S9 with no USER step (Q-S1-11 (b),
   go-ahead given 2026-12-06).
3. Claude installs an optional hook in S9 with no USER step that suggests
   errand-lang when an agent writes a new `.py` or `.sh` file (Q-S1-11
   (b), go-ahead given 2026-12-06).
4. Measure: new `.py` and `.sh` files against new errand-lang definitions
   (`txlog`) for each week.

## 9. Slices

| Slice | Deliverable | Gate row |
|---|---|---|
| S0 | Seed from lang-template `tcc-wasm`; DESIGN, PLAN, README and AGENTS drafts | `make check` exit 0 |
| S1 | Q-S1 rulings; the corpus survey (`docs/CORPUS.md`); the libtcc, SQLite and Poseidon2 probes; `SPEC.md` and `probe/CAPABILITY.md` filled | the probes run C in memory, open `errand.db` and verify the Poseidon2 reference vector |
| S2 | The Cubical TT kernel and R1 checker port from notary-lang; E-1 to E-4 | each old trap test refuses or gives a typed result |
| S3 | The codebase database port, the hash of Q-S1-4, `callers`, `type`, `find-by-signature` | export then add gives the same hashes; a rename is one row; the mutants turn rows red |
| S4 | Base groups B1 to B5 and B10 (check and eval) | the vectors of each group pass in eval |
| S5 | `Script` (the cell monad), the runner, B6 to B9 and B11, E-5 to E-10 | each fault arm is reached by a test; the peak bound holds; TinyCC builds the TLS library |
| S6 | Core to C, libtcc in memory, `langc run` and `langc build`; E-2 | UB scan; evaluator and native grid, 0 mismatches |
| S7 | The dual: cocells, stdin streams, `langc mcp` | MCP calls answer; each server step ends |
| S8 | `fmt`, `check --json`, `SKILL.md`, `AGENTS.md`, the README table, `docs/TOKENS.md` | `fmt` fixed point; the token table is reproducible |
| S9 | Adoption (section 8): ports of the top corpus scripts, the agent rules | each port agrees with its old script on the same inputs |
| S10 | Discovery and funding files, the OpenAPI description, `langc serve` with x402, the registry entry (the listing waits on the USER) | the 402 response carries the price; the files validate |
| S11 | Measure agent traffic, payments and adoption | the weekly counts are reproducible |

Status 2026-12-07: S0, S1, S2 and S3 are complete. S3 gate: `make check`
exit 0 with 0 failures (all S2 counts equal: 34 examples, 17 parse
refusals, 173 check refusals, 11 kit-only refusals, 110 evals, 34 IR
lowerings, 10 IR refusals, 37 valid Wasm modules, 2114 differential cases
with 0 mismatches; 3 S1 probes `PROBE OK`; `db rows: 26 checked`), and 16
mutants (16 KILLED, 0 survived). The next slice is S4.

## 10. Open questions for S1

All 13 S1 questions are RULED (2026-12-06, USER; details in section 1 and
verbatim labels in `errand-lang-work/USER-ASK.md` sections 4 and 5):

- Q-S1-1 (R6). RULED (a): errand-lang definitions; TypeScript is not part
  of the toolchain.
- Q-S1-2. RULED (a): keep the section 9 slice order (S1 through S11).
- Q-S1-3 (R4). RULED (b): admit function fields into the family for user
  families too (general W-types).
- Q-S1-4 (R6). RULED (c): Poseidon2 over BN254, as notary-lang.
- Q-S1-5 (E-3). RULED (a): arbitrary-precision `Int`.
- Q-S1-6 (E-9). RULED (a): a cap in each call that the world sizes, a
  static peak bound for each entry, and a reservation before the first
  effect.
- Q-S1-7 (E-10). RULED (b): each script declares a handler for `SIGINT`
  and `SIGTERM` as a typed arm.
- Q-S1-8. RULED (a): port the notary-lang S2 kernel and checker and the S3
  database at notary-lang HEAD.
- Q-S1-9 (T3). RULED (a): libtcc in memory and a tcc executable, the
  evaluator as oracle, the Wasm writer removed in S6.
- Q-S1-10 (R5). RULED (a): scripts that agents wrote (`*-work`, runners,
  hooks, skills, `~/.codex`, `~/.gemini`), vendored and cloned third-party
  code out.
- Q-S1-11. RULED (b): Claude installs the adoption pieces in S9 with no
  USER step (go-ahead given 2026-12-06).
- Q-S1-12 (A1). RULED (a): account-wide `MavenRain/.github/FUNDING.yml`
  and placeholder values until the USER gives them; registry listing waits
  on a USER go-ahead.
- Q-S1-13 (B11). RULED (b): a native HTTP client (a TLS library built by
  tcc).

All 4 S2 questions are RULED (2026-12-06, USER; details in section 1 and
verbatim labels in `errand-lang-work/USER-ASK.md` section 6):

- Q-S2-1 (R4, Q-S1-3 (b)). RULED: "Strict W form" for user W-type families
  with function fields.
- Q-S2-2 (R1). RULED: "Host tool limit" for `EVAL_FUEL` and `EVAL_DEPTH`.
- Q-S2-3 (R4). RULED: "Path replaces Eq".
- Q-S2-4 (Q-S1-8 (a)). RULED: "1bcab14 + 3 S4 fixes" for the port source.

All 4 S3 questions are RULED (2026-12-06, USER; details in section 1 and
verbatim labels in `errand-lang-work/USER-ASK.md` section 7):

- Q-S3-1 (Q-S1-8 (a), O16). RULED (a): port notary-lang `e852583` + 4 S4
  kernel fixes + `PRAGMA foreign_keys = ON` verified on open + link
  `probe/hash-probe.c` to `src/db/fr.c` and `src/db/poseidon2.c`.
- Q-S3-2 (Q-S2-1). RULED (a): encode family name on `TREE_OP_ELIM`, use
  distinct `foldNat` and `foldList` op names, and print non-mutual
  `EX_OP_FOLD`.
- Q-S3-3 (R8). RULED (a): `query callers` (1-hop) and `query type` accept
  a name or 64-hex hash; `query find-by-signature` resolves DB `Type`
  aliases and uses the `defs_type` index.
- Q-S3-4 (R6, R8). RULED (a): 6-field JSON faults (including `add` parse
  and check failures) and constant-time `rename` name check.

Open questions for later slices:

- Q-S5-1 (B11, Q-S1-13 (b)). Choice and pin of the TLS library that TinyCC
  compiles for the native HTTP/HTTPS client (for example BearSSL or
  mbedTLS) and its tcc build probe.
- Q-S5-2 (E-10, Q-S1-7 (b)). Signature of the `SIGINT` and `SIGTERM`
  handler arm and its bounded cleanup fuel.
