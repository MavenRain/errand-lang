#ifndef FRONT_PATTERN_CORE_H
#define FRONT_PATTERN_CORE_H

/* Standalone pattern compiler core and Pike VM matcher on byte slices
   (S6 U4, abi-plan.md section 2.2). */

#include <stddef.h>
#include <stdint.h>

/* Host callbacks for fuel, arena allocation, and optional diagnostics. */
typedef struct {
  void *ctx;
  int (*spend)(void *ctx, uint64_t steps);
  void *(*alloc)(void *ctx, size_t size);
  uint64_t (*fuel)(void *ctx);
  void (*oom)(void *ctx);
  void (*internal)(void *ctx, const char *what);
} PatCoreHooks;

typedef struct {
  uint32_t lo;
  uint32_t hi;
} PatRange;

typedef struct {
  uint64_t ascii[2];
  const PatRange *ranges;
  uint32_t range_count;
  int non_ascii_invert;
} PatCharset;

typedef enum {
  PAT_CLS_ANY_CHAR,
  PAT_CLS_NOT_NEWLINE,
  PAT_CLS_DIGIT,
  PAT_CLS_LETTER,
  PAT_CLS_WHITESPACE,
  PAT_CLS_WORD_CHAR
} PatBuiltinClass;

typedef enum {
  PAT_TEST_TEXT_START,
  PAT_TEST_TEXT_END,
  PAT_TEST_LINE_START,
  PAT_TEST_LINE_END,
  PAT_TEST_WORD_BOUNDARY,
  PAT_TEST_NOT_WORD_BOUNDARY,
  PAT_TEST_LOOK_POS,
  PAT_TEST_LOOK_NEG
} PatTestKind;

typedef enum {
  PAT_INST_CHAR,
  PAT_INST_CHARSET,
  PAT_INST_REP_CS,
  PAT_INST_TEST,
  PAT_INST_SPLIT,
  PAT_INST_JMP,
  PAT_INST_MATCH,
  PAT_INST_FAIL
} PatInstOp;

typedef struct {
  PatInstOp op;
  uint32_t out1;
  uint32_t out2;
  uint32_t arg;
} PatInst;

typedef struct {
  uint32_t cs_id;
  uint64_t lo;
  uint64_t hi;
  int unbounded;
  int fewest;
} PatRep;

typedef struct {
  int is_ahead;
  uint32_t start_pc;
  uint32_t end_pc;
} PatLook;

typedef struct PatProg {
  const PatInst *insts;
  uint32_t inst_count;
  uint32_t main_start;
  const PatCharset *charsets;
  uint32_t charset_count;
  const PatRep *reps;
  uint32_t rep_count;
  const PatLook *looks;
  uint32_t look_count;
} PatProg;

typedef enum {
  PAT_TR_ARM,
  PAT_TR_REP
} PatTrKind;

typedef struct PatTrace {
  const struct PatTrace *prev;
  uint32_t kind;
  uint64_t n;
} PatTrace;

typedef enum {
  PAT_MODE_WHOLE,
  PAT_MODE_PREFIX,
  PAT_MODE_FIND
} PatMode;

typedef struct {
  PatInst *items;
  uint32_t len;
  uint32_t cap;
} PatInstBuf;

typedef struct {
  PatCoreHooks hooks;
  PatInstBuf look_insts;
  PatCharset *charsets;
  uint32_t cs_len;
  uint32_t cs_cap;
  PatRep *reps;
  uint32_t rep_len;
  uint32_t rep_cap;
  PatLook *looks;
  uint32_t look_len;
  uint32_t look_cap;
  int fold;
} PatCoreBuilder;

typedef struct {
  PatCoreHooks hooks;
  const PatProg *prog;
  const uint32_t *cps;
  const size_t *byte_off;
  size_t cp_len;
  uint8_t **look_tables;
  uint32_t *seen;
  uint32_t gen;
  uint32_t *dfs_stack;
  int trace_on;
  const PatTrace **dfs_tr;
  const PatTrace *best_tr;
} PatCoreCtx;

/* Charset operations. */
void pat_core_charset_zero(PatCharset *cs);
void pat_core_charset_fold_ascii(PatCharset *cs);
void pat_core_charset_set_ascii(PatCharset *cs, uint32_t cp);
void pat_core_charset_set_ascii_range(PatCharset *cs, uint32_t lo, uint32_t hi);
int pat_core_charset_has(const PatCharset *cs, uint32_t cp);
void pat_core_charset_not(const PatCharset *in, PatCharset *out);
int pat_core_charset_or(const PatCoreHooks *h, const PatCharset *a, const PatCharset *b, PatCharset *out);
int pat_core_charset_from_one_of(const PatCoreHooks *h, const unsigned char *bytes, size_t byte_len, PatCharset *out);
int pat_core_charset_from_in_range(const PatCoreHooks *h, const unsigned char *a_bytes, size_t a_len, const unsigned char *b_bytes, size_t b_len, PatCharset *out);
void pat_core_charset_any(PatCharset *out);
void pat_core_charset_builtin(PatBuiltinClass cls, PatCharset *out);

/* Bytecode builder operations. */
void pat_core_builder_init(PatCoreBuilder *b, const PatCoreHooks *h);
void pat_core_inst_buf_init(PatInstBuf *buf);
int pat_core_inst_emit(const PatCoreHooks *h, PatInstBuf *buf, PatInst inst, uint32_t *out_pc);
int pat_core_inst_append_reloc(const PatCoreHooks *h, PatInstBuf *dst, const PatInstBuf *src);
int pat_core_builder_add_charset(PatCoreBuilder *b, const PatCharset *cs, uint32_t *out_id);
int pat_core_builder_add_look(PatCoreBuilder *b, PatLook lk, uint32_t *out_id);
int pat_core_builder_add_rep(PatCoreBuilder *b, PatRep rep, uint32_t *out_id);
int pat_core_emit_charset(PatCoreBuilder *b, PatInstBuf *dst, const PatCharset *cs);
int pat_core_emit_test(PatCoreBuilder *b, PatInstBuf *dst, PatTestKind kind, uint32_t look_id);
int pat_core_emit_zero_or_more(PatCoreBuilder *b, PatInstBuf *dst, const PatInstBuf *sub, int fewest);
int pat_core_emit_repeat_cs(PatCoreBuilder *b, PatInstBuf *dst, const PatCharset *cs, uint64_t lo, uint64_t hi, int unbounded, int fewest);
int pat_core_emit_repeat_sub(PatCoreBuilder *b, PatInstBuf *dst, const PatInstBuf *sub, uint64_t lo, uint64_t hi, int unbounded, int fewest);
int pat_core_emit_literal_cp(PatCoreBuilder *b, PatInstBuf *dst, uint32_t cp);
int pat_core_emit_literal_bytes(PatCoreBuilder *b, PatInstBuf *dst, const unsigned char *bytes, size_t byte_len, int rev);
int pat_core_finish_look(PatCoreBuilder *b, PatInstBuf *sub, int is_ahead, uint32_t *out_id);
const PatProg *pat_core_finish_prog(PatCoreBuilder *b, PatInstBuf *main_buf);

/* Pike VM matcher on UTF-8 byte slices. */
int pat_core_ctx_init(PatCoreCtx *ctx, const PatCoreHooks *hooks, const PatProg *prog, const unsigned char *bytes, size_t byte_len);
int pat_core_vm_run(PatCoreCtx *ctx, PatMode mode, size_t from_pos, int has_limit, size_t stop_pos, int *matched, size_t *out_start, size_t *out_end);
int pat_core_run_whole(PatCoreCtx *ctx, int *matched);
int pat_core_run_prefix(PatCoreCtx *ctx, int *matched, size_t *end);
int pat_core_run_find_from(PatCoreCtx *ctx, size_t from_pos, int *matched, size_t *start, size_t *end);
int pat_core_run_trace(PatCoreCtx *ctx, int whole, size_t start, size_t end, int *matched, size_t *got_start, size_t *got_end);

#endif
