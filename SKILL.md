---
name: errand-lang
description: Write, check, format, store, query, run, and build errand-lang scripts. Use it for a script that runs commands, reads or writes files, or parses JSON or text, where each failure must have an explicit arm and each read and process must have a cap. Do not use it for library ports, numeric work, long-lived services with their own dependencies, or one-off interactive commands.
---

# errand-lang

errand-lang is a total scripting language hosted on TinyCC. The checker refuses a script that does not handle each failure arm, and each loop ends. A codebase is one SQLite database of hash-keyed checked definitions (`errand.db` by default).

- A script is a value of type `Script A`. `scriptBind A B step next` puts two steps in sequence and `scriptPure A value` ends a script.
- `entryOf BUDGET CLEANUP SCRIPT ONINT` makes a runnable `Entry`. `serveOf BUDGET CLEANUP FRAME STATECAP MACHINE ONINT` makes a `Serve`, which does one bounded step for each stdin frame.
- There are no exceptions. Each effect that can fail returns a sum (`Result E A`, `Capped E A`, `Option A`, `ProcResult`), and `resultCase`, `option` and `fold` make you give each arm.
- Each read has a byte cap. Each process has a time-out and two output caps. `BUDGET` is the byte budget for those caps (16 in g3, 128 in g4, 512 in g5).
- General recursion is refused (`REFUSE_REC`). Use `fold`.

## When to use

Use errand-lang when the task is one of these:

- A script that runs commands, reads and writes files, and parses JSON or text.
- A gate, runner or hook that must not stop halfway.
- A task that must locate or reuse a checked definition (`add`, `query`, `mcp`).

For a library port, numeric work, or a long-lived service with its own dependencies, use C with TinyCC or the `*-lang` language that fits. In an existing project, use the language of that project. Use the shell for a one-off interactive command.

## The loop

Build the compiler one time with `make build`. Then do these steps for each edit:

1. Write `PROG` in guest mode. Do not pass `--kit`; it is for kit tests only.
2. Run `build/langc check --json PROG`. It writes one `errand-check-v1` JSON line to stdout.
3. If `ok` is `false`, read `diagnostics[0]` (`code`, `def`, `line`, `col`, `message`, `hint`), correct the named definition, and do step 2 again.
4. Run `build/langc fmt PROG` and save its stdout as `PROG`. Then `build/langc fmt --check PROG` exits 0.
5. Run the script with `build/langc run PROG NAME [ARGS...]`, or store it with `build/langc [--db PATH] add PROG` and read it back with `build/langc [--db PATH] query FORM ARG`.

## Commands

For local files, start with `import "lib.lang"` for all definitions or `import "lib.lang" (name, other)` for a selection. Paths are relative to the importing file. Place imports before definitions. Helpers keep their original scope. Only definitions declared in the imported file are available for selection. Inline checks over MCP or HTTP need self-contained source.

All verbs are in `build/langc` (`src/main.c`):

- `langc check [--json] PROG`: checks a guest program. The text form prints one `entry NAME budget=N cleanup=N peak=N` line for each `Entry`, one `serve NAME budget=N cleanup=N statecap=N peak=N` line for each `Serve`, and then `ok`.
- `langc fmt [--check] PROG`: prints the canonical source on stdout. With `--check` it prints nothing and exits 0 for a canonical file, or exits 1 with `FMT_DIFF`.
- `langc [--db PATH] add PROG`: checks and stores the definitions in one atomic SQLite transaction. A refusal prints one JSON fault line on stdout and exits 1.
- `langc [--db PATH] query FORM ARG`: reads the database read-only. The 8 forms are `name`, `hash`, `refs`, `callers`, `type`, `dependents`, `find-by-signature` and `history`.
- `langc [--db PATH] rename OLD NEW` and `langc [--db PATH] export DIR`: repoint one name, or write text views of the database.
- `langc run PROG NAME [ARGS...]` and `langc --db PATH run NAME [ARGS...]`: run a checked `Entry` or `Serve`. The exit code of the process is the `ExitCode` of the script.
- `langc build PROG NAME -o OUT [--c99]` and `langc --db PATH build NAME -o OUT [--c99]`: compile a checked `Entry` or `Serve` to a standalone native executable, or to standalone C99 with `--c99`.
- `langc [--db PATH] mcp` serves 11 tools on stdio. Use the 8 `query` forms, `check`, `check_json` and `fmt` (`docs/MCP.md`). Send one `source` string of at most 1 MiB to each source tool. `check_json` returns the CLI `errand-check-v1` line. Compare the canonical text from `fmt` with your input. These tools do not write files.

## Diagnostics

`langc check --json PROG` writes one `errand-check-v1` line (`docs/CHECK-JSON.md`): `{"schema":"errand-check-v1","ok":bool,"counts":{"parsed":N,"typed":N,"laws":N,"domain":{"defs":N,"laws":N}},"entries":[...],"diagnostics":[...]}`.

- Exit `0`: accepted (`ok` is `true`, `diagnostics` is `[]`). `entries` has one object for each `Entry` and `Serve` (`kind`, `name`, `budget`, `cleanup`, `statecap`, `peak`).
- Exit `1`: lex, parse, check or OOM refusal (`ok` is `false`, one diagnostic object with `code`, `def`, `line`, `col`, `message`, `hint`). Stderr has the same `langc:` line as the text form.
- Exit `2`: file fault (`IO` or `IO_SIZE`), with `ok` `false`, zero counts and an empty `entries` array; a `USAGE` fault writes no JSON line.
- Frequent codes: `TYPE_MISMATCH`, `TYPE_INFER` (give the term a declared type, as `missing` does in g2), `PARSE_EXPECT`, `REFUSE_REC` (use `fold`), `FMT_DIFF` (run `langc fmt`).

## Examples

Each file has a definition `main`. The files are canonical (`langc fmt --check` exits 0).

1. A pure function and an `Entry`. `build/langc run examples/skill/g1.lang main` prints `385` (the sum of the squares of 1 to 10).
File: `examples/skill/g1.lang`

```errand
def onInt : Interrupt -> Script ExitCode := fun (_ : Interrupt) => exit ExitCode (exitCodeOf 130)

def step : Prod Int Int -> Prod Int Int := fun (acc : Prod Int Int) => pair (intAdd (first acc) 1) (intAdd (second acc) (intMul (first acc) (first acc)))

def sumSquares : Nat -> Int := fun (n : Nat) => second (fold step (pair 1 0) n)

def main : Entry := entryOf 0 0 (scriptBind (Result StdioErr Unit) ExitCode (writeStdout (textToBytes "{intToText (sumSquares 10)}\n")) (fun (r : Result StdioErr Unit) => scriptPure ExitCode (resultCase StdioErr Unit ExitCode (fun (_ : StdioErr) => exitCodeOf 1) (fun (_ : Unit) => exitCodeOf 0) r))) onInt
```

2. `Text` and `Json`. The script parses a JSON object, reads two fields, and prints `ERRAND 42`.
File: `examples/skill/g2.lang`

```errand
def onInt : Interrupt -> Script ExitCode := fun (_ : Interrupt) => exit ExitCode (exitCodeOf 130)

def input : Text := "\{\"name\": \" errand \", \"count\": 41}"

def missing : (A : Type 0) -> Option A := fun (A : Type 0) => none

def field : (A : Type 0) -> Text -> (Json -> Option A) -> Json -> Option A := fun (A : Type 0) (key : Text) (as : Json -> Option A) (j : Json) => option (missing A) as (jsonField j key)

def report : Json -> Text := fun (j : Json) => option "no name" (fun (name : Text) => option "no count" (fun (n : Int) => "{textUpper (textTrim name)} {intToText (intAdd n 1)}") (field Int "count" jsonAsInt j)) (field Text "name" jsonAsText j)

def main : Entry := entryOf 0 0 (scriptBind (Result StdioErr Unit) ExitCode (writeStdout (textToBytes (resultCase JsonErr Json Text (fun (_ : JsonErr) => "bad json\n") (fun (j : Json) => "{report j}\n") (jsonParse input)))) (fun (r : Result StdioErr Unit) => scriptPure ExitCode (resultCase StdioErr Unit ExitCode (fun (_ : StdioErr) => exitCodeOf 1) (fun (_ : Unit) => exitCodeOf 0) r))) onInt
```

3. A file read with a cap of 16 bytes. `build/langc run examples/skill/g3.lang main PATH` prints the file and exits 0. It exits 3 on the `capOver` arm, 1 on a read failure, and 2 without `PATH`.
File: `examples/skill/g3.lang`

```errand
def onInt : Interrupt -> Script ExitCode := fun (_ : Interrupt) => exit ExitCode (exitCodeOf 130)

def say : Bytes -> ExitCode -> Script ExitCode := fun (b : Bytes) (code : ExitCode) => scriptBind (Result StdioErr Unit) ExitCode (writeStdout b) (fun (r : Result StdioErr Unit) => scriptPure ExitCode (resultCase StdioErr Unit ExitCode (fun (_ : StdioErr) => exitCodeOf 1) (fun (_ : Unit) => code) r))

def readCapped : FsPath -> Script ExitCode := fun (p : FsPath) => scriptBind (Capped FsErr Bytes) ExitCode (fsRead p 16) (fun (r : Capped FsErr Bytes) => fold (fun (b : Bytes) => say b (exitCodeOf 0)) (say b"capOver: the file is larger than 16 bytes\n" (exitCodeOf 3)) (fun (_ : FsErr) => say b"read failed\n" (exitCodeOf 1)) r)

def main : Entry := entryOf 16 0 (scriptBind (List Bytes) ExitCode argv (fun (args : List Bytes) => option (say b"usage: g3 PATH\n" (exitCodeOf 2)) (fun (arg : Bytes) => option (say b"bad path\n" (exitCodeOf 2)) readCapped (fsPath arg)) (listGet args 0))) onInt
```

4. A process run with a time-out of 2 s and two output caps of 64 bytes. The script handles the 5 `ProcResult` arms and prints `exit 0: hello from a child`.
File: `examples/skill/g4.lang`

```errand
def onInt : Interrupt -> Script ExitCode := fun (_ : Interrupt) => exit ExitCode (exitCodeOf 130)

def say : Bytes -> ExitCode -> Script ExitCode := fun (b : Bytes) (code : ExitCode) => scriptBind (Result StdioErr Unit) ExitCode (writeStdout b) (fun (r : Result StdioErr Unit) => scriptPure ExitCode (resultCase StdioErr Unit ExitCode (fun (_ : StdioErr) => exitCodeOf 1) (fun (_ : Unit) => code) r))

def twoSeconds : Duration := durationOf 2000000000

def echoSpec : Option CmdSpec := cmdSpec (cons b"/bin/echo" (cons b"hello from a child" nil)) twoSeconds 64 64

def report : ProcResult -> Script ExitCode := fun (r : ProcResult) => fold (fun (code : Nat) (out _ : Bytes) => say (bytesConcat b"exit " (bytesConcat (textToBytes (intToText (natToInt code))) (bytesConcat b": " out))) (exitCodeOf 0)) (fun (_ : Nat) (_ _ : Bytes) => say b"killed by a signal\n" (exitCodeOf 1)) (fun (_ : FsErr) => say b"spawn failed\n" (exitCodeOf 1)) (fun (_ _ : Bytes) => say b"timed out\n" (exitCodeOf 1)) (say b"output over the cap\n" (exitCodeOf 1)) r

def main : Entry := entryOf 128 0 (option (say b"bad command\n" (exitCodeOf 2)) (fun (sp : CmdSpec) => scriptBind ProcResult ExitCode (procRun sp b"") report) echoSpec) onInt
```

5. A `Serve` line filter. `build/langc run examples/skill/g5.lang main <FILE` numbers each line that is not empty, skips a line of more than 32 bytes, and prints `kept N` at the end of stdin.
File: `examples/skill/g5.lang`

```errand
def onInt : Interrupt -> Script ExitCode := fun (_ : Interrupt) => exit ExitCode (exitCodeOf 130)

def writeLine : Bytes -> Script Unit := fun (b : Bytes) => scriptBind (Result StdioErr Unit) Unit (writeStdout (bytesConcat b b"\n")) (fun (_ : Result StdioErr Unit) => scriptPure Unit unit)

def keep : Int -> Bytes -> Script (Sum ExitCode Int) := fun (n : Int) (line : Bytes) => boolIf (intEq (natToInt (bytesLen line)) 0) (scriptPure (Sum ExitCode Int) (inr n)) (scriptBind Unit (Sum ExitCode Int) (writeLine (bytesConcat (textToBytes (intToText (intAdd n 1))) (bytesConcat b": " line))) (fun (_ : Unit) => scriptPure (Sum ExitCode Int) (inr (intAdd n 1))))

def step : Int -> StdinFrame -> Script (Sum ExitCode Int) := fun (n : Int) (f : StdinFrame) => fold (fun (line : Bytes) => keep n line) (scriptBind Unit (Sum ExitCode Int) (writeLine b"skip: line over 32 bytes") (fun (_ : Unit) => scriptPure (Sum ExitCode Int) (inr n))) f

def finish : Int -> StdinEnd -> Script ExitCode := fun (n : Int) (e : StdinEnd) => scriptBind Unit ExitCode (writeLine (bytesConcat b"kept " (textToBytes (intToText n)))) (fun (_ : Unit) => scriptPure ExitCode (fold (exitCodeOf 0) (exitCodeOf 2) (fun (_ : Nat) => exitCodeOf 3) e))

def main : Serve := serveOf 512 4 (frameLines 32) 256 (pack Int (pair 0 (pair step finish))) onInt
```
