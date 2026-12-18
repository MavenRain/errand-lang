# Corpus ports

S9 covers two runners and two Claude Code hooks. The ranks below come
from the corpus survey. They explain the selection.
See [TOKENS.md](TOKENS.md#port-pairs) for the measured file sizes.

## What the checks cover

| Directory under `ports/` | Cases | Contract |
|---|---:|---|
| `u2-counts` | 6 | Read a gate log and two reference files. Compare exit status, the summary and the extracted count file. |
| `kit-gate-head` | 21 | Run the shared gate checks on a fixture kit with a compiler stub. Include examples, expected refusals, deep input and the dash check. |
| `agent-type-guard` | 111 | Check Task and Agent requests with fixture agent definitions. Compare silence, denial and context. |
| `prefer-rg-sd` | 104 + 371 | Run the two 52-case classifier groups separately. Check the full Bash hook on 31 source cases, 169 synthetic cases, 116 unit cases and 55 reader cases. |

Use `make check` for the saved expectations. It does not call Python.
Use `make ports-diff` separately to run the frozen files in each
`old/` directory. Both targets use the current compiler. Keep the
original files and the recorded results under their SHA-256 checks.
Only run the kit gate through its fixture runner. It does not require
a sibling build.

`ports/diff.lang` reads cases from stdin. It compares exit status,
stdout and the specified file effects. For hook JSON it compares
parsed values after canonical printing. The full Bash test code also
checks the final LF and exact bytes for outputs outside that JSON
domain. Silence requires zero output bytes. The tests pass command
strings to the hooks as data. They do not execute those strings.
The suite checks the interpreter, native execution and a standalone
executable. The classifier has a separate source check with all its
laws. Repeated classifier runs use the pinned executable definitions
in the original order.

### Limits

- `u2-counts` accepts `U2_COUNTS_WORK` to select the fixture tree.
  Pass a log and an output path as the first two arguments. Each
  input file must fit in 262144 bytes. The frozen file has a local
  default directory. Use fixtures for a portable check.
- `kit-gate-head` models the lend gate with a fixed test tree.
  It cannot establish that another kit or compiler works.
- `agent-type-guard` reads at most 4 MiB of input. It checks the
  project definition before the home definition. The definition read
  has a 256 KiB cap. The front matter check uses the first 4096
  characters after newline conversion. Invalid or oversized input
  can give silence. `AGENT_TYPE_GUARD=nudge` selects advice. The values
  `off`, `0`, `false` and `no` disable the guard. The default is `deny`.
- `prefer-rg-sd` uses the full `main` entry in the hook.
  `CLAUDE_RGSD_REWRITE=0` disables rewriting. A request can still
  get a denial. An absent, empty or other switch allows rewrites.
  The `classifyOnly` entry has its own tests. Do not register it as
  the full hook.

### Bash input boundaries

The full entry accepts up to 8388608 stdin bytes, including whitespace,
and up to 130775 open JSON containers, including the root. Above either
limit it exits 0 without output. These are fixed decisions for the port.

At 8388609 bytes, the frozen hook still rewrote a padded request for
`grep x f`. With rewriting disabled it denied that request. At the same
length, spaces followed by the digit zero gave exit 1. The port is
silent in all three cases.

At 130776 open containers the reference can vary on identical input.
With no switch, a nested Bash request gave either a rewrite or silence.
A nested non-object gave exit 1 or silent exit 0. A separate repeat
test on the same object found both outcomes for an empty switch and
for `1`. With `0` it found denial or silence. The live comparison for
the three explicit switch cases checks the case name, switch, exact
input hash and complete alternative response hash. It requires exit 0
and empty stderr. The saved expectation and the port still require
silence. A process fault or time-out always fails the comparison.

### Full hook results and test limits

A rewrite changes only the direct `command` field of `tool_input`.
It keeps the other input fields. Fields outside `tool_input` do
not enter the updated object. For repeated JSON keys, the last
value applies. The tests include escaped keys, nonfinite numbers
and input bytes that cannot form valid UTF-8.

A valid non-object root gives exit 1 with no stdout. The reference
writes a Python diagnostic for this case. The port omits that
diagnostic. A failed output write can also give exit 1. If the reader
or the command analysis cannot resolve a result, the full entry
exits 2. Treat this as a fault.

The input limits do not guarantee that the runtime has enough
memory or evaluation steps for every request. Two separate regular
expression tests have no reference result. The reference reached
the 10-second limit twice for each. The local result was a miss
for `conflict-32` and a match for `undo-32`. Neither result counts
as a reference comparison.

Earlier raw input checks found differences. Each engine matched
198 of 200 requests after the key handling changes and 199 of 200
after the number handling changes. An earlier strict check failed
on six inputs. All six comparisons with prepared inputs passed.
Those results do not replace the strict checks. An output that
exceeds a test capture limit gives no comparison.

## Live status and rollback

The two script ports stay local. Both hooks now use Errand.
The original Python scripts remain available for recovery.

The Bash group now runs the Errand `prefer-rg-sd` executable.
Before the change, the passive observer recorded 26 real requests
over 52 minutes. All 26 pairs matched. No start lacked a result.
There were no faults. After approval, the executable replaced the
Python command and its observer. The active command and the original
script passed the same checks with rewriting on and off.

The guard for Task and Agent now runs the Errand `agent-type-guard`
executable. The user waived the live observation period and approved
a direct change after isolated tests. The backup, installation and
change each had separate approval. No live agent comparison took place.

Before and after the change, the installed guard passed the same
isolated checks. It matched all 111 saved results and the frozen
Python reference in 111 independent comparisons. It also passed
10 direct test pairs and 9 isolated observer checks. These tests
give no evidence of live agent traffic.

Keep private comparison data, requests and replies out of this
repository. Report replay results separately from live results.
Agreement on fixtures does not establish agreement on all raw inputs.

### Procedure for a future change

The following steps include the usual observation period. The waiver
above applied only to the approved change to the agent guard.

1. Check the active settings, hook files, versions and hashes. Identify
   the hook by its matcher and exact command. Other groups can use the
   same matcher. Test the change and recovery on isolated files. Show
   the user the exact change and the recovery steps. Get approval before
   you back up or change live files. Check the inputs again. Save a
   private backup. Restrict access to the owner. Record the original
   file permissions for recovery.
2. For the selected hook keep the original command in place. Add the
   `observe` entry from `ports/shadow.lang` to the same group with a
   private log path, the new binary and the original interpreter and
   script. Both children get the same input. Only the original command
   supplies the live result. The observer records a start and an outcome
   with a time and category. It emits no decision.
3. Observe each hook for at least 30 consecutive minutes. The first
   and last real requests must span at least 15 minutes.
   Require at least 3 agent requests or 20 Bash requests, as applicable.
   Match each start to its result. A missing record, fault or difference
   prevents a switch. An empty log does not qualify. Exclude tests and
   replays. Investigate each missing record, fault or difference.
   Verify the correction and start a new observation period.
4. Obtain separate approval for each switch. Check the active files
   and the observation results again. In the selected `Task|Agent` group
   replace the agent command with the verified `agent-type-guard` binary.
   In the `Bash` group use the verified `prefer-rg-sd` binary. Remove only
   the corresponding observer if present. Check the exact changes,
   JSON, file modes and active behavior. Retain the original scripts.
5. Get new approval before you undo a live change. Verify the current
   file, backup and original script. Restore the original command in
   that group. Remove its observer only if present. Use the full backup
   only if no other setting changed. Otherwise preserve later changes
   and get approval for the exact edit. Check the JSON, owner, permissions
   and original behavior again.
   Before removing any new file, verify its identity and that no command
   still needs it.

The frozen files contain local policy text and a machine-specific
default path. Review those files and the fixture logs before any
publication.

## Weekly counts

Run `build/langc run ports/measure.lang main` in the directory that
contains the input paths. Supply one path per line on stdin. For example,
a list from `fd` with a time window can supply the candidates. The caller
must select **new** files. A modification window alone also includes
files that someone edited. The filter uses the UTC modification date
as the available date for each candidate. A later edit can change the week.
It does not read or change the database or `txlog`.

The filter counts each distinct path once. It accepts absolute and
relative byte paths, including spaces. Use LF as the delimiter. The last
line can end at EOF. Use one spelling per path. Different spellings of
the same path count separately. A file name that contains LF cannot be
represented. The filter ignores invalid paths, directories, final symbolic
links and other file types. Only the exact extensions `.py`, `.sh` and
`.lang` count.

Each output line is a JSON object. Weeks appear in chronological order.
The fields `year` and `week` use the ISO week date. Week 1 contains
4 January, and weeks start on Monday. For example, a new Python file
dated 30 December 2019 gives this row.

```json
{"lang":0,"py":1,"sh":0,"week":1,"year":2020}
```

Empty input gives no rows. The filter accepts up to 4096 bytes per
line. It keeps a 4 MiB state limit. A metadata error on a selected
path gives exit 1. An overlong line or an input error gives exit 2.
These errors stop the report before output. A write error gives exit 3.

## Decisions for the ranked scripts

The ranks refer to [CORPUS.md, section 3](CORPUS.md#3-top-30-scripts-by-use-s9-port-list).
The table gives only the file name for private scripts. A kit gate
usually needs its own compiler, test tree and tools. The lend fixture covers only the
shared checks. It does not certify a complete gate in another kit.

| Rank | Script | S9 decision and reason |
|---:|---|---|
| 1 | `lend-lang/test/evmchain.sh` | Defer. A complete comparison needs the EVM tool for Keccak operations. |
| 2 | `quotient-lang/test/gate.sh` | Defer. The large set of kit checks needs a quotient build. |
| 3 | `tranche-lang/test/gate.sh` | Defer. The tranche cases need their own compiler and files. |
| 4 | `bylaw-lang/test/gate.sh` | Defer. The large bylaw suite needs a full build. |
| 5 | `lend-lang/test/evm.sh` | Defer. EVM checks require tools outside the gate fixture. |
| 6 | `relay-lang/test/gate.sh` | Defer. A full relay build and its checks are outside the shared part. |
| 7 | `gavel-lang/test/gate.sh` | Defer. The gavel checks require their own build. |
| 8 | `accrue-lang/test/gate.sh` | Defer. The accrue cases need their kit tools and test tree. |
| 9 | `u4a-build.py` | Defer. This one-time operation changes gavel source files. |
| 10 | `ratify-lang/test/gate.sh` | Defer. The ratify cases require its built compiler. |
| 11 | `lien-lang/test/gate.sh` | Defer. The lien suite needs a lien build. |
| 12 | `lend-lang/test/gate.sh` | Port as `kit-gate-head` on fixtures. The small gate exercises common kit checks. |
| 13 | `cairn-lang/test/gate.sh` | Defer. The cairn checks need their own build and test tree. |
| 14 | `quorum-lang/test/gate.sh` | Defer. The quorum suite needs a quorum build. |
| 15 | `run11-probe.sh` | Defer. The project probe has no independent S9 fixture. |
| 16 | `lend-lang/test/build.sh` | Defer. This step builds the kit. The fixture supplies a compiler stub. |
| 17 | `mutants-u2.py` | Defer. It forces a rebuild for each mutation. |
| 18 | `xedit.py` | Defer. It executes its input as Python code. |
| 19 | `gate-close.sh` | Defer. It starts a background build and polls the process list. |
| 20 | `permit-lang/test/gate.sh` | Defer. The permit checks require its own build. |
| 21 | `attest/dev/erasure-gates.py` | Defer. The threaded checks depend on Lake and Dune builds. |
| 22 | `rampart-lang/test/gate.sh` | Defer. The rampart suite needs a rampart build. |
| 23 | `chain-close.sh` | Defer. It monitors a background build. |
| 24 | `pre-close.sh` | Defer. The child scripts need separate test doubles. See rank 29. |
| 25 | `bylaw-lang/test/review.sh` | Defer. The review needs the bylaw compiler. |
| 26 | `pontoon-lang/test/gate.sh` | Defer. Its full build and large generated case loop need a separate test. |
| 27 | `attest/dev/erasure-mutations.py` | Defer. Mutations require threaded build and test runs. |
| 28 | `zkpolicy-lang/test/gate.sh` | Defer. The zkpolicy checks depend on a zkpolicy build. |
| 29 | `pre-u2.sh` | Defer. This variant of rank 24 also needs child fixtures. |
| 30 | `u2-counts.py` | Port as `u2-counts`. Fixed text inputs make direct comparison possible. |

## Decisions for the hooks and their tests

These ranks follow section 3.1 of [CORPUS.md](CORPUS.md). Two of the
15 files are test programs.

| Rank | File | S9 decision and reason |
|---:|---|---|
| 1 | `prefer-custom-clis.py` | Defer. Both the pattern set and the session marker affect its result. |
| 2 | `effort-routing-guard.py` | Defer. It reads the end of a session transcript. |
| 3 | `prefer-rg-sd.py` | Port. The command and switch determine the result for a normal request. |
| 4 | `build-disk-floor.py` | Defer. The base has no free-space query. |
| 5 | `prefer-symx-defs.py` | Defer. Its pattern substitutions need a callback. |
| 6 | `agent-type-guard.py` | Port. The suite can supply project and home agent definitions as fixtures. |
| 7 | `rust-loop-keyword-guard.py` | Defer. Its pattern needs a backreference. |
| 8 | `size-guard.py` | Defer. This post-tool hook can stash files. |
| 9 | `prefer-leanprof.py` | Defer. The command search path affects its result and it lacks a reference suite. |
| 10 | `main-read-guard.py` | Defer. It needs a separate set of target files and size boundaries. |
| 11 | `test_agent_type_guard.py` | Use the test cases as inputs to the port at rank 6. |
| 12 | `untrusted-python-guard.py` | Defer. It depends on the Python import system. |
| 13 | `rust-loop-keyword-bash-guard.py` | Defer. It uses the Python syntax tree. |
| 14 | `oleanstash-autostash.py` | Defer. Checking the stash requires a test of side effects. |
| 15 | `test_effort_routing_closer_fallback.py` | Defer with the rank 2 hook. It tests the fallback. |
