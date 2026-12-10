# Host capability probe: tcc-wasm

Date: 2026-12-06. Host tree: `/Users/oobi/Documents/errand-lang` at e207023
(tree 0e35dadb), read only; the S1 edit to `docs/PLAN.md`, the S1 probe
sources and `vendor/sqlite/` were not committed. Driver: `build/langc`
(built 2026-12-06; `make -q build/langc` gave 0). Other work loaded the
machine (load average 23.28 at the start, 21.05 at the end), so each wall
time is an upper bound.

Status 2026-12-10 (S7 complete, staged): S7 added the `Serve` streaming
cocell (`Frame`, `StdinFrame`, `StdinEnd`, `Serve`), per-step arena and
world reclaim with state deep copy (`src/run/state_copy.c`,
`RT_ABI_VERSION 4u`, `RUN_STATE` exit 125), `langc [--db PATH] mcp`
(`src/mcp_proto.c`, `src/mcp.c`, `docs/MCP.md`), `build/mcptool` and
`build/mcp.tcc.o` (section 14). U8 timed full gate (`make -j 2 check`):
`521.231 s` wall, `663.8 MB` child peak RSS, 0 failures, 0 warnings.

Status 2026-12-10 (S6 complete, committed at b648347): S6 removed the seeded Wasm writer
and its tools (14 paths; `node`, `wasm-validate`, `wasm-objdump` and
`wat2wasm` removed from `PIN` and `test/gate.sh`; Q-S1-9 (a)), linked
`build/langc` and `build/langc-fault` with `$(CC)` plus `libtcc.a`,
`build/probe/sqlite3-cc.o` and `build/bearssl-cc/libbearssl.a` (O17,
Q-S6-2 (a)), added UB-free C99 lowering (`src/c99.c`,
`src/front/gen_lower.c`), libtcc execution (`src/native.c`), ELF runtime
archives (`build/rt/librt.a`, `build/rt/librt-fault.a`,
`RT_ABI_VERSION 3u`), and `test/ubtool.c` plus strict UBSan (section 13).
U8 timed full gate: `440.799 s` wall, `663.8 MB` child peak RSS, 0 failures,
0 warnings. Sections 1 to 10 stay as the S1 seed baseline.

Status 2026-12-07 (S5 U2 complete): S5 U2 pinned and vendored the portable C
subset of BearSSL 0.6 (`vendor/bearssl/`, 255 `.c` files, 15 headers and
`LICENSE.txt`, 0 source patches, `PIN`), ran the BearSSL X.509 and crypto
self-tests with TinyCC, and added `probe/tls-probe.c` (`make probe-tls`,
section 12). All four capability probes print `PROBE OK` in `make check`
(0 failures, base refusal/vector/db counts unchanged).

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

## 12. Slice S5 TLS probe (TinyCC compiler facts and BearSSL 0.6)

### 12.1 TinyCC (`-std=c99`) compiler facts on AArch64 Darwin

Measured with the pinned compiler `/Users/oobi/.local/bin/tcc` (`tcc version
0.9.28rc 2026-09-04 mob@0fb54300 (AArch64 Darwin)`), using standalone C99 test
files (`errand-lang-work/s5/u2/run_ccfacts.sh`):

- Predefined macros: `__TINYC__=928`, `__GNUC__=4`, `__GNUC_MINOR__` undefined,
  `__clang__` undefined, `__STDC_VERSION__=199901`, `__aarch64__=1`,
  `__arm64__=1`, `__LP64__=1`, `__BYTE_ORDER__=1234`,
  `__ORDER_LITTLE_ENDIAN__=1234`, `__SIZEOF_INT128__` undefined, `__APPLE__=1`,
  `__MACH__` undefined, `__unix__=1`. Sizes: `sizeof(long)=8`,
  `sizeof(void *)=8`, `sizeof(unsigned long long)=8`.
- Probe-forced macro fact: because TinyCC defines `__APPLE__=1` and `__unix__=1`
  but leaves `__MACH__` undefined, BearSSL `src/inner.h` does not auto-enable
  `BR_USE_URANDOM` (which tests `defined __APPLE__ && defined __MACH__`).
  Passing `-DBR_USE_URANDOM=1 -DBR_USE_UNIX_TIME=1` (official `src/config.h`
  overrides) enables `/dev/urandom` seeding and `time()` without patching
  BearSSL source.
- `__attribute__`: `unused`, `aligned(16)` and `packed` compile and run
  (`aligned_mod16=0`, `packed_sizeof=5`).
- Inline assembly: `__asm__ volatile("" : "+r"(x) : : "memory")` and
  `__asm__ volatile("nop")` compile and run cleanly.
- Atomics: C11 `<stdatomic.h>` (`_Atomic int`, `atomic_fetch_add`,
  `atomic_load`) compiles and runs under `-std=c99` (`prev=10 cur=15`).
  Legacy `__sync_add_and_fetch` fails link (`unresolved reference to
  '___sync_add_and_fetch'`). GCC `__atomic_add_fetch` / `__ATOMIC_SEQ_CST`
  fails compile (`'__ATOMIC_SEQ_CST' undeclared`).
- Thread-local storage: both `_Thread_local` and `__thread` compile with exit 0
  and 0 warnings, then crash at runtime with `SIGSEGV` (exit 139) on AArch64
  Darwin. Do not use thread-local storage in TinyCC-compiled code.
- 64x64 to 128-bit multiply: portable C99 32x32 decomposition compiles and
  passes max and hex test vectors (`0xffffffffffffffff^2` and
  `0x0123456789abcdef * 0xfedcba9876543210 = 0x0121fa00ad77d7422236d88fe5618cf0`).
  Direct `__uint128_t` conversion fails compile (`cannot convert 'unsigned long
  long' to 'struct __uint128__'`).

### 12.2 BearSSL 0.6 pin, portable C subset and self-tests (Q-S5-1 (a))

- Archive pin (`PIN`): `https://www.bearssl.org/bearssl-0.6.tar.gz`, 765094
  bytes, SHA3-256
  `a7ec7cb6b349fe9f85fe7558bc19b216094b70a2ec8e701e7e2bbca3a9439917`, SHA-256
  `6705bba1714961b41a728dfc5debbe348d2966c117649392f8c8139efc83ff14`. Upstream
  published hash on `bearssl.org`: `NOT FOUND` (the SHA-256 matches FreeBSD
  FreshPorts and Carbs Linux records).
- Vendored portable C subset in `vendor/bearssl/`: 271 files (255 `.c`, 13
  public headers in `inc/`, `src/config.h`, `src/inner.h`, `LICENSE.txt`;
  2412 KiB on disk; 0 source patches; 0 em-dash or en-dash characters).
  Excluded: 22 hardware/128-bit `.c` files (`ghash_pclmul.c`, `ghash_pwr8.c`,
  `i62_modpow2.c`, `rsa_i62_*.c`, `aes_pwr8*.c`, `aes_x86ni*.c`,
  `chacha20_sse2.c`, `poly1305_ctmulq.c`) and 8 T0 generator `.t0` files.
- Compile flags (`BEARSSL_FLAGS` in `Makefile`):
  `-DBR_INT128=0 -DBR_UMUL128=0 -DBR_AES_X86NI=0 -DBR_SSE2=0 -DBR_RDRAND=0 -DBR_POWER8=0 -DBR_ARMEL_CORTEXM_GCC=0 -DBR_LE_UNALIGNED=0 -DBR_BE_UNALIGNED=0 -DBR_USE_URANDOM=1 -DBR_USE_UNIX_TIME=1`.
- Per-file compile check (`errand-lang-work/s5/u2/step4_build.sh`):
  - `tcc -std=c99 -Wall`: 255/255 OK, 0 errors, 0 warnings (`libbearssl.a`
    packed with `tcc -ar rcs`, 929906 bytes; 255 `.o` files sum to 902446 bytes).
  - `cc -std=c99 -Wall -Wextra`: 255/255 OK, 0 errors, 0 warnings (`ar rcs`,
    727936 bytes).
- Self-tests built and run with TinyCC (`errand-lang-work/s5/u2/step5_selftest.sh`):
  - `test_x509`: exit 0, 53/53 X.509 tests OK (including RSA, EC P-256/384/521,
    dates, names, wildcards, bad signatures and policies).
  - `test_crypto all` (linked against the 255-file `libbearssl_tcc.a` plus
    test-only null stubs for the 13 disabled hardware/i62 query functions):
    exit 0, 70/70 portable suites passed (`done.`), 13 excluded hardware/i62
    suites reported `UNAVAILABLE`.

### 12.3 Handshake probe, sandbox loopback result and measurements (`probe/tls-probe.c`, `make probe-tls`)

Goal: load an explicit test CA from PEM bytes (`probe/tls-ca.crt.txt`, not
`.pem` because the sandbox denies reads of `*.pem`), run a TLS 1.2 client and
server in one process (EC P-256, zero `malloc`) over memory buffers and over a
loopback TCP socket (`127.0.0.1`), and verify two negative controls (wrong
trust anchor and wrong host name) plus a 1-byte CA mutation red control.

- Build (`Makefile`): `make -j 2 build/probe/tls-probe` compiles all 255
  BearSSL `.o` files with `tcc -std=c99 -Wall -Werror $(BEARSSL_FLAGS)`, packs
  `build/probe/libbearssl.a`, and links `build/probe/tls-probe` (349840 bytes;
  `cc` build 276688 bytes; `check-clang` passes with 0 warnings). Clean build
  time under `probe/guard.py`: 2.679 s wall, 14.7 MB peak polled, 6.7 MB peak
  child.
- Run line: `build/probe/tls-probe probe/tls-ca.crt.txt` -> exit 0,
  `PROBE OK tls bearssl-0.6 mem ok loopback ok ctrl-ta 62 ctrl-host 56`.
  (`62` = `BR_ERR_X509_NOT_TRUSTED`; `56` = `BR_ERR_X509_BAD_SERVER_NAME`.)
- Red control: changing 1 byte in line 5 of `probe/tls-ca.crt.txt` (`ABB6mtbw`
  to `ABB7mtbw`, byte offset 246) gives exit 1 and `PROBE FAIL mem-handshake 62`.
- Sandbox loopback finding: running the `tcc`-built probe from `/tmp` inside
  the standard sandbox shows:
  - `--mem-only` (PEM load, `/dev/urandom`, memory handshake and both controls)
    succeeds with exit 0 (`PROBE OK tls bearssl-0.6 mem ok loopback skip
    ctrl-ta 62 ctrl-host 56`).
  - Loopback TCP `bind(127.0.0.1:0)` and `listen()` succeed, but
    `connect(127.0.0.1:<port>)` fails with `EPERM` (`errno 1`, probe code
    `-3001`). Outside the sandbox, loopback TCP succeeds. U8 loopback TLS tests
    and `make check` therefore require loopback connect permission.
- BearSSL static context and buffer sizes (the TLS fixed runner constant of
  Q-S5-4 (a); zero `malloc` in BearSSL):
  - `sizeof(br_ssl_client_context)` = 3720 bytes
  - `sizeof(br_ssl_server_context)` = 4128 bytes
  - `sizeof(br_x509_minimal_context)` = 3168 bytes
  - `BR_SSL_BUFSIZE_MONO` = 16709 bytes (`client_total_mono` = 23597 bytes)
  - `BR_SSL_BUFSIZE_BIDI` = 33178 bytes (`client_total_bidi` = 40066 bytes,
    `server_total_bidi` = 37306 bytes)
- Handshake time (10 standalone runs, wall clock; full run executes 4 TLS
  handshakes: 1 memory, 1 loopback, 2 controls):
  - `tcc` full: min 51.78 ms, median 60.43 ms, max 95.28 ms
  - `tcc --mem-only` (3 handshakes): min 34.15 ms, median 40.99 ms, max 50.61 ms
  - `cc` full: min 45.18 ms, median 53.20 ms, max 60.46 ms
- Peak resident memory:
  - Full probe (mem + loopback + 2 controls) under `probe/guard.py`: 1.7 MB
    peak polled, 1.7 MB peak child (`ru_maxrss`), 0.294 s wall.
  - `--mem-only` probe under sandboxed `/usr/bin/time -l`: 1769472 bytes
    maximum resident set size (1.69 MiB), 1196416 bytes peak memory footprint.

### 12.4 S5 U4 to U9 runtime, Darwin header and peak measurements

- **BearSSL 0.6 runtime object set (`build/bearssl-run/libbearssl.a`, U8)**:
  TinyCC builds a second object set of the 255 vendored BearSSL `.c` files
  with `BEARSSL_RUN_FLAGS` (`BEARSSL_FLAGS` with `-DBR_USE_URANDOM=0
  -DBR_USE_UNIX_TIME=0`), 0 warnings. `nm` audit
  (`errand-lang-work/s5/u8/nm-bearssl-run.log`, `S5U8 NM OK`): 255 ELF
  objects, 889 defined symbols, and only 5 external undefined libc memory
  and string symbols (`_memcmp`, `_memcpy`, `_memmove`, `_memset`,
  `_strlen`), confirming 0 direct OS calls in the runtime library. The S5
  runner injects 32 bytes of `/dev/urandom` entropy via `sh_open`/`sh_read`
  and `br_ssl_engine_inject_entropy`, and wall time via `sh_clock_gettime`
  and `br_x509_minimal_set_time`. `build/langc`, `build/langc-fault`,
  `build/fronttool`, `build/pathtool` and `build/dbtool` link
  `build/bearssl-run/libbearssl.a`; `build/probe/tls-probe` and
  `build/test/http-fixture` continue to link `build/probe/libbearssl.a`.
- **Darwin `_POSIX_C_SOURCE 200809L` header visibility findings**: compiling
  `src/run/*.c` under `-std=c99` with `#define _POSIX_C_SOURCE 200809L`
  (without `_DARWIN_C_SOURCE`) hides four Darwin definitions that exist in
  the OS headers:
  1. `mkdtemp` prototype: declared explicitly in `src/run/shim.h`.
  2. `MAP_ANON` (`0x1000`): guarded under
     `#if !defined(MAP_ANON) && defined(__APPLE__)` in `src/run/shim.h`.
  3. `O_NOFOLLOW` (`0x00000100`): guarded under
     `#if defined(__APPLE__) && !defined(O_NOFOLLOW)` in `src/run/cmd_fs.c`.
  4. `EHOSTDOWN` (`64`): discovered during U9 mutation testing because
     `#ifdef EHOSTDOWN` silently compiled out in `src/run/cmd_http.c` and
     `src/run/shim.c`; guarded under
     `#if !defined(EHOSTDOWN) && defined(__APPLE__)` in `src/run/shim.h`.
- **Final S5 peak memory constants (`src/run/run.h`, Q-S5-4 (a), Q-S5-11 (a))**:
  - `RUN_BASE_BYTES` = 33554432 (32 MiB)
  - `RUN_ARGS_BYTES` = 1048576 (1 MiB)
  - `RUN_ARENA_BYTES` = 536870912 (512 MiB)
  - `RUN_STATIC_BYTES` = 734338 (`RUN_TLS_BYTES` 40066 +
    `TRUST_SCRATCH_BYTES` 262144 + `TRUST_TABLE_BYTES` 16384 +
    `RUN_IO_SCRATCH_BYTES` 65536 + `RUN_PATH_SCRATCH_BYTES` 4096 +
    `RUN_TEMPDIR_TABLE_BYTES` 66560 + `RUN_SWEEP_STACK_BYTES` 17408 +
    `RUN_SPAWN_SCRATCH_BYTES` 262144)
  - `RUN_FIXED_BYTES` = 572208258 (`peak = budget + 572208258`, checked with
    C99 static assertions on the static runner tables).
- **Darwin AArch64 `/usr/bin/time -l` measurements (U7, outside sandbox;
  `/usr/bin/time -l` fails inside the sandbox)**:
  - `peakEmpty` (budget 0, peak 572208258): 14565376 B (initial run
    14761984 B; plus 8 MiB stack = 23150592 B, below `RUN_BASE_BYTES` =
    33554432 B).
  - `peakOver` (budget 4096, peak 572212354): 13647872 B.
  - `peakArena` (budget 0, 100 steps, peak 572208258): 236044288 B (0.74 s).
  - `peakFull` (budget 671088640, peak 1243296898): 703447040 B (0.20 s).
  - `runCommands` (1000000 commands, `RUN_COMMANDS`): 437485568 B (0.23 s).
  - `runOom` (`RUN_OOM`): 482181120 B (0.08 s).
  - `runFuel` (one 20000000-step body grant, `RUN_FUEL`): 20332544 to
    20365312 B (0.01 to 0.02 s).
  - `runDepth` (`RUN_DEPTH`): 20824064 B; `bindLeft1000`: 16662528 B;
    `langc check test/run/fs.lang`: 16760832 B; `fsRoundTrip`: 18710528 B.
- **Darwin anonymous `mmap` reservation limit**: `sh_mmap` reserves
  `budget + (RUN_ARENA_BYTES - A0)` bytes of address space without
  pre-touching pages, bounding runner memory below `budget + 572208258`
  without forcing RSS to equal the full bound on every run (`SPEC.md`
  section 6.2).

## 13. Slice S6 native backend, runtime archives and gate measurements

Slice S6 (USER rulings Q-S6-0 to Q-S6-20, all (a)) removes Wasm and builds
the C99/libtcc native backend (`SPEC.md` section 7).

### 13.1 O17 host build and Wasm removal (Q-S6-2 (a), Q-S6-9 (a))

- **O17 `$(CC)` link**: because `libtcc.a` holds Mach-O arm64 objects
  (section 11.1), `$(CC)` links `build/langc` and `build/langc-fault` with
  `libtcc.a`, `build/probe/sqlite3-cc.o`, and `build/bearssl-cc/libbearssl.a`
  (255 portable C files compiled with the same `-DBR_USE_URANDOM=0
  -DBR_USE_UNIX_TIME=0` flags as `build/bearssl-run/libbearssl.a`).
- **`check-bearssl-nm`**: `Makefile` verifies 0 OS calls in both
  `build/bearssl-run/libbearssl.a` (external symbols limited to `_memcmp`,
  `_memcpy`, `_memmove`, `_memset`, `_strlen`) and
  `build/bearssl-cc/libbearssl.a` (same 5 plus Darwin `___memcpy_chk`,
  `___memmove_chk`, `___memset_chk`, `___stack_chk_fail`,
  `___stack_chk_guard`).
- **TinyCC targets**: standalone tools (`fronttool`, `pathtool`, `ubtool`,
  `dbtool`, `http-fixture`), the ELF runtime archives (`librt.a`,
  `librt-fault.a`) and the `sqlite`, `hash` and `tls` probes stay on
  `$(TCC)` (with `build/probe/sqlite3.o` and
  `build/bearssl-run/libbearssl.a`); `libtcc-probe` stays on `$(CC)`.
- **Wasm removal**: S6 deletes 14 Wasm paths (`src/wasm.c`, `src/wasmop.h`,
  `test/notraptool.c`, `test/run-wasm.mjs` and the 10 files under
  `test/notrap/bad/`) and removes `node`, `wasm-validate`, `wasm-objdump`
  and `wat2wasm` from `PIN` and `test/gate.sh`.

### 13.2 `RUN_TCC_BYTES` and start-time measurements (Q-S6-4 (a))

- **`RUN_TCC_BYTES`**: `langc run` compiles and relocates its C99 module in
  memory (`TCC_OUTPUT_MEMORY`, `-nostdlib`, explicit runtime symbol table)
  before `run_reserve`. `src/run/run.h` sets `RUN_TCC_BYTES = 4194304` (4
  MiB) inside `RUN_BASE_BYTES = RUN_PROC_BYTES (29360128) + RUN_TCC_BYTES
  (4194304) = 33554432`, so `RUN_FIXED_BYTES = 572208258` and all `peak=`
  lines stay unchanged.
- **Measured libtcc delta**: for the largest `test/run` entry
  (`test/run/fs.lang` `fsGlobStar`, 88,899 bytes of emitted C), the
  in-process libtcc compile and relocate delta is approximately 1.8 MB
  (below the 4 MiB cap).
- **Start-time medians (U8 gate, `errand-lang-work/s6/u8/gate-u8.log`)**:
  `irrun start` over 37 IR files: median `1032 us`. `run start` for
  `test/run/fs.lang fsGlobStar` (9 reps): median `1719 us`.

### 13.3 ELF runtime archives, binary sizes and peak RSS / DB footprint (U7, Q-S6-3 (a), Q-S6-14 (a))

Measurements from `errand-lang-work/s6/u7/u7-close.md` section 3
(`/usr/bin/time -l` on macOS):

- **Runtime archives**: `$(TCC)` builds `build/rt/librt.a` (clean, linked by
  `langc`, 1,590,054 B) and `build/rt/librt-fault.a` (7 fault-shim
  `src/run/*.o` plus shared front/BearSSL objects, linked only by
  `langc-fault`). `make check-rt-nm` checks `rt_run_standalone`,
  `run_entry`, `U rt_module_apply(rt_main.o)`, 0 fault-shim symbols in
  `librt.a`, and 0 compiler/SQLite/libtcc/domain symbols in either archive.
  `src/run/rt_main.c` checks `RT_ABI_VERSION 3u` (`meta[8]`).
- **Binary sizes**: `env.lang:hello` exe `818992 B`; `fs.lang:fsGlobStar`
  exe `873952 B`; `build/langc` `2672920 B`; `build/rt/librt.a` `1590054 B`.
- **`langc build` compile peak**: 14 to 20 MiB (`hello` 14 MiB max RSS;
  `fsGlobStar` 16 MiB max RSS / 15 MiB footprint; peak vectors 14 to 20
  MiB).
- **Peak vectors (built exe vs `langc run` vs `peak=`)**:

| Vector | `peak=` (B) | Built exe footprint | `langc run` native footprint | `langc run` eval footprint |
|---|---|---|---|---|
| `peakEmpty` | 572208258 | 1 MiB | 9 MiB | 8 MiB |
| `peakFull` | 1243296898 | 653 MiB | 667 MiB | 663 MiB |
| `peakArena` | 572208258 | 209 MiB | 221 MiB | 220 MiB |
| `peakOver` | 572212354 | 1 MiB | 10 MiB | 8 MiB |

  On all 4 peak vectors the built executable footprint stays below
  `langc run` and below `peak=`.
- **`--db P run` footprint vs file mode**: on `peakArena`,
  `langc --db P run peakArena` measured 225 MiB footprint (140 MiB max RSS)
  against 221 MiB footprint (203 MiB max RSS) in file mode: `+4.3 MB`
  (`+1.9%`, near-equal, well below the 545.7 MiB `peak=` bound). The SQLite
  handle and export arena are freed before `front_load`, but freed heap
  pages stay counted in macOS footprint.

### 13.4 U8 full gate wall/RSS, UBSan column and Darwin alignment warning (`errand-lang-work/s6/u8/gate-u8.log`)

- **Full timed gate**: `make check` outside the sandbox under
  `guard.py --rss-mb 4096 --timeout 1800` exited 0 with `gate: 0 failures`
  and 0 compiler warnings in `440.799 s` wall (host-load sensitive; U7
  baseline was `636.9 s`, S5 baseline `88.6 s`), peak RSS `663.8 MB` child
  (`662.6 MB` polled).
- **UB scan (`test/ubtool.c`) and strict UBSan (Q-S6-8 (a))**: strict
  UBSan flags `-std=c99 -fsanitize=undefined,integer
  -fno-sanitize=unsigned-integer-overflow,unsigned-shift-base
  -fno-sanitize-recover=all` run over emitted C plus `src/` runtime with
  unsanitized `build/bearssl-cc/libbearssl.a`: `ub modules: 41 checked`,
  `ub bad rows: 22 checked`, `ubsan: 37 modules, 0 reports`,
  `native ub: 375 modules, 0 violations`, `native ubsan: 375 modules, 0
  reports`, `build c99 ub: 139/139 entries passed`, and
  `run ubsan: 139/139 exes passed, 0 reports, 0 mismatches`.
- **Darwin UBSan run link alignment warning**: every UBSan standalone run
  link on Darwin prints `ld: warning: reducing alignment of section
  __DATA,__common from 0x8000 to 0x4000 because it exceeds segment maximum
  alignment`. This is a known Darwin linker warning, not a gate failure,
  and stays untouched without a USER instruction.

## 14. Slice S7 serve loop, MCP server and gate measurements

S7 measurements on the same host (AArch64 Darwin), from
`errand-lang-work/s7/u8/` (U8 close, 2026-12-10).

- **Long-session flat RSS (`serveLongRss`, Q-S7-4 (a))**: the built
  executable of `serveLongRss` (`test/run/serve.lang`) reads 100, 1,000
  and 10,000 input lines with a resident set size of 2,129,920, 2,146,304
  and 2,146,304 bytes (2.03 MiB, 2.05 MiB and 2.05 MiB). The static bound
  of the definition is `peak=572212354`. The RSS stays flat while the
  input grows 100 times.
- **MCP session under a low descriptor limit (Q-S7-10 (a))**: a 200-step
  `langc mcp` session under `ulimit -n 32` exits 0 with 201 responses, 100
  `isError` results, 0 RPC errors and 0 unexpected stderr output at
  24,215,552 bytes RSS (23.09 MiB).
- **Runtime archive hygiene**: `check-rt-nm` refuses the symbols
  `mcp_run`, `mcp_serve` and `check_summary_print` in `librt.a`.
  `check-rt-nm`, `check-bearssl-nm` and the `nm` scans of `librt.a` and
  `librt-fault.a` give 0 hits for those three symbols, and the two archive
  mutants of the U8 mutation pass (`M25_rt_mcp_run`,
  `M25_rt_check_summary_print`) turn the check red.
- **TinyCC targets**: `$(TCC)` builds `build/mcptool` from
  `test/mcptool.c`, `src/mcp_proto.c` and `src/front/json.c`, and compiles
  `src/mcp.c` to `build/mcp.tcc.o` (compile only). `src/mcp_proto.c` and
  `src/mcp.c` are in `SRC`, which `$(CC)` links. `mcptool` passes 256/256
  checks.
- **Full timed gate (`errand-lang-work/s7/u8/gate.log`)**: `make -j 2
  check` outside the sandbox under `guard.py --rss-mb 4096 --timeout 1800`
  exited 0 with `gate: 0 failures` and 0 compiler warnings in `521.231 s`
  wall, peak RSS `663.8 MB` child (`661.8 MB` polled); `check-clang` alone
  takes `3.616 s`. S7 rows: `check refusals: 252 checked`, `arm table: 55
  checked (36 arms, 5 capOver, 14 codes)`, `run vectors: 153 checked (16
  files, 10 peak)`, `run built: 151 exes passed, 2 refusals, 0 mismatches
  (5 peak)`, `build c99 ub: 151/151 entries passed`, `run ubsan: 151/151
  exes passed, 0 reports, 0 mismatches`, `db run/build: 32/32 checks
  passed`, `serve (S7 U4/U5): 27/27 checks passed`, `mcptool: 256/256
  checks passed` and `mcp (S7 U7): 42/42 checks passed`.
- **Start-time medians in the U8 gate run**: `irrun start` `1169 us` (37
  files) and `run start` `5573 us` (`fsGlobStar`). The S6 U8 run gave
  `1032 us` and `1719 us` (section 13.2). The cause of the difference is
  not measured.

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
   O14, RULED for all groups B1 to B11 in S4 and S5).
6. `Nat` is u64 (section 4). Arbitrary-precision `Int` (Q-S1-5 (a)) and
   BN254 field elements (Q-S1-4 (c)) need multi-word representations in C.
7. The S1 seed had no `add`, `export`, `rename`, `query`, `run`, `fmt`,
   `mcp` or `serve` verb (section 1). S3 added `add`, `export`, `rename`
   and `query` (8 forms). S5 added `langc run` on the evaluator (`Script`
   runner). S6 moved `langc run` to libtcc in memory (with `--db PATH` and
   hidden `--engine eval`), added native standalone `langc build` (file and
   `--db PATH`, `--c99`) and `irrun`, and removed Wasm. S7 added `Serve`
   definitions on `langc run` and `langc build` and the
   `langc [--db PATH] mcp` verb (section 14). Slices S8 and S10 add `fmt`
   and `serve`.
8. SQLite reports `foreign_keys 0` by default (section 11.2). Resolved in
   S3 (`SPEC.md` O16 RULED Q-S3-1): `db_open` in `src/db/db.c` runs
   `PRAGMA foreign_keys = ON` on every open and verifies it reads back 1
   (gate row (4) and mutant m4).
9. `libtcc.a` holds Mach-O arm64 objects and TinyCC cannot link it directly
   (section 11.1). Built in S6 (`SPEC.md` O17, Q-S6-2 (a), section 13.1):
   `$(CC)` links `build/langc` and `build/langc-fault` with `libtcc.a`,
   `build/probe/sqlite3-cc.o` and `build/bearssl-cc/libbearssl.a`, while
   standalone tools, ELF runtime archives and non-libtcc probes stay on
   TinyCC.
10. Q-S1-13 (b) admits a native HTTP/HTTPS client backed by a TLS library
    compiled by TinyCC. S5 pinned and integrated BearSSL 0.6 (Q-S5-1 (a),
    section 12): 255 portable C files compile with 0 errors and 0 warnings
    under both `tcc` and `cc` with 0 source patches, self-tests pass, the
    runtime archive `build/bearssl-run/libbearssl.a` (`-DBR_USE_URANDOM=0
    -DBR_USE_UNIX_TIME=0`) has 0 direct OS calls (verified via `nm`), client
    static footprint is 40066 bytes bidi with zero `malloc`
    (`RUN_FIXED_BYTES = 572208258`, Q-S5-4 (a)), and loopback `connect`,
    `/usr/bin/time -l` and `lsof +D` require running the full gate outside
    the sandbox.
