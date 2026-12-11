#!/usr/bin/env python3
"""agent-type-guard.py -- PreToolUse(Task|Agent): route every ad-hoc Agent spawn
through a minimal-tool-surface agent definition (wf-* and friends).

Why (2026-09-08 24h token audit): ad-hoc Agent-tool agents were 25% of all
subagent spend. A general-purpose spawn carries the full tool schema block plus
the ~3.3k-token skill catalog in a COLD prefix that no sibling shares, and it
inherits the session model. The wf-* definitions pin a small `tools:` list, a
model and an effort, so the prefix drops from ~24k to ~10k tokens per agent.

A PreToolUse hook can NOT rewrite `subagent_type` (tool metadata is excluded
from updatedInput), so this guard DENIES fat spawns with a one-line routing
table; the caller re-issues the same call with the named type. One extra
main-loop step buys ~14k tokens per agent.

Rules
  allowed silently : any type in MINIMAL, or 'fork' (inherits by design), or a
                     type whose definition file declares a `tools:` line
  nudge            : a type whose definition exists but declares no `tools:`
                     (inherits every tool)
  deny             : missing subagent_type, or one of the FAT built-ins
                     (general-purpose, claude, Explore, Plan)
  unknown, no def  : allowed silently (effort-routing-guard already denies a
                     type that fails to resolve)

Tiers in TABLE mirror the agent definitions on disk (user ruling 2026-09-23:
no tier targeted Fable from then to 2026-10-03; user ruling 2026-09-29: closer and
mechanical move to Sonnet 5; user ruling 2026-10-02: mechanical moves on to
opus/xhigh). wf-reviewer, wf-verifier and wf-builder run fable at xhigh
effort with an opus/xhigh fallback (user ruling 2026-10-03; all three ran
opus/xhigh before that, the builder from 2026-10-01, the others from
2026-09-23), wf-mechanical runs opus at xhigh effort (user ruling 2026-10-02;
sonnet/high from 2026-09-29, opus/medium from 2026-09-22), and wf-closer runs
sonnet at high effort (user ruling 2026-09-29; opus/medium from 2026-09-22 to
2026-09-29). Finder-labelled stages (find/finder/lens/hunt/scan) pin
sonnet/high at the call site, even under wf-reviewer (user ruling 2026-09-29;
opus/medium from 2026-09-23). wf-builder and
wf-verifier never run a sonnet model; effort-routing-guard denies that. An
opus builder or verifier (the fallback after a fable death, user ruling
2026-10-03) that stops on the classifier halts and reports.

Escapes
  prompt contains `[adhoc-type-ok]`     -> allow this call (context line only)
  AGENT_TYPE_GUARD=nudge                -> never deny, nudge instead
  AGENT_TYPE_GUARD=off | =0             -> silent
Fail-open: any exception exits 0 with no output.
Tests: python3 -P test_agent_type_guard.py (sibling file)
"""
import json
import os
import re
import sys

MINIMAL = {
    "wf-mechanical", "wf-reviewer", "wf-verifier", "wf-builder", "wf-closer",
    "safe-run-auditor", "web-summarize", "statusline-setup", "claude-code-guide",
}
FAT = {"", "general-purpose", "claude", "Explore", "Plan"}
MARKER = "[adhoc-type-ok]"

ROUTES = (
    ("wf-builder", r"\b(edit|implement|fix|patch|apply|write|repair|refactor|build|add|create|port|migrate)\b"),
    ("wf-verifier", r"\b(verify|refute|adjudicat\w*|judge|confirm|attack|disprove|check)\b"),
    ("wf-reviewer", r"\b(review|defect|finding|hunt|scan|audit|bug|vulnerab\w*)\b"),
    ("wf-closer", r"\b(stage|git add|commit message|copy artifacts?|refresh (the )?index|tally|count)\b"),
    ("web-summarize", r"\b(url|https?://|web ?page|summari[sz]e (the )?(site|page|link))\b"),
)

TABLE = (
    "  wf-mechanical  read-only search / extract / structured return  (Read Bash Grep Glob; opus xhigh)\n"
    "  wf-reviewer    find defects in a diff or slice               (Read Bash Grep Glob; fable xhigh, opus xhigh fallback)\n"
    "  wf-verifier    refute or adjudicate a claim                  (Read Bash Grep Glob; fable xhigh, opus xhigh fallback)\n"
    "  wf-builder     edit / implement / fix files                  (+Edit Write; fable xhigh, opus xhigh fallback)\n"
    "  wf-closer      git add, commit-msg file, copy, rerun, count  (+Edit Write; sonnet high)\n"
    "  web-summarize  read web pages only                           (WebFetch WebSearch Read; sonnet high)\n"
    "  safe-run-auditor  static is-it-safe-to-run review           (Read Grep Glob)"
)


def _emit(obj):
    print(json.dumps({"hookSpecificOutput": {"hookEventName": "PreToolUse", **obj}}))


def _def_paths(sub_type, cwd):
    home = os.path.expanduser("~")
    out = [os.path.join(home, ".claude", "agents", f"{sub_type}.md")]
    if cwd:
        out.insert(0, os.path.join(cwd, ".claude", "agents", f"{sub_type}.md"))
    return out


def _def_tools_line(sub_type, cwd):
    """None when no definition file resolves; True/False for a `tools:` line
    inside the frontmatter of the first definition found."""
    if not re.fullmatch(r"[A-Za-z0-9_.-]{1,80}", sub_type or ""):
        return None
    for p in _def_paths(sub_type, cwd):
        try:
            with open(p, encoding="utf-8") as fh:
                head = fh.read(4096)
        except OSError:
            continue
        m = re.match(r"---\n(.*?)\n---", head, re.S)
        fm = m.group(1) if m else ""
        return bool(re.search(r"^tools:\s*\S", fm, re.M))
    return None


def suggest(text):
    low = (text or "").lower()
    hits = [name for name, pat in ROUTES if re.search(pat, low)]
    return hits[0] if hits else "wf-mechanical"


def deny_reason(shown, picked):
    return (
        f"agent-type guard (deny): subagent_type '{shown}' spawns the full tool "
        "surface (every tool schema + the ~3.3k-token skill catalog) in a cold "
        "prefix no sibling shares, and inherits the session model. Ad-hoc agents "
        "were 25% of subagent spend in the 2026-09-08 audit.\n"
        f"Re-issue the SAME call with subagent_type '{picked}' (picked from the "
        "prompt wording; choose another row if it fits better):\n"
        + TABLE + "\n"
        "The Agent tool has no per-call tool list: the small `tools:` list lives "
        "in the definition, so naming the type IS the tool list. Keep the prompt "
        "exact and hand it a return schema or a file to write. If the spawn truly "
        f"needs the general-purpose surface, append {MARKER} to the prompt "
        "(or set AGENT_TYPE_GUARD=nudge for the call)."
    )


def handle(ti, cwd, mode):
    sub_type = (ti.get("subagent_type") or "").strip()
    prompt = ti.get("prompt") or ""
    desc = ti.get("description") or ""
    if sub_type == "fork" or sub_type in MINIMAL:
        return
    if MARKER in prompt or MARKER in desc:
        _emit({"additionalContext": (
            f"[agent-type] {MARKER} honoured: '{sub_type or 'general-purpose'}' "
            "spawned with the full tool surface (cold ~24k-token prefix)."
        )})
        return
    if sub_type in FAT:
        shown = sub_type or "general-purpose"
        picked = suggest(f"{desc} {prompt}")
        if mode == "deny":
            _emit({"permissionDecision": "deny",
                   "permissionDecisionReason": deny_reason(shown, picked)})
            return
        _emit({"additionalContext": (
            f"[agent-type] '{shown}' carries the full tool surface in a cold "
            f"prefix; next time spawn '{picked}' (AGENT_TYPE_GUARD=nudge is on)."
        )})
        return
    has_tools = _def_tools_line(sub_type, cwd)
    if has_tools is False:
        _emit({"additionalContext": (
            f"[agent-type] definition '{sub_type}' declares no `tools:` line, so "
            "it inherits every tool schema (+ skill catalog) into its prefix. Add "
            "a `tools:` list to the definition, or spawn a wf-* type."
        )})


def main():
    raw = sys.stdin.read()
    payload = json.loads(raw) if raw.strip() else {}
    mode = os.environ.get("AGENT_TYPE_GUARD", "deny").strip().lower()
    if mode in ("off", "0", "false", "no"):
        return
    if mode not in ("deny", "nudge"):
        mode = "deny"
    if payload.get("tool_name") not in ("Agent", "Task"):
        return
    ti = payload.get("tool_input") or {}
    if not isinstance(ti, dict):
        return
    handle(ti, payload.get("cwd"), mode)


if __name__ == "__main__":
    try:
        main()
    except Exception:
        pass  # fail open: never wedge a tool call
    sys.exit(0)
