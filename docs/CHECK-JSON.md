# `langc check --json` specification (`errand-check-v1`)

This document defines the JSON output of `langc [--kit] check --json PROG`
(Q-S8-4 to Q-S8-8 (a)).

Implementation placement:

- `src/check_json.c` implements the `errand-check-v1` encoder and hint table.
  It is listed in `SRC` in the `Makefile` and is outside `RT_FRONT`, so
  `build/rt/librt.a` and `build/rt/librt-fault.a` stay clean under
  `check-rt-nm`.
- String escaping uses `json_quote` (`src/front/json.h`).
- Plain `langc [--kit] check PROG` text output bytes do not change.
- The CLI uses `check_json_file` to resolve imports. MCP and HTTP use
  `check_json_run` for self-contained text and never load source files.

## 1. Command form

- Run `langc check --json PROG` for guest mode.
- Run `langc --kit check --json PROG` for kit mode.
- Place `--json` directly after the `check` command word (the same placement
  rule as `langc fmt --check PROG`).
- The CLI refuses `--json` as an option on any other command, duplicate `--json` flags,
  `check PROG --json`, missing `PROG`, and extra arguments with `USAGE` and
  exit code `2`.
- After a `run` or `eval` definition name, `--json` and `--check` are argument
  values and are passed through unchanged.

## 2. Output streams and exit codes

In `--json` mode, `stdout` receives one single-line UTF-8 JSON object followed
by one LF byte (`0x0a`). `langc` does not write plain-text `entry`, `serve`,
or `ok` lines to `stdout`.

`stderr` keeps the same diagnostic line (`langc: CODE: DEF: message`) as plain
`langc check`.

| Exit code | Meaning | `stdout` | `stderr` |
|---|---|---|---|
| `0` | Program accepted | One `errand-check-v1` line (`"ok":true`) | Empty |
| `1` | Lex, parse, check, or OOM refusal | One `errand-check-v1` line (`"ok":false`) | Standard `langc:` diagnostic line |
| `2` | File I/O fault (`IO` or `IO_SIZE`) | One `errand-check-v1` line (`"ok":false`, zero counts, empty `entries`) | Standard `langc:` diagnostic line |
| `2` | CLI usage fault (`USAGE`) | Empty (no JSON line) | Standard `langc:` diagnostic and usage text |

## 3. Schema `errand-check-v1`

Every JSON line has five top-level keys in fixed order. Success and refusal
share the same object shape.

| Key | JSON type | Meaning |
|---|---|---|
| `schema` | string | Fixed schema identifier `"errand-check-v1"` |
| `ok` | boolean | `true` when checking succeeds, `false` on refusal or I/O fault |
| `counts` | object | Program and embedded domain declaration, typing, and law counts |
| `entries` | array | `Entry` and `Serve` summary objects in source order, or `[]` |
| `diagnostics` | array | `[]` on success, or one diagnostic object on refusal or I/O fault |

### 3.1 `counts` object (Q-S8-6 (a))

`counts` separates user program counts (`ORIGIN_PROGRAM`) from embedded domain
counts (`ORIGIN_DOMAIN`).

| Key | JSON type | Meaning |
|---|---|---|
| `parsed` | unsigned integer | Program declarations parsed from `PROG` (`ORIGIN_PROGRAM`) |
| `typed` | unsigned integer | Program definitions (`ORIGIN_PROGRAM`) that completed checking |
| `laws` | unsigned integer | Program `law` definitions (`ORIGIN_PROGRAM`) discharged by the run (`0` while programs cannot declare `law def`) |
| `domain` | object | Embedded domain (`ORIGIN_DOMAIN`) summary counts |
| `domain.defs` | unsigned integer | Embedded domain definitions checked during the run |
| `domain.laws` | unsigned integer | Embedded domain `law def` declarations discharged during the run |

Counts rule:

- For a CLI file with imports, counts include each file once in dependency
  order, including private definitions. Import statements do not count as
  definitions. Only visible entries appear in `entries`.
- On an I/O fault, an import resolution failure, a lex refusal, or a parse refusal, `parsed`, `typed`,
  `laws`, `domain.defs`, and `domain.laws` are all `0`. The parser commits
  program declarations only when parsing completes, and `check_program` does
  not run.
- On success, `parsed` and `typed` hold the program declaration and definition
  counts. `laws` is `0` (programs cannot declare `law def` today;
  `REFUSE_DATA`). `domain.defs` and `domain.laws` hold the checked embedded
  domain definition and discharged `law def` counts.
- On a check refusal, `parsed` holds the count of all parsed program
  declarations. `typed` holds the exact count of the earlier `ORIGIN_PROGRAM`
  definitions that passed the check before the failing declaration.
  `check_program` checks the declarations in order and increments
  `m->def_count` only after a definition passes. `laws` is `0`. `domain.defs`
  and `domain.laws` hold the embedded domain counts that the tool checked
  before the failure.

### 3.2 `entries` element (Q-S8-4 (a))

When `ok` is `false` or when the program declares no `Entry` or `Serve`
definition, `entries` is `[]`. Otherwise `entries` holds one object for each
`Entry` or `Serve` program definition in source order, matching plain
`langc check`.

| Key | JSON type | Meaning |
|---|---|---|
| `kind` | string | `"entry"` for an `Entry` definition, `"serve"` for a `Serve` definition |
| `name` | string | Definition name |
| `budget` | unsigned integer | Declared world memory budget in bytes |
| `cleanup` | unsigned integer | Effective cleanup fuel cap (`min(cleanupFuel, RUN_CLEANUP_FUEL_MAX)`) |
| `statecap` | unsigned integer or `null` | Declared per-step state cap in bytes for `"serve"`, or `null` for `"entry"` |
| `peak` | unsigned integer | Static peak memory bound in bytes (`budget + RUN_FIXED_BYTES`) |

### 3.3 `diagnostics` element (Q-S8-4 (a), Q-S8-5 (a), Q-S8-7 (a))

When `ok` is `true`, `diagnostics` is `[]`. When `ok` is `false`,
`diagnostics` contains one object with six keys.

| Key | JSON type | Meaning |
|---|---|---|
| `code` | string | Compiler diagnostic code (for example `"REFUSE_REC"`, `"PARSE_EXPECT"`, `"IO"`) |
| `def` | string | Failing definition name, or `""` when no definition applies (`Diag.def` value `"-"` maps to `""`) |
| `line` | unsigned integer or `null` | 1-based source line number, or `null` when no program position applies |
| `col` | unsigned integer or `null` | 1-based source column number, or `null` when no program position applies |
| `message` | string | Human-readable diagnostic message from `Diag.msg` |
| `hint` | string | Deterministic one-sentence imperative repair hint (never `null` and never empty) |

## 4. Position rule (Q-S8-5 (a))

- `Diag` carries 1-based `line` and `col` fields (`0` when unset).
- Lexer and parser failure sites record the 1-based token or character `line`
  and `col` on `Diag`. `errand-check-v1` emits those positive integers.
- In a file graph, the diagnostic message includes the source path. Positions
  refer to that file. A missing selection points at the requested name and
  a missing file points at the import.
- For unscoped text, the JSON reporter looks up the failing declaration in `decls` whose
  origin is `ORIGIN_PROGRAM` and whose `name` equals `diag->def` (skipping any
  earlier program definitions or `state` already committed to `machine`), and
  reports that declaration's 1-based `line` and `col`.
- When no program declaration matches `diag->def` (for example an I/O fault,
  an OOM fault without source position, or a refusal whose `def` is unset or
  not in the program file), both `line` and `col` are `null`.

## 5. Hint rule (Q-S8-7 (a))

- `src/check_json.c` holds one sorted static table mapping each diagnostic
  code that `langc check` or `langc fmt` can print (including lexer, parser,
  checker, `IO`, `IO_SIZE`, `OOM`, and `FMT_DIFF`) to one imperative sentence
  that states the repair.
- If the hint lookup receives an unknown or empty code, it returns this
  fallback sentence:

```text
Read the message, correct the named definition, then run langc check again.
```

- The `hint` field is never `null` and never empty.
- Gate coverage rule: a gate row extracts the diagnostic code literals from
  `src/front/check.c`, `src/front/lexer.c`, `src/front/parser.c`,
  `src/front/eval.c`, `src/front/pattern.c`, and `src/fmt.c` (plus the `check`
  and `fmt` I/O, OOM, and diff codes emitted by `src/main.c`) at gate time
  with no hand-kept code list, and fails if any emitted code has no table row
  or if any table row has no matching code.

## 6. JSON string encoding

All JSON strings are valid UTF-8 encoded through `json_quote`
(`src/front/json.h`):

- `"` and `\` escape as `\"` and `\\`.
- Backspace, form feed, LF, CR, and TAB escape as `\b`, `\f`, `\n`, `\r`, and
  `\t`.
- Any other byte below `0x20` escapes as `\u00xx` (lowercase hex).
- Any byte outside a valid UTF-8 sequence in a diagnostic message or file path
  is replaced with `U+FFFD` before quoting so output is always valid UTF-8
  RFC 8259 JSON.

## 7. Examples

`counts.domain` values below match the current embedded `domain/domain.lang`
(`defs: 91`, `laws: 0`); actual values reflect the embedded domain checked at
run time.

Accepted program with one `Entry` and one `Serve` (exit `0`):

```json
{"schema":"errand-check-v1","ok":true,"counts":{"parsed":2,"typed":2,"laws":0,"domain":{"defs":91,"laws":0}},"entries":[{"kind":"entry","name":"firstEntry","budget":128,"cleanup":0,"statecap":null,"peak":2182821122},{"kind":"serve","name":"lineServe","budget":4096,"cleanup":8,"statecap":512,"peak":2182825090}],"diagnostics":[]}
```

Check refusal (`test/check/rec.lang`, exit `1`; declaration position `1:1`):

```json
{"schema":"errand-check-v1","ok":false,"counts":{"parsed":1,"typed":0,"laws":0,"domain":{"defs":91,"laws":0}},"entries":[],"diagnostics":[{"code":"REFUSE_REC","def":"loop","line":1,"col":1,"message":"def rec is refused (rule R3); use fold or unfold","hint":"Remove rec and rewrite the loop with structural fold or guarded unfold."}]}
```

Parse refusal (`test/parse/unclosed.lang`, exit `1`; token position `2:1`,
zero counts):

```json
{"schema":"errand-check-v1","ok":false,"counts":{"parsed":0,"typed":0,"laws":0,"domain":{"defs":0,"laws":0}},"entries":[],"diagnostics":[{"code":"PARSE_EXPECT","def":"x","line":2,"col":1,"message":"test/parse/unclosed.lang:2:1: expected ')', found end of input","hint":"Insert the expected token or close the open delimiter at the reported line and column."}]}
```

File I/O fault (`missing.lang`, exit `2`; zero counts, `null` position):

```json
{"schema":"errand-check-v1","ok":false,"counts":{"parsed":0,"typed":0,"laws":0,"domain":{"defs":0,"laws":0}},"entries":[],"diagnostics":[{"code":"IO","def":"","line":null,"col":null,"message":"cannot open missing.lang","hint":"Verify that the file path exists and is readable."}]}
```

## 8. Stability rule (additive-only)

`errand-check-v1` permits additive changes only:

- Future releases may add new optional JSON keys or new diagnostic codes under
  `"errand-check-v1"`.
- Future releases will not remove, rename, or change the JSON types of
  `schema`, `ok`, `counts`, `counts.parsed`, `counts.typed`, `counts.laws`,
  `counts.domain`, `counts.domain.defs`, `counts.domain.laws`, `entries`,
  `entries[].kind`, `entries[].name`, `entries[].budget`, `entries[].cleanup`,
  `entries[].statecap`, `entries[].peak`, `diagnostics`, `diagnostics[].code`,
  `diagnostics[].def`, `diagnostics[].line`, `diagnostics[].col`,
  `diagnostics[].message`, or `diagnostics[].hint`.
- Future releases will not change the exit code mapping for `0`, `1`, and `2`,
  or the `stdout` and `stderr` stream assignments.
- Any breaking change requires a new `schema` string (for example
  `"errand-check-v2"`).
