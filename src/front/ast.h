/* The syntax tree. SHARED by the tcc kits. Terms and types share one syntax. */
#ifndef LANG_FRONT_AST_H
#define LANG_FRONT_AST_H

#include <stddef.h>
#include <stdint.h>

typedef enum {
  TERM_VAR,   /* name */
  TERM_NAT,   /* unsigned decimal literal (Int or hinted Nat) */
  TERM_INT,   /* negative decimal literal (Int) */
  TERM_TEXT,  /* UTF-8 text literal */
  TERM_BYTES, /* raw bytes literal */
  TERM_APP,   /* left applied to right */
  TERM_LAM,   /* fun (name : left) => right; left is NULL for a bare binder */
  TERM_PI,    /* (name : left) -> right; name is NULL for left -> right */
  TERM_SIGMA, /* Sigma (name : left) right, or (name : left) * right */
  TERM_UNIV,  /* Type nat */
  TERM_PAPP,  /* left @ right: a path applied to an interval term */
  TERM_INEG,  /* ~left */
  TERM_IMEET, /* left /\ right */
  TERM_IJOIN, /* left \/ right */
  /* [ k1 -> t1, ... ]: a list of TERM_SYSTEM cells. Left is a TERM_BRANCH
     (NULL in the cell of `[ ]`), right the next cell or NULL. Only the
     body of a `fun` can be a system (the tube of hcomp, S2 R2 (a)). */
  /* [a, b, c] or []: a list of TERM_LIST cells. Left is an item (NULL for
     []), right the next cell or NULL (S4 B2, Q-S4-5 (a)). */
  TERM_LIST,
  /* "...{e1}...{e2}...": a list of TERM_INTERP cells in source order. Left is
     a part (TERM_TEXT literal segment or hole term), right is the next cell
     or NULL (S4 B3, Q-S4-3 (a)). */
  TERM_INTERP,
  TERM_SYSTEM,
  TERM_BRANCH /* left -> right: left the key, right the branch */
} TermKind;

typedef struct Term Term;
struct Term {
  TermKind kind;
  int line;
  int col;
  const char *name;
  uint64_t nat;
  int nat_fits;
  const char *text;
  size_t text_len;
  const unsigned char *bytes;
  size_t byte_len;
  const Term *left;
  const Term *right;
};

/* A named field of a constructor, or a parameter of a family. */
typedef struct {
  const char *name;
  const Term *type;
  int line;
  int col;
  int history; /* after the history marker of the state form (slice K3a) */
} Field;

typedef struct {
  const char *name;
  const Field *fields;
  size_t field_count;
  /* The result `: F params indices` after the fields of a constructor of an
     indexed family (S6), or NULL. */
  const Term *result;
  /* The boundary `[ k1 -> t1, ... ]` of a path constructor (a TERM_SYSTEM
     list), or NULL. */
  const Term *boundary;
  int line;
  int col;
} Ctor;

typedef enum {
  DECL_DEF,    /* def [rec] name : type := body */
  DECL_AXIOM,  /* axiom name : type */
  DECL_FAMILY, /* family name params [: index] := ctor | ... [and ...] */
  DECL_COFAMILY /* cofamily name params := corec field* (S4): elaborated */
} DeclKind;

/* A family is legal only in the domain file (rule R1). ORIGIN_KIT is the
   kit prelude (orbit-lang S3, empty after S2): trusted as domain text, and its names
   are kit items outside the base span. */
typedef enum {
  ORIGIN_DOMAIN,
  ORIGIN_KIT,
  ORIGIN_PROGRAM
} Origin;

/* A generated prelude may draw its slots from different source files. */
typedef struct {
  const char *name;
  uint64_t scope;
} SlotBinding;

/* A program can span at most 64 files. Each has one bit, with bit zero
   reserved for the root. A zero visibility mask denotes unscoped text
   (the prelude, database exports and programs without imports). */
#define SOURCE_MAX_FILES 64u
typedef struct {
  const char *path;
  uint64_t bit;
  const SlotBinding *slots; /* NULL for source files */
} SourceFile;

typedef struct {
  DeclKind kind;
  Origin origin;
  const SourceFile *file;
  uint64_t visible_to;
  int is_rec;
  int is_state; /* the state form, a family with the keyword state (slice K3a) */
  int is_sealed; /* `sealed family` (S5): guest elim and fold are law-only */
  int is_law;    /* `law def` (S5): the def is law-only (the law-only rule) */
  int line;
  int col;
  const char *name;
  const Term *type;
  const Term *body;
  const Field *params;
  size_t param_count;
  const Ctor *ctors;
  size_t ctor_count;
  /* The index telescope `: T1 -> ... -> Type 0` of a family (S6), or NULL
     for a uniform family. */
  const Term *index;
  /* The block of the declaration (S6): the list position of its first sort
     and the number of sorts. A declaration outside a block is a block of
     one. */
  size_t block_first;
  size_t block_count;
} Decl;

/* Domain declarations come first, then the program. */
typedef struct {
  Decl *items;
  size_t count;
  size_t cap;
} DeclList;

#endif
