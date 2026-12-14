#!/usr/bin/env python3
"""PreToolUse(Bash) hook: enforce the user's standing rg-over-grep / sd-over-sed policy,
REWRITING the mechanical cases instead of denying them.

Detection is unchanged from the deny-only hook: grep/egrep/fgrep/sed are caught in
*command position* (start of line, after a pipe/`;`/`&&`/`||`/`&`, inside `$( )`/
backticks/`{ }`, or right after git/sudo/xargs/env/time/nice/nohup/command), and
find/bfs is caught when it does plain name/type/path traversal. Matching is limited
to command position so that grep/sed appearing as a *search string* or inside a
*filename* (e.g. `rg "grep"`, `cat notes-about-sed.txt`) is NOT touched.

Quoted arguments are MASKED before matching, so a shell metacharacter or a
tool-name literal INSIDE a quoted rg/sd PATTERN (e.g. `rg 'grep|sed'`,
`rg '(sed)'`, `rg 'foo|find'`) cannot masquerade as a command separator and
trigger a false-positive deny. A quoted span that itself opens a command
substitution (`"$(grep ...)"`) is left active and still caught. The mask is
LENGTH-PRESERVING, so every offset in the masked text maps 1:1 onto the original.

What is new: when every caught occurrence is a MECHANICAL use, the hook emits the
rg/sd/awk/fd equivalent as `hookSpecificOutput.updatedInput` (the harness then runs
the rewritten command) plus a one-line `additionalContext`. Rewriting is
all-or-nothing per command: if any occurrence cannot be translated faithfully the
whole command is DENIED with the original reason text plus one sentence naming the
bail. Only commands the deny-only hook would block are candidates, so the only
possible verdict transition is deny -> rewrite; a command that used to pass still
passes untouched.

Kill switch: `CLAUDE_RGSD_REWRITE=0` (read inside main(), so the replay harness can
flip it per side) restores byte-identical deny-only behavior.

Fails OPEN on a bad payload: any parse/IO error -> allow, so a malformed payload can
never wedge the user's shell. Fails CLOSED inside the rewriter: any exception while
translating falls back to the DENY path, never to allow. Reads the PreToolUse JSON
payload on stdin and emits its decision as JSON on stdout while exiting 0 (the
canonical PreToolUse mechanism; exit 2 would make the harness ignore the JSON and
treat it as a non-blocking error instead).
"""
import json
import os
import re
import sys

# grep/sed only when they start a command (precision over recall: never block
# grep/sed that merely appears as an argument or inside a path/string).
_SEP = r"(?:^|[|&;(`{\n]|\$\(|\bgit\s+|\bsudo\s+|\bxargs\s+|\benv\s+|\btime\s+|\bnice\s+|\bnohup\s+|\bcommand\s+)"
_CMD = r"(grep|egrep|fgrep|sed)"
_PATTERN = re.compile(_SEP + r"\s*" + _CMD + r"\b", re.MULTILINE)

_REASON = (
    "Blocked by your global errgrep/sd policy (PreToolUse hook): this command invokes "
    "`{tool}` in command position. Use `errgrep` (compiled errand-lang search and "
    "--lines/--fields helper at ~/.local/bin/errgrep) instead of grep/rg/awk, and `sd` "
    "instead of sed. `sd` uses Rust-regex syntax: capture groups are $1/${{1}}, "
    "there is no s/// wrapper, and it replaces the whole match literally. For "
    "editing a single known file, prefer the Edit tool over sd. If grep/sed is "
    "genuinely unavoidable here, the user can run it manually to bypass this hook."
)

# find/bfs traversal DENY (same tier as grep/sed). Reuses the command-position
# machinery of _SEP. _FIND_KEEP holds the find-only predicates fd cannot cleanly
# or safely replace; when any is present the command runs untouched. Everything
# else (bare `find .`, -name/-path/-regex, and -type f/d/l/s/p/x) is plain
# traversal that fd does gitignore-pruned, so it is denied and steered to fd.
# Note the asymmetry: -type b/c (device nodes) are KEPT (no fd equivalent) but
# -type d/l/f are NOT (fd -t d/-t l/-t f cover them).
_FIND_PATTERN = re.compile(_SEP + r"\s*(find|bfs)\b", re.MULTILINE)
_FIND_KEEP = re.compile(
    r"(?:^|\s)-(?:delete|exec(?:dir)?|ok(?:dir)?|perm|[acm]time|[acm]min"
    r"|newer\w*|size|empty|user|group|nouser|nogroup|inum|links|f?printf"
    r"|type\s+[bc]\b)"
)
_FIND_DENY = (
    "Blocked by your rg/sd/fd token policy (PreToolUse hook): this runs "
    "`find`/`bfs` for plain name/type/path traversal, which in this shell does "
    "NOT honor .gitignore and walks target/, .lake/, .git/ (a token bomb on your "
    "repos). Use `fd` (installed, gitignore-aware) instead: bare `find .` -> "
    "`fd`; `find . -type f` -> `fd -t f`; `find . -type d` -> `fd -t d`; "
    "`find . -name '*.rs'` -> `fd -e rs` (or `fd '<regex>'`); `find DIR -name X` "
    "-> `fd X DIR`. fd hides dotfiles and ignored paths by default, so add "
    "-H/-I/-u for find-parity when you need them. find runs untouched for the "
    "predicates fd can't cleanly do (-delete, -perm, -exec, -inum, -links, "
    "-printf, and time/size/owner/empty filters). If find is genuinely required "
    "here, run it manually to bypass this hook."
)

_CONTEXT = (
    "[errgrep/sd policy] Rewrote and ran: {cmd}. grep -> errgrep, sed -> sd or "
    "errgrep --lines, find -> fd is house policy; author it that way next time."
)


def _mask_quotes(command):
    """Neutralise the body of single-/double-quoted spans so a shell
    metacharacter or a grep/sed/find literal INSIDE a quoted rg/sd PATTERN
    (`rg 'grep|sed'`, `rg '(sed)'`) is not misread as command position. A quoted
    span that itself opens a command substitution (`$(`, backtick, or `${`) is
    left INTACT so a genuine `"$(grep ...)"` is still denied. Backticks are NOT
    treated as quotes (they open a command substitution = real command
    position). Escape-aware inside double quotes. Fails toward the original
    text: an unterminated quote leaves the remainder untouched."""
    out = []
    n = len(command)
    i = 0
    while i < n:
        ch = command[i]
        if ch == "'" or ch == '"':
            j = i + 1
            body = []
            closed = False
            while j < n:
                cj = command[j]
                if ch == '"' and cj == "\\" and j + 1 < n:
                    body.append(command[j:j + 2])  # escaped char inside "" (\" stays)
                    j += 2
                    continue
                if cj == ch:
                    closed = True
                    break
                body.append(cj)
                j += 1
            span = "".join(body)
            if not closed:
                out.append(command[i:])  # unterminated quote: leave rest verbatim
                return "".join(out)
            active_subst = "$(" in span or "`" in span or "${" in span
            out.append(ch + (span if active_subst else "x" * len(span)) + ch)
            i = j + 1
            continue
        out.append(ch)
        i += 1
    return "".join(out)


def _mask_heredoc_bodies(command, masked):
    """Blank here-document BODIES for classification: that text is file
    content, not shell (token audit 09-17: 15 denies of `cat > f <<'EOF'`
    whose script body mentioned grep or sed, each costing a sub turn). A body
    line carrying `$(` or a backtick can expand at run time under an unquoted
    delimiter, so it stays intact and a `$(grep ...)` there is still denied.
    Length-preserving, so every offset in `masked` still maps to `command`."""
    out = masked
    for start, end in _heredoc_ranges(command, masked):
        body = command[start:end]
        kept = "\n".join(
            line if ("$(" in line or "`" in line) else "x" * len(line)
            for line in body.split("\n")
        )
        out = out[:start] + kept + out[end:]
    return out


def _classify(command):
    """Decide the deny class for a Bash command, quote-masking first so a
    tool-name literal inside a quoted argument never triggers. Returns
    ("rgsd", tool) for a grep/sed invocation, ("find", None) for a plain
    find/bfs traversal, or None to allow."""
    masked = _mask_heredoc_bodies(command, _mask_quotes(command))
    match = _PATTERN.search(masked)
    if match:
        return ("rgsd", match.group(1))
    # find/bfs: deny plain name/type/path traversal (a token bomb that ignores
    # .gitignore) and steer to fd. Stays silent when a find-only predicate fd
    # cannot cleanly replace is present (see _FIND_KEEP).
    if _FIND_PATTERN.search(masked) and not _FIND_KEEP.search(masked):
        return ("find", None)
    return None


# ---------------------------------------------------------------------------
# Rewriter
# ---------------------------------------------------------------------------

_ALL_PATTERN = re.compile(
    _SEP + r"\s*(grep|egrep|fgrep|sed|find|bfs)\b", re.MULTILINE
)


class _Bail(Exception):
    """A mechanical translation is not available: deny instead of rewriting."""


# --- lexical helpers -------------------------------------------------------

_BARE_META = set("$`\\\"'*?[]{}()~|&;<>!#")


def _literal(token):
    """The literal string a token denotes, or None when the token is opaque
    (parameter expansion, command substitution, glob, escape)."""
    if len(token) >= 2 and token[0] == "'" and token[-1] == "'":
        body = token[1:-1]
        return None if "'" in body else body
    if len(token) >= 2 and token[0] == '"' and token[-1] == '"':
        body = token[1:-1]
        if any(c in body for c in ('"', "$", "`", "\\")):
            return None
        return body
    if token and not (set(token) & _BARE_META):
        return token
    return None


_GLOB_META = set("$`\\\"'{}~|&;<>!#()")


def _glob_literal(token):
    """Like _literal, but a BARE glob (`*.rs` in `--include=*.rs`) counts as a
    literal: grep received those characters unexpanded. The value is re-quoted
    on the way out so the shell cannot expand it against the rewriter's cwd."""
    quoted = _literal(token)
    if quoted is not None:
        return quoted
    if token and not (set(token) & _GLOB_META):
        return token
    return None


def _matches_empty(pattern):
    """Can this Rust-regex pattern match the empty string? sd applies a
    multi-line `^`/`$` at the position after a trailing newline, where sed
    applies nothing, so an empty-matching pattern with a non-empty replacement
    would append a spurious line. Fails CLOSED: an exotic pattern Python cannot
    compile counts as empty-matching and bails."""
    try:
        return re.compile(pattern, re.MULTILINE).search("") is not None
    except re.error:
        return True


def _quoted_ranges(command):
    """Byte ranges of quoted BODIES in the real shell reading of a command.
    _mask_quotes deliberately leaves a quoted span active when it holds `$(`,
    a backtick or `${`, so a genuine `"$(grep ...)"` still denies; but text
    inside quotes is DATA (a JSON blob, an rg pattern) and rewriting it would
    change what the command searches for. Rewriting therefore skips it."""
    ranges = []
    i = 0
    n = len(command)
    while i < n:
        ch = command[i]
        if ch == "\\":
            i += 2
            continue
        if ch in ("'", '"'):
            j = i + 1
            while j < n:
                if ch == '"' and command[j] == "\\" and j + 1 < n:
                    j += 2
                    continue
                if command[j] == ch:
                    break
                j += 1
            if j >= n:
                return ranges
            ranges.append((i + 1, j))
            i = j + 1
            continue
        i += 1
    return ranges


def _sq(text):
    """Single-quote a string for the shell (embedded ' becomes '\\'')."""
    return "'" + text.replace("'", "'\\''") + "'"


def _tokenize(text):
    """Split a simple-command span into tokens, preserving the ORIGINAL spelling
    of every token (quotes and escapes included). None on an unterminated
    quote."""
    tokens = []
    cur = []
    i = 0
    n = len(text)
    while i < n:
        ch = text[i]
        if ch.isspace():
            if cur:
                tokens.append("".join(cur))
                cur = []
            i += 1
            continue
        if ch == "\\" and i + 1 < n:
            cur.append(text[i:i + 2])
            i += 2
            continue
        if ch == "'":
            j = text.find("'", i + 1)
            if j < 0:
                return None
            cur.append(text[i:j + 1])
            i = j + 1
            continue
        if ch == '"':
            j = i + 1
            while j < n:
                if text[j] == "\\" and j + 1 < n:
                    j += 2
                    continue
                if text[j] == '"':
                    break
                j += 1
            if j >= n:
                return None
            cur.append(text[i:j + 1])
            i = j + 1
            continue
        cur.append(ch)
        i += 1
    if cur:
        tokens.append("".join(cur))
    return tokens


def _has_unquoted(token, chars):
    i = 0
    n = len(token)
    while i < n:
        ch = token[i]
        if ch == "\\":
            i += 2
            continue
        if ch == "'":
            j = token.find("'", i + 1)
            i = n if j < 0 else j + 1
            continue
        if ch == '"':
            j = i + 1
            while j < n and token[j] != '"':
                j += 2 if token[j] == "\\" else 1
            i = n if j >= n else j + 1
            continue
        if ch in chars:
            return True
        i += 1
    return False


_REDIR_COMPLETE = re.compile(r"^(?:[0-9]*(?:>>|>|<)&[0-9]+-?)$")
_REDIR_BARE = re.compile(r"^(?:&>>?|[0-9]*(?:>>|>|<))$")
_REDIR_PREFIX = re.compile(r"^(?:&>>?|[0-9]*(?:>>|>|<))(?=\S)")


def _split_redirections(tokens):
    """Separate redirection tokens (passed through verbatim) from real
    arguments. Returns (args, redirs); raises _Bail on a shape we cannot read."""
    args = []
    redirs = []
    i = 0
    n = len(tokens)
    while i < n:
        token = tokens[i]
        if token.startswith("<(") or token.startswith(">("):
            raise _Bail("argument is a process substitution")
        if _REDIR_COMPLETE.match(token):
            redirs.append(token)
            i += 1
            continue
        if _REDIR_BARE.match(token):
            redirs.append(token)
            if i + 1 < n:
                redirs.append(tokens[i + 1])
                i += 2
                continue
            i += 1
            continue
        if _REDIR_PREFIX.match(token):
            redirs.append(token)
            i += 1
            continue
        if _has_unquoted(token, "><"):
            raise _Bail("argument carries an inline redirection")
        args.append(token)
        i += 1
    return (args, redirs)


# --- regex translation -----------------------------------------------------

_BRE_META = "(){}+?|"


_BRE_GNU_ONLY = "+?|"


def _bre_to_rust(pattern, gnu=True):
    """POSIX BRE -> Rust regex. `\\(` becomes `(`, bare `(` becomes `\\(`, and so
    on; `\\<`/`\\>` become `\\b`. Anything whose meaning we cannot preserve
    (backreferences, a bracket expression holding a backslash, a positional `^`
    or `$` that is literal in BRE) bails.

    `gnu` selects the dialect. The shell here has BSD grep 2.6 in GNU-compatible
    mode (`\\+`, `\\?`, `\\|`, `\\<`, `\\w` all work) but plain BSD sed, where
    those same escapes are LITERAL characters and `\\t` is a literal `t`. Getting
    this wrong silently changes what a command matches, so sed passes gnu=False."""
    out = []
    i = 0
    n = len(pattern)
    while i < n:
        ch = pattern[i]
        if ch == "\\":
            if i + 1 >= n:
                raise _Bail("pattern ends with a backslash")
            nxt = pattern[i + 1]
            if nxt.isdigit() and nxt != "0":
                raise _Bail("pattern uses a BRE backreference")
            if not gnu and nxt in _BRE_GNU_ONLY:
                out.append("\\" + nxt)  # literal in BSD BRE
            elif nxt in _BRE_META:
                out.append(nxt)
            elif nxt in "<>":
                if not gnu:
                    raise _Bail("BSD sed has no \\< / \\> word boundary")
                out.append("\\b")
            elif nxt.isalnum():
                if not gnu:
                    raise _Bail("BSD sed has no \\%s escape" % nxt)
                out.append("\\" + nxt)
            else:
                out.append("\\" + nxt)
            i += 2
            continue
        if ch == "[":
            j = i + 1
            if j < n and pattern[j] == "^":
                j += 1
            if j < n and pattern[j] == "]":
                j += 1
            while j < n and pattern[j] != "]":
                if pattern[j] == "\\":
                    raise _Bail("bracket expression contains a backslash")
                j += 1
            if j >= n:
                raise _Bail("unterminated bracket expression")
            out.append(pattern[i:j + 1])
            i = j + 1
            continue
        if ch in _BRE_META:
            out.append("\\" + ch)
            i += 1
            continue
        if ch == "^" and i != 0:
            raise _Bail("BRE ^ is literal away from the pattern start")
        if ch == "$" and i != n - 1:
            raise _Bail("BRE $ is literal away from the pattern end")
        out.append(ch)
        i += 1
    return "".join(out)


def _check_ere(pattern, gnu=True):
    """ERE is close enough to Rust regex to pass through, but a backreference is
    not supported by either rg or sd, and BSD ERE (sed -E here) reads `\\t`/`\\w`
    as literal letters where Rust regex reads them as a tab / a class."""
    i = 0
    n = len(pattern)
    while i < n:
        if pattern[i] == "\\" and i + 1 < n:
            nxt = pattern[i + 1]
            if nxt.isdigit() and nxt != "0":
                raise _Bail("pattern uses a backreference")
            if not gnu and nxt.isalnum():
                raise _Bail("BSD ERE has no \\%s escape" % nxt)
            i += 2
            continue
        i += 1
    return pattern


# --- grep ------------------------------------------------------------------

_GREP_SAME = set("nilcvwxoqabHFP")
_GREP_DROP = set("rEGI")
_GREP_RENAME = {
    "L": "--files-without-match",
    "h": "--no-filename",
    "R": "--follow",
    "z": "--null-data",
    "Z": "--null",
    "s": "--no-messages",
    "y": "-i",
}
_GREP_NUM = set("ABCm")
_GREP_VAL = set("efd")

_GREP_LONG = {
    "--recursive": None,
    "--extended-regexp": None,
    "--basic-regexp": None,
    "--line-number": "-n",
    "--ignore-case": "-i",
    "--files-with-matches": "-l",
    "--count": "-c",
    "--invert-match": "-v",
    "--word-regexp": "-w",
    "--line-regexp": "-x",
    "--only-matching": "-o",
    "--quiet": "-q",
    "--silent": "-q",
    "--text": "-a",
    "--byte-offset": "-b",
    "--with-filename": "-H",
    "--no-filename": "--no-filename",
    "--files-without-match": "--files-without-match",
    "--fixed-strings": "-F",
    "--perl-regexp": "-P",
    "--no-messages": "--no-messages",
    "--dereference-recursive": "--follow",
    "--null-data": "--null-data",
    "--null": "--null",
    "--line-buffered": "--line-buffered",
    "--color": "--color=auto",
    "--colour": "--color=auto",
}
_GREP_LONG_NUM = {
    "--after-context": "-A",
    "--before-context": "-B",
    "--context": "-C",
    "--max-count": "-m",
}
_GIT_GREP_BAD = {
    "--cached", "--untracked", "--no-index", "-O", "--and", "--or", "--not",
    "--all-match", "--open-files-in-pager", "--recurse-submodules",
}


def _rewrite_grep(tool, args, is_git, piped, external):
    """grep/egrep/fgrep (optionally `git grep`) -> rg."""
    if is_git and any(a in _GIT_GREP_BAD or a.startswith("-O") for a in args):
        raise _Bail("git grep uses a git-only option")

    flags = []
    epats = []
    pos_pat = None
    paths = []
    paths_before_dashdash = 0
    recursive = bool(is_git)
    ere = tool == "egrep"
    fixed = tool == "fgrep"
    perl = False
    no_opts = False
    if fixed:
        flags.append("-F")

    def take_value(index, name):
        if index + 1 >= len(args):
            raise _Bail("grep %s has no value" % name)
        return (index + 1, args[index + 1])

    def glob_arg(raw, prefix="", suffix=""):
        value = _glob_literal(raw)
        if value is None:
            raise _Bail("grep include/exclude glob is not a literal")
        return _sq(prefix + value + suffix)

    i = 0
    while i < len(args):
        arg = args[i]
        if no_opts or arg == "-" or not arg.startswith("-"):
            if pos_pat is None and not epats:
                pos_pat = arg
            else:
                paths.append(arg)
                if not no_opts:
                    paths_before_dashdash += 1
            i += 1
            continue
        if arg == "--":
            no_opts = True
            i += 1
            continue
        if arg.startswith("--"):
            head, sep, tail = arg.partition("=")
            if arg in ("--binary-files=without-match", "--directories=skip"):
                i += 1
                continue
            if head in ("--binary-files", "--directories") and sep:
                raise _Bail("grep %s is not translatable" % arg)
            if arg in _GREP_LONG:
                if arg in ("--recursive", "--dereference-recursive"):
                    recursive = True
                if arg == "--extended-regexp":
                    ere = True
                if arg == "--fixed-strings":
                    fixed = True
                if arg == "--perl-regexp":
                    perl = True
                mapped = _GREP_LONG[arg]
                if mapped:
                    flags.append(mapped)
                i += 1
                continue
            if head in ("--color", "--colour") and sep:
                flags.append("--color=" + tail)
                i += 1
                continue
            if head == "--include":
                value = tail if sep else None
                if value is None:
                    i, value = take_value(i, "--include")
                flags.extend(["-g", glob_arg(value)])
                i += 1
                continue
            if head in ("--exclude", "--exclude-dir"):
                value = tail if sep else None
                if value is None:
                    i, value = take_value(i, head)
                suffix = "/" if head == "--exclude-dir" else ""
                flags.extend(["-g", glob_arg(value, "!", suffix)])
                i += 1
                continue
            if head in _GREP_LONG_NUM:
                value = tail if sep else None
                if value is None:
                    i, value = take_value(i, head)
                flags.extend([_GREP_LONG_NUM[head], value])
                i += 1
                continue
            if head == "--regexp":
                value = tail if sep else None
                if value is None:
                    i, value = take_value(i, head)
                epats.append(value)
                i += 1
                continue
            if head == "--file":
                value = tail if sep else None
                if value is None:
                    i, value = take_value(i, head)
                flags.extend(["-f", value])
                i += 1
                continue
            raise _Bail("grep flag %s is not translatable" % arg)

        # bundled short flags
        chars = arg[1:]
        j = 0
        while j < len(chars):
            ch = chars[j]
            rest = chars[j + 1:]
            if ch in _GREP_DROP:
                if ch == "r":
                    recursive = True
                if ch == "E":
                    ere = True
                j += 1
                continue
            if ch in _GREP_SAME:
                if ch == "F":
                    fixed = True
                if ch == "P":
                    perl = True
                flags.append("-" + ch)
                j += 1
                continue
            if ch in _GREP_RENAME:
                if ch == "R":
                    recursive = True
                flags.append(_GREP_RENAME[ch])
                j += 1
                continue
            if ch in _GREP_NUM:
                if rest:
                    value = rest
                else:
                    i, value = take_value(i, "-" + ch)
                flags.extend(["-" + ch, value])
                j = len(chars)
                break
            if ch in _GREP_VAL:
                if rest:
                    value = rest
                else:
                    i, value = take_value(i, "-" + ch)
                if ch == "e":
                    epats.append(value)
                elif ch == "f":
                    flags.extend(["-f", value])
                else:
                    if _literal(value) != "skip":
                        raise _Bail("grep -d %s is not translatable" % value)
                j = len(chars)
                break
            raise _Bail("grep flag -%s is not translatable" % ch)
        i += 1

    if is_git and paths_before_dashdash:
        raise _Bail("git grep takes a pathspec before --")
    if is_git and any(_has_unquoted(p, "*?[") for p in paths):
        raise _Bail("git grep pathspec is a glob")

    def emit_pattern(token):
        if fixed or perl:
            return token
        value = _literal(token)
        if value is None:
            return token
        translated = _check_ere(value) if ere else _bre_to_rust(value)
        return token if translated == value else _sq(translated)

    _UNSUPPORTED_ERRGREP = {
        "-x", "-a", "-b", "-f", "-P",
        "--files-without-match", "--no-messages", "--null", "--null-data",
        "--line-buffered",
    }
    for fl in flags:
        if fl in _UNSUPPORTED_ERRGREP:
            raise _Bail("grep flag %s has no direct errgrep rewrite" % fl)

    out = ["errgrep"] + flags
    if epats:
        for token in epats:
            out.extend(["-e", emit_pattern(token)])
    elif pos_pat is not None:
        out.append(emit_pattern(pos_pat))
    else:
        raise _Bail("grep has no pattern")
    out.extend(paths)

    if not paths and not is_git and not external:
        if recursive:
            out.append(".")
        elif not piped:
            raise _Bail("grep has no path and does not read a pipe")
    return " ".join(out)


# --- sed -------------------------------------------------------------------

_SED_RANGE_ONE = re.compile(r"^(\d+)p$")
_SED_RANGE_TWO = re.compile(r"^(\d+),(\d+)p$")
_SED_RANGE_END = re.compile(r"^(\d+),\$p$")


def _sed_replacement(rep, delim, shift):
    """sed replacement -> sd replacement. `\\N` -> `${N+shift}`, `&` -> `$0`,
    `\\&` -> `&`, `$` -> `$$`. Returns (text, uses_whole_match)."""
    out = []
    whole = False
    i = 0
    n = len(rep)
    while i < n:
        ch = rep[i]
        if ch == "\\":
            if i + 1 >= n:
                raise _Bail("sed replacement ends with a backslash")
            nxt = rep[i + 1]
            if nxt.isdigit():
                if nxt == "0":
                    whole = True
                    out.append("$0")
                else:
                    out.append("${%d}" % (int(nxt) + shift))
            elif nxt == "&":
                out.append("&")
            elif nxt == "\\":
                out.append("\\")
            elif nxt == delim:
                out.append(delim)
            else:
                raise _Bail("sed replacement uses \\%s" % nxt)
            i += 2
            continue
        if ch == "&":
            whole = True
            out.append("$0")
            i += 1
            continue
        if ch == "$":
            out.append("$$")
            i += 1
            continue
        out.append(ch)
        i += 1
    return ("".join(out), whole)


def _rewrite_sed(args, piped):
    """sed -> sd (for a single s///) or awk (for a numeric print range)."""
    quiet = False
    ere = False
    in_place = False
    script = None
    script_from_e = False
    files = []
    no_opts = False

    i = 0
    while i < len(args):
        arg = args[i]
        if no_opts or arg == "-" or not arg.startswith("-"):
            if script is None:
                script = arg
            else:
                files.append(arg)
            i += 1
            continue
        if arg == "--":
            no_opts = True
            i += 1
            continue
        if arg.startswith("--"):
            head, sep, tail = arg.partition("=")
            if arg in ("--quiet", "--silent"):
                quiet = True
                i += 1
                continue
            if arg == "--regexp-extended":
                ere = True
                i += 1
                continue
            if arg == "--in-place":
                # GNU-only spelling; the sed on this box is BSD and errors out.
                raise _Bail("sed --in-place is GNU-only and fails on BSD sed")
            if head == "--expression":
                value = tail if sep else None
                if value is None:
                    if i + 1 >= len(args):
                        raise _Bail("sed --expression has no script")
                    i += 1
                    value = args[i]
                if script is not None and script_from_e:
                    raise _Bail("sed has more than one script")
                if script is not None:
                    raise _Bail("sed has more than one script")
                script = value
                script_from_e = True
                i += 1
                continue
            raise _Bail("sed flag %s is not translatable" % arg)

        chars = arg[1:]
        j = 0
        consumed_bundle = False
        while j < len(chars):
            ch = chars[j]
            rest = chars[j + 1:]
            if ch == "n":
                quiet = True
                j += 1
                continue
            if ch in "Er":
                ere = True
                j += 1
                continue
            if ch == "i":
                # BSD sed (this box) REQUIRES a suffix argument after -i, so
                # `sed -i 's/a/b/' f` reads the script as the suffix and errors.
                # Only the unambiguous empty-suffix forms are translatable.
                if rest and rest not in ("''", '""'):
                    raise _Bail("sed -i carries a backup suffix")
                if not rest:
                    if i + 1 >= len(args) or args[i + 1] not in ("''", '""'):
                        raise _Bail(
                            "sed -i without an empty backup suffix is ambiguous "
                            "on BSD sed")
                    i += 1
                in_place = True
                consumed_bundle = True
                break
            if ch == "e":
                if rest:
                    value = rest
                else:
                    if i + 1 >= len(args):
                        raise _Bail("sed -e has no script")
                    i += 1
                    value = args[i]
                if script is not None:
                    raise _Bail("sed has more than one script")
                script = value
                script_from_e = True
                consumed_bundle = True
                break
            raise _Bail("sed flag -%s is not translatable" % ch)
        if not consumed_bundle and not chars:
            raise _Bail("sed got a bare dash flag")
        i += 1

    if script is None:
        raise _Bail("sed has no script")
    body = _literal(script)
    if body is None:
        raise _Bail("sed script is not a literal")

    if body.startswith("s") and len(body) > 1:
        return _rewrite_sed_subst(body, quiet, ere, in_place, files, piped)

    for pattern, template in (
        (_SED_RANGE_TWO, "%s:%s"),
        (_SED_RANGE_END, "%s:"),
        (_SED_RANGE_ONE, "%s"),
    ):
        match = pattern.match(body)
        if not match:
            continue
        if not quiet:
            raise _Bail("sed print range without -n")
        if in_place:
            raise _Bail("sed -i with a print range")
        spec = template % match.groups()
        out = ["errgrep", "--lines", spec, "-N"] + files
        if not files and not piped:
            raise _Bail("sed reads no file and does not read a pipe")
        return " ".join(out)
    raise _Bail("sed script is not a single s/// or numeric range")


def _rewrite_sed_subst(body, quiet, ere, in_place, files, piped):
    delim = body[1]
    if delim.isalnum() or delim in ("\\", "\n"):
        raise _Bail("sed s command uses an unusable delimiter")
    parts = []
    cur = []
    k = 2
    n = len(body)
    while k < n and len(parts) < 2:
        ch = body[k]
        if ch == "\\" and k + 1 < n:
            cur.append(body[k:k + 2])
            k += 2
            continue
        if ch == delim:
            parts.append("".join(cur))
            cur = []
            k += 1
            continue
        cur.append(ch)
        k += 1
    if len(parts) < 2:
        raise _Bail("sed s command is unterminated")
    sflags = body[k:]
    if set(sflags) - set("giI"):
        raise _Bail("sed s command uses a flag beyond g/i/I")
    if quiet:
        raise _Bail("sed -n with an s command suppresses output")

    pat, rep = parts
    if delim != "/" and ("\\" + delim) in pat:
        raise _Bail("sed pattern escapes its own delimiter")
    global_flag = "g" in sflags
    icase = "i" in sflags or "I" in sflags
    translated = (_check_ere(pat, gnu=False) if ere
                  else _bre_to_rust(pat, gnu=False))
    anchored = pat.startswith("^")
    shift = 0 if (global_flag or anchored) else 1
    replacement, whole = _sed_replacement(rep, delim, shift)
    if shift and whole:
        raise _Bail("sed no-g replacement uses & (the whole match)")
    find = translated if shift == 0 else "^(.*?)" + translated
    if shift:
        replacement = "${1}" + replacement
    if replacement and _matches_empty(find):
        raise _Bail("the pattern can match the empty string, where sd also "
                    "substitutes past the trailing newline")

    out = ["sd"]
    if icase:
        out.extend(["-f", "i"])
    out.extend([_sq(find), _sq(replacement)])
    if in_place:
        if not files:
            raise _Bail("sed -i has no file")
        out.extend(files)
        return " ".join(out)
    if len(files) == 1:
        out.extend(["<", files[0]])
        return " ".join(out)
    if not files:
        if not piped:
            raise _Bail("sed reads no file and does not read a pipe")
        return " ".join(out)
    raise _Bail("sed rewrites several files without -i")


# --- find ------------------------------------------------------------------

_FIND_TYPES = set("fdlspx")


def _rewrite_find(args):
    """find/bfs plain traversal -> fd."""
    follow = False
    path = None
    glob_raw = None
    glob_full = False
    icase = False
    maxdepth = None
    mindepth = None
    ftype = None
    print0 = False

    i = 0
    while i < len(args) and args[i] in ("-L", "-H", "-P"):
        if args[i] in ("-L", "-H"):
            follow = True
        i += 1
    if i < len(args) and not args[i].startswith("-"):
        path = args[i]
        i += 1

    def take(index, name):
        if index + 1 >= len(args):
            raise _Bail("find %s has no value" % name)
        return args[index + 1]

    while i < len(args):
        arg = args[i]
        if not arg.startswith("-"):
            raise _Bail("find takes a second path or an operand")
        if arg == "-maxdepth":
            value = _literal(take(i, arg))
            if value is None or not value.isdigit():
                raise _Bail("find -maxdepth is not a number")
            if value == "0":
                # find -maxdepth 0 prints the search root itself; fd never does.
                raise _Bail("find -maxdepth 0 lists only the root, which fd "
                            "cannot express")
            maxdepth = value
            i += 2
            continue
        if arg == "-mindepth":
            value = _literal(take(i, arg))
            if value is None or not value.isdigit():
                raise _Bail("find -mindepth is not a number")
            mindepth = value
            i += 2
            continue
        if arg == "-type":
            value = _literal(take(i, arg))
            if value is None or value not in _FIND_TYPES:
                raise _Bail("find -type %s has no fd equivalent" % value)
            ftype = value
            i += 2
            continue
        if arg in ("-name", "-iname", "-path", "-ipath", "-wholename"):
            if glob_raw is not None:
                raise _Bail("find uses more than one name/path test")
            value = _literal(take(i, arg))
            if value is None:
                raise _Bail("find name pattern is not a literal")
            glob_raw = value
            glob_full = arg in ("-path", "-ipath", "-wholename")
            icase = arg in ("-iname", "-ipath")
            i += 2
            continue
        if arg == "-print":
            i += 1
            continue
        if arg == "-print0":
            print0 = True
            i += 1
            continue
        raise _Bail("find predicate %s has no fd equivalent" % arg)

    out = ["fd"]
    if follow:
        out.append("-L")
    if glob_raw is not None and glob_raw.startswith("."):
        out.append("-H")
    if icase:
        out.append("-i")
    if maxdepth is not None:
        out.extend(["-d", maxdepth])
    if mindepth is not None:
        out.extend(["--min-depth", mindepth])
    if ftype is not None:
        out.extend(["-t", ftype])
    if glob_full:
        out.append("-p")
    if glob_raw is not None:
        out.extend(["-g", _sq(glob_raw)])
    elif path is not None:
        out.append(".")
    if print0:
        out.append("-0")
    if path is not None:
        out.append(path)
    return " ".join(out)


# --- span location ---------------------------------------------------------

def _span_end(masked, start):
    """End of the simple command that starts at `start`: the next UNQUOTED
    terminator at nesting depth 0."""
    depth = 0
    i = start
    n = len(masked)
    while i < n:
        ch = masked[i]
        if ch == "\\":
            i += 2
            continue
        if ch in ("'", '"'):
            j = i + 1
            while j < n and masked[j] != ch:
                j += 2 if (ch == '"' and masked[j] == "\\") else 1
            if j >= n:
                return n
            i = j + 1
            continue
        if ch == "`":
            return i
        if ch == "$" and i + 1 < n and masked[i + 1] == "(":
            depth += 1
            i += 2
            continue
        if ch == "$" and i + 1 < n and masked[i + 1] == "{":
            j = masked.find("}", i + 2)
            i = n if j < 0 else j + 1
            continue
        if ch == "(":
            depth += 1
            i += 1
            continue
        if ch == ")":
            if depth == 0:
                return i
            depth -= 1
            i += 1
            continue
        if ch == "&":
            prev = masked[i - 1] if i > 0 else ""
            nxt = masked[i + 1] if i + 1 < n else ""
            if prev in "><" or nxt == ">":
                i += 1
                continue
            if depth == 0:
                return i
            i += 1
            continue
        if ch in ("|", ";", "\n"):
            if depth == 0:
                return i
            i += 1
            continue
        i += 1
    return n


_HEREDOC_HEAD = re.compile(r"<<-?\s*(['\"]?)([A-Za-z_][A-Za-z0-9_.-]*)\1")


def _heredoc_ranges(command, masked):
    """Byte ranges of heredoc BODIES: that text is file content, never shell."""
    ranges = []
    for match in re.finditer("<<", masked):
        i = match.start()
        if masked[i:i + 3] == "<<<" or (i > 0 and masked[i - 1] == "<"):
            continue
        head = _HEREDOC_HEAD.match(command, i)
        if not head:
            continue
        delim = head.group(2)
        newline = command.find("\n", head.end())
        if newline < 0:
            ranges.append((head.end(), len(command)))
            continue
        body_start = newline + 1
        end = len(command)
        pos = body_start
        while pos <= len(command):
            eol = command.find("\n", pos)
            line = command[pos:eol if eol >= 0 else len(command)]
            if line.strip() == delim:
                end = pos
                break
            if eol < 0:
                break
            pos = eol + 1
        ranges.append((body_start, end))
    return ranges


def _preceded_by_pipe(masked, start):
    k = start - 1
    while k >= 0 and masked[k] in " \t":
        k -= 1
    if k < 0 or masked[k] != "|":
        return False
    return k == 0 or masked[k - 1] != "|"


_GIT_PREFIX = re.compile(r"\bgit\s+$")
_XARGS_PREFIX = re.compile(r"\bxargs\s+$")


def rewrite_command(command):
    """Translate every command-position grep/sed/find occurrence in `command`.
    Returns (new_command, None) on success or (None, bail_reason). All or
    nothing: one untranslatable occurrence denies the whole command."""
    if _classify(command) is None:
        return (None, "command is not blocked")
    masked = _mask_quotes(command)
    heredocs = _heredoc_ranges(command, masked)
    quoted = _quoted_ranges(command)
    occurrences = list(_ALL_PATTERN.finditer(masked))
    if not occurrences:
        return (None, "no command-position occurrence was located")
    find_keep = bool(_FIND_KEEP.search(masked))

    edits = []
    for match in occurrences:
        tool = match.group(1)
        start = match.start(1)
        if any(low <= start < high for low, high in heredocs):
            return (None, "an occurrence lies inside a heredoc body")
        if any(low <= start < high for low, high in quoted):
            return (None, "an occurrence lies inside a quoted string")
        if tool in ("find", "bfs") and find_keep:
            return (None, "find uses a predicate fd cannot replace")
        end = _span_end(masked, start)
        prefix = masked[:start]
        git_match = _GIT_PREFIX.search(prefix)
        is_git = bool(git_match) and tool == "grep"
        external = bool(_XARGS_PREFIX.search(prefix))
        piped = _preceded_by_pipe(masked, start)
        span_start = git_match.start() if is_git else start
        raw = command[start:end]
        trail = raw[len(raw.rstrip()):]
        tokens = _tokenize(raw.rstrip())
        if tokens is None:
            return (None, "the command span could not be tokenized")
        try:
            args, redirs = _split_redirections(tokens[1:])
            if tool in ("grep", "egrep", "fgrep"):
                new = _rewrite_grep(tool, args, is_git, piped, external)
            elif tool == "sed":
                new = _rewrite_sed(args, piped)
            else:
                new = _rewrite_find(args)
        except _Bail as exc:
            return (None, str(exc))
        if redirs:
            new = new + " " + " ".join(redirs)
        edits.append((span_start, end, new + trail))

    out = []
    pos = 0
    for span_start, end, new in edits:
        if span_start < pos:
            return (None, "rewrite spans overlap")
        out.append(command[pos:span_start])
        out.append(new)
        pos = end
    out.append(command[pos:])
    new_command = "".join(out)
    if new_command == command:
        return (None, "the rewrite changed nothing")
    if _classify(new_command) is not None:
        return (None, "the rewritten command would still be blocked")
    return (new_command, None)


def main() -> int:
    try:
        payload = json.load(sys.stdin)
    except Exception:
        return 0  # fail open: never wedge the shell on a bad payload

    if payload.get("tool_name") != "Bash":
        return 0

    tool_input = payload.get("tool_input", {})
    if not isinstance(tool_input, dict):
        return 0
    command = tool_input.get("command", "")
    if not isinstance(command, str):
        return 0

    verdict = _classify(command)
    if verdict is None:
        return 0
    kind, tool = verdict

    bail = None
    if os.environ.get("CLAUDE_RGSD_REWRITE", "1") != "0":
        try:
            new_command, bail = rewrite_command(command)
        except Exception:
            new_command, bail = (None, "the rewriter raised")
        if new_command:
            updated = dict(tool_input)
            updated["command"] = new_command
            print(json.dumps({
                "hookSpecificOutput": {
                    "hookEventName": "PreToolUse",
                    "updatedInput": updated,
                    "additionalContext": _CONTEXT.format(cmd=new_command),
                }
            }))
            return 0

    reason = _REASON.format(tool=tool) if kind == "rgsd" else _FIND_DENY
    if bail:
        reason = reason + " Rewrite bailed: " + bail + "."
    decision = {
        "hookSpecificOutput": {
            "hookEventName": "PreToolUse",
            "permissionDecision": "deny",
            "permissionDecisionReason": reason,
        }
    }
    print(json.dumps(decision))
    return 0


if __name__ == "__main__":
    sys.exit(main())
