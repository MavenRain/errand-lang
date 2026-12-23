/* Core terms, values and the evaluator. SHARED by the tcc kits.

   The checker (front/check.c) writes core terms. Evaluation is normalization
   by evaluation: each value is a normal form. A neutral value (VAL_VAR,
   VAL_APP, VAL_STUCK) is stuck on a variable. No value is a trap: an
   operation that can overflow takes the evidence that it does not (AddFits
   and MulFits, notary S2), and a divisor is a NonZero Nat (S3). */
#ifndef LANG_FRONT_CORE_H
#define LANG_FRONT_CORE_H

#include "front/ast.h"
#include "front/base.h"
#include "front/bigint.h"
#include "front/rt_abi.h"

#define EVAL_DEPTH_LIMIT 2000u
#define EVAL_FUEL_STEPS 20000000u

/* The core names: type formers, constructors and operations. */
typedef enum {
  OP_NAT,
  OP_FLAG,
  OP_UNIT,
  OP_PROD,
  OP_SUM,
  OP_OPTION,
  OP_LIST,
  OP_FAMILY,
  OP_UNIT_VAL,
  OP_FLAG_YES,
  OP_FLAG_NO,
  OP_PAIR,
  OP_INL,
  OP_INR,
  OP_NONE,
  OP_SOME,
  OP_NIL,
  OP_CONS,
  OP_PACK,
  OP_CTOR,
  OP_FIRST,
  OP_SECOND,
  OP_EITHER,
  OP_OPTION_ELIM,
  OP_ELIM,
  OP_PURE,
  OP_MAP,
  OP_BIND,
  OP_FOLD_NAT,
  OP_FOLD_LIST,
  OP_FOLD_FAMILY,
  OP_UNFOLD,
  OP_FILTER,
  OP_WITNESS,
  OP_PAYLOAD,
  OP_NAT_ADD,
  OP_NAT_SUB,
  OP_NAT_EQ,
  OP_NAT_LE,
  OP_FLAG_IF,
  /* sealed-lang S2 (R14, R20): the base span. */
  OP_NAT_DIV,
  OP_NAT_MOD,
  OP_FM_LEN, /* S3: len A r, the op count of a FreeMon trace */
  OP_PROJ,
  /* Slice K4a0: Map K V, the map value (k0 v0 k1 v1 ... with the keys in
     order and no zero value), mapGet V m k and mapSet V m k v. */
  OP_KMAP,
  OP_KMAP_OF,
  OP_KMAP_GET,
  OP_KMAP_SET,
  OP_INTERVAL, /* the sort I: never a type, only the type of an interval term */
  OP_TRANSP,   /* transp L phi a: L a line (a path value in U), phi a face */
  OP_SYSTEM,   /* a system: key0, branch0, key1, branch1, ...; each branch a PLAM */
  OP_HCOMP,    /* hcomp A phi sys u0: phi a face, sys an OP_SYSTEM value */
  OP_FIN,      /* Fin n: the numbers below n; a value is a VAL_NAT literal */
  OP_FIN_ADD,  /* finAdd n a b: (a + b) mod n */
  OP_FIN_NEG,  /* finNeg n a: (n - a) mod n */
  OP_FIN_CASE, /* finAll case: k, body0, ..., body(n-1); body j at the literal j */
  OP_GLUE,     /* Glue A phi sys: a type; sys as in OP_HCOMP, each branch pack T e */
  OP_GLUE_ELEM, /* glue: phi, sys, a; sys as in OP_HCOMP, each branch t */
  OP_UNGLUE,   /* unglue: A, phi, sys, g; stuck when no rule applies */
  /* S3: NonZero Nat. A value of NonZero
     Nat is a Nat that is not 0: the type carries the fact. */
  OP_NONZERO,      /* NonZero Nat: a type */
  OP_NONZERO_OF,   /* nonZero x: some x, or none when x is 0 */
  OP_NONZERO_VALUE, /* nonZeroValue x: the base value; stuck on an open x */
  /* notary S2 (Q-S2-6 (b), Q-S2-7 (a)): the no-overflow evidence. A value
     of AddFits a b is the fact that a + b is at most 2^64 - 1. MulFits a b
     is the same fact for a * b. natAdd and natMul take it as argument 3. */
  OP_ADD_FITS,    /* AddFits a b: a type */
  OP_MUL_FITS,    /* MulFits a b: a type */
  OP_FITS,        /* fits: the one closed value of each evidence type */
  OP_ADD_FITS_OF, /* addFits a b: some fits, or none when a + b overflows */
  OP_MUL_FITS_OF, /* mulFits a b: some fits, or none when a * b overflows */
  OP_NAT_MUL,     /* natMul a b w: a * b, with w : MulFits a b */
  /* S4 U2: guest Bool, Int, Text, Bytes (Q-S4-1, Q-S4-2, Q-S4-3). */
  OP_BOOL,
  OP_BOOL_TRUE,
  OP_BOOL_FALSE,
  OP_BOOL_AND,
  OP_BOOL_OR,
  OP_BOOL_NOT,
  OP_BOOL_EQ,
  OP_BOOL_IF,
  OP_INT,
  OP_TEXT,
  OP_BYTES,
  OP_INT_ADD,
  OP_INT_SUB,
  OP_INT_MUL,
  OP_INT_NEG,
  OP_INT_EQ,
  OP_INT_LT,
  OP_INT_LE,
  OP_INT_DIVMOD,
  OP_NAT_TO_INT,
  OP_INT_TO_NAT,
  OP_LIST_LEN, /* S4 B2: listLen xs */
  OP_LIST_APPEND, /* S4 B2: listAppend xs ys */
  OP_LIST_GET, /* S4 B2: listGet xs i, a total index (E-4) */
  /* S4 B2: guest ordered Map K V (Q-S4-4 (a)). */
  OP_GMAP,
  OP_GMAP_OF,
  OP_MAP_INSERT,
  OP_MAP_DELETE,
  OP_MAP_LOOKUP,
  OP_MAP_FOLD,
  OP_MAP_SIZE,
  /* S4 B1 Bytes ops and B3 Text ops (U4). Each op is total. An op with an
     index takes the subject first (bytesSlice b start end). An op with a
     Text pattern takes the pattern first and the subject last
     (textSplit sep s, textFind needle s, textReplace needle new s). */
  OP_BYTES_LEN,
  OP_BYTES_SLICE,
  OP_BYTES_CONCAT,
  OP_BYTES_EQ,
  OP_BYTES_LT,
  OP_TEXT_TO_BYTES,
  OP_BYTES_TO_TEXT,    /* Option Text: none for ill-formed UTF-8 (E-5) */
  OP_BYTES_UTF8_ERROR, /* Option (Prod Nat Bool): first UTF-8 error (offset, truncated) */
  OP_TEXT_LEN,         /* the code point count */
  OP_TEXT_BYTE_LEN,
  OP_TEXT_CONCAT,
  OP_TEXT_EQ,
  OP_TEXT_LT,
  OP_TEXT_SLICE,    /* code point indices, clamped */
  OP_TEXT_SPLIT,
  OP_TEXT_JOIN,
  OP_TEXT_TRIM,
  OP_TEXT_REPLACE,
  OP_TEXT_FIND,     /* Option Nat: a code point index (E-4) */
  OP_TEXT_STARTS_WITH,
  OP_TEXT_ENDS_WITH,
  OP_TEXT_LINES,
  OP_TEXT_UPPER,
  OP_TEXT_LOWER,
  OP_INT_TO_TEXT,
  OP_TEXT_TO_INT,   /* Option Int: strict decimal (E-5) */
  /* S4 B4 Pattern type, vocabulary (U5b, layer L/C/P) and 10 text functions
     (Q-S4-8 to Q-S4-19, D-1 to D-3). */
  OP_PATTERN,
  OP_PAT_NOTHING,
  OP_PAT_EMPTY,
  OP_PAT_LITERAL,
  OP_PAT_ANY_CHAR,
  OP_PAT_NOT_NEWLINE,
  OP_PAT_DIGIT,
  OP_PAT_LETTER,
  OP_PAT_WHITESPACE,
  OP_PAT_WORD_CHAR,
  OP_PAT_ONE_OF,
  OP_PAT_IN_RANGE,
  OP_PAT_ANY_CHAR_EXCEPT,
  OP_PAT_THEN,
  OP_PAT_OR,
  OP_PAT_ZERO_OR_MORE,
  OP_PAT_ONE_OR_MORE,
  OP_PAT_OPTIONAL,
  OP_PAT_EXACTLY,
  OP_PAT_AT_LEAST,
  OP_PAT_BETWEEN,
  OP_PAT_ZERO_OR_MORE_FEWEST,
  OP_PAT_ONE_OR_MORE_FEWEST,
  OP_PAT_OPTIONAL_FEWEST,
  OP_PAT_AT_LEAST_FEWEST,
  OP_PAT_BETWEEN_FEWEST,
  OP_PAT_TEXT_START,
  OP_PAT_TEXT_END,
  OP_PAT_LINE_START,
  OP_PAT_LINE_END,
  OP_PAT_WORD_BOUNDARY,
  OP_PAT_NOT_WORD_BOUNDARY,
  OP_PAT_AHEAD,
  OP_PAT_NOT_AHEAD,
  OP_PAT_BEHIND,
  OP_PAT_NOT_BEHIND,
  OP_PAT_IGNORE_CASE,
  OP_PAT_THEN_SKIP,
  OP_PAT_SKIP_THEN,
  OP_PAT_PURE,
  OP_PAT_MAP,
  OP_PAT_MATCHED,
  OP_PAT_SPAN,
  OP_PAT_MATCH_WHOLE,
  OP_PAT_MATCH_PREFIX,
  OP_PAT_FIND,
  OP_PAT_CONTAINS,
  OP_PAT_SCAN,
  OP_PAT_FIND_ALL,
  OP_PAT_REPLACE_ALL,
  OP_PAT_REPLACE_FIRST,
  OP_PAT_SPLIT,
  OP_PAT_COUNT,
  /* S4 B4 (Q-S4-20 (a)): C-core Found A and Piece A record/sum types. */
  OP_FOUND,
  OP_FOUND_OF,
  OP_FOUND_START,
  OP_FOUND_END,
  OP_FOUND_VALUE,
  OP_PIECE,
  OP_PIECE_GAP,
  OP_PIECE_HIT,
  OP_FOLD_PIECE,
  /* S4 B10 (Q-S4-1 (a)): SHA-256, hex and base64. */
  OP_SHA256_DIGEST,
  OP_SHA256_OF,
  OP_SHA256,
  OP_SHA256_TO_BYTES,
  OP_HEX_ENCODE,
  OP_HEX_DECODE,
  OP_BASE64_ENCODE,
  OP_BASE64_DECODE,
  /* S4 B5 (Q-S4-1 (a), Q-S4-7 (a)): strict RFC 8259 JSON. */
  OP_JSON,
  OP_JSON_DEC_OF,
  OP_JSON_NULL,
  OP_JSON_BOOL,
  OP_JSON_INT,
  OP_JSON_DECIMAL,
  OP_JSON_TEXT,
  OP_JSON_ARRAY,
  OP_JSON_OBJECT,
  OP_JSON_IS_NULL,
  OP_JSON_AS_BOOL,
  OP_JSON_AS_INT,
  OP_JSON_AS_DECIMAL,
  OP_JSON_AS_TEXT,
  OP_JSON_AS_ARRAY,
  OP_JSON_AS_OBJECT,
  OP_JSON_FIELD,
  OP_JSON_INDEX,
  OP_JSON_DECODE,
  OP_JSON_ERROR,
  OP_JSON_PRINT,
  /* S5 U4 (Q-S5-3 (a), Q-S5-9 (a)): Script carriers and pure ops. */
  OP_FS_PATH,
  OP_FS_PATH_OF,
  OP_FS_PATH_MAKE,
  OP_FS_PATH_BYTES,
  OP_UTC_TIME,
  OP_UTC_TIME_OF,
  OP_UTC_TIME_MICROS,
  OP_UTC_TIME_OF_MICROS,
  OP_FORMAT_ISO8601,
  OP_ISO8601_PARSE,
  OP_INSTANT,
  OP_INSTANT_OF,
  OP_INSTANT_SINCE,
  OP_DURATION,
  OP_DURATION_OF,
  OP_DURATION_OF_NANOS,
  OP_DURATION_NANOS,
  OP_EXIT_CODE,
  OP_EXIT_CODE_OF,
  OP_EXIT_CODE_CLAMP,
  OP_EXIT_CODE_NAT,
  OP_SCRIPT_BIND,
  /* S5 U5: B6 paths, glob and FsStat carrier and pure ops. */
  OP_FS_PATH_JOIN,
  OP_FS_PATH_PARENT,
  OP_FS_PATH_NAME,
  OP_FS_PATH_EXT,
  OP_FS_GLOB_MATCH,
  OP_FS_STAT,
  OP_FS_STAT_OF,
  OP_FS_STAT_KIND_CODE,
  OP_FS_STAT_SIZE,
  OP_FS_STAT_MODIFIED,
  OP_FS_STAT_MODE,
  /* S5 U6: B7 CmdSpec carrier and pure ops. */
  OP_CMD_SPEC,
  OP_CMD_SPEC_OF,
  OP_CMD_SPEC_MAKE,
  OP_CMD_WITH_CWD,
  OP_CMD_WITH_ENV,
  OP_CMD_CLEAR_ENV,
  /* S5 U8: B11 HttpReq and HttpResp carriers and pure ops. */
  OP_HTTP_REQ,
  OP_HTTP_REQ_OF,
  OP_HTTP_REQ_MAKE,
  OP_HTTP_WITH_HEADER,
  OP_HTTP_RESP,
  OP_HTTP_RESP_OF,
  OP_HTTP_RESP_STATUS,
  OP_HTTP_RESP_HEADER,
  OP_HTTP_RESP_BODY,
  /* S5 U8: B11 TrustAnchors carrier and pure ops. */
  OP_TRUST_ANCHORS,
  OP_TRUST_ANCHORS_OF,
  OP_TRUST_PEM_PARSE,
  OP_TRUST_ANCHORS_COUNT,
  /* Packed little-endian signed 16-bit integer vector dot product on Bytes. */
  OP_BYTES_DOT_I16,
  /* transpBack L phi x: transport from L(i1) to L(i0) (Dedekind D2). */
  OP_TRANSP_BACK
} Op;

/* The instance of pure, map, bind and filter (formers F5 and F8). */
typedef enum {
  CARRIER_OPTION,
  CARRIER_LIST,
  CARRIER_SUM
} Carrier;

typedef enum {
  CORE_VAR,    /* index: de Bruijn index */
  CORE_GLOBAL, /* index: definition number */
  CORE_NAT,    /* nat */
  CORE_UNIV,   /* Type nat */
  CORE_LAM,    /* fun name => b; a retains an explicit annotation for checks */
  CORE_PI,     /* (name : a) -> b */
  CORE_SIGMA,  /* Sigma (name : a) b */
  CORE_APP,    /* a b */
  CORE_OP,     /* a core name with all of its arguments */
  CORE_PLAM,   /* fun name => b, name an interval variable */
  CORE_PAPP,   /* a @ b; args[0], args[1]: the two ends of the path a */
  CORE_PATHP,  /* PathP (fun name => b) args[0] args[1] */
  CORE_IZERO,  /* i0 */
  CORE_IONE,   /* i1 */
  CORE_INEG,   /* ~a */
  CORE_IMEET,  /* a /\ b */
  CORE_IJOIN,  /* a \/ b */
  CORE_INT,    /* bigint */
  CORE_TEXT,   /* bytes, byte_len (valid UTF-8) */
  CORE_BYTES   /* bytes, byte_len */
} CoreKind;

typedef struct Core Core;
struct Core {
  CoreKind kind;
  uint32_t index;
  uint64_t nat;
  BigInt bigint;
  const unsigned char *bytes;
  size_t byte_len;
  Op op;
  /* OP_FAMILY, OP_FOLD_FAMILY: the family. OP_CTOR, OP_PROJ: the
     constructor. OP_PURE, OP_MAP, OP_BIND, OP_FILTER: the Carrier. */
  uint32_t inst;
  uint32_t field; /* OP_PROJ: the field number */
  const char *name;
  const Core *a;
  const Core *b;
  const Core *const *args;
  uint32_t argc;
};

typedef enum {
  VAL_NAT,
  VAL_UNIV,
  VAL_LAM,
  VAL_PI,
  VAL_SIGMA,
  VAL_OP,   /* a canonical value or a type */
  VAL_VAR,  /* neutral: a variable at a de Bruijn level */
  VAL_APP,  /* neutral: a neutral function applied to a value */
  VAL_STUCK, /* neutral: an operation with a neutral scrutinee */
  VAL_PLAM,  /* a path abstraction (a closure on an interval variable) */
  VAL_PATHP, /* a path type: the line is the closure, args[0..1] the ends */
  VAL_IVAL,  /* an interval term in normal form */
  VAL_PAPP,  /* neutral: a neutral path at an interval value */
  VAL_INT,   /* arbitrary-precision signed integer */
  VAL_TEXT,  /* valid UTF-8 bytes */
  VAL_BYTES  /* raw bytes */
} ValKind;

/* An interval literal is level * 2 + 1 for a negated variable, else
   level * 2. A conjunction is a sorted array of distinct literals. */
typedef struct {
  const uint32_t *lits;
  uint32_t count;
} IConj;

/* The closure of a LAM or PLAM value (R11 (a)). CLOS_CORE is the S1 shape
   (env + body). Each other tag is a closure of a Kan rule: ARGS holds its
   values, L is the line and phi the face. */
typedef enum {
  CLOS_CORE,
  CLOS_LINE_PART, /* PLAM: r |-> the type argument FIELD of L(r); args: L */
  /* FIELD holds the transport direction. The domain closures use the
     direction of their own fill, opposite to the function for Pi.
     The fill point is r /\ j forward and r \/ j back. */
  CLOS_PI_DOM,    /* PLAM from j to the Pi domain at the fill point (L, r) */
  CLOS_PI_COD,    /* PLAM from i to B(i) at the argument fill (L, phi, x) */
  CLOS_TRANSP_PI, /* LAM from x to the transported result of f (L, phi, f) */
  CLOS_SIGMA_DOM, /* PLAM from j to the Sigma domain at the fill point (L, r) */
  CLOS_SIGMA_COD, /* PLAM from i to B(i) at the first component fill (L, phi, u) */
  /* S2b. A SYS tag is the map of one branch b of a system. */
  CLOS_CONST,          /* PLAM: _ |-> v; args: v */
  CLOS_SYS_APP,        /* PLAM: i |-> b i x; args: b, x */
  CLOS_SYS_PAPP,       /* PLAM: i |-> b i @ j; args: b, j, a, b1 (the ends) */
  CLOS_SYS_SIGMA,      /* PLAM: i |-> the part FIELD of b i; args: b */
  CLOS_SYS_ARG,        /* PLAM: i |-> the argument FIELD of b i; args: b */
  CLOS_SYS_MEET,       /* PLAM: j |-> b (i /\ j); args: b, i */
  CLOS_COMP_BRANCH,    /* PLAM: i |-> transp (fun j => L (i \/ j)) i (b i), or transpBack (fun j => L (i /\ j)) (~i) (b i); field: direction; args: b, L */
  CLOS_LINE_JOIN,      /* PLAM: j |-> L (i \/ j); args: L, i */
  CLOS_HCOMP_PI,       /* LAM: x |-> hcomp (B x) phi (sys x) (u0 x); args: A, phi, sys, u0 */
  CLOS_HCOMP_PATHP,    /* PLAM: j |-> hcomp (A j) ...; args: A, phi, sys, u0 */
  CLOS_SIGMA_FILL_COD, /* PLAM: i |-> B (hfill A phi sys u i); args: A, phi, sys, u */
  CLOS_TRANSP_PATHP,   /* PLAM: r |-> comp of p0 @ r (rule 7); field: direction; args: L, phi, p0 */
  CLOS_COMP_TURN,      /* PLAM: r |-> the tube b of a back comp, moved to L(i0) and turned; args: b, L */
  CLOS_PATHP_LINE,     /* PLAM: i |-> L(i) at r; args: L, r */
  CLOS_PATHP_END,      /* PLAM: i |-> the end FIELD of L(i); args: L */
  CLOS_SYS_FOLD,       /* PLAM: j |-> fold (b j) with the cases and RES of F; args: b, F (a stuck fold); field: the family */
  /* Transport at a family with parameters (S4 items 11 and 13). */
  CLOS_FAMILY_FIELD,   /* PLAM from r to the type of FIELD at L(r) and earlier fills (L, v, phi, source end) */
  CLOS_SYS_TRANSP,     /* PLAM from j to b j transported in direction FIELD (b, L, phi) */
  CLOS_LINE_MEET,      /* PLAM: j |-> L (i /\ j); args: L, i */
  /* S4 item 14. */
  CLOS_FOLD_PATH,      /* PLAM: k |-> fold (p @ k) with the cases and RES of F; args: p, a, b (the ends of p), F (a stuck fold); field: the family */
  CLOS_FOLD_FACE,      /* PLAM: k |-> fold (X at the first interval E, the second k) with the cases and RES of F; args: X, E, F (a stuck fold); field: the family */
  /* transp and transpBack at Glue (S3b). */
  CLOS_GLUE_BASE,      /* PLAM: r |-> A(r) of the Glue line L; args: L */
  CLOS_GLUE_T,         /* PLAM: j |-> T(j) of the branch KEYF; field: the fresh level of KEYF; args: L, keyf */
  CLOS_GLUE_FILL,      /* PLAM: r |-> witness (e r) (the fill of u0 along T at r); field: direction; args: T (a CLOS_GLUE_T), psi, u0 */
  CLOS_CONTR_AT,       /* PLAM: j |-> c x @ j, c a contraction; args: c, x, center */
  CLOS_PATH_AT,        /* PLAM: j |-> w @ j; args: w, a, b (the ends of w) */
  CLOS_SYS_UNGLUE,     /* PLAM: j |-> unglue (b j) at the Glue type G; args: b, G */
  CLOS_GLUE_HFILL,     /* PLAM: j |-> witness e (hfill T psi u u0 j); args: pack T e, psi, u, u0 */
  CLOS_SYS_RESTRICT,   /* PLAM: j |-> b j restricted to the Glue key K; args: b, K */
  CLOS_EQUIV_LINE,     /* PLAM: j |-> Equiv T (b j) (hcomp in U); args: b, T */
  CLOS_SCRIPT_BIND,    /* LAM: r |-> bind queue over base_k r (Q-S5-9 (a)); args: base_k, queue, b_last */
  CLOS_NATIVE          /* LAM: x |-> the native lambda FIELD at x (S6 Q-S6-0 (a)); args: the captured free variables */
} ClosTag;

typedef struct Value Value;
typedef struct Env Env;

/* The head is de Bruijn index 0. */
struct Env {
  const Value *value;
  const Env *next;
};

struct Value {
  ValKind kind;
  uint64_t nat; /* NAT: the number. UNIV: the level. VAR: the level. */
  BigInt bigint;
  const unsigned char *bytes;
  size_t byte_len;
  Op op;        /* OP, STUCK */
  uint32_t inst;
  uint32_t field;
  const Value *const *args;
  uint32_t argc;
  const char *name; /* LAM, PI, SIGMA: the binder */
  const Value *dom; /* PI, SIGMA: the domain. APP, PAPP: the function. */
  const Value *arg; /* APP, PAPP: the argument. A PI with no body: the codomain. */
  const Env *env;   /* LAM, PI, SIGMA, PLAM, PATHP: the closure */
  const Core *body;
  ClosTag tag;      /* LAM, PLAM: CLOS_CORE, or a Kan rule closure */
  /* IVAL: the join of CONJ_COUNT conjunctions, in a canonical order, with
     no conjunction that contains another. i0 has no conjunction; i1 has
     one empty conjunction. */
  const IConj *conj;
  uint32_t conj_count;
  /* Cached compiled Pike VM program for a closed Pattern Value (S4 B4). */
  const void *pat_prog;
};

typedef struct {
  const char *name;
  /* In the context of the family parameters and the earlier point fields
     (S4 item 13): index 0 is the field before this one. */
  const Core *type;
  int recursive;      /* the field type is the family itself */
  int fun;            /* strictly positive function field (b1 : B1) -> ... -> F params idx (Q-S2-1) */
  uint32_t fun_arity; /* number of leading Pi binders when fun is 1 */
  int dependent;      /* the field type uses an earlier point field */
  int over_recursive; /* the field type uses an earlier recursive field */
  /* A path field `Path F x y` (S4 item 14): x and y are the earlier
     recursive fields ENDS[0] and ENDS[1]. The fold gives it the type
     `Path RES x' y'`. */
  int path;
  uint32_t ends[2];
  int history;        /* a history field of the state (slice K3a) */
  int has_sort;       /* 1 when sort holds the precomputed field sort (S6 U7) */
  uint32_t sort;      /* precomputed family index of the field when has_sort is 1 */
} FieldInfo;

typedef struct {
  const char *name;
  uint32_t family;
  const FieldInfo *fields;
  uint32_t field_count; /* the point fields only */
  /* A path constructor (S4 R1 (a)): 1 or 2 interval fields after the
     point fields, and the boundary, an OP_SYSTEM core over the
     parameters, the point fields and the interval fields. A point
     constructor has 0 and NULL. */
  uint32_t interval_count;
  const Core *boundary;
  /* The result indices (S6): one core for each index of the family, in the
     context of the parameters and the point fields. NULL for a uniform
     family. */
  const Core *const *result;
} CtorInfo;

/* A domain family. Its constructors are ctors[first_ctor ...]. A family
   with one constructor has one projection for each field. */
typedef struct {
  const char *name;
  const Core *const *param_types;
  uint32_t param_count;
  uint32_t first_ctor;
  uint32_t ctor_count;
  uint64_t universe; /* the largest universe of a constructor field */
  Origin origin;     /* ORIGIN_KIT: the kit prelude (empty after S2 C1b) */
  uint64_t visible_to; /* a generated family follows its defining slot */
  /* The index telescope (S6): index_count cores, index k in the context of
     the parameters and the indices before it. 0 for a uniform family. */
  const Core *const *index_types;
  uint32_t index_count;
  /* The block (S6): the families block_first up to block_first +
     block_count. A family outside a block is a block of one. */
  uint32_t block_first;
  uint32_t block_count;
  /* A sealed family (the law-only rule): a guest elim or fold of it is law-only. */
  int sealed;
} FamilyInfo;

typedef struct {
  const char *name;
  Origin origin;
  const Core *body;
  const Value *type;
  const Value *value; /* computed when first used */
  /* A law-only def (the law-only rule): a `law def` of the domain, or a guest def
     that uses one outside a Trunc1 argument. */
  int law_only;
  int native; /* 1 when the installed native module holds this definition */
  uint64_t visible_to;
} DefInfo;

static inline int def_visible(const DefInfo *def) {
  return def->visible_to == 0 || (def->visible_to & 1u) != 0;
}

#define FOLD_GC_MIN ((size_t)1u << 20)

/* Fold arena reclamation state (S9 U3, Q-S9-12 (b)). */
typedef struct FoldGc {
  ArenaMark mark;
  size_t limit;
} FoldGc;

struct Machine;
typedef const Value *(*FoldGcFn)(struct Machine *m, FoldGc *g, const Value *acc);

/* Newest-first log of Values whose pat_prog cache was populated while fold
   reclamation is enabled, so compaction can clear caches pointing after M. */
typedef struct PatLog {
  const Value *pat;
  const struct PatLog *next;
} PatLog;

/* The checked program and the evaluation state. No global state: every
   function gets this context. */
typedef struct Machine {
  Arena *arena;
  Diag *diag;
  const char *def; /* the current definition, for diagnostics */
  DefInfo *defs;
  uint32_t def_count;
  uint32_t def_cap;
  FamilyInfo *families;
  uint32_t family_count;
  uint32_t family_cap;
  CtorInfo *ctors;
  uint32_t ctor_count;
  uint32_t ctor_cap;
  unsigned depth;
  uint64_t fuel;
  int has_state;          /* the program declares the state (slice K3a) */
  uint32_t state_family; /* the state family, when has_state is 1 */
  uint32_t fresh; /* the count of fresh levels for the Kan head test */
  /* Each Glue that a true key reduced, newest first. transp at Glue reads
     them to get A, phi and sys at an end. */
  const struct GlueRec *glue_recs;
  /* Non-NULL during Serve per-step reclaim. Prevents caching arena pointers
     inside Values that live below the mark or in state_buf (S7 U5). */
  const ArenaMark *reclaim_mark;
  /* Fold arena reclamation hook and pattern cache log (S9 U3). */
  FoldGcFn fold_gc;
  const struct PatLog *pat_log;
  /* The apply entry and metadata of the native module (S6 U4, U5), or NULL. */
  RtApplyFn native_apply;
  const char *const *native_names;
  uint32_t native_fn_count;
} Machine;

/* One Glue that a true key reduced. OUT is the result, a fresh copy of the
   branch type T, so that its pointer is unique. RAW is the OP_GLUE value. */
typedef struct GlueRec {
  const Value *out;
  const Value *raw;
  const struct GlueRec *next;
} GlueRec;

/* Each function returns NULL (or 0) after a diagnostic. A NULL input gives a
   NULL result, so a caller can test once at the end. */
const Value *val_nat(Machine *m, uint64_t n);
const Value *val_int(Machine *m, BigInt n);
const Value *val_text(Machine *m, const unsigned char *bytes, size_t len);
const Value *val_bytes(Machine *m, const unsigned char *bytes, size_t len);
const Value *val_var(Machine *m, uint32_t level);
/* The interval variable at LEVEL. */
const Value *val_ivar(Machine *m, uint32_t level);
/* i0 when SIDE is 0, else i1. */
const Value *val_iend(Machine *m, int side);
/* 1 when V is the interval value i0 (SIDE 0) or i1 (SIDE 1). */
int ival_is_end(const Value *v, int side);
/* The face normal form of PHI (R1 (a)): each conjunction that holds a
   literal and its negation goes, as the face of such a conjunction is
   empty. Face equality is then interval value equality. */
const Value *face_norm(Machine *m, const Value *phi);
/* The face normal form of A \/ B and of A /\ B. */
const Value *face_join(Machine *m, const Value *a, const Value *b);
const Value *face_meet(Machine *m, const Value *a, const Value *b);
/* The face map: R with the interval variable at LEVEL set to the end SIDE. */
const Value *ival_face(Machine *m, const Value *r, uint32_t level, int side);
/* The face map of the conjunction C on each interval value of ENV. The
   checker context binds only variables, so this is the act of C on the
   context (S1 R5 (a)). Returns 0 after a diagnostic. */
int env_face(Machine *m, const Env *env, const IConj *c, const Env **out);
/* P @ R. A and B are the ends of P (NULL only in a value that conversion
   alone reads). A neutral P at i0 gives A, at i1 gives B. */
const Value *path_apply(Machine *m, const Value *p, const Value *r, const Value *a, const Value *b);
const Value *val_univ(Machine *m, uint64_t level);
const Value *val_op(Machine *m, ValKind kind, Op op, uint32_t inst, uint32_t field, const Value *const *args, uint32_t argc);
const Value *val_make(Machine *m, Op op, uint32_t inst, uint32_t argc, const Value *a, const Value *b, const Value *c);
/* The constructor INST at the arguments A (S4 R2 (a)): a path constructor
   at a true face of its boundary is the branch. */
const Value *val_ctor(Machine *m, uint32_t inst, const Value *const *a, uint32_t n);
/* A non-dependent function type. */
const Value *val_arrow(Machine *m, const Value *dom, const Value *cod);
const Value *val_closure(Machine *m, ValKind kind, const char *name, const Value *dom, const Env *env, const Core *body);
int val_is(const Value *v, Op op);
const Env *env_push(Machine *m, const Env *env, const Value *value);
const Value *def_value(Machine *m, uint32_t index);
const Value *eval_core(Machine *m, const Env *env, const Core *core);
const Value *apply_value(Machine *m, const Value *fn, const Value *arg);
/* transp LINE PHI BASE, for JSON rule 1 (S3b). LINE is a path value in U. */
const Value *val_transp(Machine *m, const Value *line, const Value *phi, const Value *base);
/* The body of a LAM, PI, SIGMA, PLAM or PATHP value at ARG. */
const Value *closure_apply(Machine *m, const Value *binder, const Value *arg);
/* 1 when A and B have the same normal form. LEVEL is the next free level. */
int conv_values(Machine *m, uint32_t level, const Value *a, const Value *b);
const Core *quote_value(Machine *m, uint32_t level, const Value *v);
/* Writes V in the surface syntax. NAMES gives the names of the levels below
   NAME_COUNT. */
int value_print(Machine *m, const char *const *names, uint32_t name_count, const Value *v, char *buf, size_t cap);
const char *op_name(const Machine *m, Op op, uint32_t inst, uint32_t field);
/* Installs binder names and lowered definition indices for the native module
   of M, clearing cached evaluator values for those definitions. Returns 0 on
   bad input or after a diagnostic. */
int rt_install_meta(Machine *m, const char *const *names, uint32_t fn_count, const uint32_t *defs, uint32_t def_count);

#endif
