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
  ask says "TypeScript definitions"; Q-S1-1 reads that word.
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

Readings for S1 (not ruled):

- T2 (database engine). The SQLite amalgamation, built by TinyCC, as in
  notary-lang T4. Turso reads the SQLite file format. The Turso engine is
  Rust, so the TinyCC host cannot build it.
- T3 (run targets). Native through libtcc in memory (`langc run`) and one
  executable file through tcc (`langc build`). The kit evaluator is the
  reference for the differential grid (Q-S1-9). `~/.local/lib/libtcc.a` is
  present at the pin (2026-12-06); the S1 probe proves that it links.

## 2. The reading of R1 for a scripting language

A script touches the world, and the world fails. R1 does not forbid that.
R1 forbids a program that the compiler accepts and that then stops with an
error. So each failure of the world is a typed value, and the checker
refuses a program that does not handle each arm. Reading, ruled in S1:

| # | Runtime error class | Removal |
|---|---|---|
| E-1 | The ten trap sites of the kit (T-1 to T-10 of bylaw-lang and notary-lang `docs/PLAN.md` section 2) | The notary-lang S2 removal, ported (Q-S1-8) |
| E-2 | Undefined behavior in the emitted C (signed overflow, shifts out of range, aliasing) | Fixed-width unsigned types only; each shift count is a literal or masked; a UB scan of the emitted C is a gate row |
| E-3 | Integer overflow, division by zero | `Int` has arbitrary precision (Q-S1-5). Division takes a `NonZero` divisor, or the program handles the `Option` result |
| E-4 | Index out of range, key not found, head of an empty list | Each lookup is total and gives `Option`. There is no partial `head`, `tail` or index |
| E-5 | Decode failure (UTF-8, JSON, number text, a regex built at run time) | Each decode gives a sum. A regex literal compiles at check time. A regex from run-time text gives a sum |
| E-6 | File system faults (missing, permission, not a directory, disk full, a race with another process) | Each file command gives a sum with one arm for each fault. The checker refuses a match that does not handle each arm |
| E-7 | Process faults (spawn failure, nonzero exit, signal, time-out, output too large) | `run` takes an argument vector (no shell text, so no quoting errors and no injection), a time-out and output caps. It gives a sum: `Exited`, `Signaled`, `SpawnFailed`, `TimedOut`, `Over` |
| E-8 | Divergence | Recursion is structural only. Each loop is a fold over finite data or over a `Nat` fuel. A poll loop has a fuel and a deadline. The regex engine is linear in time (a Pike VM, no backtracking), so each match ends. A server is a cocell (section 3): each step ends |
| E-9 | Out of memory, stack overflow | Each input whose size the world sets (a file read, process output, stdin, a request body) has a byte cap in the call and an `Over` arm. The checker computes a peak bound for each entry, and the runner reserves it before the first effect (Q-S1-6). Folds compile to loops, so the stack depth is static |
| E-10 | Faults from outside the process (kill, power loss, a full machine) | Out of R1: the accepted program does not cause them (Q-S1-7). The runner masks `SIGPIPE`, so a write to a closed pipe gives the `Closed` arm |
| E-11 | Database faults (busy, full, corrupt) | Each database call gives a sum (`Ok`, `Busy`, `Full`, `Corrupt`), as notary-lang E-3 |
| E-12 | Missing environment variable, text that is not UTF-8 in arguments or the environment | `env` gives `Option`. Arguments and environment values are `Bytes`, with a decode sum to `Text` |

## 3. The reading of R4: scripts are a cell monad, servers are its dual

Data. The cell reading of restrict-lang and notary-lang carries over (row
CM: a `family` with a type parameter, the parameter is the one field of one
generator, and each other field is closed base data, the family at its own
parameters, or a path in it; else `REFUSE_CELL`). Finitary signatures only,
as notary-lang Q-S1-3. `List`, `Option`, `Result`, `Map` and `Json` are
cells.

Effects. A script of type `Script A` is the free monad over the command
signature (section 5): a cell monad. Each command has a finite argument
record and a response type. The continuation field of a command node has
the type `Resp c -> Script A`. Row CM does not admit a function field into
the family, so Q-S1-3 rules it. The runner reads the tree: it does the
command, gets the typed response and gives it to the continuation. The tree
is inductive and each continuation is total, so each script ends after a
finite number of commands.

Duals. A server is a cocell: the final coalgebra of
`Req -> Script (Resp, Server)`, a Mealy machine whose step is a finite
script. A line filter on stdin is a cofree stream. `langc mcp`, a watch
loop and the x402 endpoint are cocells. Corecursion must be guarded, so
each step ends (E-8). The program never diverges between two inputs.

Paths. The Cubical TT kernel gives paths, transport and Glue. Laws (for
example `fmt` is a fixed point, or a parser inverts a printer) are paths.
`langc check --json` counts the laws that it discharges.

## 4. The codebase database

Reading, ruled in S1. errand-lang ports the notary-lang S3 database
(`src/db/`, schema, `add`, `export`, `rename`, `query`, `txlog`, the busy
fault, the 8 mutants) at notary-lang HEAD (Q-S1-8). The file is one SQLite
database (`errand.db`).

| Table | Rows |
|---|---|
| `defs` | `hash` (key), `kind` (term, type, test, contract, proof), the canonical binary Core tree, the resolved type hash |
| `refs` | `from_hash`, `to_hash`: one row for each reference |
| `names` | `namespace`, `name`, `hash`: the only mutable table except `checks` |
| `checks` | `hash`, `kind` (typed, test, contract, law), the verdict and the cost |
| `txlog` | one row for each commit: the verb, the repointed names, the new hashes, the counts |

Changes from notary-lang:

- The hash function is Q-S1-4. The hash input is the canonical binary Core
  tree (node tags, de Bruijn indices, the 32-byte hash of each reference,
  no names, no comments), then the 32-byte type hash.
- R8 names `callers`, `type` and `find-by-signature`, so S3 adds them
  (notary-lang put them in its S10). `find-by-signature` uses an index on
  the hash of the normalized type.
- A failed transaction prints one JSON fault: the hash, the name, the kind
  (definition, contract, type constraint) and a fix hint. `langc query`
  gives the detail on demand.

## 5. The base signature

R5 says "the minimum". S1 measures it. The corpus is each Python and Bash
script that an agent wrote on this computer (Q-S1-10). A first count with
`fd` (2026-12-06, under `~/Documents` and `~/.claude`, before vendored code
is removed) finds 91,894 `.py` files and 42,773 `.sh` files. S1 removes
vendored code, then counts each module, call, command, pipe and redirect,
and writes `docs/CORPUS.md`. An operation goes into the base only when the
corpus uses it and no composition of other base operations replaces it.
Each row of the base cites its corpus count.

Draft groups (S1 confirms or removes each one):

| Group | Draft contents |
|---|---|
| B1 values | `Bool`, `Int` (Q-S1-5), `Nat`, `Bytes`, `Text` (valid UTF-8 by construction), `Unit`, records, sums |
| B2 collections | `List`, `Map` (ordered by key), `Option`, `Result` (all cells) |
| B3 text | length, total slice, split, join, trim, replace, find, prefix and suffix tests, lines, ASCII case, one interpolation form, `Int` to and from text |
| B4 regex | literal regex, linear-time match, find all, captures, replace |
| B5 JSON | parse (a sum), canonical print, typed field access (`Option`) |
| B6 paths and files | pure path join, parent, name and extension; read (with a cap), write, append, atomic replace, list, glob, stat, make directories, remove, copy, move, temporary directory |
| B7 processes | `run` with argument vector, directory, environment, stdin, time-out and caps; a pipe of two commands is one command |
| B8 environment | arguments, `env`, current directory, exit code, stdout, stderr, stdin lines (a cocell) |
| B9 time | UTC now, monotonic clock, bounded sleep, ISO 8601 text |
| B10 hashing and encoding | SHA-256, hex, base64 |
| B11 network | None in the first base: `curl` and `gh` run through B7 (Q-S1-13). The HTTP server of the x402 endpoint is S10 |

## 6. Run targets and the runner

Reading (Q-S1-9):

- `langc run FILE|NAME [ARGS]` checks the text (or loads the definition by
  name or hash), lowers Core to C, compiles the C in memory with libtcc,
  and runs the entry under the script runner of section 3. S6 measures the
  start time.
- `langc build NAME -o FILE` writes one executable file through tcc.
- The kit evaluator (`src/front/eval.c`) is the oracle. The gate runs each
  grid case on the evaluator and on the native code: 0 mismatches.
- The kit Wasm writer stays until S6. S6 removes it or keeps it as a third
  grid column (Q-S1-9).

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
2. `AGENTS.md` and `SKILL.md` in the repo. A skill for `~/.claude/skills`,
   a rule for codex (`~/.codex`) and a rule for antigravity (`~/.gemini`).
   These change global agent behavior, so the USER installs them or gives
   the go-ahead (Q-S1-11).
3. An optional hook that suggests errand-lang when an agent writes a new
   `.py` or `.sh` file (Q-S1-11).
4. Measure: new `.py` and `.sh` files against new errand-lang definitions
   (`txlog`) for each week.

## 9. Slices

| Slice | Deliverable | Gate row |
|---|---|---|
| S0 | Seed from lang-template `tcc-wasm`; DESIGN, PLAN, README and AGENTS drafts | `make check` exit 0 |
| S1 | Q-S1 rulings; the corpus survey (`docs/CORPUS.md`); the libtcc and SQLite probes; `SPEC.md` and `probe/CAPABILITY.md` filled | the probes build, run C in memory and open `errand.db` |
| S2 | The Cubical TT kernel and R1 checker port from notary-lang; E-1 to E-4 | each old trap test refuses or gives a typed result |
| S3 | The codebase database port, the hash of Q-S1-4, `callers`, `type`, `find-by-signature` | export then add gives the same hashes; a rename is one row; the mutants turn rows red |
| S4 | Base groups B1 to B5 and B10 (check and eval) | the vectors of each group pass in eval |
| S5 | `Script` (the cell monad), the runner, B6 to B9 with E-5 to E-9 | each fault arm is reached by a test; the peak bound holds |
| S6 | Core to C, libtcc in memory, `langc run` and `langc build`; E-2 | UB scan; evaluator and native grid, 0 mismatches |
| S7 | The dual: cocells, stdin streams, `langc mcp` | MCP calls answer; each server step ends |
| S8 | `fmt`, `check --json`, `SKILL.md`, `AGENTS.md`, the README table, `docs/TOKENS.md` | `fmt` fixed point; the token table is reproducible |
| S9 | Adoption (section 8): ports of the top corpus scripts, the agent rules | each port agrees with its old script on the same inputs |
| S10 | Discovery and funding files, the OpenAPI description, `langc serve` with x402, the registry entry (the listing waits on the USER) | the 402 response carries the price; the files validate |
| S11 | Measure agent traffic, payments and adoption | the weekly counts are reproducible |

## 10. Open questions for S1

Each question has a recommended answer (a). S1 asks them as multiple
choice. Q-S1-1 and Q-S1-11 are FOR USER ATTENTION.

- Q-S1-1 (R6, FOR USER ATTENTION). The ask says "TypeScript definitions".
  (a) The definitions are errand-lang definitions; TypeScript is not part
  of the toolchain. (b) errand-lang gets a TypeScript-like surface syntax
  (agents write TypeScript well) over the same Core. (c) The database
  stores definitions of a TypeScript subset that errand-lang checks.
- Q-S1-2. Slice order. (a) The order of section 9.
- Q-S1-3 (R4). The continuation field `Resp c -> Script A`. (a) Admit it
  for the one built-in `Script` family only. (b) Admit function fields
  into the family for user families too (general W-types). (c) No
  monad: a fixed command loop in the runner.
- Q-S1-4 (R6). The definition hash. (a) SHA-256. (b) BLAKE3. (c)
  Poseidon2 over BN254, as notary-lang. (d) SHA3-512, as Unison.
- Q-S1-5 (E-3). `Int`. (a) Arbitrary precision. (b) 64-bit words with a
  no-overflow obligation (notary-lang Q-S1-5). (c) Both types.
- Q-S1-6 (E-9). Memory. (a) A cap in each call that the world sizes, a
  static peak bound for each entry, and a reservation before the first
  effect. (b) The caps only.
- Q-S1-7 (E-10). Outside faults. (a) Out of R1; the runner records an
  interrupt in its exit record. (b) Each script declares a handler for
  `SIGINT` and `SIGTERM` as a typed arm.
- Q-S1-8. Port source. (a) The notary-lang S2 kernel and checker and the S3
  database at notary-lang HEAD. (b) A fresh build.
- Q-S1-9 (T3). Run targets. (a) libtcc in memory and a tcc executable,
  the evaluator as oracle, the Wasm writer removed in S6. (b) The same,
  and keep Wasm as a third grid column. (c) The evaluator only.
- Q-S1-10 (R5). Corpus scope. (a) Scripts that agents wrote: the `*-work`
  directories, runners, hooks, skills, `~/.codex`, `~/.gemini`; vendored
  and cloned third-party code out. (b) Each `.py` and `.sh` file on the
  computer.
- Q-S1-11 (FOR USER ATTENTION). Steps that change global agent behavior
  (the skill, the agent rules, the hook). (a) S9 drafts them and the USER
  installs them. (b) Claude installs them after a USER go-ahead in S9.
- Q-S1-12 (A1). Prices, payee, facilitator and channels. (a) The
  account-wide `MavenRain/.github/FUNDING.yml` and placeholder values until
  the USER gives them; the registry listing waits on a USER go-ahead. (b)
  The USER gives the values in S1.
- Q-S1-13 (B11). Network. (a) No native HTTP client; `curl` and `gh` run
  through B7. (b) A native HTTP client (a TLS library built by tcc).
