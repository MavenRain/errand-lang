/* The C99 back end of errand-lang (S6 U3, port of notary-lang src/c99.c).
   It writes one portable C99 source file from an IrProgram. It is also the
   target of src/target.h: `langc abi`, `langc build -o OUT --c99`.

   File layout:
   - The includes: inttypes.h (PRIu64, so that a cc build and a tcc build
     print a uint64_t the same way, Risk R-1), stdint.h, stdio.h, stdlib.h.
   - Each value is a uint64_t. The heap is `static uint64_t nl_heap[W]`, W =
     the largest heap bound of an entry (IrFunc heap_words), at least 1 (C99
     has no array of length 0). An address is a byte address: word K of the block at address A is nl_heap[(A >> 3u) + K].
     Each entry first sets the bump index nl_top to 0.
   - The helpers: one static function for each operator that reads an
     operand two times or that compares (SUB, EQ, LE, ADD_CARRY, DIV, MOD).
     The writer writes a helper only when the IR uses it, so -Wall finds no
     unused function. ADD and MUL are inline: unsigned arithmetic wraps
     modulo 2^64. DIV and MOD have the guard `d == 0u ? 0u : x / d`.
   - Entry K is `static uint64_t nl_eK(...)`, with one uint64_t parameter
     for each IR parameter. The entry ABI: when an entry has a Flag
     parameter, a Flag argument of 2 or more sets nl_status to 1
     (Refused) and gives 0, and the body does not run. Else nl_status is 0.
   - nl_call runs entry K on an argument array.
   - The fixed driver block, between the marker comments ERRAND_DRIVER_BEGIN
     and ERRAND_DRIVER_END: the entry names and arities, and `main`. main reads
     one `NAME ARGS` line on stdin for each call and prints each result in
     the form of `langc eval` (a number, `Refused`, or `status N`). A
     line with an unknown name or a wrong argument count gives a message on
     stderr and exit 1. test/ubtool.c checks the text outside the markers
     with the full rules and the text inside the markers with the driver
     rules.
   - The library form (c99_write_lib) has no driver block and includes
     only stdint.h. It defines one external function, errand_ir_call, for
     libtcc in memory with -nostdlib (src/native.c, Q-S6-3 (a)). */
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>

#include "c99.h"
#include "target.h"

#define C99_DEPTH_MAX 200u
#define ERRAND_DRIVER_BEGIN "/* errand-c99-driver-begin */\n"
#define ERRAND_DRIVER_END "/* errand-c99-driver-end */\n"

/* The uses of a program: bit K for IrOp K, then ALLOC and LOAD. */
enum { USE_ALLOC = 256, USE_LOAD = 512 };

typedef struct {
  FILE *out;
  FILE *err;
  unsigned uses;
} Writer;

static int put(Writer *w, const char *text) {
  return fputs(text, w->out) != EOF;
}

static int indent(Writer *w, unsigned level) {
  unsigned k;
  int ok = 1;
  for (k = 0; k < level && ok; k++) ok = put(w, "  ");
  return ok;
}

static int deep(Writer *w) {
  fprintf(w->err, "langc: C99_DEPTH: -: the IR nests deeper than %u levels\n", C99_DEPTH_MAX);
  return 0;
}

static unsigned expr_uses(const IrExpr *e, unsigned depth) {
  if (e == NULL || depth > C99_DEPTH_MAX) return 0;
  switch (e->kind) {
    case IR_EXPR_CONST:
    case IR_EXPR_LOCAL:
      return 0;
    case IR_EXPR_BINARY:
      return (1u << (unsigned)e->op) | expr_uses(e->left, depth + 1u) | expr_uses(e->right, depth + 1u);
    case IR_EXPR_LOAD:
      return USE_LOAD | expr_uses(e->left, depth + 1u);
  }
  return 0;
}

static unsigned block_uses(const IrBlock *b, unsigned depth);

static unsigned stmt_uses(const IrStmt *st, unsigned depth) {
  size_t k;
  unsigned u = expr_uses(st->expr, depth + 1u);
  if (depth > C99_DEPTH_MAX) return 0;
  switch (st->kind) {
    case IR_STMT_SET:
    case IR_STMT_RETURN:
      return u;
    case IR_STMT_ALLOC:
      for (k = 0; k < st->field_count; k++) u |= expr_uses(st->fields[k], depth + 1u);
      return u | USE_ALLOC;
    case IR_STMT_IF:
      return u | block_uses(&st->body, depth + 1u) | block_uses(&st->otherwise, depth + 1u);
    case IR_STMT_SWITCH:
      for (k = 0; k < st->arm_count; k++) u |= block_uses(&st->arms[k], depth + 1u);
      return u;
    case IR_STMT_REPEAT:
    case IR_STMT_WHILE:
      return u | block_uses(&st->body, depth + 1u);
  }
  return u;
}

static unsigned block_uses(const IrBlock *b, unsigned depth) {
  size_t i;
  unsigned u = 0;
  for (i = 0; i < b->count && depth <= C99_DEPTH_MAX; i++) u |= stmt_uses(b->items[i], depth + 1u);
  return u;
}

/* The helper of OP, or NULL for ADD and MUL (inline). */
static const char *helper(IrOp op) {
  switch (op) {
    case IR_OP_ADD:
    case IR_OP_MUL:
      return NULL;
    case IR_OP_SUB:
      return "nl_sub";
    case IR_OP_EQ:
      return "nl_eq";
    case IR_OP_LE:
      return "nl_le";
    case IR_OP_ADD_CARRY:
      return "nl_carry";
    case IR_OP_DIV:
      return "nl_div";
    case IR_OP_MOD:
      return "nl_mod";
  }
  return NULL;
}

static int emit_expr(Writer *w, const IrExpr *e, unsigned depth) {
  const char *h;
  if (depth > C99_DEPTH_MAX) return deep(w);
  switch (e->kind) {
    case IR_EXPR_CONST:
      return fprintf(w->out, "%" PRIu64 "ull", e->value) > 0;
    case IR_EXPR_LOCAL:
      return fprintf(w->out, "v%" PRIu32, e->local) > 0;
    case IR_EXPR_BINARY:
      h = helper(e->op);
      return (h == NULL ? put(w, "(") : fprintf(w->out, "%s(", h) > 0) && emit_expr(w, e->left, depth + 1u) &&
             put(w, h != NULL ? ", " : e->op == IR_OP_ADD ? " + " : " * ") && emit_expr(w, e->right, depth + 1u) &&
             put(w, ")");
    case IR_EXPR_LOAD:
      return put(w, "nl_load(") && emit_expr(w, e->left, depth + 1u) &&
             fprintf(w->out, ", %" PRIu32 "u)", e->field) > 0;
  }
  return 0;
}

static int emit_block(Writer *w, const IrBlock *b, unsigned level, unsigned depth);

/* nl_a := the address of a new block of N words; word k := fields[k]; local := nl_a. */
static int emit_alloc(Writer *w, const IrStmt *st, unsigned level, unsigned depth) {
  size_t k;
  int ok = indent(w, level) && fprintf(w->out, "nl_a = nl_alloc(%" PRIu64 "u);\n", (uint64_t)st->field_count) > 0;
  for (k = 0; k < st->field_count && ok; k++) {
    ok = indent(w, level) && fprintf(w->out, "nl_store(nl_a, %" PRIu64 "u, ", (uint64_t)k) > 0 &&
         emit_expr(w, st->fields[k], depth + 1u) && put(w, ");\n");
  }
  return ok && indent(w, level) && fprintf(w->out, "v%" PRIu32 " = nl_a;\n", st->local) > 0;
}

/* Arm k for the value k; the last arm is the default, so a value of n - 1
   or more runs it. With no arm, nothing runs. */
static int emit_switch(Writer *w, const IrStmt *st, unsigned level, unsigned depth) {
  size_t k;
  size_t n = st->arm_count;
  int ok;
  if (n == 0) return 1;
  ok = indent(w, level) && put(w, "switch (") && emit_expr(w, st->expr, depth + 1u) && put(w, ") {\n");
  for (k = 0; k < n && ok; k++) {
    ok = indent(w, level + 1u) &&
         (k + 1u < n ? fprintf(w->out, "case %" PRIu64 "u: {\n", (uint64_t)k) > 0 : put(w, "default: {\n")) &&
         emit_block(w, &st->arms[k], level + 2u, depth + 1u) && indent(w, level + 2u) && put(w, "break;\n") &&
         indent(w, level + 1u) && put(w, "}\n");
  }
  return ok && indent(w, level) && put(w, "}\n");
}

/* counter := expr; at the top of each run, leave when counter = 0 or (for
   WHILE) local = 0; counter decreases by 1 after each run. */
static int emit_loop(Writer *w, const IrStmt *st, int is_while, unsigned level, unsigned depth) {
  int ok = indent(w, level) && fprintf(w->out, "v%" PRIu32 " = ", st->counter) > 0 &&
           emit_expr(w, st->expr, depth + 1u) && put(w, ";\n") && indent(w, level) &&
           fprintf(w->out, "while (v%" PRIu32 " != 0u", st->counter) > 0 &&
           (!is_while || fprintf(w->out, " && v%" PRIu32 " != 0u", st->local) > 0);
  return ok && put(w, ") {\n") && emit_block(w, &st->body, level + 1u, depth + 1u) && indent(w, level + 1u) &&
         fprintf(w->out, "v%" PRIu32 " = v%" PRIu32 " - 1u;\n", st->counter, st->counter) > 0 && indent(w, level) &&
         put(w, "}\n");
}

static int emit_stmt(Writer *w, const IrStmt *st, unsigned level, unsigned depth) {
  if (depth > C99_DEPTH_MAX) return deep(w);
  switch (st->kind) {
    case IR_STMT_SET:
      return indent(w, level) && fprintf(w->out, "v%" PRIu32 " = ", st->local) > 0 &&
             emit_expr(w, st->expr, depth + 1u) && put(w, ";\n");
    case IR_STMT_ALLOC:
      return emit_alloc(w, st, level, depth);
    case IR_STMT_IF:
      return indent(w, level) && put(w, "if (") && emit_expr(w, st->expr, depth + 1u) && put(w, " != 0u) {\n") &&
             emit_block(w, &st->body, level + 1u, depth + 1u) && indent(w, level) && put(w, "} else {\n") &&
             emit_block(w, &st->otherwise, level + 1u, depth + 1u) && indent(w, level) && put(w, "}\n");
    case IR_STMT_SWITCH:
      return emit_switch(w, st, level, depth);
    case IR_STMT_REPEAT:
      return emit_loop(w, st, 0, level, depth);
    case IR_STMT_WHILE:
      return emit_loop(w, st, 1, level, depth);
    case IR_STMT_RETURN:
      return indent(w, level) && put(w, "return ") && emit_expr(w, st->expr, depth + 1u) && put(w, ";\n");
  }
  return 0;
}

static int emit_block(Writer *w, const IrBlock *b, unsigned level, unsigned depth) {
  size_t i;
  int ok = depth <= C99_DEPTH_MAX || deep(w);
  for (i = 0; i < b->count && ok; i++) ok = emit_stmt(w, b->items[i], level, depth + 1u);
  return ok;
}

/* The helper of OP, when the IR uses OP. */
static int helper_def(Writer *w, IrOp op, const char *text) {
  return (w->uses & (1u << (unsigned)op)) == 0 || put(w, text);
}

static int emit_prelude(Writer *w, uint64_t words, int lib) {
  unsigned u = w->uses;
  return put(w, lib ? "#include <stdint.h>\n\n"
                    : "#include <inttypes.h>\n#include <stdint.h>\n#include <stdio.h>\n#include <stdlib.h>\n\n") &&
         put(w, "static uint64_t nl_status;\n") &&
         ((u & (USE_ALLOC | USE_LOAD)) == 0 || fprintf(w->out, "static uint64_t nl_heap[%" PRIu64 "u];\n", words) > 0) &&
         ((u & USE_ALLOC) == 0 ||
          put(w, "static uint64_t nl_top;\nstatic uint64_t nl_a;\n\n"
                 "static uint64_t nl_alloc(uint64_t n) {\n  uint64_t a = nl_top;\n  nl_top = nl_top + 8u * n;\n"
                 "  return a;\n}\n\nstatic void nl_store(uint64_t a, uint64_t k, uint64_t v) {\n"
                 "  nl_heap[(a >> 3u) + k] = v;\n}\n")) &&
         ((u & USE_LOAD) == 0 ||
          put(w, "\nstatic uint64_t nl_load(uint64_t a, uint64_t k) {\n  return nl_heap[(a >> 3u) + k];\n}\n")) &&
         helper_def(w, IR_OP_SUB, "\nstatic uint64_t nl_sub(uint64_t a, uint64_t b) {\n  return a >= b ? a - b : 0u;\n}\n") &&
         helper_def(w, IR_OP_EQ, "\nstatic uint64_t nl_eq(uint64_t a, uint64_t b) {\n  return a == b ? 1u : 0u;\n}\n") &&
         helper_def(w, IR_OP_LE, "\nstatic uint64_t nl_le(uint64_t a, uint64_t b) {\n  return a <= b ? 1u : 0u;\n}\n") &&
         helper_def(w, IR_OP_ADD_CARRY,
                    "\nstatic uint64_t nl_carry(uint64_t a, uint64_t b) {\n  return a + b < a ? 1u : 0u;\n}\n") &&
         helper_def(w, IR_OP_DIV,
                    "\nstatic uint64_t nl_div(uint64_t x, uint64_t d) {\n  return d == 0u ? 0u : x / d;\n}\n") &&
         helper_def(w, IR_OP_MOD,
                    "\nstatic uint64_t nl_mod(uint64_t x, uint64_t d) {\n  return d == 0u ? 0u : x % d;\n}\n");
}

static int emit_entry(Writer *w, const IrFunc *fn, size_t index) {
  uint32_t k;
  int ok = fprintf(w->out, "\nstatic uint64_t nl_e%" PRIu64 "(", (uint64_t)index) > 0;
  for (k = 0; k < fn->param_count && ok; k++) ok = fprintf(w->out, "%suint64_t v%" PRIu32, k == 0 ? "" : ", ", k) > 0;
  ok = ok && put(w, fn->param_count == 0 ? "void) {\n" : ") {\n");
  for (k = (uint32_t)fn->param_count; k < fn->local_count && ok; k++)
    ok = fprintf(w->out, "  uint64_t v%" PRIu32 " = 0u;\n", k) > 0;
  for (k = 0; k < fn->local_count && ok; k++) ok = fprintf(w->out, "  (void)v%" PRIu32 ";\n", k) > 0;
  ok = ok && put(w, "  nl_status = 0u;\n") && ((w->uses & USE_ALLOC) == 0 || put(w, "  nl_top = 0u;\n"));
  for (k = 0; k < fn->param_count && ok; k++) {
    ok = fn->params[k] == IR_SCALAR_NAT ||
         fprintf(w->out, "  if (1u < v%" PRIu32 ") {\n    nl_status = 1u;\n    return 0u;\n  }\n", k) > 0;
  }
  /* The body ends in RETURN on each path (lower_entry); the last line is
     for the compiler. */
  return ok && emit_block(w, &fn->body, 1u, 0) && put(w, "  return 0u;\n}\n");
}

static int emit_call(Writer *w, const IrProgram *prog) {
  size_t i;
  size_t k;
  int ok = put(w, "\nstatic uint64_t nl_call(uint64_t k, const uint64_t *a) {\n  (void)a;\n  switch (k) {\n");
  for (i = 0; i < prog->func_count && ok; i++) {
    ok = fprintf(w->out, "    case %" PRIu64 "u:\n      return nl_e%" PRIu64 "(", (uint64_t)i, (uint64_t)i) > 0;
    for (k = 0; k < prog->funcs[i].param_count && ok; k++)
      ok = fprintf(w->out, "%sa[%" PRIu64 "u]", k == 0 ? "" : ", ", (uint64_t)k) > 0;
    ok = ok && put(w, ");\n");
  }
  return ok && put(w, "    default:\n      return 0u;\n  }\n}\n");
}

/* NAME as a C string literal: each byte outside the printable ASCII range,
   and each of `"`, `\` and `?` (no trigraph), as an octal escape. */
static int put_cstring(Writer *w, const char *name) {
  int ok = put(w, "\"");
  for (; *name != '\0' && ok; name++) {
    unsigned c = (unsigned char)*name;
    ok = (c >= 0x20u && c < 0x7Fu && c != '"' && c != '\\' && c != '?') ? fputc((int)c, w->out) != EOF
                                                                          : fprintf(w->out, "\\%03o", c) > 0;
  }
  return ok && put(w, "\"");
}

/* The fixed part of the driver block, after the names, arities and NL_ARGS. */
static const char DRIVER[] =
    "\nstatic int nl_same(const char *a, const char *b) {\n"
    "  while (*a != '\\0' && *a == *b) {\n    a++;\n    b++;\n  }\n  return *a == *b;\n}\n"
    "\nstatic int nl_line(char *line) {\n"
    "  uint64_t args[NL_ARGS];\n  uint64_t value;\n  unsigned n = 0u;\n  unsigned i = 0u;\n  unsigned k = 0u;\n"
    "  int ok = 1;\n  char end;\n"
    "  while (line[i] != ' ' && line[i] != '\\n' && line[i] != '\\0') i++;\n"
    "  if (i == 0u && line[0] == '\\n') return 0;\n"
    "  end = line[i];\n  line[i] = '\\0';\n"
    "  while (nl_names[k] != 0 && !nl_same(line, nl_names[k])) k++;\n"
    "  if (nl_names[k] == 0) {\n    fprintf(stderr, \"c99 driver: no entry '%s'\\n\", line);\n    return 1;\n  }\n"
    "  while (ok && end == ' ') {\n    uint64_t v = 0u;\n    unsigned digits = 0u;\n    i++;\n"
    "    while (line[i] >= '0' && line[i] <= '9') {\n      v = v * 10u + (uint64_t)(line[i] - '0');\n"
    "      digits++;\n      i++;\n    }\n    ok = digits > 0u && n < NL_ARGS;\n"
    "    if (ok) {\n      args[n] = v;\n      n++;\n    }\n    end = line[i];\n  }\n"
    "  if (!ok || n != nl_arity[k] || (end != '\\n' && end != '\\0')) {\n"
    "    fprintf(stderr, \"c99 driver: bad call to '%s'\\n\", line);\n    return 1;\n  }\n"
    "  value = nl_call(k, args);\n"
    "  if (nl_status == 0u) printf(\"%\" PRIu64 \"\\n\", value);\n"
    "  else if (nl_status == 1u) printf(\"Refused\\n\");\n"
    "  else printf(\"status %\" PRIu64 \"\\n\", nl_status);\n  return 0;\n}\n"
    "\nint main(void) {\n  static char line[4096];\n  int rc = 0;\n"
    "  while (rc == 0 && fgets(line, (int)sizeof line, stdin) != NULL) rc = nl_line(line);\n"
    "  return rc != 0 || fflush(stdout) != 0 ? EXIT_FAILURE : EXIT_SUCCESS;\n}\n";

static int emit_driver(Writer *w, const IrProgram *prog, size_t args) {
  size_t i;
  int ok = put(w, "\n" ERRAND_DRIVER_BEGIN "static const char *const nl_names[] = {");
  for (i = 0; i < prog->func_count && ok; i++) ok = put_cstring(w, prog->funcs[i].name) && put(w, ", ");
  ok = ok && put(w, "0};\nstatic const unsigned nl_arity[] = {");
  for (i = 0; i < prog->func_count && ok; i++)
    ok = fprintf(w->out, "%" PRIu64 "u, ", (uint64_t)prog->funcs[i].param_count) > 0;
  return ok && fprintf(w->out, "0u};\n#define NL_ARGS %" PRIu64 "u\n", (uint64_t)args) > 0 && put(w, DRIVER) &&
         put(w, ERRAND_DRIVER_END);
}

/* The external entry of the library form: entry K on the arguments A, the
   status in *STATUS. */
static const char LIB_CALL[] =
    "\nuint64_t errand_ir_call(uint64_t k, const uint64_t *a, uint64_t *status) {\n"
    "  uint64_t v = nl_call(k, a);\n  *status = nl_status;\n  return v;\n}\n";

static int c99_emit(const IrProgram *prog, FILE *out, FILE *err, int lib) {
  Writer w = {out, err, 0};
  uint64_t words = 1;
  size_t args = 1;
  size_t i;
  int ok;
  for (i = 0; i < prog->func_count; i++) {
    w.uses |= block_uses(&prog->funcs[i].body, 0);
    words = prog->funcs[i].heap_words > words ? prog->funcs[i].heap_words : words;
    args = prog->funcs[i].param_count > args ? prog->funcs[i].param_count : args;
  }
  ok = emit_prelude(&w, words, lib);
  for (i = 0; i < prog->func_count && ok; i++) ok = emit_entry(&w, &prog->funcs[i], i);
  ok = ok && emit_call(&w, prog) && (lib ? put(&w, LIB_CALL) : emit_driver(&w, prog, args));
  if (!ok && ferror(out)) fputs("langc: IO: -: cannot write the C99 source\n", err);
  return ok;
}

int c99_write(const IrProgram *prog, FILE *out, FILE *err) {
  return c99_emit(prog, out, err, 0);
}

int c99_write_lib(const IrProgram *prog, FILE *out, FILE *err) {
  return c99_emit(prog, out, err, 1);
}

const char target_name[] = "c99";

int target_abi_line(const IrFunc *fn, FILE *out, FILE *err) {
  (void)err;
  return fprintf(out, "%s\n", fn->name) > 0;
}

int target_write(const IrProgram *prog, FILE *out, FILE *err) {
  return c99_write(prog, out, err);
}
