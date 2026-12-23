/* Structured JSON output and deterministic repair hints for `langc check --json`
   (S8 U5, Q-S8-4 to Q-S8-8 (a), docs/CHECK-JSON.md). Pure C99, TinyCC clean. */
#include "check_json.h"

#include <string.h>

#include "front/front.h"
#include "front/json.h"
#include "run/run.h"

typedef struct {
  const char *code;
  const char *hint;
} HintRow;

static const char HINT_FALLBACK[] =
  "Read the message, correct the named definition, then run langc check again.";

/* Strictly sorted by code (strcmp order). Covers every diagnostic code
   emitted by src/front/check.c, src/front/lexer.c, src/front/parser.c, src/front/imports.c,
   src/front/eval.c, src/front/pattern.c, src/fmt.c, and the check/fmt paths
   of src/main.c. */
static const HintRow HINT_TABLE[] = {
  {"BLOCK_ORDER", "Reorder the mutual block so each family header references only earlier sorts of the block."},
  {"CANONICAL_LITERAL", "Pass a literal of the exact form and byte length required by the canonical constructor."},
  {"CHECK_DEPTH", "Split the deeply nested term into smaller helper definitions."},
  {"DOMAIN_FAMILY", "Fix the domain family declaration so recursive fields satisfy strict positivity and parameter rules."},
  {"ENTRY_BUDGET", "Reduce the Entry budget literal so it does not exceed 1073741824 bytes."},
  {"ENTRY_FORM", "Write the Entry definition as entryOf BUDGET FUEL BODY HANDLER with Nat numerals."},
  {"EVAL_ARGS", "Pass the expected number and types of Nat, Flag, Bool, Int, or Text arguments to langc eval."},
  {"EVAL_DEPTH", "Reduce the evaluation nesting depth by factoring the term into smaller definitions."},
  {"EVAL_ENTRY", "Name an existing program definition that evaluates to a printable entry value."},
  {"EVAL_FUEL", "Reduce the normalization work so evaluation finishes within the fuel limit."},
  {"EVAL_PRINT", "Evaluate a definition whose normal form has a printable surface syntax."},
  {"FIN_CASE", "Fix the failing branch of finCase so every Fin index satisfies the target type."},
  {"FIN_RANGE", "Use a closed Nat literal strictly smaller than the Fin bound."},
  {"FMT_DIFF", "Run langc fmt on the file and write the canonical output back to disk."},
  {"GLUE_BINDER", "Replace the Glue branch binder with _ because a Glue branch cannot use the tube variable."},
  {"GLUE_BOUNDARY", "Adjust the glue base term so unglue matches each branch where its face key holds."},
  {"GLUE_EQUIV", "Give each Glue branch a pair pack T e where T has type Type 0 and e has type Equiv T A."},
  {"HCOMP_CAP", "Match the hcomp base term to each tube branch evaluated at i0."},
  {"HCOMP_UNIVERSE", "Keep hcomp universe arguments at Type 0 where Glue is supported."},
  {"HIT_BOUNDARY", "Align the higher inductive constructor boundary fields with the earlier recursive fields."},
  {"HIT_INDEX", "Give each path constructor boundary term the same family index as the constructor result."},
  {"IMPORT_CYCLE", "Break the import cycle by moving shared definitions to a separate file."},
  {"IMPORT_LIMIT", "Reduce the program to at most 64 distinct files including the root."},
  {"IMPORT_NAME", "Select a definition declared in the named file or import it directly from its defining file."},
  {"IMPORT_PATH", "Use a nonempty quoted file path within the system path limit and without NUL bytes."},
  {"IMPORT_SOURCE", "Check a local file with langc or supply self-contained source text."},
  {"INTERNAL", "Report this internal compiler fault along with the minimal failing program."},
  {"INTERVAL_TYPE", "Bind interval variables only in path abstractions or PathP lines, not as ordinary types."},
  {"IO", "Verify that the file path exists and is readable."},
  {"IO_SIZE", "Reduce the source file size so it does not exceed the 1048576-byte limit."},
  {"LEX_BYTES", "Fix the Bytes literal escapes, use \\xHH for non-ASCII or control bytes, and close the quote on the same line."},
  {"LEX_CHAR", "Remove the unexpected character or separate the number literal from the following identifier."},
  {"LEX_STRING", "Fix the Text literal escape or interpolation hole and close the quote on the same line."},
  {"LEX_UTF8", "Replace the invalid byte sequence in the Text literal with valid UTF-8."},
  {"NAME_UNKNOWN", "Declare the referenced name earlier in the file or correct its spelling."},
  {"NAT_RANGE", "Use a Nat literal that fits in an unsigned 64-bit integer, or annotate the term as Int."},
  {"OOM", "Reduce the program size or term expansion so it fits within the arena memory limit."},
  {"PARSE_DEPTH", "Flatten the nested expression into helper definitions to stay below the parser depth limit."},
  {"PARSE_EXPECT", "Insert the expected token or close the open delimiter at the reported line and column."},
  {"PATH_END", "Update the path body so its endpoints at i0 and i1 normalize to the declared type."},
  {"PATH_UIP", "Provide an explicit path witness instead of relying on uniqueness of identity proofs."},
  {"PAT_RANGE", "Pass Text literals of exactly one Unicode code point for each inRange bound."},
  {"REFUSE_AXIOM", "Replace the axiom with a proved def using an explicit term."},
  {"REFUSE_CELL", "Fix the family, cofamily, or state fields so they satisfy the cell signature and strict W-type rules."},
  {"REFUSE_DATA", "Remove family, cofamily, and law def declarations from guest programs and use domain types."},
  {"REFUSE_HISTORY_WRITE", "Do not write to or bypass history fields outside the checked state transition rules."},
  {"REFUSE_KIT", "Avoid kit-only items in guest code or run with langc --kit for kit tests."},
  {"REFUSE_LAW", "Give the definition a Path or Trunc1 return type or remove the law-only reference."},
  {"REFUSE_MAP", "Use Text, Bytes, Int, or Nat as the Map key type, and Nat or Flag for kit map values."},
  {"REFUSE_NAME", "Rename the identifier so it does not reuse a domain, constructor, or earlier program name."},
  {"REFUSE_PARTIAL", "Replace the partial operation with its total counterpart using explicit proof evidence."},
  {"REFUSE_REC", "Remove rec and rewrite the loop with structural fold or guarded unfold."},
  {"REFUSE_SIG", "Give the named design signature slot the exact type required by the signature."},
  {"REFUSE_STATE", "Declare at most one parameterless single-constructor state named State with first-order fields and Nat history fields."},
  {"REFUSE_TIME", "Replace the wall-clock time word with an operation-count name such as len r."},
  {"REFUSE_TRAP", "Obtain arithmetic overflow evidence dynamically via addFits or mulFits."},
  {"SERVE_BUDGET", "Set the Serve frame cap to at least 1 byte and keep 2 * frameCap + stateCap within the budget limit of 1073741824 bytes."},
  {"SERVE_FORM", "Write the Serve definition as serveOf BUDGET FUEL (frameLines CAP | frameChunks CAP) STATECAP SEED HANDLER with Nat numerals."},
  {"SYSTEM_COVER", "Add system branches so the join of the face keys covers the required face."},
  {"SYSTEM_OVERLAP", "Make overlapping system branches agree wherever their face keys both hold."},
  {"TRANSP_LINE", "Ensure the type line passed to transp or transpBack is constant on the face where phi holds."},
  {"TYPE_ARITY", "Pass the exact number of arguments required by the primitive or constructor."},
  {"TYPE_INFER", "Add an explicit type annotation so the bidirectional checker can infer the term type."},
  {"TYPE_MISMATCH", "Change the term or its declared type annotation so both normalize to the same type."},
  {"TYPE_NOT_FUNCTION", "Remove the extra argument or apply a term that has a function type."},
  {"TYPE_UNIVERSE", "Lower the universe level so it stays within Type 0 or Type 1."},
  {"UNGLUE_TYPE", "Pass a term whose type normalizes to Glue A phi sys to unglue."},
};

#define HINT_TABLE_COUNT (sizeof HINT_TABLE / sizeof HINT_TABLE[0])

#define JSON_CHUNK_BYTES 256u

static int flush_quoted_chunk(FILE *out, const char *clean, size_t clean_len) {
  char quoted[JSON_CHUNK_BYTES * 6u + 2u];
  size_t qlen;
  if (clean_len == 0u) return 1;
  qlen = json_quoted_len(clean, clean_len);
  json_quote(clean, clean_len, quoted);
  return fwrite(quoted + 1u, 1u, qlen - 2u, out) == qlen - 2u;
}

int check_json_put_string_n(FILE *out, const char *text, size_t len) {
  static const unsigned char FFFD[3] = {0xEFu, 0xBFu, 0xBDu};
  const unsigned char *p = (const unsigned char *)(text == NULL ? "" : text);
  char clean[JSON_CHUNK_BYTES];
  size_t clean_len = 0u;
  size_t pos = 0u;

  if (text == NULL) len = 0u;
  if (fputc('"', out) == EOF) return 0;

  while (pos < len) {
    size_t w = utf8_step(p, len, pos, NULL);
    if (w > 0u) {
      if (clean_len + w > sizeof clean) {
        if (!flush_quoted_chunk(out, clean, clean_len)) return 0;
        clean_len = 0u;
      }
      memcpy(clean + clean_len, p + pos, w);
      clean_len += w;
      pos += w;
    } else {
      if (clean_len + 3u > sizeof clean) {
        if (!flush_quoted_chunk(out, clean, clean_len)) return 0;
        clean_len = 0u;
      }
      memcpy(clean + clean_len, FFFD, 3u);
      clean_len += 3u;
      pos += 1u;
    }
  }
  if (!flush_quoted_chunk(out, clean, clean_len)) return 0;
  return fputc('"', out) != EOF;
}

int check_json_put_string(FILE *out, const char *text) {
  return check_json_put_string_n(out, text, text == NULL ? 0u : strlen(text));
}

const char *check_json_hint(const char *code) {
  size_t lo = 0u;
  size_t hi = HINT_TABLE_COUNT;
  if (code == NULL || code[0] == '\0') return HINT_FALLBACK;
  while (lo < hi) {
    size_t mid = lo + (hi - lo) / 2u;
    int cmp = strcmp(HINT_TABLE[mid].code, code);
    if (cmp == 0) return HINT_TABLE[mid].hint;
    if (cmp < 0) lo = mid + 1u;
    else hi = mid;
  }
  return HINT_FALLBACK;
}

static int write_entries(FILE *out, const Machine *machine) {
  uint32_t i;
  int first = 1;
  if (machine == NULL || machine->defs == NULL) return 1;
  for (i = 0u; i < machine->def_count; i++) {
    uint64_t budget = 0u;
    uint64_t cleanup = 0u;
    ServeInfo si;
    if (script_entry_info(machine, i, &budget, &cleanup)) {
      uint64_t cleanup_cap = cleanup > RUN_CLEANUP_FUEL_MAX ? RUN_CLEANUP_FUEL_MAX : cleanup;
      uint64_t peak = budget + RUN_FIXED_BYTES;
      if (!first && fputc(',', out) == EOF) return 0;
      first = 0;
      if (fputs("{\"kind\":\"entry\",\"name\":", out) == EOF) return 0;
      if (!check_json_put_string(out, machine->defs[i].name)) return 0;
      if (fprintf(out, ",\"budget\":%llu,\"cleanup\":%llu,\"statecap\":null,\"peak\":%llu}",
                  (unsigned long long)budget,
                  (unsigned long long)cleanup_cap,
                  (unsigned long long)peak) < 0) return 0;
    }
    if (serve_entry_info(machine, i, &si)) {
      uint64_t cleanup_cap = si.cleanup > RUN_CLEANUP_FUEL_MAX ? RUN_CLEANUP_FUEL_MAX : si.cleanup;
      uint64_t peak = si.budget + RUN_FIXED_BYTES;
      if (!first && fputc(',', out) == EOF) return 0;
      first = 0;
      if (fputs("{\"kind\":\"serve\",\"name\":", out) == EOF) return 0;
      if (!check_json_put_string(out, machine->defs[i].name)) return 0;
      if (fprintf(out, ",\"budget\":%llu,\"cleanup\":%llu,\"statecap\":%llu,\"peak\":%llu}",
                  (unsigned long long)si.budget,
                  (unsigned long long)cleanup_cap,
                  (unsigned long long)si.state_cap,
                  (unsigned long long)peak) < 0) return 0;
    }
  }
  return 1;
}

int check_json_write(FILE *out, int ok, const CheckCounts *counts, const Machine *machine, const Diag *diag) {
  CheckCounts zero = {0u, 0u, 0u, 0u, 0u};
  const CheckCounts *c = counts == NULL ? &zero : counts;

  if (fprintf(out,
              "{\"schema\":\"errand-check-v1\",\"ok\":%s,"
              "\"counts\":{\"parsed\":%llu,\"typed\":%llu,\"laws\":%llu,"
              "\"domain\":{\"defs\":%llu,\"laws\":%llu}},\"entries\":[",
              ok ? "true" : "false",
              (unsigned long long)c->parsed,
              (unsigned long long)c->typed,
              (unsigned long long)c->laws,
              (unsigned long long)c->domain_defs,
              (unsigned long long)c->domain_laws) < 0) {
    return 0;
  }
  if (ok && !write_entries(out, machine)) return 0;
  if (fputs("],\"diagnostics\":[", out) == EOF) return 0;
  if (!ok && diag != NULL && diag->set) {
    const char *code = diag->code != NULL ? diag->code : "";
    const char *def = (diag->def[0] == '\0' || strcmp(diag->def, "-") == 0) ? "" : diag->def;
    if (fputs("{\"code\":", out) == EOF) return 0;
    if (!check_json_put_string(out, code)) return 0;
    if (fputs(",\"def\":", out) == EOF) return 0;
    if (!check_json_put_string(out, def)) return 0;
    if (diag->line > 0 && diag->col > 0) {
      if (fprintf(out, ",\"line\":%d,\"col\":%d", diag->line, diag->col) < 0) return 0;
    } else {
      if (fputs(",\"line\":null,\"col\":null", out) == EOF) return 0;
    }
    if (fputs(",\"message\":", out) == EOF) return 0;
    if (!check_json_put_string(out, diag->msg)) return 0;
    if (fputs(",\"hint\":", out) == EOF) return 0;
    if (!check_json_put_string(out, check_json_hint(code))) return 0;
    if (fputc('}', out) == EOF) return 0;
  }
  if (fputs("]}\n", out) == EOF) return 0;
  return !ferror(out);
}

/* On a check refusal without a lexer/parser position, look up the failing
   ORIGIN_PROGRAM declaration named by DIAG->def, skipping any earlier program
   definitions or state already committed to MACHINE. */
static void resolve_decl_pos(const DeclList *decls, const Machine *machine, Diag *diag) {
  const char *name;
  uint64_t seen = 0u;
  size_t i;

  if (decls == NULL || diag == NULL || !diag->set) return;
  if (diag->def[0] == '\0' || strcmp(diag->def, "-") == 0) return;
  name = diag->def;

  if (machine != NULL) {
    if (machine->defs != NULL) {
      uint32_t j;
      for (j = 0u; j < machine->def_count; j++) {
        if (machine->defs[j].origin == ORIGIN_PROGRAM &&
            machine->defs[j].name != NULL &&
            strcmp(machine->defs[j].name, name) == 0) {
          seen++;
        }
      }
    }
    if (machine->has_state && machine->families != NULL &&
        machine->state_family < machine->family_count &&
        machine->families[machine->state_family].name != NULL &&
        strcmp(machine->families[machine->state_family].name, name) == 0) {
      seen++;
    }
  }

  for (i = 0u; i < decls->count; i++) {
    const Decl *d = &decls->items[i];
    if (d->origin != ORIGIN_PROGRAM || d->name == NULL) continue;
    if (strcmp(d->name, name) != 0) continue;
    if (seen > 0u) {
      seen--;
      continue;
    }
    if (d->line > 0 && d->col > 0) {
      diag->line = d->line;
      diag->col = d->col;
    }
    return;
  }
}

static int check_json_run_impl(Arena *arena, CheckMode mode, const char *source, const char *domain, const char *text, size_t len, FILE *out, Diag *diag, int files) {
  DeclList decls;
  Machine machine;
  CheckCounts counts;
  int ok = 0;
  int loaded;

  memset(&decls, 0, sizeof decls);
  memset(&machine, 0, sizeof machine);
  memset(&counts, 0, sizeof counts);

  loaded = domain != NULL
    ? front_load_domain(arena, source, domain, text, len, &decls, diag)
    : files ? front_load_file(arena, source, text, len, &decls, diag)
            : front_load(arena, source, text, len, &decls, diag);
  if (loaded) {
    size_t i;
    for (i = 0u; i < decls.count; i++) {
      if (decls.items[i].origin == ORIGIN_PROGRAM) counts.parsed++;
    }
    ok = check_program(arena, &decls, &machine, diag, mode);
    if (machine.defs != NULL) {
      uint32_t j;
      for (j = 0u; j < machine.def_count; j++) {
        if (machine.defs[j].origin == ORIGIN_PROGRAM) {
          counts.typed++;
        } else if (machine.defs[j].origin == ORIGIN_DOMAIN) {
          counts.domain_defs++;
          if (machine.defs[j].law_only) counts.domain_laws++;
        }
      }
    }
    if (!ok && diag != NULL && diag->set && (diag->line <= 0 || diag->col <= 0)) {
      resolve_decl_pos(&decls, &machine, diag);
    }
  }
  if (!ok && diag != NULL && !diag->set) {
    diag_fail(diag, "OOM", NULL, "out of memory");
  }
  if (!check_json_write(out, ok, &counts, ok ? &machine : NULL, ok ? NULL : diag)) {
    if (ok && diag != NULL) {
      diag_fail(diag, "IO", NULL, "cannot write check json output");
      return 2;
    }
  }
  if (!loaded && diag != NULL && diag->code != NULL
      && (strcmp(diag->code, "IO") == 0 || strcmp(diag->code, "IO_SIZE") == 0)) return 2;
  return ok ? 0 : 1;
}

int check_json_run(Arena *arena, CheckMode mode, const char *source, const char *text, size_t len, FILE *out, Diag *diag) {
  return check_json_run_impl(arena, mode, source, NULL, text, len, out, diag, 0);
}

int check_json_file(Arena *arena, CheckMode mode, const char *source, const char *text, size_t len, FILE *out, Diag *diag) {
  return check_json_run_impl(arena, mode, source, NULL, text, len, out, diag, 1);
}

int check_json_run_domain(Arena *arena, CheckMode mode, const char *source, const char *domain, const char *text, size_t len, FILE *out, Diag *diag) {
  return check_json_run_impl(arena, mode, source, domain, text, len, out, diag, 0);
}

size_t check_json_hint_count(void) {
  return HINT_TABLE_COUNT;
}

const char *check_json_hint_code_at(size_t index) {
  return index < HINT_TABLE_COUNT ? HINT_TABLE[index].code : NULL;
}

const char *check_json_hint_text_at(size_t index) {
  return index < HINT_TABLE_COUNT ? HINT_TABLE[index].hint : NULL;
}

const char *check_json_hint_fallback(void) {
  return HINT_FALLBACK;
}
