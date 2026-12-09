# errand-lang Corpus Survey (S1, R5)

Survey date: 2026-12-06. Scope follows Q-S1-10 ruling (a): Python (`.py`) and Bash/Zsh (`.sh`) scripts written by claude, codex, and antigravity agents on this computer, excluding vendored code, build outputs, caches, temporary gate copies, and cloned third-party upstream repositories.

## 1. Reproducible File Count and Method

### 1.1 Exact Roots and Inclusion Rules

The survey script (`errand-lang-work/s1/corpus-survey.py`) scans six disjoint in-scope buckets without following symlinks:

1. `/Users/oobi/Documents/*-work` (51 directories): all `.py` and `.sh` files, excluding build/vendored directories and nested third-party git clones.
2. `/Users/oobi/Documents/` (direct top-level files only): agent-written probes, oracles, mutant runners, and gate scripts.
3. Agent-authored git repositories under `/Users/oobi/Documents` (350 repositories): every non-hidden top-level directory `D` (not ending in `-work`) where `D/.git` is a directory (excludes git worktrees where `.git` is a file) and every configured remote URL in `D/.git/config` either points to `MavenRain` or has no remote (local-only git repository).
4. `/Users/oobi/.claude`: direct top-level `.py`/`.sh` files, `hooks/`, `workflows/`, non-excluded task directories (`exhaustive-match/`, `tn-1153-r3/`, etc.), and `skills/` excluding `.trash/` and `synced/`.
5. `/Users/oobi/.codex`: direct top-level `.py`/`.sh` files, `hooks/`, `claude-import/`, and `skills/` excluding `.system/`.
6. `/Users/oobi/.gemini`: direct top-level `.py`/`.sh` files and `config/plugins/migrated-settings/` (`hooks/`, `skills/`, `scripts/`).

### 1.2 Exact Exclusion Rules

- Excluded directory names inside every scanned root: `.git`, `node_modules`, `target`, `_build`, `_opam`, `.lake`, `.venv`, `venv`, `.tox`, `__pycache__`, `.mypy_cache`, `.pytest_cache`, `vendor`, `third_party`, `third-party`, `external`, `deps`, `submodules`, `dist`, `build`, `.cargo`, `.rustup`, `site-packages`, `pkg`, `.next`, `.nuxt`, `.cache`, `caches`, `cache`, `.tools`, `.toolchain`, `.gatework`, `Pods`, `bazel-out`, `.gradle`, `zig-cache`, `zig-out`, `.ruff_cache`, `.eggs`, plus `*.sparsebundle`, `*.app`, `*.framework`, `*.xcframework`.
- Nested third-party git clone pruning: inside any included root, any subdirectory that contains a `.git/` directory with a non-`MavenRain` external remote URL (for example `noir-work/noir`, `jstprove-work/JSTprove`, `gavel-lang-work/s8b/tools/Noir-Groth16`) is pruned.
- Under `/Users/oobi/Documents`: excluded 200 cloned or forked third-party upstream repositories (repos with at least one non-`MavenRain` remote), 65 duplicate git worktree checkouts (`.git` is a file), and 1,112 non-git archive/scratch/SDK directories (for example `google-cloud-sdk`, `chia-blockchain-2.5.1`).
- Under `/Users/oobi/.claude`: excluded `plugins/`, `skills-archive/`, `skills/.trash/`, `skills/synced/` (third-party official skills), `backups/`, `cache/`, `chrome/`, `debug/`, `downloads/`, `file-history/`, `paste-cache/`, `projects/`, `session-env/`, `sessions/`, `shell-snapshots/`, and `telemetry/`.
- Under `/Users/oobi/.codex`: excluded `.tmp/`, `plugins/`, `skills/.system/`, `cache/`, `sessions/`, `shell_snapshots/`, `tmp/`, `packages/`, `app-server-control/`, and `app-server-daemon/`.
- Under `/Users/oobi/.gemini`: excluded `antigravity-cli/` (brain and runtime state), `history/`, `sandbox/`, and `tmp/`.

### 1.3 Raw Baseline vs Filtered Counts

| Scope | `.py` files | `.sh` files | Total files | Notes |
|---|---:|---:|---:|---|
| PLAN.md reference baseline (2026-12-06, `~/Documents` + `~/.claude`) | 91,894 | 42,773 | 134,667 | Recorded in `docs/PLAN.md` section 5 before vendored removal |
| Live `fd` default baseline (`~/Documents` + `~/.claude`) | 93,749 | 42,796 | 136,545 | Default `fd` (matches PLAN.md method: skips hidden and gitignored paths) |
| Live `fd -H -I` baseline (`~/Documents` + `~/.claude`) | 116,761 | 44,016 | 160,777 | Unrestricted `fd` excluding `*.sparsebundle` |
| Live `fd -H -I` raw baseline (all 4 roots) | 117,369 | 44,066 | 161,435 | `~/Documents`, `~/.claude`, `~/.codex`, `~/.gemini` |
| **Excluded total (raw 4-root minus in-scope)** | **111,537** | **35,792** | **147,329** | Vendored, build, caches, `.gatework`/`.tools`/`.toolchain`, third-party repos, archives, worktrees |
| **In-scope filtered corpus (Q-S1-10 (a))** | **5,832** | **8,274** | **14,106** | Exact corpus analyzed in Sections 2 to 4 |
| Unique SHA-256 content subset of in-scope | 5,108 | 7,127 | 12,235 | Deduplicates mirrored hooks across `.claude`, `.codex`, `.gemini`, `claude-env` |

### 1.4 In-Scope Breakdown by Bucket

| Bucket | `.py` files | `.sh` files | Total |
|---|---:|---:|---:|
| `/Users/oobi/Documents/*-work` (51 dirs) | 4,031 | 6,893 | 10,924 |
| `/Users/oobi/Documents/` top-level loose scripts | 60 | 442 | 502 |
| `/Users/oobi/Documents` agent-authored git repos (350 repos) | 1,441 | 922 | 2,363 |
| `/Users/oobi/.claude` (hooks, workflows, top-level, non-excluded) | 145 | 14 | 159 |
| `/Users/oobi/.codex` (hooks, claude-import, skills, top-level) | 88 | 2 | 90 |
| `/Users/oobi/.gemini` (`config/plugins/migrated-settings`) | 67 | 1 | 68 |
| **Total in-scope** | **5,832** | **8,274** | **14,106** |

Selected excluded dotdir totals: `~/.claude/skills-archive` = 4,516 `.py` / 2,043 `.sh`, `~/.claude/plugins` = 238 `.py` / 21 `.sh`, `~/.claude/skills/.trash+synced` = 404 `.py` / 2 `.sh`, `~/.codex/.tmp` = 388 `.py` / 28 `.sh`, `~/.codex/plugins` = 22 `.py` / 5 `.sh`.

## 2. Corpus Usage Counts (Python AST and Bash/Zsh Lexer)

### 2.1 Python Corpus Summary

- In-scope `.py` files: 5,832 (937,333 lines).
- Parsed cleanly with Python 3 `ast.parse`: 5,830 files.
- Parse errors (syntax-error test fixtures or non-Python-3 files): 2 files.
- Sample parse errors: `~/Documents/charter-lang-work/s8-u5-k3d-lig-part1.py` (SyntaxError: '[' was never closed (s8-u5-k3d-lig-part1.py, line 1)); `~/Documents/charter-lang-work/s8-u5-k3d-lig-part2.py` (IndentationError: unexpected indent (s8-u5-k3d-lig-part2.py, line 1)).

#### Top 35 Imported Python Modules

| Rank | Module | Origin | Files | % of parsed `.py` | Import statements |
|---:|---|---|---:|---:|---:|
| 1 | `sys` | stdlib | 4,599 | 78.9% | 4,632 |
| 2 | `subprocess` | stdlib | 2,497 | 42.8% | 2,497 |
| 3 | `pathlib` | stdlib | 2,431 | 41.7% | 2,434 |
| 4 | `os` | stdlib | 2,363 | 40.5% | 2,363 |
| 5 | `hashlib` | stdlib | 1,840 | 31.6% | 1,840 |
| 6 | `json` | stdlib | 1,687 | 28.9% | 1,687 |
| 7 | `re` | stdlib | 1,674 | 28.7% | 1,677 |
| 8 | `shutil` | stdlib | 1,364 | 23.4% | 1,364 |
| 9 | `time` | stdlib | 732 | 12.6% | 732 |
| 10 | `tempfile` | stdlib | 645 | 11.1% | 645 |
| 11 | `argparse` | stdlib | 557 | 9.6% | 557 |
| 12 | `importlib` | stdlib | 362 | 6.2% | 363 |
| 13 | `signal` | stdlib | 279 | 4.8% | 279 |
| 14 | `resource` | stdlib | 258 | 4.4% | 258 |
| 15 | `functools` | stdlib | 220 | 3.8% | 221 |
| 16 | `ctypes` | stdlib | 215 | 3.7% | 215 |
| 17 | `datetime` | stdlib | 149 | 2.6% | 200 |
| 18 | `unittest` | stdlib | 131 | 2.2% | 174 |
| 19 | `textwrap` | stdlib | 114 | 2.0% | 114 |
| 20 | `shlex` | stdlib | 113 | 1.9% | 113 |
| 21 | `contextlib` | stdlib | 108 | 1.9% | 110 |
| 22 | `collections` | stdlib | 98 | 1.7% | 106 |
| 23 | `glob` | stdlib | 92 | 1.6% | 92 |
| 24 | `runpy` | stdlib | 84 | 1.4% | 84 |
| 25 | `difflib` | stdlib | 65 | 1.1% | 65 |
| 26 | `stat` | stdlib | 63 | 1.1% | 63 |
| 27 | `io` | stdlib | 59 | 1.0% | 59 |
| 28 | `itertools` | stdlib | 56 | 1.0% | 56 |
| 29 | `typing` | stdlib | 51 | 0.9% | 54 |
| 30 | `math` | stdlib | 49 | 0.8% | 49 |
| 31 | `native_mutations` | local/3rd-party | 47 | 0.8% | 47 |
| 32 | `ast` | stdlib | 46 | 0.8% | 46 |
| 33 | `dataclasses` | stdlib | 36 | 0.6% | 40 |
| 34 | `copy` | stdlib | 35 | 0.6% | 35 |
| 35 | `__future__` | stdlib | 33 | 0.6% | 33 |

#### Top 40 Python Function and Method Calls

| Rank | Call target | Files | Total calls |
|---:|---|---:|---:|
| 1 | `len` | 4,187 | 25,992 |
| 2 | `print` | 5,214 | 19,725 |
| 3 | `.count` | 3,321 | 14,566 |
| 4 | `.append` | 2,112 | 11,858 |
| 5 | `.join` | 3,108 | 11,695 |
| 6 | `open` | 2,798 | 11,083 |
| 7 | `str` | 2,020 | 10,376 |
| 8 | `.replace` | 3,359 | 8,511 |
| 9 | `.startswith` | 2,460 | 8,178 |
| 10 | `.get` | 1,379 | 7,806 |
| 11 | `.split` | 2,333 | 7,291 |
| 12 | `sys.exit` | 3,849 | 6,405 |
| 13 | `.read_text` | 1,975 | 5,680 |
| 14 | `.read` | 2,536 | 5,466 |
| 15 | `.write` | 2,632 | 5,322 |
| 16 | `pathlib.Path` | 2,405 | 5,160 |
| 17 | `.splitlines` | 1,833 | 4,920 |
| 18 | `.write_text` | 1,908 | 4,745 |
| 19 | `run` | 714 | 4,720 |
| 20 | `require` | 218 | 4,425 |
| 21 | `.strip` | 1,860 | 4,212 |
| 22 | `subprocess.run` | 2,140 | 3,568 |
| 23 | `os.path.join` | 745 | 3,512 |
| 24 | `isinstance` | 645 | 3,262 |
| 25 | `.items` | 1,582 | 3,097 |
| 26 | `sha` | 418 | 2,999 |
| 27 | `.read_bytes` | 1,083 | 2,968 |
| 28 | `sorted` | 1,249 | 2,919 |
| 29 | `.hexdigest` | 1,782 | 2,879 |
| 30 | `.encode` | 1,308 | 2,791 |
| 31 | `.group` | 796 | 2,753 |
| 32 | `int` | 987 | 2,675 |
| 33 | `enumerate` | 1,454 | 2,663 |
| 34 | `range` | 1,028 | 2,661 |
| 35 | `re.compile` | 659 | 2,656 |
| 36 | `json.dumps` | 1,379 | 2,502 |
| 37 | `ValueError` | 295 | 2,480 |
| 38 | `.exists` | 830 | 2,473 |
| 39 | `.endswith` | 1,332 | 2,356 |
| 40 | `hashlib.sha256` | 1,424 | 2,353 |

#### Key Qualified Stdlib Calls (Alias-Resolved)

| Call | Files | Total calls |
|---|---:|---:|
| `pathlib.Path` | 2,405 | 5,160 |
| `open` | 2,798 | 11,083 |
| `json.loads` | 745 | 1,437 |
| `json.dumps` | 1,379 | 2,502 |
| `json.load` | 321 | 345 |
| `json.dump` | 118 | 135 |
| `subprocess.run` | 2,140 | 3,568 |
| `subprocess.Popen` | 317 | 323 |
| `subprocess.check_output` | 123 | 153 |
| `re.search` | 626 | 1,210 |
| `re.compile` | 659 | 2,656 |
| `re.sub` | 251 | 371 |
| `re.findall` | 562 | 1,238 |
| `re.match` | 369 | 516 |
| `re.finditer` | 151 | 217 |
| `os.path.join` | 745 | 3,512 |
| `os.path.exists` | 1,002 | 1,714 |
| `os.path.isfile` | 108 | 170 |
| `os.path.isdir` | 66 | 69 |
| `os.path.basename` | 261 | 453 |
| `os.path.dirname` | 343 | 398 |
| `os.path.abspath` | 231 | 317 |
| `os.path.relpath` | 52 | 70 |
| `os.walk` | 45 | 47 |
| `os.makedirs` | 631 | 768 |
| `os.remove` | 102 | 136 |
| `os.replace` | 99 | 104 |
| `os.rename` | 32 | 33 |
| `os.environ.get` | 443 | 740 |
| `os.getcwd` | 73 | 105 |
| `os.stat` | 77 | 92 |
| `shutil.rmtree` | 196 | 239 |
| `shutil.copy2` | 495 | 650 |
| `shutil.move` | 5 | 5 |
| `shutil.which` | 210 | 261 |
| `tempfile.TemporaryDirectory` | 478 | 853 |
| `tempfile.NamedTemporaryFile` | 15 | 17 |
| `tempfile.mkdtemp` | 133 | 158 |
| `glob.glob` | 82 | 145 |
| `sys.exit` | 3,849 | 6,405 |
| `argparse.ArgumentParser` | 552 | 552 |
| `time.time` | 253 | 753 |
| `time.monotonic` | 429 | 1,216 |
| `time.perf_counter` | 23 | 60 |
| `time.sleep` | 282 | 298 |
| `datetime.datetime.now` | 65 | 68 |
| `hashlib.sha256` | 1,424 | 2,353 |
| `base64.b64encode` | 7 | 8 |
| `base64.b64decode` | 15 | 37 |
| `urllib.request.urlopen` | 3 | 4 |
| `urllib.request.Request` | 3 | 4 |
| `http.client.HTTPConnection` | 3 | 3 |
| `sqlite3.connect` | 19 | 22 |

### 2.2 Bash and Zsh Corpus Summary

- In-scope `.sh` files: 8,274 (597,215 lines, 0 read errors).
- Shebang distribution: `zsh`=3,454, `bash`=506, `sh`=2,613, none=1,701, other=0.
- Total external command invocations (excluding POSIX/Bash/Zsh builtins, local shell functions, comments, and heredoc bodies): 197,336.

#### Top 40 External Commands in `.sh` Scripts

| Rank | Command | Files | % of `.sh` | Total calls |
|---:|---|---:|---:|---:|
| 1 | `rg` | 4,907 | 59.3% | 23,058 |
| 2 | `langc` | 2,219 | 26.8% | 21,542 |
| 3 | `head` | 4,145 | 50.1% | 19,349 |
| 4 | `cut` | 3,352 | 40.5% | 12,882 |
| 5 | `awk` | 3,379 | 40.8% | 11,947 |
| 6 | `tr` | 2,701 | 32.6% | 9,826 |
| 7 | `git` | 2,600 | 31.4% | 8,959 |
| 8 | `wc` | 3,042 | 36.8% | 7,715 |
| 9 | `cat` | 2,513 | 30.4% | 6,613 |
| 10 | `cmp` | 2,523 | 30.5% | 6,374 |
| 11 | `shasum` | 1,571 | 19.0% | 5,643 |
| 12 | `tail` | 2,758 | 33.3% | 4,634 |
| 13 | `cp` | 1,547 | 18.7% | 3,295 |
| 14 | `make` | 2,030 | 24.5% | 3,196 |
| 15 | `mkdir` | 2,457 | 29.7% | 3,077 |
| 16 | `rm` | 1,597 | 19.3% | 2,351 |
| 17 | `python3` | 1,397 | 16.9% | 2,284 |
| 18 | `node` | 581 | 7.0% | 2,222 |
| 19 | `sd` | 801 | 9.7% | 1,947 |
| 20 | `diff` | 1,201 | 14.5% | 1,938 |
| 21 | `date` | 876 | 10.6% | 1,828 |
| 22 | `pad` | 251 | 3.0% | 1,785 |
| 23 | `sort` | 988 | 11.9% | 1,766 |
| 24 | `basename` | 695 | 8.4% | 1,488 |
| 25 | `wasm-validate` | 479 | 5.8% | 1,291 |
| 26 | `zsh` | 784 | 9.5% | 1,156 |
| 27 | `check` | 280 | 3.4% | 1,099 |
| 28 | `paste` | 500 | 6.0% | 1,052 |
| 29 | `ls` | 651 | 7.9% | 1,015 |
| 30 | `sh` | 605 | 7.3% | 826 |
| 31 | `wasm-objdump` | 387 | 4.7% | 724 |
| 32 | `perl` | 348 | 4.2% | 696 |
| 33 | `mktemp` | 481 | 5.8% | 655 |
| 34 | `notraptool` | 234 | 2.8% | 602 |
| 35 | `build` | 212 | 2.6% | 590 |
| 36 | `evm` | 291 | 3.5% | 564 |
| 37 | `fronttool` | 233 | 2.8% | 458 |
| 38 | `deploy` | 265 | 3.2% | 435 |
| 39 | `step` | 322 | 3.9% | 413 |
| 40 | `dirname` | 357 | 4.3% | 399 |

#### Shell Constructs (Pipes, Redirects, Substitutions, Loops, Conditionals)

| Construct | Files | % of `.sh` | Total count |
|---|---:|---:|---:|
| Pipe (`|` and `|&`) | 6,145 | 74.3% | 48,469 |
| Command substitution (`$(...)`) | 6,326 | 76.5% | 73,990 |
| Legacy backtick substitution (`` `...` ``) | 80 | 1.0% | 391 |
| Stdout redirect (`>`) | 5,821 | 70.4% | 41,046 |
| Stdout append redirect (`>>`) | 2,441 | 29.5% | 7,649 |
| Stderr redirect (`2>` and `2>>`) | 3,192 | 38.6% | 20,705 |
| Stderr-to-stdout (`2>&1`) | 4,598 | 55.6% | 15,676 |
| Stdout-to-stderr (`>&2` / `1>&2`) | 165 | 2.0% | 437 |
| Combined redirect (`&>`) | 3 | 0.0% | 3 |
| Stdin redirect (`<`) | 2,864 | 34.6% | 12,494 |
| Heredoc (`<<` / `<<-`) | 1,053 | 12.7% | 2,973 |
| Here-string (`<<<`) | 16 | 0.2% | 20 |
| Single-bracket test (`[ ... ]`) | 3,008 | 36.4% | 26,658 |
| Double-bracket test (`[[ ... ]]`) | 926 | 11.2% | 3,555 |
| `test` builtin | 339 | 4.1% | 2,003 |
| `if` conditional | 3,349 | 40.5% | 17,507 |
| `elif` branch | 327 | 4.0% | 963 |
| `for` loop | 3,408 | 41.2% | 8,978 |
| `while` loop | 1,503 | 18.2% | 3,919 |
| `until` loop | 31 | 0.4% | 31 |
| `case` dispatch | 1,708 | 20.6% | 6,886 |
| Subshell / grouping `(` | 3,123 | 37.7% | 11,672 |
| Short-circuit AND (`&&`) | 3,430 | 41.5% | 12,245 |
| Short-circuit OR (`||`) | 4,986 | 60.3% | 47,689 |
| Arithmetic (`((...))` / `$((...))`) | 2,891 | 34.9% | 40,386 |

#### Shell Test Operators (Inside `[ ... ]`, `[[ ... ]]`, and `test`)

| Operator | Files | Total count |
|---|---:|---:|
| `-eq` | 1,551 | 9,681 |
| `=` | 2,022 | 7,033 |
| `-ne` | 966 | 3,216 |
| `!=` | 1,167 | 2,489 |
| `-s` | 779 | 2,343 |
| `-f` | 923 | 1,835 |
| `==` | 598 | 1,819 |
| `-n` | 571 | 957 |
| `-z` | 467 | 829 |
| `-e` | 476 | 680 |
| `-gt` | 271 | 364 |
| `-d` | 186 | 263 |
| `-le` | 145 | 241 |
| `-lt` | 201 | 232 |
| `-x` | 188 | 212 |
| `-ge` | 171 | 211 |
| `=~` | 13 | 27 |
| `-nt` | 17 | 24 |
| `-L` | 9 | 15 |
| `-r` | 8 | 10 |
| `-w` | 5 | 5 |

## 3. Top 30 Scripts by Use (S9 Port List)

Reference scan covered 16,673 caller files: 8 settings/config files (`settings`), 327 hook/bridge files (`hooks`), 2,235 memory files (`memory`, `~/.claude/projects/*/memory/*.md`), and 14,103 runner/work/repo files (`runners`). Self-references are excluded. Ambiguous multi-repo relative paths (such as `test/gate.sh`) resolve only within the caller's own repo or sibling repo; mirrored global hooks resolve to their canonical path (`~/.claude/hooks/` first). Distinct referenced in-scope scripts: 7,457.

| Rank | Script path | Kind | Callers | Total hits | Caller categories |
|---:|---|---|---:|---:|---|
| 1 | `~/Documents/lend-lang/test/evmchain.sh` | `.sh` | 309 | 309 | runners:309 |
| 2 | `~/Documents/quotient-lang/test/gate.sh` | `.sh` | 305 | 575 | runners:305 |
| 3 | `~/Documents/tranche-lang/test/gate.sh` | `.sh` | 197 | 376 | runners:197 |
| 4 | `~/Documents/bylaw-lang/test/gate.sh` | `.sh` | 144 | 378 | runners:144 |
| 5 | `~/Documents/lend-lang/test/evm.sh` | `.sh` | 134 | 182 | runners:134 |
| 6 | `~/Documents/relay-lang/test/gate.sh` | `.sh` | 109 | 217 | runners:109 |
| 7 | `~/Documents/gavel-lang/test/gate.sh` | `.sh` | 101 | 229 | runners:101 |
| 8 | `~/Documents/accrue-lang/test/gate.sh` | `.sh` | 99 | 199 | runners:99 |
| 9 | `~/Documents/gavel-lang-work/s9b/u4a-build.py` | `.py` | 84 | 163 | memory:1, runners:83 |
| 10 | `~/Documents/ratify-lang/test/gate.sh` | `.sh` | 84 | 161 | runners:84 |
| 11 | `~/Documents/lien-lang/test/gate.sh` | `.sh` | 82 | 148 | runners:82 |
| 12 | `~/Documents/lend-lang/test/gate.sh` | `.sh` | 82 | 86 | runners:82 |
| 13 | `~/Documents/cairn-lang/test/gate.sh` | `.sh` | 72 | 192 | runners:72 |
| 14 | `~/Documents/quorum-lang/test/gate.sh` | `.sh` | 67 | 134 | runners:67 |
| 15 | `~/Documents/the-adjoint-post-23-work/run11-probe.sh` | `.sh` | 67 | 113 | runners:67 |
| 16 | `~/Documents/lend-lang/test/build.sh` | `.sh` | 64 | 65 | runners:64 |
| 17 | `~/Documents/quotient-lang-work/s10b/mutants-u2.py` | `.py` | 60 | 137 | memory:1, runners:59 |
| 18 | `~/Documents/accrue-lang-work/s3/xedit.py` | `.py` | 59 | 92 | memory:1, runners:58 |
| 19 | `~/Documents/quotient-lang-work/s10/gate-close.sh` | `.sh` | 56 | 65 | memory:1, runners:55 |
| 20 | `~/Documents/permit-lang/test/gate.sh` | `.sh` | 54 | 112 | runners:54 |
| 21 | `~/Documents/attest/dev/erasure-gates.py` | `.py` | 54 | 97 | memory:21, runners:33 |
| 22 | `~/Documents/rampart-lang/test/gate.sh` | `.sh` | 53 | 118 | runners:53 |
| 23 | `~/Documents/quotient-lang-work/s10/chain-close.sh` | `.sh` | 53 | 63 | runners:53 |
| 24 | `~/Documents/quotient-lang-work/s10/pre-close.sh` | `.sh` | 53 | 63 | memory:1, runners:52 |
| 25 | `~/Documents/bylaw-lang/test/review.sh` | `.sh` | 52 | 83 | runners:52 |
| 26 | `~/Documents/pontoon-lang/test/gate.sh` | `.sh` | 51 | 93 | runners:51 |
| 27 | `~/Documents/attest/dev/erasure-mutations.py` | `.py` | 50 | 138 | memory:20, runners:30 |
| 28 | `~/Documents/zkpolicy-lang/test/gate.sh` | `.sh` | 49 | 71 | runners:49 |
| 29 | `~/Documents/quotient-lang-work/s10b/pre-u2.sh` | `.sh` | 49 | 59 | memory:1, runners:48 |
| 30 | `~/Documents/quotient-lang-work/s10b/u2-counts.py` | `.py` | 47 | 60 | runners:47 |

### 3.1 Top 15 Global Agent Hooks and Dotdir Scripts (High-Frequency Session Targets)

Global hooks under `~/.claude/`, `~/.codex/`, and `~/.gemini/` fire on every matching tool call across all sessions even when fewer static runner scripts mention them. Ranked by distinct caller files (settings, hooks/bridges, memory, runners):

| Rank | Script path | Kind | Callers | Total hits | Caller categories |
|---:|---|---|---:|---:|---|
| 1 | `~/.claude/hooks/prefer-custom-clis.py` | `.py` | 41 | 67 | hooks:13, memory:20, runners:7, settings:1 |
| 2 | `~/.claude/hooks/effort-routing-guard.py` | `.py` | 29 | 57 | hooks:2, memory:26, settings:1 |
| 3 | `~/.claude/hooks/prefer-rg-sd.py` | `.py` | 29 | 42 | hooks:12, memory:8, runners:8, settings:1 |
| 4 | `~/.claude/hooks/build-disk-floor.py` | `.py` | 24 | 32 | hooks:5, memory:5, runners:13, settings:1 |
| 5 | `~/.claude/hooks/prefer-symx-defs.py` | `.py` | 23 | 35 | hooks:7, memory:15, settings:1 |
| 6 | `~/.claude/hooks/agent-type-guard.py` | `.py` | 20 | 34 | hooks:2, memory:17, settings:1 |
| 7 | `~/.claude/hooks/rust-loop-keyword-guard.py` | `.py` | 19 | 33 | hooks:13, memory:5, settings:1 |
| 8 | `~/.claude/hooks/size-guard.py` | `.py` | 17 | 20 | hooks:4, memory:12, settings:1 |
| 9 | `~/.claude/hooks/prefer-leanprof.py` | `.py` | 16 | 22 | hooks:4, memory:6, runners:5, settings:1 |
| 10 | `~/.claude/hooks/main-read-guard.py` | `.py` | 16 | 19 | hooks:2, memory:3, runners:10, settings:1 |
| 11 | `~/.claude/hooks/test_agent_type_guard.py` | `.py` | 15 | 29 | hooks:1, memory:14 |
| 12 | `~/.claude/hooks/untrusted-python-guard.py` | `.py` | 15 | 15 | hooks:6, memory:1, runners:7, settings:1 |
| 13 | `~/.claude/hooks/rust-loop-keyword-bash-guard.py` | `.py` | 14 | 24 | hooks:11, memory:2, settings:1 |
| 14 | `~/.claude/hooks/oleanstash-autostash.py` | `.py` | 13 | 20 | hooks:5, memory:2, runners:5, settings:1 |
| 15 | `~/.claude/hooks/test_effort_routing_closer_fallback.py` | `.py` | 13 | 20 | memory:13 |

## 4. Base Signature Classification (B1 to B11)

Each draft group from `docs/PLAN.md` section 5 is classified as `IN`, `OUT`, or `CHANGED` using the measured corpus counts and S1 rulings.

| Group | Status | Corpus counts | Notes |
|---|---|---|---|
| B1 values | **IN** | Py: int in 5,665/5,830 files, str in 5,826, bool in 3,621, bytes in 970, UTF-8 encode/decode in 1,657, dataclass/NamedTuple/TypedDict in 54, Enum in 3; Sh: integer test ops (-eq/-ne/-gt/-ge/-lt/-le) = 13,945 calls | Core value types appear across nearly every script; Int signedness follows Q-S1-5. |
| B2 collections | **IN** | Py: list in 5,230/5,830 files, dict in 3,277, set in 836, None/Option in 2,215, try/except (Result) in 1,272, collections mod in 98 files | List, ordered Map, Option, and Result cover pervasive list/dict/None/try patterns. |
| B3 text | **IN** | Py: f-strings in 2,057 files (18,629 uses), text ops (split/join/strip/replace/find/case/len) in 5,262 files (76,928 calls), slice in 4,218 files, int()/str() calls = 13,051; Sh: awk/tr/cut/head/tail/wc/sort/uniq/sed/sd = 70,372 calls | Highest-frequency pure operation group in both Python scripts and shell text pipelines. |
| B4 regex | **IN** | Py: re module in 1,674/5,830 files (9,632 calls: search=1,210, sub=371, findall=1,238, compile=2,656, match=516); Sh: rg=23,058 (4,907 files), grep=24 (13 files), sed/sd=1,997, =~=27 | Heavy use in hooks, guards, log parsers, and shell rg/grep/sed workflows; linear-time engine satisfies R1. |
| B5 JSON | **IN** | Py: json module in 1,687/5,830 files (4,419 calls: loads=1,437, dumps=2,502, load=345, dump=135); Sh: jq=77 calls in 25 files | Primary interchange format for Claude/Codex/Gemini hooks, check --json, and jq pipelines. |
| B6 paths and files | **IN** | Py: pathlib in 2,431 files, os in 2,363, shutil in 1,364, tempfile in 645, glob in 92; open()=11,083 (append=255), os.replace=104, total FS calls=50,621 in 5,318 files; Sh: FS cmds=19,683 calls (mkdir=3,077, rm=2,351, cp=3,295, mv=315, cat=6,613, mktemp=655), file tests (-f/-d/-e/-s/etc.)=5,363 | Path operations, read/write, append, atomic replace, glob, stat, mkdir, rm, copy, move, and tempdir all show strong counts. |
| B7 processes | **IN** | Py: subprocess in 2,497 files (4,350 calls: run=3,568, Popen=323, check_output=153; kw cwd=1,491, env=257, timeout=1,026, input/stdin=364); Sh: 197,336 external cmd calls across 8,274 files, 48,469 pipes in 6,145 files, 73,990 $(...) in 6,326 files, timeout=53 | Core driver of shell runners and Python gate scripts; cwd, env, timeout, stdin, and pipes are all heavily used. Guest operations are named `procRun` and `procPipe` (Q-S5-8 (a)). |
| B8 environment | **IN** | Py: sys in 4,599 files (sys.argv in 1,743, sys.exit=6,405, stdio in 988), argparse in 557 files, os.environ in 696 files, os.environ.get=740, os.getenv=0, os.getcwd=105, print=19,725; Sh: 101,003 redirects, echo/printf/print=101,662, exit=7,394, export=448, read=3,665 | Hooks and CLI runners rely on argv, env, cwd, exit code, stdio, and redirects. |
| B9 time | **IN** | Py: time in 732 files, datetime in 149 files (2,722 calls: monotonic/perf_counter=1,276, sleep=298, isoformat/fromisoformat=154); Sh: date=1,828 (876 files), sleep=238 (208 files) | Used for hook latency, timestamps, monotonic clocks, bounded sleep backoff, and ISO 8601 logs. |
| B10 hashing and encoding | **IN** | Py: hashlib in 1,840 files (sha256=2,353), base64 in 24 files (51 calls), binascii in 0, hmac in 5, total hash/hex/base64 calls=6,576 in 1,945 files; Sh: shasum=5,643 (1,571 files), sha256sum=1, base64=0, xxd=15, openssl=35 | Heavy SHA-256 and hex/base64 use for fingerprints and cache keys. Separate from DB def hash (Poseidon2 over BN254 per Q-S1-4). |
| B11 network | **CHANGED** | Py: modules (files): urllib=15, http=3, socket=6 (submodules: urllib.request=4, urllib.parse=11, urllib.error=2, http.client=3; total net calls=38 in 22 files); Sh: curl=40 (19 files), gh=11 (5 files), wget=0, ssh/scp/rsync=127 | Now IN per Q-S1-13 (b): native HTTP client with a TLS library built by tcc. Draft PLAN.md had B11 OUT; corpus confirms steady urllib/http/curl/gh use. |

### 4.1 Notable Modules Outside B1 to B11

For R5 minimum-base review, these stdlib and local/third-party modules appear in the Python corpus outside B1 to B11:

| Module | `.py` files | % of parsed `.py` | Role in corpus |
|---|---:|---:|---|
| `csv` | 3 | 0.1% | tabular data parsing and writing |
| `sqlite3` | 23 | 0.4% | local SQLite databases (the S1 probe links SQLite for the planned R6 codebase) |
| `concurrent` | 26 | 0.4% | thread and process pools (`concurrent.futures`) |
| `threading` | 14 | 0.2% | threads and locks |
| `fcntl` | 8 | 0.1% | POSIX file locks (`flock`) in hooks and state files |
| `math` | 49 | 0.8% | basic numeric math |
| `random` | 31 | 0.5% | PRNG for fuzzing and sampling |
| `secrets` | 2 | 0.0% | CSPRNG tokens |
| `struct` | 23 | 0.4% | binary pack and unpack |
| `tarfile` | 4 | 0.1% | tar archive handling |
| `gzip` | 6 | 0.1% | gzip compression |
| `tomllib` | 11 | 0.2% | TOML parsing |
| `difflib` | 65 | 1.1% | text diffs |
| `ast` | 46 | 0.8% | Python AST inspection in meta-tools and hooks |

None of these modules justifies expanding the minimal base signature beyond B1 to B11: most are specialized (AST, difflib, TOML) or composed from B1 to B10 (CSV, simple binary framing), while SQLite is already part of the R6 codebase engine.
