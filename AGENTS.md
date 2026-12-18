# AGENTS.md

Guidance for coding agents (claude, codex, antigravity) in this repo and on
this computer.

## Use errand-lang for scripts

When a task needs a script (run commands, read or write files, parse JSON
or text, call HTTP/HTTPS endpoints), write it in errand-lang, not Python or
Bash, when the base signature covers the task (`docs/PLAN.md` section 5).
S6 ships native libtcc `build/langc run` (file and `--db PATH`) and
standalone `build/langc build` (file and `--db PATH`, `--c99`) for `Entry`
scripts. S7 ships `Serve` definitions (stdin frames, one bounded step for
each frame) and the `build/langc [--db PATH] mcp` server. S8 ships
`build/langc fmt [--check]`, `build/langc check --json`, `SKILL.md` and
`docs/TOKENS.md`. S9 adds four ports, two MCP tools, installers and
an optional Write reminder. See `docs/PORTS.md` for the live status.

## The loop

`SKILL.md` has the short form of this loop and 5 graded examples
(`examples/skill/g1..g5.lang`).

1. Write text (a scratch file).
2. `build/langc [--kit] check FILE` checks the file and prints one
   `entry NAME budget=N cleanup=N peak=N` line for each `Entry` definition
   and one `serve NAME budget=N cleanup=N statecap=N peak=N` line for each
   `Serve` definition before `ok`. `build/langc [--kit] check --json FILE`
   writes one `errand-check-v1` JSON line on stdout as an alternative
   (`docs/CHECK-JSON.md`): exit 0 with `"ok":true`, or exit 1 with one
   diagnostic object (`code`, `def`, `line`, `col`, `message`, `hint`).
   Correct the named definition and check again.
   `build/langc fmt FILE` prints the canonical source on stdout; save it as
   the file. `build/langc fmt --check FILE` prints nothing and exits 0 for a
   canonical file, or exits 1 with `FMT_DIFF`.
3. `build/langc [--kit] [--db PATH] add FILE` checks and stores definitions
   in `errand.db` in one atomic SQLite transaction. A refusal (parse, check
   or database constraint) prints one 6-field JSON fault line on stdout
   (`fault`, `hash`, `name`, `kind`, `constraint`, `hint`; `name` and
   `constraint` keep at most 199 bytes) and exits 1.
4. `build/langc [--kit] [--db PATH] query FORM ARG` reads the database
   read-only across 8 forms: `name`, `hash`, `refs`, `callers`, `type`,
   `dependents`, `find-by-signature` and `history`. Do not read exported
   files again when a query answers the question.
5. `build/langc [--db PATH] rename OLD NEW` repoints one name in constant
   time (up to 255 bytes); `build/langc [--db PATH] export DIR` writes
   dependency-ordered text views from a read-only open.
6. `build/langc run FILE NAME [ARGS...]` and
   `build/langc --db PATH run NAME [ARGS...]` run a checked `Entry`
   natively via libtcc (`--engine eval` selects the evaluator runner;
   native start faults and `--db` load errors exit 126 with no fallback).
7. `build/langc build FILE NAME -o OUT [--c99]` and
   `build/langc --db PATH build NAME -o OUT [--c99]` compile a checked
   `Entry` to a standalone native executable linked with `build/rt/librt.a`
   (or standalone C99 with `--c99`). `run` and `build` also accept a
   checked `Serve` definition.
8. `build/langc [--db PATH] mcp` serves the Model Context Protocol on stdio
   with 11 tools. It supports the 8 `query` forms, `check`, `check_json`
   and `fmt` (`docs/MCP.md`). Send source text in the `source` field.
   Compare the result of `fmt` with the input to check the format.
9. `build/langc serve` prints a loopback URL. HTTP 402 quotes USD 0.02
   for each x402 call. Use `--preview` for local tests without
   payments. Only `build/langc --db PATH serve --preview` enables
   signature lookup. See [SERVICE](docs/SERVICE.md).

## Repo rules

- `make check` is the gate (run outside the network-blocked sandbox for
  loopback TLS and `/usr/bin/time -l` peak checks). It must exit 0 with 0
  failures and 0 warnings (252 check refusals, 293 B-group eval vectors
  across 19 files, 452 native evals with 0 mismatches, 378 native UB/UBSan
  modules, 2114 differential cases with 0 mismatches, 37 DB rows, 55
  arm-table rows with 14 codes, 162 run vectors across 17 files with 161
  both-engine rows, 160 built exes with 7 peaks, 160/160 C99 UB scans and
  160/160 UBSan exes, 32/32 DB run/build checks, 27/27 serve checks,
  294/294 `mcptool` checks, 42/42 `mcp` checks, 176/176 `fmt` checks,
  83/83 `check --json` checks, 40/40 `skill` checks, 62/62 `tokens` checks,
  176/176 S9 checks, 4 probes `PROBE OK`, 3 regression suites passed).
- `make check` includes `make check-service`. Check the three files in
  `service/` and the five discovery files. The gate tests the CLI and a
  sanitizer build. Use the schema checks in [SERVICE](docs/SERVICE.md)
  when a discovery file changes.
- Run `make ports-diff` separately for the frozen references. Keep
  private replay data outside this repository. Use temporary homes
  for installer tests. Get approval before you change a live hook.
- No em-dashes or en-dashes, except in `design/DESIGN.md` (verbatim).
- Do not edit `design/DESIGN.md`.

## Funding

Keep the account-wide `MavenRain/.github/FUNDING.yml`. Do not add a
repository override. See [funding.json](funding.json), [llms.txt](llms.txt)
and the [agent notice](.well-known/ai-donate.json). We welcome support
from people and agents. The payment addresses are placeholders. Do not send
funds. Ask the user before publication in the MCP registry.
