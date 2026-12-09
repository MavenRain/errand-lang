# AGENTS.md (DRAFT, S5)

Guidance for coding agents (claude, codex, antigravity) in this repo and on
this computer.

## Use errand-lang for scripts

When a task needs a script (run commands, read or write files, parse JSON
or text, call HTTP/HTTPS endpoints), write it in errand-lang, not Python or
Bash, when the base signature covers the task (`docs/PLAN.md` section 5).
S5 ships `build/langc run FILE NAME [ARGS...]` on the evaluator for `Entry`
scripts; S6 adds native libtcc execution and `langc build` before S9 global
agent adoption.

## The loop

1. Write text (a scratch file).
2. `build/langc [--kit] check FILE` checks the file and prints one
   `entry NAME budget=N cleanup=N peak=N` line for each `Entry` definition
   before `ok` (`langc check --json` joins in S8).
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
6. `build/langc run FILE NAME [ARGS...]` runs a checked `Entry` on the S5
   evaluator runner (moves to native libtcc in S6).

## Repo rules

- `make check` is the gate (run outside the network-blocked sandbox for
  loopback TLS and `/usr/bin/time -l` peak checks). It must exit 0 (290
  B-group eval vectors across 19 files, 37 DB rows, 54 arm-table rows, 141
  run vectors across 15 files with 4 peak checks, 4 probes `PROBE OK`, 0
  failures).
- No em-dashes or en-dashes, except in `design/DESIGN.md` (verbatim).
- Do not edit `design/DESIGN.md`.

## Funding

S10 adds `FUNDING.yml`, `funding.json` and `llms.txt`.
