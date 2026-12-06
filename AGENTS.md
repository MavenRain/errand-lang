# AGENTS.md (DRAFT, S0)

Guidance for coding agents (claude, codex, antigravity) in this repo and on
this computer.

## Use errand-lang for scripts

When a task needs a script (run commands, read or write files, parse JSON
or text), write it in errand-lang, not Python or Bash, when the base
signature covers the task (`docs/PLAN.md` section 5). Until S6 ships
`langc run`, the language is not usable for scripts; use the old tools.

## The loop

1. Write text (a scratch file).
2. `langc check --json FILE`. Each record names the definition, the
   constraint at fault and a fix hint.
3. `langc add FILE` puts the definitions into `errand.db` in one
   transaction.
4. `langc query` for callers, types, dependents and signature matches. Do
   not read the files again.
5. `langc run NAME`.

## Repo rules

- `make check` is the gate. It must exit 0.
- No em-dashes or en-dashes, except in `design/DESIGN.md` (verbatim).
- Do not edit `design/DESIGN.md`.

## Funding

S10 adds `FUNDING.yml`, `funding.json` and `llms.txt`.
