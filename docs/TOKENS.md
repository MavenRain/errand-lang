# Token Efficiency Comparison (`test/tokens/`)

## Purpose

This document compares source size for the 5 graded `SKILL.md` tasks (`test/tokens/g1` to `g5`) in `errand`, `python`, and `rust`. Each `test/tokens/gN.lang` file is byte-equal to `examples/skill/gN.lang`. Each `.py` and `.rs` file is a standalone baseline that uses only the standard library and handles the same failure arms, byte caps, time-out, and stdin line framing as the errand-lang script.

Each task stands for a base class from `docs/CORPUS.md` section 4:

| Task | Corpus class (`docs/CORPUS.md`) | Scope |
|---|---|---|
| `g1` | `B1 values`, `B8 environment` | Pure integer fold (`sumSquares 10`) and `Entry` stdout write |
| `g2` | `B3 text`, `B5 JSON` | JSON parse, typed field lookup, text trim and upper case, integer add |
| `g3` | `B6 paths and files`, `B8 environment` | `argv` check, path check, 16-byte capped file read with `capOver` arm |
| `g4` | `B7 processes`, `B9 time` | Child process with 2 s time-out, 64-byte output caps, all 5 `ProcResult` arms |
| `g5` | `B8 environment`, `B3 text` | `Serve` stdin line filter with 32-byte line cap and `StdinEnd` arms |

The [port pairs](#port-pairs) have separate totals. See [PORTS.md](PORTS.md)
for the scope and the limits of each comparison.

## Method

`build/toktool` (`test/toktool.c`) counts pieces offline. The gate checks
the results with TinyCC and Clang. The example files in `test/tokens/` must
contain only ASCII bytes from `0x01` to `0x7F`. The port files can contain
UTF-8. In both sets the tool rejects missing files, empty files, files over
1 MiB, and NUL bytes. It also rejects extra files in `test/tokens/`.

Each byte belongs to one of four disjoint classes (`NL` is a subset of `S`):

- `L`: ASCII letters `[A-Za-z]`
- `N`: ASCII digits `[0-9]`
- `S`: ASCII whitespace (`0x20`, `\t`, `\n`, `\v`, `\f`, `\r`), with `NL` = `\n` or `\r`
- `P` includes all other ASCII bytes. In the port set it also includes
  each byte of a non-ASCII character.

At each input position, `toktool` consumes one piece with the first matching rule in this order:

1. `'` followed by `s`, `t`, `m`, `d`, `re`, `ve`, or `ll` (ASCII case ignored).
2. An optional single byte that is not `NL`, not `L`, and not `N`, followed by one or more `L` (a letter at the position starts the run directly).
3. One to three `N`.
4. An optional single space (`0x20`), followed by one or more `P`, followed by zero or more `NL`.
5. The `S` run from the position, cut after its last `NL` (only when the run contains an `NL`).
6. The `S` run of length `k`: all of it at end of file, or `k - 1` bytes when `k >= 2` and a non-`S` byte follows.
7. The remaining single `S` byte before a non-`S` byte.

Every input byte belongs to `L`, `N`, `S`, or `P`. One rule matches at each
position and each piece contains at least one byte.

The column `pieces (pre-tokenizer estimate, not model tokens)` gives
the result of these rules. Byte pair encoding can split a piece into
several tokens. The rules here classify bytes, so a tokenizer that uses
Unicode character classes can also choose different boundaries.

The `Bytes` column is the exact file size in bytes. The `Lines` column counts non-blank lines (lines that hold at least one byte not in `S`).

## Limits

- The `.py` and `.rs` files are hand-written standalone baselines, not generated from a shared spec.
- `make check` checks and format-checks the 5 `.lang` twins, checks their byte equality with `examples/skill/g1..g5.lang`, checks the pinned sha256 of all 15 twin files, and runs `build/toktool --verify docs/TOKENS.md test/tokens`. `make check` does not invoke `python3` or `rustc`.
- `make tokens-twins` compares the output of the 5 `.lang` twins (on both engines) and the 5 `.py` twins over the 8 U6 vectors, on demand (not a `check` prerequisite).
- The 5 `.rs` twins are fixed text. They are counted, but no target compiles or runs them. Their output was last compared on 2026-12-10 (S8 U7, `42/42` checks).
- On small tasks with no bounded process control (`g1`, `g2`, `g3`, `g5`), Python takes fewer pieces than errand-lang because errand-lang writes explicit types on every binder and `scriptBind`. Errand-lang saves pieces on bounded subprocess control (`g4`: 317 vs 705 in Python and 1042 in Rust). Errand-lang also saves pieces against Rust with its built-in JSON parser (`g2`: 298 vs 1889), because the Rust standard library has no JSON parser.

## Commands

Print the table or verify 0 drift against this document:

```sh
make build/toktool && build/toktool test/tokens
build/toktool --verify docs/TOKENS.md test/tokens
```

Run the on-demand twin parity proof across `build/langc run`, `build/langc --engine eval run`, and `python3`:

```sh
make tokens-twins
```

## Table

Caption: Deterministic 7-rule pre-tokenizer counts (`pieces (pre-tokenizer estimate, not model tokens)`), exact file sizes (`Bytes`), and non-blank line counts (`Lines`) for `g1` to `g5` across `errand`, `python`, and `rust`.

| Task | Language | pieces (pre-tokenizer estimate, not model tokens) | Bytes | Lines |
|---|---|---:|---:|---:|
| g1 | errand | 168 | 642 | 4 |
| g1 | python | 110 | 416 | 18 |
| g1 | rust | 144 | 491 | 17 |
| g2 | errand | 298 | 1058 | 6 |
| g2 | python | 203 | 824 | 31 |
| g2 | rust | 1889 | 7864 | 250 |
| g3 | errand | 264 | 994 | 4 |
| g3 | python | 211 | 771 | 28 |
| g3 | rust | 341 | 1287 | 46 |
| g4 | errand | 317 | 1216 | 6 |
| g4 | python | 705 | 3081 | 97 |
| g4 | rust | 1042 | 4749 | 140 |
| g5 | errand | 344 | 1316 | 6 |
| g5 | python | 312 | 1374 | 49 |
| g5 | rust | 583 | 2330 | 76 |
| total | errand | 1391 | 5226 | 26 |
| total | python | 1541 | 6466 | 223 |
| total | rust | 3999 | 16721 | 529 |

## Port pairs

Each pair uses the complete `ports/TASK/port.lang` file and its frozen
source in `ports/TASK/old/`. A row includes comments and any proofs in
that file. It excludes separate test sources, fixtures and build outputs.
The kit port covers only the first part of the gate. The totals cover
four Errand files, three Python files and one shell file.

These estimates use the seven rules above. A piece count cannot predict
the number of tokens in a model or the cost of a script change. The
`prefer-rg-sd` port includes its parsers and laws. It accounts for most
of the Errand pieces in this set.

```text
build/toktool --ports ports
build/toktool --verify-ports docs/TOKENS.md ports README.md
```

| Task | Language | pieces (pre-tokenizer estimate, not model tokens) | Bytes | Lines |
|---|---|---:|---:|---:|
| u2-counts | errand | 1732 | 6773 | 25 |
| u2-counts | python | 515 | 1737 | 22 |
| agent-type-guard | errand | 4449 | 19103 | 113 |
| agent-type-guard | python | 2053 | 8404 | 162 |
| kit-gate-head | errand | 6947 | 24066 | 176 |
| kit-gate-head | sh | 1443 | 4573 | 120 |
| prefer-rg-sd | errand | 113843 | 461309 | 2603 |
| prefer-rg-sd | python | 10295 | 45256 | 1192 |
| total | errand | 126971 | 511251 | 2917 |
| total | python | 12863 | 55397 | 1376 |
| total | sh | 1443 | 4573 | 120 |

## Example totals and ratios

- All 5 tasks (`g1` to `g5`): `errand` uses 1391 pieces (5226 bytes, 26 lines); `python` uses 1541 pieces (1.11x `errand`, 6466 bytes, 223 lines); `rust` stdlib uses 3999 pieces (2.87x `errand`, 16721 bytes, 529 lines).
- Bounded subprocess task (`g4`): `errand` uses 317 pieces vs 705 in `python` (2.22x) and 1042 in `rust` (3.29x).
- Excluding `g2` (where Rust's standard library has no JSON parser): `g1`, `g3`, `g4`, `g5` total 1093 pieces in `errand`, 1338 in `python` (1.22x), and 2110 in `rust` (1.93x).
