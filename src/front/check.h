/* The type checker, the refusals R1-R4 and the eval command. SHARED by the
   tcc kits. */
#ifndef LANG_FRONT_CHECK_H
#define LANG_FRONT_CHECK_H

#include "front/core.h"

#define ENTRY_PARAMS_MAX 32u /* 16 before sealed-lang S2 (R23): slashUsr takes 19 words */

typedef enum {
  ENTRY_NAT,
  ENTRY_FLAG,
  ENTRY_BOOL,
  ENTRY_INT,
  ENTRY_TEXT
} EntryKind;

/* An entry: a program definition of type Nat, Flag, Bool, Int, Text, or a
   function of such arguments to such a result (or an Option of one). */
typedef struct {
  uint32_t param_count;
  EntryKind param_kind[ENTRY_PARAMS_MAX];
  EntryKind result_kind;
  int result_option;
} Entry;

/* The check mode (orbit-lang S3). In guest mode a program declaration
   cannot use a kit item (REFUSE_KIT). Kit mode is the trusted test scope of
   the kit gate (`langc --kit`). */
typedef enum {
  CHECK_GUEST,
  CHECK_KIT
} CheckMode;

/* Checks the domain declarations, then the program, into M, in mode MODE.
   Returns 1, or 0 after a diagnostic. */
int check_program(Arena *arena, const DeclList *decls, Machine *m, Diag *diag, CheckMode mode);
/* Parses and checks one type expression TEXT of LEN bytes in the checked
   Machine M in mode MODE, and rejects trailing tokens. Returns its normal
   Value, or NULL after a diagnostic in M->diag. */
const Value *check_type_text(Machine *m, const char *source, const char *text, size_t len, CheckMode mode);
/* Returns 1 when TYPE is the type of an entry. */
int entry_of(Machine *m, const Value *type, Entry *out);
/* Returns 1 when DEF_INDEX is a program Entry definition (S5), writing its
   declared world-byte budget and cleanup fuel numerals. */
int script_entry_info(const Machine *m, uint32_t def_index, uint64_t *budget, uint64_t *cleanup);
/* Extracted parameters of a program Serve definition (S7 U3): budget, cleanup
   fuel as declared, frame cap, frame mode (0 for frameLines, 1 for
   frameChunks), and state cap. */
typedef struct {
  uint64_t budget;
  uint64_t cleanup;
  uint64_t frame_cap;
  int frame_chunks;
  uint64_t state_cap;
} ServeInfo;
/* Returns 1 when DEF_INDEX is a program Serve definition (S7 U3), writing its
   parameters to OUT when OUT is not NULL. */
int serve_entry_info(const Machine *m, uint32_t def_index, ServeInfo *out);
/* Evaluates the definition NAME on ARGS and prints the result. Returns 0, 1
   after a diagnostic, or 2 after an EVAL_ARGS diagnostic. */
int eval_command(Machine *m, const char *name, char *const *args, int arg_count, FILE *out, FILE *err);

#endif
