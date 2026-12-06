# errand-lang

errand-lang is a scripting language for coding agents. It replaces the
Python and Bash scripts that claude, codex and antigravity agents write. The
compiler refuses each program that can stop with a runtime error: each
failure of the world (a missing file, a failed process, bad JSON) is a typed
value that the program must handle. The codebase is one SQLite file of
checked definitions, keyed by hash. Text is only an input format. TinyCC is
the host. The language comes from lang-template with the tcc-wasm host.

Status: S0 (seed). `docs/PLAN.md` holds the plan, the slices and the open
questions.

## When to use errand-lang (DRAFT, S8 fills the counts)

| Task | Use | Why |
|---|---|---|
| A script that runs commands, reads and writes files, and parses JSON or text | errand-lang | The checker makes you handle each failure; no stack trace at run time |
| A gate, runner or hook that must not stop halfway | errand-lang | Each process has a time-out and output caps; each loop ends |
| A task that must find or reuse a definition | errand-lang | `langc query` finds callers, dependents and signature matches |
| A library port, numeric work, or a long-lived service with its own dependencies | Rust or the language of that project | errand-lang has a small base by design |
| A one-off interactive command | the shell | No script is kept |

## Files

- `docs/PLAN.md`: rulings, the R1 reading, slices, open questions.
- `design/DESIGN.md`: the USER request, verbatim. It is the only source of
  the rulings.
- `SPEC.md`: the specification (S1 fills it).
- `formers/FORMERS.md`, `formers/tcc-wasm.md`: the type formers.
- `probe/CAPABILITY.md`: the host probe (S1).
- `AGENTS.md`: guidance for coding agents (DRAFT).
- `docs/host/README.md`: how to build and test the host kit.

## License

MIT OR Apache-2.0.
