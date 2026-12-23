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

The user made the S1 decisions on 2026-12-06.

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
  fuel in S5.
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
- Q-S1-11. Option (b) put installation of the skills, rules and reminder
  in S9 after the runner and script ports. The later S9 approvals below
  apply to live changes.
- Q-S1-12. "(Recommended) (a) The account-wide MavenRain/.github/FUNDING.yml
  and placeholder values until the USER gives them; the registry listing
  waits on a USER go-ahead". (a): S10 uses the account-wide `FUNDING.yml`
  and placeholder payment values until the USER supplies them; the public
  MCP registry listing waits on a USER go-ahead.
- Q-S1-13. "(b) A native HTTP client (a TLS library built by tcc)". (b):
  group B11 admits a native HTTP/HTTPS client backed by a TLS library that
  TinyCC compiles. Q-S5-1 pins the TLS library and probes its tcc build
  before S5 implements B11.

The user made the S2 decisions on 2026-12-06.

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

The user made the S3 decisions on 2026-12-06.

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

The user made the S4 decisions on 2026-12-07.

- Q-S4-0 (S4 base). RULED (a): base S4 on USER S3 commit `d577e13`.
- Q-S4-1 (O14 host form for S4). RULED (a): opaque C-core carriers
  (`Bool`, `Int`, `Nat`, `Bytes`, `Text`, `List`, `Map`, `Option`,
  `Pattern`, `Json`, `Sha256Digest`, `NonZero`) with total C ops hashed by
  name, plus small domain families in `domain/domain.lang` (`Result`,
  `Utf8Err`, `JsonErr`).
- Q-S4-2 (`Int`, `Nat` and number literals). RULED (a): `Int` uses sign
  plus u32 limbs in C; decimal digits check as `Int` (or u64 `Nat` under a
  `Nat`/`Fin` hint; `-5` is one token); guest `Nat` is u64 for sizes,
  indices and fuel (`natToInt`, `intToNat : Int -> Option Nat`).
- Q-S4-3 (`Text` and `Bytes` literals, interpolation). RULED (a): `"..."`
  checked for valid UTF-8 at lex time with `\n \t \r \\ \" \{ \u{HEX}`, one
  interpolation form `"a{e}b"` where each `{e}` has type `Text` and
  desugars to `textConcat`; `b"..."` with `\xHH` for `Bytes`.
- Q-S4-4 (`Map` keys). RULED (a): guest `Map K V` admits `K` in `Text`,
  `Bytes`, `Int` or `Nat` in built-in total order (sorted array, binary
  search); kit `OP_KMAP` (`mapGet`, `mapSet`) stays unchanged.
- Q-S4-5 (guest `List`). RULED (a): open C-core `List` to guests with list
  literals `[a, b, c]`; `FreeMon` stays for law-level work.
- Q-S4-6 (regex subset). RULED (b), then SUPERSEDED the same day by Q-S4-8.
- Q-S4-7 (`Json` numbers and limits). RULED (a): opaque C-core `Json`;
  integers as `Int`; fraction/exponent numbers kept as validated text;
  total `Option` accessors; depth above 512 and duplicate keys are
  `JsonErr` arms; canonical compact sorted-key print.
- Q-S4-8 (B4 direction). RULED (USER text): text patterns by denotation
  (`Pattern A` combinators, `docs/PATTERNS.md`) replace regex; no regex
  syntax, no regex literal and no `RegexErr`.
- Q-S4-9 to Q-S4-19 (B4 settled API, U5a): bare combinators with `pat`
  prefix on `patPure`, `patMap` and the 10 text functions (Q-S4-9 (c));
  function application only (Q-S4-10 (a)); `inRange` takes two 1-code-point
  `Text` literals checked at check time (Q-S4-11 (a)); derived
  `anyCharExcept` with no `Class` type (Q-S4-12 (a)); ASCII sets and ASCII
  case fold (Q-S4-13 (a)); all 4 lookarounds (`ahead`, `notAhead`, `behind`,
  `notBehind`, Q-S4-14 (a)); resource rule with no static repeat bound or
  error arm (Q-S4-15 (a)); `Found A` record and `Piece A` sum (Q-S4-16 (a),
  placed in C core by Q-S4-20 (a)); backreferences stay outside the
  vocabulary (Q-S4-17 (a)); no run-time pattern text decode in S4
  (Q-S4-18 (a)); `textEnd` stays strict (Q-S4-19 (a)).
- Q-S4-20 (Rule R1 vs `Found A` and `Piece A`). RULED (a): place `Found A`
  and `Piece A` in the C core so Rule R1 (`REFUSE_CELL`) stays untouched
  and `foundStart`/`foundEnd`/`foundValue` take no explicit type argument.
- Open S4 working answers (awaiting USER ruling, pinned by guest vectors):
  Q-S4-21 (a) (bounded `between` extras may match empty while unbounded
  loops drop 0-width iterations), Q-S4-22 (a) (`ignoreCase` homomorphism
  distributes inside `anyCharExcept` and lookarounds before complement or
  negation), and Q-S4-23 (a) (`json.c` returns `jsonBadSurrogate` at the
  high surrogate offset when input ends inside the second `\u` escape).

The user made the S5 decisions on 2026-12-07 and 2026-12-08.

- Q-S5-0 (S5 base). RULED (a): base S5 on USER S4 commit `bf41526` (tree
  `6c25231`).
- Q-S5-1 (O20; TLS library, pin and tcc build probe). RULED (a): BearSSL
  0.6 portable C subset vendored in `vendor/bearssl/` with SHA3-256 and
  SHA-256 pins in `PIN`, 0 source patches, compiled by TinyCC and `cc` with
  0 warnings; zero `malloc` (`RUN_TLS_BYTES = 40066`); TLS 1.2 max (no
  TLS 1.3). Runtime object set `build/bearssl-run/libbearssl.a` compiles
  with `-DBR_USE_URANDOM=0 -DBR_USE_UNIX_TIME=0` and makes 0 direct OS
  calls (verified via `nm`).
- Q-S5-2 (O21; `SIGINT`/`SIGTERM` handler arm and cleanup bound). RULED
  (a): one static handler `entryOnInterrupt : Interrupt -> Script ExitCode`
  in `Entry` (`Interrupt := sigInt | sigTerm`, replacing `Signal` per C1),
  bounded by cleanup fuel `min(entryCleanupFuel, RUN_CLEANUP_FUEL_MAX)`
  (`RUN_CLEANUP_FUEL_MAX = 256`, C2), wall deadline `RUN_CLEANUP_WALL_MS =
  5000` ms, and handler evaluator grant `RUN_CLEANUP_EVAL_STEPS = 2000000`;
  bound end or second signal exits `128 + sig` with `RUN_BOUND`, third
  signal calls `_exit(128 + sig)`, and tempdirs are swept at exit.
- Q-S5-3 (O14 host form for S5). RULED (a): 10 opaque C-core carriers
  (`FsPath`, `FsStat`, `CmdSpec`, `UtcTime`, `Instant`, `Duration`,
  `HttpReq`, `HttpResp`, `ExitCode`, `TrustAnchors`) with total C ops
  hashed by name, plus 11 domain families in `domain/domain.lang` (`FsErr`,
  `FsKind`, `StdioErr`, `ProcResult`, `HttpErr`, `TrustErr`, `Iso8601Err`,
  `Interrupt`, `Capped`, 26-constructor `Script A`, `Entry`) and 17 response
  decoders. `Script` uses its own monad names (`scriptPure`, `scriptMap`,
  `scriptBind`), not the `pure`/`map`/`bind` builtins (C5).
- Q-S5-4 (O6 peak bound and reservation in S5). RULED (a): each `Entry`
  declares a literal world-byte budget (`<= RUN_BUDGET_MAX = 1073741824`);
  `langc check` prints `peak = budget + RUN_FIXED_BYTES` (`RUN_FIXED_BYTES =
  2182820994`); the runner reserves `budget + (RUN_ARENA_BYTES - A0)` via
  one `sh_mmap` before the first effect (`RUN_RESERVE`, exit 126 on
  failure) and debits world caps from the ledger before each world-sized
  call.
- Q-S5-5 (fault-arm test harness and `langc run`). RULED (a): `langc run
  FILE NAME [ARGS]` runs on the evaluator through a 34-call OS shim table
  (`src/run/shim.{h,c}`); `build/langc-fault` (`-DERRAND_FAULT_SHIM=1`)
  injects errno/short/signal faults for arms the test host cannot make
  directly; real fixtures and `build/test/http-fixture` cover the rest; the
  gate checks `test/run/arms.tsv` against `domain/domain.lang` and
  `src/run/codes.h`.
- Q-S5-6 (stdin in S5; C3, C4). RULED (a): one capped read `readStdin :
  Nat -> Script (Capped StdioErr Bytes)` in S5; `StdinStream` / `stdinLines`
  cocell stays in S7.
- Q-S5-7 (B11 trust anchors). RULED (a): `systemTrust` reads `SSL_CERT_FILE`
  if set or the fixed machine bundle path list; `trustAnchorsOfPem` parses
  explicit PEM bytes.
- Q-S5-8 (C6; B7 guest names). RULED (a): guest names are `procRun` and
  `procPipe` (avoiding collision with `run` entry names and `langc run`).
- Q-S5-9 (`scriptBind` depth on left-nested chains). RULED (a): `scriptBind`
  is C op `OP_SCRIPT_BIND` with flat continuation queue `CLOS_SCRIPT_BIND`,
  giving O(1) depth and amortized O(1) fuel on 1000+ command chains.
- Q-S5-10 (`fsCopy` self-copy). RULED (a): `sh_stat` guard before `O_TRUNC`
  returns `resOk FsErr Unit unit` without truncating when `st_dev` and
  `st_ino` match.
- Q-S5-11 (`fs_tempdirs` and `fs_sweep_stack` peak constants). RULED (a):
  keep `RUN_TEMPDIRS_MAX = 64` and `FS_PATH_MAX_BYTES = 1023`; reconcile
  `RUN_TEMPDIR_TABLE_BYTES` (66560) and `RUN_SWEEP_STACK_BYTES` (17408)
  into `RUN_STATIC_BYTES` (734338) and `RUN_FIXED_BYTES` (2182820994).
- U8 implements option (a) for R-U8-1 to R-U8-15. These cover the host
  character set and lower-case normalization (R-U8-1), the check for
  printable target bytes other than `#` (R-U8-2),
  lower-case header name check (R-U8-3), keeping non-CA and empty-DN X.509
  certificates like BearSSL `brssl` (R-U8-4, R-U8-5), `respHttp` and
  `httpErrOfCode` fallback decode arms (R-U8-6, R-U8-7), chunked streaming
  PEM read and `systemTrust` `capOver` / empty `SSL_CERT_FILE` / shape-only
  `is_trust_anchors_val` rules (R-U8-8 to R-U8-11), RFC 9112 body framing
  for `HEAD`/`204`/`304`, ambiguous framing refusal, and `close_notify` on
  EOF-framed HTTPS only (R-U8-12 to R-U8-14), and fixture route `/redirect`
  in `test/http-fixture.c` (R-U8-15, awaiting USER confirmation).

The user chose option (a) for all 21 S6 questions on 2026-12-09.

- Q-S6-0 (engine seam and lowering model). RULED (a): closure-converted
  Core to first-order C99 over the shared evaluator `Value` heap model
  (`src/front/gen_lower.c`); `Nat` and `Flag` inline `uint64_t`; heap types
  and S4/S5 ops call the op library through a fixed runtime ABI; a
  `CLOS_NATIVE` arm in `apply_value` calls native continuations, so
  `src/run/` stays unchanged.
- Q-S6-1 (closure form). RULED (a): defunctionalized `Value` records
  `[lambda id, free vars]` and one generated `apply` switch per module;
  emitted C has no function pointers.
- Q-S6-2 (O17 host build). The original S6 ruling (a) used `$(CC)`
  with Mach-O `libtcc.a`. The current O17 build uses TinyCC for both
  hosts, the tools and all probes (see `SPEC.md` and `PIN`). This change
  also applies to the host links described in Q-S6-3 and Q-S7-7.
- Q-S6-3 (runtime linkage). RULED (a): one runtime source set compiled
  twice: by `$(TCC)` into `langc` and bound into libtcc with `-nostdlib` and
  an explicit symbol table (runtime ABI plus `memcpy`, `memmove`, `memset`);
  by `$(TCC)` into an ELF runtime archive linked by `langc build` via
  `tcc_add_file` (`TCC_OUTPUT_EXE`).
- Q-S6-4 (libtcc memory and peak). RULED (a): libtcc compiles and relocates
  before `run_reserve`; `RUN_TCC_BYTES` (`4194304`, 4 MiB) fits inside
  `RUN_BASE_BYTES` headroom, so `RUN_FIXED_BYTES` (`2182820994`) and all
  `peak=` lines stay unchanged.
- Q-S6-5 (fuel and depth in native code). RULED (a): native code charges
  the same per-command `run_grant` at closure calls and loop iterations (at
  most evaluator work) and checks a depth counter at native closure calls
  (`EVAL_DEPTH`); limit rows compare by code class.
- Q-S6-6 (folds and static stack). RULED (a): all folds and unfold compile
  to loops; tree and mutual-block folds use an explicit post-order work
  stack in the arena inside one loop; C recursion only at guarded closure
  calls.
- Q-S6-7 (oracle and grid scope). RULED (a): evaluator stays selectable as
  hidden `--engine eval` (`native` default for `run` only); native grid
  covers the 2114 baseline, `langc run` in memory, all 141 run vectors
  under both engines, and the 290 B-group vectors natively; 0 mismatches.
- Q-S6-8 (UB scan). RULED (a): port notary `test/ubtool.c` with marker
  rename, 21 bad rows, plus narrow-unsigned (`uint8_t`/`uint16_t`) rule and
  bad row (22 bad rows total); UB scan on every emitted C file; strict
  UBSan column (`-std=c99 -fsanitize=undefined,integer
  -fno-sanitize=unsigned-integer-overflow,unsigned-shift-base
  -fno-sanitize-recover=all`) scoped to emitted C plus `src/` runtime (not
  `vendor/`).
- Q-S6-9 (staging and the old IR). RULED (a): stage U3 to port `src/c99.c`
  and `src/native.c`, switch the 2114 grid to native, and drop Wasm (14
  paths); u64 IR stays as the fast path (`langc ir`, 2-arg `langc build`)
  alongside Value-model lowering.
- Q-S6-10 (CLI forms). RULED (a): both file and `--db PATH` forms for
  `langc run` and `langc build` in S6.
- Q-S6-11 (proof and cubical forms). RULED (a): types, proofs and cubical
  values erase; computational `KMap`, `Fin`, `elim` and `FreeMon` `len`
  lower through runtime ops; a residual Kan operation on run-time data
  gives `NATIVE_REFUSE_KAN` (counted; `--engine eval` still runs it).
- Q-S6-12 (`runStuck` in the two-engine run gate). RULED (a):
  `test/run/limits.lang runStuck` is an eval-only `RUN_STUCK` row (native
  exits 126 `NATIVE_REFUSE_KAN`); the other 140 vectors run on both engines
  with byte-equal stdout, stderr and exit.
- Q-S6-13 (single-entry `langc build` scope and 2-arg IR form). RULED (a):
  keep 2-arg `build FILE -o OUT [--c99]` for the 37-file IR grid;
  single-entry `build FILE ENTRY -o OUT [--c99]` and `--db P build NAME -o
  OUT [--c99]` accept only program `Entry` defs (`RUN_ENTRY` exit 1).
- Q-S6-14 (fault-injected run vectors in built-exe gate). RULED (a): build
  both `build/rt/librt.a` (clean, linked by `langc`) and
  `build/rt/librt-fault.a` (7 fault-shim `src/run/*.o` plus shared
  front/BearSSL objects, linked only by `langc-fault`); gate builds and
  runs 139 runnable vectors plus 2 refusals (141/141) and checks 0
  fault-shim symbols in `librt.a`.
- Q-S6-15 (DB `NAME` resolution and closure export). RULED (a): match exact
  name in `names(namespace='program')` first; else case-insensitive hex
  prefix of length >= 4 matching 1 `term` row in `defs` (0 not found, >1
  ambiguous); export transitive dependency closure with synthetic internal
  names (`dbHashN`) for unnamed historical hashes.
- Q-S6-16 (`foldNat` and `foldList` in `src/db/export.c`). RULED (a):
  render `foldNat` and `foldList` as `fold` in `src/db/export.c`; update S3
  gate Rows 19 and 24 accordingly.
- Q-S6-17 (U6 red-gate gap, row 2). RULED (a): add U8 gate row `deepFold`
  (family fold deeper than 2000 expecting `EVAL_DEPTH`) killing `r2-drop-enter`.
- Q-S6-18 (U6 red-gate gap, row 3). RULED (a): add U8 gate row `fieldOrder`
  (family ctor with >= 2 fields) killing `r3-field-order`.
- Q-S6-19 (U6 red-gate gaps, rows 1 and 7). RULED (a): add U8 gate rows
  `spin` and bounded-alarm `burnOn` killing `r1-drop-spend` and
  `r7-drop-null-guard`.
- Q-S6-20 (U7 red controls R1..R8 in U8). RULED (a): promote U7 detectors
  R1..R8 into the S6 U8 mutation runner (24 mutants total).
- Q-S7-0 (cocell representation). RULED (a): closed domain family `Serve` on
  the `Entry` pattern, with the state type hidden in `Sigma` and total step
  and end functions; the runner drives the loop; no new kernel former, no
  syntactic guardedness checker and no lazy `Value` tag (each step is a
  finite `Script` W-tree).
- Q-S7-1 (requests and step type). RULED (a): requests are stdin frames only
  in S7 (HTTP server bodies and `langc serve` stay in S10);
  `step : S -> StdinFrame -> Script (Sum ExitCode S)` (`inl` stops with an
  exit code, `inr` continues with the next state) and
  `onEnd : S -> StdinEnd -> Script ExitCode` (the types force an end at
  EOF); steps write output with `writeStdout`.
- Q-S7-2 (state fallback). RULED (a): general `S : Type 0` in `Sigma`; if U3
  finds a `Type 1` family refused downstream, fall back to `S = Json` and
  report.
- Q-S7-3 (stdin framing). RULED (a): `serveFrame` = `frameLines cap |
  frameChunks cap`; lines split at LF, LF removed, CR kept, last line
  without LF delivered; a line over `cap` gives `stdinOver` and drops bytes
  up to the next LF; chunks are exact `cap` bytes except the last; frame and
  carry-over buffers come from the world budget (checker checks
  `2 * cap + serveStateCap <= budget`), so `RUN_FIXED_BYTES` and every
  `Entry` `peak=` line do not change.
- Q-S7-4 (per-step memory). RULED (a): mark the arena and the world before
  each step; after a continuing step, deep-copy the new state (sharing kept
  by a forwarding table, closures copied as `[id, env]`, Core terms below
  the mark) into a state region of `serveStateCap` bytes, then rewind both
  to the mark; a state over `serveStateCap` gives `RUN_STATE` (exit 125).
- Q-S7-5 (per-step bounds). RULED (a): each step gets the per-run bounds
  afresh (`RUN_COMMANDS_MAX`, per-command fuel grant, `EVAL_DEPTH`); a step
  that hits a bound stops the server with that code class.
- Q-S7-6 (signals). RULED (a): same E-10 contract as `Entry`; `SIGINT` or
  `SIGTERM` at a safe point (between commands or in the blocking frame read
  through the wake pipe) runs `serveOnInterrupt` under cleanup fuel and wall
  limits, then exits; a partial frame is dropped.
- Q-S7-7 (`langc mcp` placement). RULED (a): `src/mcp_proto.c` (framing,
  host `JsonSink`, JSON-RPC dispatch and writer; no SQLite or front end)
  plus `src/mcp.c` (tool glue) linked into `build/langc` and
  `build/langc-fault` by `$(TCC)` for `langc [--db P] mcp`. A separate
  `$(TCC)` compile target checks the glue. `check-clang` covers both
  through `SRC`.
- Q-S7-8 (MCP protocol scope). RULED (a): stdio transport, one JSON-RPC 2.0
  message per LF-delimited UTF-8 line, stdout protocol only, stderr empty;
  methods `initialize`, `notifications/initialized`, `ping`, `tools/list`,
  `tools/call`; notifications get no answer; JSON arrays get `-32600`;
  errors `-32700`, `-32600`, `-32601`, `-32602`; no resources, prompts,
  logging or sampling; the supported revision list stays OPEN until U6 reads
  the 2026-07-28 text.
- Q-S7-9 (tools and output). RULED (a): 9 tools, one for each of the 8
  `langc query` forms plus `check`; each result is
  `content: [{type: "text", text}]` holding the exact CLI output bytes, with
  `isError: true` on a refusal or fault; fixed `tools/list` order; gate
  parity rows compare tool text with CLI stdout.
- Q-S7-10 (MCP step isolation and bounds). RULED (a): one request is one
  step; line cap `MCP_LINE_MAX` 4 MiB (over cap gives `-32600` with `id`
  `null` and drops bytes to the next LF); fresh arena and fresh read-only
  database open for each `tools/call`, released after the answer; response
  cap `MCP_RESPONSE_MAX` 8 MiB (over cap gives `isError: true` with a hint);
  EOF exits 0.
- Q-S7-11 (CLI forms and gate). RULED (a): `Serve` entries use `langc run`
  and `langc build` (file and `--db P` forms); `langc check` prints
  `serve NAME budget=N cleanup=N statecap=N peak=N`; gate adds
  `test/run/serve.lang` rows (both engines, built executable, UBSan), a
  long-session flat-RSS row, `test/mcptool.c` under strict UBSan,
  `test/mcp/*.jsonl` byte-exact sessions and CLI parity rows.
- Q-S7-12 (rule R4 name collision, found in U3). RULED (a): the S7
  constructors `stdinOver` and `stdinClosed` keep their names; the two S5
  test entries in `test/run/stdin.lang` become `readStdinOver` and
  `readStdinClosed`, with their rows in `test/run/expect.tsv`,
  `test/run/arms.tsv`, `test/run/out/` and `test/gate.sh`.
- Q-S8-0 (`fmt` architecture and CLI). RULED (a): new `src/fmt.c` lexes,
  parses and prints the surface AST (no checker, no Core, no database);
  ports the notary-lang frame (`FmtBuf`, precedence enum) with a new printer
  body for errand-lang terms; shares the `Text` and `Bytes` escape printers
  with `src/db/export.c`; CLI `langc fmt [--check] PROG` (stdout receives
  canonical text; `--check` prints nothing and exits 0 on a canonical file,
  else exit 1 with `FMT_DIFF`; lex or parse refusal exit 1; usage or I/O
  exit 2); no stdin form, no in-place write flag, no MCP `fmt` tool in S8.
- Q-S8-1 (comments in `fmt`). RULED (a): keep comments; the lexer records
  each `--` comment and each blank line in a side table (line, column, text;
  the token stream and parser do not change); `fmt` prints a comment block
  before the declaration that follows it; a comment inside a declaration
  moves before that declaration (text and order kept); a block at the end of
  the file stays there.
- Q-S8-2 (canonical layout and forms). RULED (a): one declaration on one
  line (`def NAME : T := BODY`), no line-width logic; one blank line where
  the source has one or more, none at the start or the end; minimal
  parentheses by precedence; adjacent binders that share one type print as
  one group `(x y : A)`; `fun` heads curry into one head; `Sigma` prints as
  `Sigma (x : A) B`; `Nat` and `Int` print in decimal with no leading zeros;
  `Text` and `Bytes` print with the `src/db/export.c` escape rules.
- Q-S8-3 (fixed-point law, file sets and gate rows). RULED (a): three gate
  blocks: (1) byte fixed point `fmt(x) == x` on each `examples/*.lang` and
  each SKILL example, after S8 rewrites the 34 examples with `fmt` one
  time; (2) on every other `.lang` file that parses (`test/`, `domain/`,
  parsed with the permissive origin; the files are not rewritten):
  `fmt(fmt(x)) == fmt(x)`, AST equality with positions ignored
  (`test/fmttool.c`), and the comment text is kept; (3) each example gives
  the same definition hashes in a fresh database before and after `fmt`.
- Q-S8-4 (`check --json` shape). RULED (a): `langc [--kit] check --json
  PROG` (`--json` directly after `check`, same rule as `fmt --check`); one
  line plus LF on stdout with schema `errand-check-v1`:
  `{"schema","ok","counts":{...},"entries":[{"kind","name","budget","cleanup","statecap","peak"}],"diagnostics":[{"code","def","line","col","message","hint"}]}`,
  same shape on success and refusal; exit codes as text mode (0, 1, 2); a
  refusal also keeps the stderr line; usage faults print no JSON; code in a
  new `src/check_json.c` (in `SRC`, not in the runtime archive), writer on
  `json_quote`; text mode bytes do not change; additive-only stability rule
  in `docs/CHECK-JSON.md`.
- Q-S8-5 (position of a refusal). RULED (a): add `line` and `col` to `Diag`,
  set by the lexer and parser failure sites; for a check refusal `src/main.c`
  looks up the declaration named by `diag->def` and reports its line and
  column (`null` when the def is not in the program file); no
  `src/front/check.c` edit.
- Q-S8-6 (counts and "laws discharged"). RULED (a): `counts` =
  `{"parsed","typed","laws"}` for the program file only (origin filter;
  `laws` is 0 until a program can declare a law) plus
  `"domain":{"defs","laws"}` for the embedded domain, where `laws` counts
  the `law def` declarations that the run discharged; on a refusal `typed`
  counts the program defs before the failing one if U5 proves the check
  order, else it is 0 with a note in `docs/CHECK-JSON.md`.
- Q-S8-7 (fix hints). RULED (a): one sorted static table
  `code -> hint sentence` in `src/check_json.c` for each code that `langc
  check` or `langc fmt` can print, with a fallback sentence; field name
  `hint`; a gate row extracts the code literals from `check.c`, `lexer.c`,
  `parser.c` and `fmt.c` at gate time and fails if a code has no table row
  or a table row has no code (no hand-kept list).
- Q-S8-8 (MCP in S8). RULED (a): no MCP change in S8; the `check` tool
  keeps its text bytes, and the 42/42 `mcp` and 256/256 `mcptool` rows stay;
  `src/check_json.c` exposes one entry function so a later slice can add a
  tool; a new OPEN item records "MCP `check_json` and `fmt` tools" for S9.
- Q-S8-9 (`SKILL.md`, `AGENTS.md`, README table). RULED (a): root `SKILL.md`
  with `name` and `description` frontmatter and a fixed section set; 5
  examples graded by difficulty (g1 pure function and entry, g2 `Text` and
  JSON, g3 file read with the `capOver` arm, g4 process run with time-out
  and output cap, g5 a `Serve` line filter on stdin) in
  `examples/skill/g1..g5.lang`; rows in `test/gate.sh` (no new C tool): the
  5 fenced blocks are byte-equal to the files, frontmatter and section set
  are as fixed, and each file passes `langc check`, `fmt --check` and
  `langc run` with a pinned stdout; `AGENTS.md` loses the DRAFT mark and
  gets the `fmt` and `check --json` loop; the README table gets a pieces
  column from `docs/TOKENS.md`; `docs/STATUS.md` and `SPEC.md:3` are updated
  at the close.
- Q-S8-10 (the `docs/TOKENS.md` corpus). RULED (a): the 5 SKILL tasks, each
  as `test/tokens/<task>.lang`, `.py` and `.rs`; each row names the corpus
  class from `docs/CORPUS.md` that it stands for; U7 proves one time that
  each twin compiles and prints the same stdout as the errand-lang script on
  the same input (log in `errand-lang-work`, plus a `make tokens-twins`
  target that is not a `check` prerequisite); the gate pins a sha256 for
  each twin and reproduces the counts; S9 adds a row for each real port.
- Q-S8-11 (the tokenizer and the counter). RULED (a): one fixed
  pre-tokenizer (the notary-lang 7 rules) for all 3 languages; the column is
  labelled "pieces (pre-tokenizer estimate, not model tokens)"; the counter
  is an errand-lang script `test/tokens/count.lang` run by `langc run` if a
  U7 probe shows that the base ops can walk the bytes inside the fuel
  bounds, else a C tool `test/toktool.c` (port of the notary-lang tool), and
  the close reports which; the gate block reproduces the table in
  `docs/TOKENS.md` byte for byte.
- Q-S8-12 (the counter after the U7 probe). RULED (a) (2026-12-10, USER):
  the C tool `test/toktool.c` now, because the U7 probe hit `RUN_OOM` near
  25000 to 27000 fold steps in one `Entry` run while an S9 corpus port can
  exceed that bound.
- Q-S8-13 (gate rows for two text surfaces that no gate row reads). RULED
  (a) (2026-12-11, USER): add gate rows in U9 for a sha256 pin of the hint
  table output (`checkjsontool hints-table`), byte equality of the
  `docs/CHECK-JSON.md` section 7 examples, `AGENTS.md` S8 count checks
  against gate `want` values, and `README.md` piece-count table checks
  against live `toktool` output, then re-run the mutation pass.
- Q-S9-0 (S9 base after the S9 U1 STEP 0 mismatch). RULED (a) (2026-12-11,
  USER): accept USER commit `6c12097` (S8 committed, tree `f9dd192d`, parent
  `0d606a9`) as the S9 base and run one full gate on HEAD as the baseline.
- Q-S9-0b (S9 U2 base after the S9 U2 STEP 0 mismatch). RULED (a)
  (2026-12-11, USER): accept USER commit `d022416` (`bytesDotI16` core op,
  tree `51ca89da`, parent `6c12097`) as the S9 U2 base and continue U2 (U2
  STEP 3 runs the full gate).
- Q-S9-1 (port set). RULED (a) (2026-12-11, USER): 4 ports (`u2-counts.py`,
  lend `test/gate.sh` on a fixture kit tree, `agent-type-guard.py`,
  `prefer-rg-sd.py`); each other ranked script gets a "not ported in S9" row
  with the reason in `docs/PORTS.md`.
- Q-S9-2 (differential harness and gate). RULED (a) (2026-12-11, USER):
  `ports/diff.lang`, an errand-lang `Serve` harness reading one case per stdin
  line and comparing exit code, stdout (normalized via `jsonParse` and
  `jsonPrint` for hooks), and written files; `make check` compares each port
  against recorded `expect.jsonl` files (no `python3` in `check`); a new
  `make ports-diff` target (not a `check` prerequisite) runs the old scripts
  live. U2 probe P1 verified 2 `procRun` calls in one `Serve` step, so no
  per-case `Entry` fallback is needed.
- Q-S9-3 (old script copies and inputs in R). RULED (a) (2026-12-11, USER):
  store a frozen copy of each old script in `ports/<name>/old/` with a sha256
  pin. Store the original tests and synthetic cases in the repository.
  Keep the 45,240 replay inputs and their runner outside the repository.
  Review `ports/*/old/` before publication.
- Q-S9-4 (swap of the live scripts). RULED (b) (2026-12-11, USER): swap each
  hook after its port passes, with a shadow period that runs both and logs
  disagreements. Get user approval before each live change.
  Bash completed this period. On 2026-12-18 the user waived the live
  period for Task and Agent and approved a direct change after isolated
  tests. See [PORTS](PORTS.md#live-status-and-rollback).
- Q-S9-5 (`docs/TOKENS.md` rows for ports). RULED (a) (2026-12-11, USER): 2
  rows for each port (errand vs frozen old Python or sh copy), no Rust twin;
  extend `test/toktool.c` with a per-task language set and a second totals
  block for ports.
- Q-S9-6 (MCP `check_json` and `fmt` shape). RULED (a) (2026-12-11, USER):
  both tools take one inline `source` string (1 MiB cap, no path, no file
  write); `fmt` returns the canonical text; `check_json` returns the exact
  `errand-check-v1` line as text content (no `structuredContent`, `isError` is
  `rc != 0`); append as tools 10 `check_json` and 11 `fmt` (fixing the
  `MCP_QUERY_FORM` range check in `src/mcp.c`); move `serverInfo` from `0.7.0`
  to `0.9.0`.
- Q-S9-7 (MCP `fmt` check mode). RULED (a) (2026-12-11, USER): none; the
  client compares the returned text with its input source.
- Q-S9-8 (`langc` on PATH). RULED (b) (2026-12-11, USER): symlink
  `~/.local/bin/langc` directly to `R/build/langc` (plus `errand -> langc`).
  U2 probe P2 verified that `ERRAND_RT_LIB` and `TCC_LIB_DIR` are embedded
  absolute paths and built executables link `librt.a` statically.
- Q-S9-9 (skill and agent rules). RULED (a) (2026-12-11, USER): one
  idempotent script `scripts/install-agents.sh` (with `--dry-run` and
  `--uninstall`, tested on a temp `HOME` in the gate) installs `SKILL.md` for
  Claude, Codex, and Gemini, appends one bullet to `~/.codex/AGENTS.md`, and
  installs the Gemini rule (`trigger: always_on`); ask the USER once more
  before running live.
- Q-S9-10 (suggestion hook). RULED (a) (2026-12-11, USER): an errand-lang
  hook `hooks/suggest.lang` in R, built to `~/.claude/hooks/prefer-errand-lang`
  and registered in the `Write` PreToolUse group of `~/.claude/settings.json`
  (backup and JSON check first); nudge only (`additionalContext`, exit 0, fails
  open) on new `.py` or `.sh` paths, at most once per session, kill switch
  `CLAUDE_ERRAND_LANG_NUDGE_DISABLE=1`, Claude Code only.
- Q-S9-11 (weekly measure). RULED (a) (2026-12-11, USER): an errand-lang
  `Serve` line filter `ports/measure.lang` reading a path list from stdin and
  printing ISO-week counts of new `.py`, `.sh`, and `.lang` files; no database
  schema change (`txlog` stays unchanged); gate rows on a fixture list.
- Q-S9-12 (`Entry` arena bound near 25000 fold steps). RULED (b) (2026-12-11,
  USER): first modify the runner so an `Entry` reclaims arena memory between
  fold steps (adds a dedicated unit U3 before the hook and kit ports; runtime
  ABI and pins may move). U2 probe P3 confirmed linear arena growth in pure
  `Entry` folds up to the `RUN_OOM` cap (then 512 MiB, now 2 GiB).
- Q-S9-13 (U6 classifier input). RULED (2026-12-12, USER). Count all
  stdin bytes, including JSON whitespace. Classify up to and including
  8,388,608 bytes. Above this limit, exit 0 with no stdout. On each
  engine, 906 of 938 results matched the frozen hook. All 32 differences
  were above the limit and met this rule.
- Q-S9-14 (U6 JSON depth). RULED (2026-12-12, USER). Use a fixed, minimal
  environment for the frozen reference child only. On this host the
  reference accepted 130,775 open containers and refused 130,776. Both
  counts include the root. The classifier matched both results.
- For the full hook, count all bytes and open containers as above.
  Exit 0 without output above 8,388,608 bytes or 130,775 open containers.
  With excess whitespace, the reference can still return a rewrite
  or exit 1. At 130,776 containers it gave different results for
  identical inputs. See `docs/PORTS.md` for the differences.
- The installation interfaces use two POSIX launchers. They locate
  the checkout and start the Errand installer. Use an existing complete
  Gemini skill and rule. Use `migrated-settings` on a clean home.
  Get separate approval for each hook change. For the observation
  rule and the exception for Task and Agent, see Q-S9-4.

## 2. The reading of R1 for a scripting language

A script touches the world, and the world fails. R1 does not forbid that.
R1 forbids a program that the compiler accepts and that then stops with an
error. So each failure of the world is a typed value, and the checker
refuses a program that does not handle each arm (ruled in S1):

| # | Runtime error class | Removal |
|---|---|---|
| E-1 | The ten trap sites of the kit (T-1 to T-10 of bylaw-lang and notary-lang `docs/PLAN.md` section 2) | The notary-lang S2 removal, ported (Q-S1-8 (a)). Done in S2: the T-1 to T-10 table below |
| E-2 | Undefined behavior in the emitted C (signed overflow, shifts out of range, aliasing) | Fixed-width unsigned types only; each shift count is a literal or masked; `test/ubtool.c` UB scan over all emitted C plus strict UBSan column in the gate (done in S6, Q-S6-8 (a)) |
| E-3 | Integer overflow, division by zero | `Int` has arbitrary precision (Q-S1-5 (a)). Division takes a `NonZero` divisor, or the program handles the `Option` result |
| E-4 | Index out of range, key not found, head of an empty list | Each lookup is total and gives `Option`. There is no partial `head`, `tail` or index |
| E-5 | Decode failure (UTF-8, JSON, number text) | Each decode gives a sum. For B4 text patterns, a `Pattern A` is a total value, thus there is no pattern text to refuse (Q-S4-8) |
| E-6 | File system faults (missing, permission, not a directory, disk full, a race with another process) | Each file command gives a sum with one arm for each fault. The checker refuses a match that does not handle each arm |
| E-7 | Process faults (spawn failure, nonzero exit, signal, time-out, output too large) | `procRun` and `procPipe` (Q-S5-8 (a)) take a `CmdSpec` argument vector (no shell text, so no quoting errors and no injection), a time-out and output caps, with guest `Bytes` stdin. They give `ProcResult`: `procExited`, `procSignaled`, `procSpawnFailed`, `procTimedOut`, `procOver` |
| E-8 | Divergence | Recursion is structural only. Each loop is a fold over finite data or over a `Nat` fuel. A poll loop has a fuel and a deadline. The B4 text pattern engine is linear in time (no backtracking, Q-S4-8), so each match ends. A server is a cocell (section 3): each step ends |
| E-9 | Out of memory, stack overflow | Each input whose size the world sets (a file read or list, process output, `readStdin` per Q-S5-6 (a), HTTP response, system trust bundle or HTTP server request body) has a byte cap in the call and an `Over` arm (`capOver` or `procOver`). The S10 host maps an over-cap body to HTTP 413. B11 client request body and `procRun`/`procPipe` stdin are guest `Bytes`. The checker prints `peak = budget + RUN_FIXED_BYTES` (`2182820994`), and the runner reserves it before the first effect (Q-S1-6 (a), Q-S5-4 (a), Q-S6-4 (a); Darwin `mmap` reserves address space and faults pages on write). Folds and unfold compile to loops in S6 (arena post-order stack for trees and mutual blocks; guarded C recursion only at closure calls with `EVAL_DEPTH`, Q-S6-5 (a), Q-S6-6 (a)) |
| E-10 | Faults from outside the process (`SIGINT`, `SIGTERM`, `SIGKILL`, power loss, a full machine) | Each `Entry` declares `entryOnInterrupt : Interrupt -> Script ExitCode` (`sigInt`, `sigTerm`, C1) and `entryCleanupFuel` (C2, Q-S1-7 (b), Q-S5-2 (a)); the runner dispatches `SIGINT` and `SIGTERM` to that arm under `RUN_CLEANUP_FUEL_MAX = 256` and `RUN_CLEANUP_WALL_MS = 5000` ms. `SIGKILL`, power loss and a full machine stay outside R1. The runner masks `SIGPIPE`, so a write to a closed pipe gives `stdioClosed` |
| E-11 | Database faults (busy, full, corrupt) | Each database call gives a sum (`Ok`, `Busy`, `Full`, `Corrupt`), as notary-lang E-3 |
| E-12 | Missing environment variable, text that is not UTF-8 in arguments or the environment | `env` gives `Option`. Arguments and environment values are `Bytes`, with a decode sum to `Text` |

S2 removed the ten kit trap sites of E-1 (Q-S2-4). Each old trap test now
refuses or gives a typed result. The table gives the guard for each site
and the mutants of the S2 mutation run that verify the guard. The run had
41 mutants: 40 KILLED and 1 EQUIVALENT (U4-a2, with a proof). The IDs
refer to the S2 U4 tests.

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
W-7a, W-7b, W-7c). In S6, `src/c99.c`, `src/front/gen_lower.c`,
`src/native.c`, `test/ubtool.c` and strict UBSan replaced `src/wasm.c`,
`test/notraptool.c` and `test/run-wasm.mjs` while keeping all ten trap
removals (the table above stays as the S2 baseline record).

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
- Verified in S3 by 26 DB gate rows in `test/gate.sh` and 16 mutants (8
  notary-lang replays and 8 new S3 mutants; 16/16 KILLED). S4 adds
  canonical literal tags `TREE_TAG_INT` (0x13), `TREE_TAG_TEXT` (0x14) and
  `TREE_TAG_BYTES` (0x15) in `src/db/tree.c`, plain-name export for all S4
  operations in `src/db/export.c`, and 6 S4 export/add roundtrip gate rows
  (`s4-literals`, `s4-b2`, `s4-b3`, `s4-b4`, `s4-b10`, `s4-b5`; 32 DB rows
  total, keeping the 26 S3 rows and `base.lang` pin unchanged). S5 adds
  plain-name export and canonical literal readback forms (`fsPathOf`,
  `cmdSpecOf`, `utcTimeOf`, `durationOf`, `httpReqOf`, `exitCodeOf`,
  `trustAnchorsOf`) for all S5 carriers and operations in `src/db/export.c`
  and 5 S5 export/add roundtrip gate rows (`s5-u4`, `s5-u5`, `s5-u6`,
  `s5-u7`, `s5-u8`; 37 DB rows total, keeping all S3 and S4 rows intact).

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
| B1 values | IN (S4) | `Bool`, `Int` (arbitrary precision, Q-S1-5 (a), Q-S4-2 (a)), `Nat` (u64 sizes/fuel), `Bytes`, `Text` (valid UTF-8 by construction), `Unit`, records, sums, `NonZero`, domain `Utf8Err` | Py: int 5,665/5,830 files, str 5,826, bool 3,621, bytes 970, UTF-8 1,657; Sh: integer test ops 13,945 |
| B2 collections | IN (S4) | `List` (guest C-core, `[a, b, c]`, Q-S4-5 (a)), `Map` (ordered by `Text`/`Bytes`/`Int`/`Nat` key, Q-S4-4 (a)), `Option`, domain `Result` (all cells) | Py: list 5,230 files, dict 3,277, set 836, None/Option 2,215, try/except 1,272 |
| B3 text | IN (S4) | length (code points and bytes), total slice, split, join, trim, replace, find, prefix and suffix tests, lines, ASCII case, `"a{e}b"` interpolation (Q-S4-3 (a)), `Int` to and from text | Py: text ops in 5,262 files (76,928 calls), f-strings 2,057 (18,629), slice 4,218; Sh: text pipelines 70,372 |
| B4 text patterns | IN (S4) | `Pattern A`, `Found A`, `Piece A` (C-core, Q-S4-20 (a)), 42 combinators and 10 text functions by denotation, no regex syntax, linear-time matching, find, scan, replace, split (Q-S4-8 to Q-S4-19; `docs/PATTERNS.md`) | Py: `re` in 1,674 files (9,632 calls); Sh: `rg` 23,058 (4,907 files), `sed`/`sd` 1,997 |
| B5 JSON | IN (S4) | C-core `Json` and domain `JsonErr` (9 arms), strict RFC 8259 parse (depth 512, duplicate keys refused), canonical print, typed field/index access (`Option`, Q-S4-7 (a)) | Py: `json` in 1,687 files (4,419 calls); Sh: `jq` 77 (25 files) |
| B6 paths and files | IN (S5) | C-core `FsPath`, `FsStat`; domain `FsKind`, `FsErr` (12 arms), `Capped`; pure path join, parent, name, ext and glob match; commands `fsRead` (cap), `fsWrite`, `fsAppend`, `fsReplace`, `fsList` (cap), `fsGlob` (cap), `fsStat`, `fsMkdir`, `fsRemove`, `fsCopy` (self-copy no-op, Q-S5-10 (a)), `fsMove`, `fsTempdir` (swept at exit) | Py: `pathlib` 2,431, `os` 2,363, `shutil` 1,364, `tempfile` 645, 50,621 FS calls in 5,318 files; Sh: 19,683 FS cmds, 5,363 file tests |
| B7 processes | IN (S5) | C-core `CmdSpec` (`cmdSpec`, `cmdWithCwd`, `cmdWithEnv`, `cmdClearEnv`), domain `ProcResult` (5 arms); `procRun` and `procPipe` (Q-S5-8 (a)) with argument vector, directory, environment, guest `Bytes` stdin, time-out and output caps | Py: `subprocess` in 2,497 files (4,350 calls); Sh: 197,336 external cmds, 48,469 pipes, 73,990 `$(...)` |
| B8 environment | IN (S5, S7) | C-core `ExitCode`, domain `StdioErr`, `Interrupt` (`sigInt`, `sigTerm`, C1), `Entry`; `argv`, `env`, `cwd`, `exit`, `writeStdout`, `writeStderr`, `readStdin` (one capped read in S5, Q-S5-6 (a), C4), `entryOnInterrupt` with cleanup fuel (C2, Q-S5-2 (a)); the S7 stdin duals are the domain families `Frame`, `StdinFrame`, `StdinEnd` and `Serve` (Q-S7-0 to Q-S7-3 (a)) | Py: `sys` 4,599 files, `os.environ` 696, `argparse` 557, `signal` 279; Sh: 101,003 redirects, 101,662 echo/printf/print, 7,394 exit |
| B9 time | IN (S5) | C-core `UtcTime`, `Instant`, `Duration`, domain `Iso8601Err` (3 arms); `utcNow`, `monotonicNow`, `sleepBounded` (`RUN_SLEEP_MAX_MS = 3600000`), `formatIso8601`, `parseIso8601` | Py: `time` 732 files, `datetime` 149 (2,722 calls); Sh: `date` 1,828, `sleep` 238 |
| B10 hashing and encoding | IN (S4) | C-core `Sha256Digest`, FIPS 180-4 SHA-256 (distinct from Poseidon2 DB def hashes per Q-S1-4 (c)), hex, RFC 4648 base64 | Py: `hashlib` 1,840 files (`sha256` 2,353), `base64` 24; Sh: `shasum` 5,643 (1,571 files) |
| B11 network | IN (S5) | C-core `HttpReq`, `HttpResp`, `TrustAnchors`, domain `HttpErr` (8 arms), `TrustErr` (4 arms); native HTTP/1.1 + HTTPS (TLS 1.2) client via vendored BearSSL 0.6 built by TinyCC with 0 OS calls in runtime objects (`httpReq`, `httpWithHeader`, `httpRequest`, `httpResp*`, `systemTrust`, `trustAnchorsOfPem`, `trustAnchorsCount`; Q-S1-13 (b), Q-S5-1 (a), Q-S5-7 (a)). The HTTP server of the x402 endpoint is S10 | Py: `urllib` 15, `http` 3, `socket` 6 (38 calls in 22 files); Sh: `curl` 40 (19 files), `gh` 11 (5 files) |

## 6. Run targets and the runner

Ruled (Q-S1-9 (a), Q-S5-5 (a), Q-S6-0 to Q-S6-16 (a)):

- S5 added `langc run FILE NAME [ARGS]` on the evaluator with the `Script`
  runner (`src/run/`, 34-call OS shim table, `sh_mmap` peak reservation,
  world ledger, `SIGINT`/`SIGTERM` handler dispatch, tempdir sweep) and
  `build/langc-fault` (`-DERRAND_FAULT_SHIM=1`).
- S6 makes native libtcc execution (`TCC_OUTPUT_MEMORY`, `-nostdlib` +
  explicit runtime symbol table) the default engine of `langc run PROG NAME
  [ARGS...]` and adds `langc --db PATH run NAME [ARGS...]` (Q-S6-7 (a),
  Q-S6-10 (a)). Passing `--engine eval` before `run` selects the S5
  evaluator runner; native start faults and `--db` load errors exit 126
  with no fallback. `RUN_TCC_BYTES` (`4194304`) comes out of
  `RUN_BASE_BYTES`, leaving `RUN_FIXED_BYTES` (`2182820994`) and `peak=`
  unchanged (Q-S6-4 (a)).
- S6 adds standalone native executable builds: `langc build PROG NAME -o
  OUT [--c99]` and `langc --db PATH build NAME -o OUT [--c99]` link a
  program `Entry` with `build/rt/librt.a` (or `build/rt/librt-fault.a` for
  `langc-fault`; `RT_ABI_VERSION 3u`), or emit standalone C99 with `--c99`
  (Q-S6-3 (a), Q-S6-13 (a), Q-S6-14 (a)). The 2-arg IR form `langc [--kit]
  build PROG -o OUT [--c99]` stays for the 37-file IR grid (Q-S6-9 (a),
  Q-S6-13 (a)).
- DB `NAME` resolution (`--db PATH run` and `--db PATH build`) matches
  exact name in `names(namespace='program')` first, else a case-insensitive
  hex prefix of at least 4 hex digits matching 1 `term` row in `defs`,
  exporting the transitive closure with synthetic internal names for
  unnamed hashes (Q-S6-15 (a)).
- The kit evaluator (`src/front/eval.c`) is the oracle. The gate checks
  evaluator and native parity across the 2114 IR grid, 449 native evals and
  140 both-engine run rows with 0 mismatches.
- S6 removed the kit Wasm writer and its tools (14 paths; Q-S1-9 (a)).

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
| MCP registry draft, OpenAPI description, price in each 402 response | `server.json`, `docs/openapi.yaml`, the local x402 endpoint |
| Check a script for R1, port a Python or Bash script and check it, or find a definition by signature in a shared codebase | Each x402 call costs USD 0.02. See `langc serve` (Q-S1-12) |
| `FUNDING.yml` | Account-wide default in `MavenRain/.github` (Q-S1-12). No local override |
| `funding.json`, `llms.txt`, `.well-known/ai-donate.json` | Discovery files in this repository. No active payment method |
| AgentFund milestones and human channels | The user controls the accounts. The funding plan has inactive placeholders |

## 8. Adoption: how agents come to prefer errand-lang

R2 is met only when agents use the language. The plan (S9, ruled Q-S9-1 to Q-S9-12):

1. Port 4 corpus scripts (`u2-counts.py`, lend `test/gate.sh` on a fixture kit
   tree, `agent-type-guard.py`, `prefer-rg-sd.py`) and compare each port with
   its frozen old script via `ports/diff.lang` (`make ports-diff` live;
   `make check` against `expect.jsonl`). Both hooks now use Errand.
   Q-S9-4 records the Bash observation period and the agent waiver.
2. `AGENTS.md` and `SKILL.md` in the repo. Install `langc` on PATH via symlink
   (Q-S9-8 (b)) and install the skill and agent rules for `~/.claude`,
   `~/.codex`, and `~/.gemini` via `scripts/install-agents.sh` (Q-S9-9 (a)).
3. Install `hooks/suggest.lang` as a built executable at
   `~/.claude/hooks/prefer-errand-lang` that nudges toward errand-lang when an
   agent writes a new `.py` or `.sh` file (Q-S9-10 (a)).
4. Measure: `ports/measure.lang` counts new `.py`, `.sh`, and `.lang` files
   for each ISO week from a stdin path list without changing `txlog`
   (Q-S9-11 (a)).

## 9. Slices

| Slice | Deliverable | Gate row |
|---|---|---|
| S0 | Seed from lang-template `tcc-wasm`; DESIGN, PLAN, README and AGENTS drafts | `make check` exit 0 |
| S1 | Q-S1 rulings; the corpus survey (`docs/CORPUS.md`); the libtcc, SQLite and Poseidon2 probes; `SPEC.md` and `probe/CAPABILITY.md` filled | the probes run C in memory, open `errand.db` and verify the Poseidon2 reference vector |
| S2 | The Cubical TT kernel and R1 checker port from notary-lang; E-1 to E-4 | each old trap test refuses or gives a typed result |
| S3 | The codebase database port, the hash of Q-S1-4, `callers`, `type`, `find-by-signature` | export then add gives the same hashes; a rename is one row; the mutants turn rows red |
| S4 | Base groups B1 to B5 and B10 (check and eval) | the vectors of each group pass in eval |
| S5 | `Script` (the cell monad), the runner, B6 to B9 and B11, E-5 to E-10 | each fault arm is reached by a test; the peak bound holds; TinyCC builds the TLS library |
| S6 | Core to UB-free C99, libtcc in memory, `langc run` and `langc build`, Wasm removed; E-2 (DONE, committed `b648347`) | UB scan, strict UBSan, evaluator and native grid (0 mismatches), 24/24 mutants killed |
| S7 | The dual: cocells, stdin streams, `langc mcp` (DONE 2026-12-10, committed `0d606a9`) | MCP calls answer (256/256 `mcptool` checks, 42/42 `mcp` checks); each server step ends (27/27 serve checks); 26/26 mutants killed |
| S8 | `fmt`, `check --json`, `SKILL.md`, `AGENTS.md`, the README table, `docs/TOKENS.md` (DONE 2026-12-11, committed `6c12097`) | `fmt` fixed point (176/176 `fmt`, 83/83 `check --json`, 40/40 `skill`, 60/60 `tokens`); the token table is reproducible; 18/18 mutants + 4/4 probes killed |
| S9 | Adoption (section 8), fold reclamation, four ports, two MCP tools, counts, installers and hooks (DONE 2026-12-18) | The ports passed the saved and frozen reference checks under the rules in [PORTS](PORTS.md). Both hooks use Errand. |
| S10 | Discovery and funding files, OpenAPI, `langc serve` with x402 quotes and local preview, the MCP registry draft | The HTTP 402 response gives the price. The files validate. Publication needs user approval |
| S11 | Measure agent traffic, payments and adoption | the weekly counts are reproducible |

Status 2026-12-11: S0, S1, S2, S3, S4, S5, S6, S7 and S8 are DONE (S6
committed at `b648347`, tree `cde72c34`; S7 committed at `0d606a9`, tree
`41ab311d`; S8 committed at `6c12097`, tree `f9dd192d`, followed by USER
commit `d022416` adding `bytesDotI16`, tree `51ca89da`). S8 U8 timed full gate (`make -j 2 check`
outside the sandbox under `guard.py --rss-mb 4096 --timeout 1800`)
exited 0 with `gate: 0 failures` and
0 compiler warnings in `503.177 s` at `663.9 MB` peak child RSS. S8 U9 added
the Q-S8-13 (a) gate rows (`check --json` 83/83, `tokens` 60/60, `fmt`
176/176, `skill` 40/40), killed 4/4 Q-S8-13 (a) probes (`152.2 s`) and 18/18
cross-unit mutants (`488.0 s`), and ran the final full gate.
S7 U8 timed full gate (`make -j 2 check` outside the sandbox under
`guard.py --rss-mb 4096 --timeout 1800`) exited 0 with `gate: 0 failures` and 0
compiler warnings (`check-clang` 14 targets, `check-bearssl-nm`,
`check-rt-nm`) in `521.231 s` wall at `663.8 MB` peak child RSS (`661.8 MB`
polled): 34 examples, 32 parse refusals, 252 check refusals, 14 kit-only
refusals, 1 time hint, 110 evals, 19 B-group files / 290 vectors / 12 ABI
checks, 449 native evals (403 parity, 46 kan, 0 defer, 0 mismatches), 375
native UB modules (0 violations), 375 native UBSan modules (0 reports), 1
build check, 34 IR lowerings, 48 IR refusals, 2 IR golden lowerings, 22 UB
bad rows, 10 spine evals, 37 native IR executables, 41 UB modules, 37 IR
UBSan modules (0 reports), 2114 differential cases (0 mismatches), 18 irrun
smoke rows (0 mismatches), 4 `PROBE OK`, 37 DB rows, 55 arm-table rows (36
arms, 5 capOver, 14 codes), 153 run vectors (16 files, 10 peak), 152
both-engine run rows (0 mismatches, 1 eval-only kan row), 151 built exes (2
refusals, 0 mismatches, 5 peak), 151/151 C99 UB scans, 151/151 UBSan run
exes (0 reports, 0 mismatches), `librt.a + librt-fault.a ok`, 32/32 DB
run/build checks, 27/27 serve checks, 256/256 `mcptool` checks, 42/42 `mcp`
checks, 3 regression suites passed, 0 dash hits. S7 U8 cross-unit mutation
tests passed all 7 baseline checks and `check-rt-nm`. They detected
all 26 mutations without a harness error. These included 24 mutations
for U3 to U7 and two archive checks. The tests took `175.233 s` with
a peak of `366.8 MB`. In the S7 U8 resource checks, the
built `serveLongRss` executable has a flat RSS of 2,129,920 / 2,146,304 /
2,146,304 bytes for 100 / 1,000 / 10,000 input lines (static bound
`peak=2182825090`); a 200-step MCP session under `ulimit -n 32` passes (201
responses, 100 `isError` results, 0 RPC errors, 24,215,552 bytes RSS);
`check-rt-nm` refuses `mcp_run`, `mcp_serve` and `check_summary_print` in
`librt.a`, and the `nm` scans of `librt.a` and `librt-fault.a` find 0 hits
for those three symbols.

Prior gate history. S6 U8 timed full gate (`make check` outside the sandbox
under `guard.py --rss-mb 4096 --timeout 1800`) exited 0 with `gate: 0 failures` and
0 compiler warnings (`check-clang` 13 targets, `check-bearssl-nm`,
`check-rt-nm`) in `440.799 s` wall at `663.8 MB` peak child RSS (`662.6 MB`
polled): 34 examples, 32 parse refusals, 240 check refusals, 14 kit-only
refusals, 1 time hint, 110 evals, 19 B-group files / 290 vectors / 12 ABI
checks, 449 native evals (403 parity, 46 kan, 0 defer, 0 mismatches), 375
native UB modules (0 violations), 375 native UBSan modules (0 reports), 1
build check, 34 IR lowerings, 48 IR refusals, 2 IR golden lowerings, 22 UB
bad rows, 10 spine evals, 37 native IR executables, 41 UB modules, 37 IR
UBSan modules (0 reports), 2114 differential cases (0 mismatches), 18 irrun
smoke rows (0 mismatches), `irrun start` median `1032 us`, 4 `PROBE OK`,
37 DB rows, 54 arm-table rows, 141 run vectors (15 files, 8 peak), 140
both-engine run rows (0 mismatches, 1 eval-only kan row), 139 built exes (2
refusals, 0 mismatches, 4 peak), 139/139 C99 UB scans, 139/139 UBSan run
exes (0 reports, 0 mismatches), `run start` median `1719 us`
(`fsGlobStar`), `librt.a + librt-fault.a ok`, 28/28 DB run/build checks, 3
regression suites passed, 0 dash hits, 0 leftover `http-fixture`. S6 U8
passed all 23 baseline checks and detected all 24 mutations
(`u8-m6 check: OK`). The tests took `189 s` with a peak of
`205 MB`. S5 killed 37/37 mutants plus 7/7
arm-table red controls; S4 killed 41/41 mutants (`p02` and `p04` cover
`REP_CS` greedy order and lower count bound).

The following risks remained at the end of S6.

1. Gate wall time: `440.799 s` in U8 (`636.9 s` in U7, host-load sensitive,
   well above S5's `88.6 s` because of 139 built exes, 139 UBSan exes and
   375 native UBSan modules); keep `--timeout 1800` on `guard.py`.
2. Mach-O `tcc_error` `exit(1)` paths inside `langc build` (for example
   codesign failure) are not covered in the gate.
3. `--db P run` footprint is `+1.9%` (`+4.3 MB`, 225 MiB vs 221 MiB on
   `peakArena`, far below the 545.7 MiB `peak=` bound); the "equal" claim
   is near-equal, not exact.
4. Every Darwin UBSan standalone run link prints `ld: warning: reducing
   alignment of section __DATA,__common from 0x8000 to 0x4000 because it
   exceeds segment maximum alignment` (not a gate failure; do not fix
   without a USER instruction).
5. `test/ubtool.c` named function pointer declarators (U5 r3b gap):
   `is_ptr_cast` accepts named function pointer declarators (mitigated
   because neither `src/c99.c` nor `src/front/gen_lower.c` emits function
   pointers and `test/fronttool.c` rejects `(*` on `gen_lower.c` output).

Risk 1 remained at the end of S7. The gate
wall time is `521.231 s` in S7 U8 (`552.638 s` in U3, `435.741 s` in U4),
because S7 adds 12 built exes, 12 UBSan exes, the serve block and the MCP
blocks; keep `--timeout 1800` on `guard.py`. Risks 2 to 5 did not change.
S7 adds no new residual risk.

Remaining OPEN items (wait on a USER decision; do not start without USER
instruction):

- `test/ubtool.c` named function pointer declarators (S6 U5 r3b gap).
- `REP_CS` multi-entry check (S4 U5b/U7 note: 1 start with many entry
  positions into the same `REP_CS`): OPEN, NOT done (the U7 verifier agent
  was stopped by model safeguards).
- Open S4 working answers Q-S4-21 (a), Q-S4-22 (a) and Q-S4-23 (a) stay in
  force until ruled (pinned by guest vectors).
- S5 U8 recorded choices R-U8-1 to R-U8-14 are built as (a), and R-U8-15
  (fixture route `/redirect` in `test/http-fixture.c`, built as (a)) awaits
  USER confirmation.
- S7 U9 SPEC finding 6 (`src/run/run.c` line 1038 start check exits 126 with
  `RUN_INTERNAL` vs `SPEC.md` exit 125) awaits USER choice.

Slice S7 status (2026-12-10): DONE and committed (`0d606a9`, tree
`41ab311d`). U1 completed the survey. On 2026-12-10 the user chose
option (a) for all 13 questions Q-S7-0 to Q-S7-12. The U1 open item (the MCP
protocol revision list) closed in U6: the server supports `2025-11-25`
(latest) and `2025-06-18`, and an unknown revision string gets the latest
(`docs/MCP.md` section 1). U1 also found 2026-07-28, but safeguards
stopped the reading of its lifecycle pages, so the list does not include
it.

S7 units (Q-S7-0 to Q-S7-12 ruled (a)):

| Unit | Work | Status |
|---|---|---|
| U2 | Rulings dialog (Q-S7-0 to Q-S7-11), then docs (`docs/PLAN.md`, `SPEC.md`, `docs/MCP.md`) | DONE (2026-12-10) |
| U3 | Domain families (`Frame`, `StdinFrame`, `StdinEnd`, `Serve`) and checker (`SERVE_FORM`, `SERVE_BUDGET`, frame and state caps, `serve_entry_info`, `langc check` `serve` line, check refusal rows) | DONE: Q-S7-2 `Type 1` verdict PASS (no `Json` fallback), Q-S7-12 ruled (a), 13 fixtures (252 check refusal rows), 6/6 mutants killed |
| U4 | Runner serve loop (evaluator engine): frame buffer in the world budget, per-step bound reset, `StdinEnd` arm, signals, run vectors | DONE: `test/run/serve.lang`, serve gate block, 8/8 mutants killed |
| U5 | Per-step reclaim: arena and world mark and rewind, state deep copy, `RUN_STATE`, long-session flat-RSS row, native, built and UBSan rows, gate counts | DONE: `src/run/state_copy.c`, `RT_ABI_VERSION 4u`, 12 `Serve` run rows (153 run vectors, 151 built, C99 UB and UBSan rows), 27/27 serve checks |
| U6 | `src/mcp_proto.c`, `$(TCC)` compile target, `test/mcptool.c` under strict UBSan, protocol error rows, pin the MCP protocol revision list | DONE: revisions `2025-11-25` and `2025-06-18` pinned, 256/256 `mcptool` checks |
| U7 | `src/mcp.c` tools (8 query tools plus `check`), `langc [--db P] mcp`, session and CLI parity rows | DONE: 9 tools, 42/42 `mcp` checks, 7/7 mutants killed |
| U8 | Mutation pass, red controls, full timed gate | DONE: 26/26 mutants KILLED, hygiene `fail=0`, gate exit 0 in `521.231 s` at `663.8 MB` |
| U9 | Close: docs, stage, commit message | DONE (committed `0d606a9`) |

Slice S8 status (2026-12-11): DONE and committed (`6c12097`, tree `f9dd192d`, parent `0d606a9`).
U1 completed the survey. On 2026-12-10 and 2026-12-11 the user chose
option (a) for all 14 questions Q-S8-0 to Q-S8-13. S9 U8 supplies the MCP
`check_json` and `fmt` tools requested in Q-S8-8 (a).

S8 units (Q-S8-0 to Q-S8-13 ruled (a)):

| Unit | Work | Status |
|---|---|---|
| U1 | Survey, agent-surface architecture and design questions Q-S8-0 to Q-S8-11 | DONE (2026-12-10) |
| U2 | Docs only: `docs/PLAN.md` sections 1 and 9, `SPEC.md` sections 2 and 7 (`fmt`, `check --json` forms, exit codes, canonical layout rules), `docs/CHECK-JSON.md` | DONE (2026-12-10) |
| U3 | Lexer comment side table; `src/fmt.c`; `langc fmt [--check]`; `test/fmttool.c` (AST equality, idempotence); Makefile | DONE: `lex_source_trivia`, `src/fmt.{h,c}`, `test/fmttool.c`, 4/4 red controls caught |
| U4 | Rewrite the 34 examples with `fmt`; gate blocks: byte fixed point, test and domain sets, same Core hash | DONE: 26 examples rewritten (34/34 canonical, 896/896 Core hashes equal), 176/176 `fmt` checks (`351 / 31` test pin) |
| U5 | `Diag` line and column; `src/check_json.c`; `langc check --json`; hint table; source-derived coverage row | DONE: `errand-check-v1`, 62-code sorted hint table, 77/77 `check --json` checks (moved to 83/83 in U9), 11/11 red controls caught |
| U6 | `SKILL.md`, `examples/skill/g1..g5.lang`, SKILL gate rows; `AGENTS.md`; README table | DONE: `SKILL.md` + 5 graded examples, 40/40 `skill` checks, 10/10 red controls caught |
| U7 | `test/tokens/` twins; pre-tokenizer counter (errand-lang probe, C fallback); `docs/TOKENS.md`; `--verify` row; README pieces column | DONE: Q-S8-12 (a) `test/toktool.c`, 15 pinned twins (`42/42` parity via `make tokens-twins`), `docs/TOKENS.md` (0 drift), 52/52 `tokens` checks (moved to 60/60 in U9), 8/8 red controls caught |
| U8 | Cross-unit mutation pass, hygiene, red controls | DONE: 5 audit fixes (dead export `fmt_term_text` removed, `check-rt-nm` `fmt_*` guards, doc fixes), 18/18 mutants killed, R1 red control killed, Q-S8-13 raised |
| U9 | Q-S8-13 (a) gate rows, docs close (`docs/STATUS.md`, `SPEC.md:3`, `docs/PLAN.md`, `README.md`, `AGENTS.md`), full gate, stage, commit message | DONE (2026-12-11, committed `6c12097`): 4/4 Q-S8-13 probes + 18/18 mutants killed, 176/176 `fmt`, 83/83 `check --json`, 40/40 `skill`, 60/60 `tokens` |

Slice S9 is complete (2026-12-18). The closing commit is `45e305e`.
U2 started on `d022416`.
The implementation is in `446f564` and `72ed84d`. Section 1 gives the
decisions from Q-S9-0 through Q-S9-14, including Q-S9-0b and the later
waiver for Q-S9-4. The counts below apply to each unit at the time of
its tests. See [PORTS](PORTS.md) for current limits and recovery.

| Unit | Work | Status |
|---|---|---|
| U1 | Survey, S9 baseline gate on `6c12097`, design questions Q-S9-0 to Q-S9-12 | DONE (2026-12-11) |
| U2 | Decisions, four probes, `ports/diff.lang`, `ports/runner.lang`, `u2-counts` and `make ports-diff` | Done on 2026-12-11. The original gate passed 27/27 port checks and the separate comparison passed 9/9. The test detected the changed result. Review added output isolation checks and raised the port target to 30. No separate result is available for that 30-check run. |
| U3 | `Entry` fold arena reclamation between fold steps (Q-S9-12 (b)) | DONE (2026-12-11): `ArenaHole` (`base.{h,c}`), `FoldGc` / `PatLog` (`core.h`), `ev_fold_begin` / `ev_fold_step` (`eval.c`, `ops.c`), `pat_log` (`pattern.c`), `run_fold_compact` (`state_copy.c`), native `rt_fold_begin` / `rt_fold_step` (`RT_ABI_VERSION 5u`, `rt_abi.h`, `gen_lower.c`, `native.c`), 9 `test/run/foldgc.lang` vectors (162 total, 160 built/UB/UBSan, 7 built peak), 4/4 mutants killed, P3 flat RSS across N=250,000 and N=500,000 |
| U4 | Hook protocol, `agent-type-guard` and the shadow runner | The 33 checks on 23 invocations and the 88 comparison cases passed in all three modes. The original port had 49 `Path` proofs. The runner had 13 proofs and passed 7 tests. The gate passed 64/64 port checks and the comparison passed 15/15. All three modes detected the changed result. The installation on 2026-12-11 is historical. See U11 for the final change. |
| U5 | Port `kit-gate-head` (`lend-lang/test/gate.sh`) with two isolated test kits | DONE (2026-12-11). The port has 92 `Path` laws. The stub and the case runner use errand-lang. Eval, native and the built executable each passed 21/21 cases with `checkExpect` and `diffLive`. Each form detected the wrong kit list. The gate has 107 port checks. `make ports-diff` has 23 checks. For parity with `old/gate.sh`, the port keeps two source weaknesses and does not harden them. `evalOk` uses a prefix match on a pipe-joined key (so stdout with a pipe or any stderr first line on non-trap rows passes), and expectation files skip a last row with no final newline. |
| U6 | Port `prefer-rg-sd` part 1 (shell command parser and classifier) | DONE (2026-12-13; review fixes 2026-12-14). The port has 369 `Path` laws. Eval, native and the built executable each passed 104 cases (31 source and 73 synthetic) against saved results and the frozen hook. Each form detected all 51 wrong replies in the mutation test. The gate has 129 port checks (including permanent negative stdout, deny-exit, and non-object root-exit checks). `make ports-diff` has 36 live checks. Q-S9-13 and Q-S9-14 apply to the classifier. |
| U7 | Full `prefer-rg-sd` hook and shadow | All 371 cases passed in each mode. All 45,240 private replays agreed. All 26 live comparisons matched. The Bash group now runs the Errand hook. See [PORTS](PORTS.md) for limits and recovery. |
| U8 | MCP `check_json`, `fmt` and `serverInfo` version `0.9.0` | 294 protocol checks and 42 session checks passed. |
| U9 | Port comparisons and weekly counts | The gate checks 4 port pairs and 7 weekly cases. See [TOKENS](TOKENS.md) and [PORTS](PORTS.md). |
| U10 | CLI and skill installers and Write reminder | Temporary home tests passed. The CLI link, Claude and Codex skills, Codex instruction and Claude Write reminder are installed. The `errand` link did not change. Gemini uses its existing skill and rule. |
| U11 | Mutation tests, controls, full gate and hook changes | All 14 controls detected the changes. All restored cases passed. Bash completed its live observation period. The user waived this period for Task and Agent. The installed guard passed 111 saved cases, 111 independent reference comparisons, 10 direct pairs and 9 isolated observer checks before and after the change. No live agent comparison took place. |
| U12 | Documentation, final checks and review | The gate passed 176/176 S9 checks and three regression suites. The separate `make ports-diff` target passed 36/36 checks. All 371 full Bash cases passed in each of the three modes. See [PORTS](PORTS.md) for known differences and comparison limits. |

Slice S10 passed its local acceptance checks on 2026-12-18.
Q-S1-12 still applies.
On 2026-12-18 the user set the price of each x402 call to USD 0.02.
Payment addresses remain placeholders. Local preview is free.
See [SERVICE](SERVICE.md) for the supported subset, controls and limits.

| Unit | Work | Local result |
|---|---|---|
| U1 | Baseline | The starting commit is the S9 closeout, `45e305e` |
| U2 | Errand laws | The policy covers routes, the fixed price, access and caps. The port laws define the literal output subset |
| U3 | HTTP host and tools | The server quotes three tools on loopback. Preview uses the guest checker and an explicit read-only database. Only a test fixture supplies a facilitator |
| U4 | Discovery | The account-wide funding default stays in force. The five local files include an inactive plan and a draft entry for the stdio server |
| U5 | Documentation and tests | `make check-service` checks the laws, five discovery files and 14 invalid command lines. The CLI and sanitizer runs each check 58 HTTP responses. Seven use a test facilitator. The full gate includes this target |

The CLI cannot settle payments. Get separate approval for live payments,
distribution, deployment and registry publication. S11 covers measurement.

## 10. Open questions for S1

The user decided all 13 S1 questions on 2026-12-06. See section 1.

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
- Q-S1-11. Option (b) originally authorized installation in S9 without
  a separate user step. The later S9 decisions require approval for each
  live change. See section 1.
- Q-S1-12 (A1). RULED (a): account-wide `MavenRain/.github/FUNDING.yml`
  and placeholder values until the USER gives them; registry listing waits
  on a USER go-ahead.
- Q-S1-13 (B11). RULED (b): a native HTTP client (a TLS library built by
  tcc).

The user decided all four S2 questions on 2026-12-06. See section 1.

- Q-S2-1 (R4, Q-S1-3 (b)). RULED: "Strict W form" for user W-type families
  with function fields.
- Q-S2-2 (R1). RULED: "Host tool limit" for `EVAL_FUEL` and `EVAL_DEPTH`.
- Q-S2-3 (R4). RULED: "Path replaces Eq".
- Q-S2-4 (Q-S1-8 (a)). RULED: "1bcab14 + 3 S4 fixes" for the port source.

The user decided all four S3 questions on 2026-12-06. See section 1.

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

The user decided all 21 questions Q-S4-0 to Q-S4-20 on 2026-12-07.
See section 1. Q-S4-8 superseded Q-S4-6 (b) (text
patterns by denotation, `docs/PATTERNS.md`). O14 is RULED for S4 groups B1
to B5 and B10 (Q-S4-1 (a), Q-S4-20 (a)).

Open items from S4 (awaiting USER ruling; working answers (a) pinned by
guest vectors):

- Q-S4-21 (B4): empty iterations in bounded `between` extras vs unbounded
  loops; working answer (a) keeps unbounded loops dropping 0-width
  iterations while mandatory lower copies and bounded `between` extras may
  match empty.
- Q-S4-22 (B4): `ignoreCase` homomorphism under `anyCharExcept` and
  negative lookarounds; working answer (a) distributes ASCII case closure
  inside before complement or negation.
- Q-S4-23 (B5): `src/front/json.c` returns `jsonBadSurrogate` at the high
  surrogate offset when input ends inside the second `\u` escape; working
  answer (a) keeps this behavior and pins it in
  `test/eval/b5-json.lang t_u8_surrogate_trunc_second_u`.
- `REP_CS` multi-entry check (S4 U5b/U7 note): OPEN, NOT done (U7 verifier
  agent stopped by model safeguards); waits on a USER decision.

The user chose option (a) for Q-S5-0 to Q-S5-11 on 2026-12-07 and
2026-12-08. See section 1. These decisions closed O14 for B6 to B9
and B11, O20 (BearSSL 0.6) and O21 (the `Interrupt` handler arm and
bounded cleanup fuel).

- Q-S5-0: base S5 on USER S4 commit `bf41526`.
- Q-S5-1 (B11, O20, Q-S1-13 (b)): BearSSL 0.6 vendored portable C subset
  built by TinyCC with 0 warnings and 0 OS calls in runtime objects.
- Q-S5-2 (E-10, O21, Q-S1-7 (b)): static `entryOnInterrupt : Interrupt ->
  Script ExitCode` (`Interrupt` replaces `Signal`, C1) and bounded cleanup
  fuel (`RUN_CLEANUP_FUEL_MAX = 256`, `RUN_CLEANUP_WALL_MS = 5000`, C2).
- Q-S5-3 (O14 for S5): opaque C-core carriers plus domain sums, 26-ctor
  `Script A`, and `Entry`.
- Q-S5-4 (O6): declared world-byte budget, static `peak = budget +
  RUN_FIXED_BYTES` (`2182820994`), `sh_mmap` reservation and world ledger.
- Q-S5-5: `langc run` evaluator runner + 34-call OS shim + `build/langc-fault`
  + arm-table gate row.
- Q-S5-6 (C3, C4): one capped `readStdin` in S5; `StdinStream` cocell stays
  in S7.
- Q-S5-7: `systemTrust` (`SSL_CERT_FILE` or fixed path list) plus explicit
  `trustAnchorsOfPem`.
- Q-S5-8 (C6): B7 guest names `procRun` and `procPipe`.
- Q-S5-9: `scriptBind` as C op `OP_SCRIPT_BIND` with flat continuation queue.
- Q-S5-10: `fsCopy` self-copy `sh_stat` guard returns `resOk FsErr Unit unit`.
- Q-S5-11: keep `RUN_TEMPDIRS_MAX = 64` and reconcile `RUN_TEMPDIR_TABLE_BYTES`
  (66560) and `RUN_SWEEP_STACK_BYTES` (17408) in `RUN_STATIC_BYTES` (734338).

Open S5 item awaiting USER confirmation:

- R-U8-15 (U8 fixture): `test/http-fixture.c` adds route `/redirect` (302,
  `Location: /ok`, no body) for `httpRedirectNotFollowed`; built as (a).
  U8 also implemented option (a) for R-U8-1 to R-U8-14.

The user chose option (a) for all 21 questions Q-S6-0 to Q-S6-20 on
2026-12-09. See section 1. This closed O17 (original S6 link, superseded
by the TinyCC build in `SPEC.md`). At the time, `$(CC)` linked `build/langc`
and `build/langc-fault` with `libtcc.a`, `build/probe/sqlite3-cc.o` and
`build/bearssl-cc/libbearssl.a`.

- Q-S6-0 to Q-S6-11: Value-model C99 over shared `Value` heap with
  `CLOS_NATIVE` arm; defunctionalized closures (no function pointers); O17
  `$(CC)` link; dual runtime compilation (`-nostdlib` explicit symbol table
  for `run`, ELF `librt.a` for `build`); `RUN_TCC_BYTES` within
  `RUN_BASE_BYTES`; native `run_grant` fuel and `EVAL_DEPTH` guard; loops
  with arena post-order stack for folds/unfold; hidden `--engine eval`
  oracle; `test/ubtool.c` + strict UBSan; staged U3 Wasm removal + u64 IR
  fast path; file and `--db PATH` forms; type/proof/cubical erasure with
  `NATIVE_REFUSE_KAN` for residual Kan ops.
- Q-S6-12: `runStuck` eval-only `RUN_STUCK` row (native exits 126
  `NATIVE_REFUSE_KAN`); other 140 vectors run on both engines.
- Q-S6-13 to Q-S6-16: 2-arg IR `build` kept and single-entry / `--db`
  `build` restricted to `Entry` (`RUN_ENTRY` exit 1); `librt.a` +
  `librt-fault.a` archives with `check-rt-nm`; DB exact-name-first then
  >= 4 hex prefix lookup with transitive closure export; `foldNat`/`foldList`
  exported as `fold`.
- Q-S6-17 to Q-S6-20: U8 gate rows `deepFold`, `fieldOrder`, `spin`,
  bounded-alarm `burnOn`, and U7 R1..R8 promoted into the unified 24-mutant
  runner.

Carried OPEN items (wait on a USER decision; do not start without USER
instruction):

- `test/ubtool.c` named function pointer declarators (S6 U5 r3b gap).
- `REP_CS` multi-entry check (S4 U5b/U7 note).
- Q-S4-21 (a), Q-S4-22 (a) and Q-S4-23 (a) (S4 working answers).
- R-U8-15 (S5 U8 fixture route `/redirect`).

Open questions for later slices: none new; S7 carries dual cocells, stdin
streams and `langc mcp`.
