/* The export printer (S3 U3). See export.h. Tags: tree.c (encoding 1). */
#define _POSIX_C_SOURCE 200809L
#define _POSIX_C_SOURCE 200809L /* S6 U7: open_memstream for db_export_target faults */

#include "db/export.h"

#include <ctype.h>
#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "db/store.h"
#include "front/lexer.h"

#define EX_HASH_BYTES 32u

enum {
  EX_NONE = 0x00, EX_VAR = 0x01, EX_DEF = 0x02, EX_ITEM = 0x03, EX_NAT = 0x04,
  EX_UNIV = 0x05, EX_LAM = 0x06, EX_PI = 0x07, EX_SIGMA = 0x08, EX_APP = 0x09,
  EX_OP = 0x0a, EX_PLAM = 0x0b, EX_PAPP = 0x0c, EX_PATHP = 0x0d, EX_IZERO = 0x0e,
  EX_IONE = 0x0f, EX_INEG = 0x10, EX_IMEET = 0x11, EX_IJOIN = 0x12,
  EX_INT = 0x13, EX_TEXT = 0x14, EX_BYTES = 0x15
};

enum { EX_OP_FAMILY = 1, EX_OP_CTOR = 2, EX_OP_PROJ = 3, EX_OP_FOLD = 4, EX_OP_CARRIER = 5, EX_OP_PLAIN = 6, EX_OP_ELIM = 7 };

/* The print levels, loosest first (survey Q4). */
enum { EX_LV_TERM, EX_LV_JOIN, EX_LV_MEET, EX_LV_PAPP, EX_LV_APP, EX_LV_ATOM };

typedef struct ExNode ExNode;
struct ExNode {
  unsigned tag;
  unsigned sub;
  unsigned carrier;
  int neg; /* EX_INT: 0 or 1 */
  uint64_t num; /* VAR index, NAT, UNIV level, PROJ field */
  const unsigned char *hash; /* DEF: 32 bytes in the arena */
  const unsigned char *bytes; /* EX_INT magnitude, EX_TEXT, EX_BYTES */
  size_t byte_len;
  const char *name; /* ITEM, OP */
  const ExNode *a;
  const ExNode *b;
  const ExNode **args;
  uint32_t argc;
};

typedef struct {
  Arena *arena;
  const unsigned char *bytes;
  size_t len;
  size_t pos;
  int failed;
} ExReader;

typedef struct {
  char *text;
  size_t len;
  size_t cap;
  int failed;
} ExBuf;

typedef struct {
  const char *name;
  const unsigned char *hash;
} ExName;

typedef struct {
  const unsigned char *hash;
  const ExNode *term;
  const ExNode *type;
  int emitted;
} ExDef;

typedef struct {
  const Machine *m;
  Arena *arena;
  const ExName *names;
  uint32_t name_count;
  ExBuf *out;
  const char **binders;
  uint32_t depth;
  uint32_t binder_cap;
  const ExNode *root_term;
  const ExNode *root_type;
  const char *shape; /* the refused shape */
} ExPrinter;

/* Keywords, reserved names, time words (check.c:424) and interval builtins. */
static const char *const EX_WORDS[] = {
  "def", "rec", "fun", "family", "axiom", "Type", "Sigma", "state", "and", "cofamily",
  "sealed", "law", "Bool", "Text", "Prop", "SProp", "now", "block", "timestamp", "time",
  "clock", "epoch", "I", "i0", "i1", "Path", "PathP"
};

/* The PLAIN ops whose Core args are the surface args. The others refuse. */
static const char *const EX_PLAIN_OK[] = {
  "Sum", "Unit", "Prod", "Option", "unit", "either", "inl", "inr", "pair", "first", "second", "some",
  "none", "option", "len", "witness", "payload", "pack", "transp", "transpBack",
  "AddFits", "MulFits", "fits", "addFits", "mulFits", "NonZero", "nonZero", "nonZeroValue",
  "Fin", "finAdd", "finNeg", "Nat", "Flag", "flagYes", "flagNo", "flagIf",
  "natAdd", "natMul", "natSub", "natDiv", "natMod", "natEq", "natLe",
  "List", "nil", "cons", "unfold", "Map", "I",
  "Bool", "true", "false", "boolAnd", "boolOr", "boolNot", "boolEq", "boolIf",
  "Int", "Text", "Bytes",
  "intAdd", "intSub", "intMul", "intNeg", "intEq", "intLt", "intLe", "intDivMod",
  "natToInt", "intToNat",
  "listLen", "listAppend", "listGet",
  "mapEmpty", "mapInsert", "mapDelete", "mapLookup", "mapFold", "mapSize",
  "bytesLen", "bytesSlice", "bytesConcat", "bytesEq", "bytesLt", "textToBytes", "bytesToText",
  "bytesUtf8Error",
  "textLen", "textByteLen", "textConcat", "textEq", "textLt", "textSlice", "textSplit", "textJoin",
  "textTrim", "textReplace", "textFind", "textStartsWith", "textEndsWith", "textLines",
  "textUpper", "textLower", "intToText", "textToInt",
  "Pattern",
  "nothing", "empty", "literal", "anyChar", "notNewline",
  "digit", "letter", "whitespace", "wordChar",
  "oneOf", "inRange", "anyCharExcept",
  "then", "or",
  "zeroOrMore", "oneOrMore", "optional", "exactly", "atLeast", "between",
  "zeroOrMoreFewest", "oneOrMoreFewest", "optionalFewest", "atLeastFewest", "betweenFewest",
  "textStart", "textEnd", "lineStart", "lineEnd", "wordBoundary", "notWordBoundary",
  "ahead", "notAhead", "behind", "notBehind",
  "ignoreCase", "thenSkip", "skipThen", "patPure", "patMap", "matched", "span",
  "patMatchWhole", "patMatchPrefix", "patFind", "patContains", "patScan",
  "patFindAll", "patReplaceAll", "patReplaceFirst", "patSplit", "patCount",
  "Found", "found", "foundStart", "foundEnd", "foundValue",
  "Piece", "pieceGap", "pieceHit",
  "Sha256Digest", "sha256", "sha256Of", "sha256ToBytes",
  "hexEncode", "hexDecode", "base64Encode", "base64Decode",
  "Json", "jsonNull", "jsonBool", "jsonInt", "jsonDecimal", "jsonDecimalOf",
  "jsonText", "jsonArray", "jsonObject",
  "jsonIsNull", "jsonAsBool", "jsonAsInt", "jsonAsDecimal",
  "jsonAsText", "jsonAsArray", "jsonAsObject",
  "jsonField", "jsonIndex", "jsonDecode", "jsonError", "jsonPrint",
  "FsPath", "fsPathOf", "fsPath", "fsPathBytes",
  "fsPathJoin", "fsPathParent", "fsPathName", "fsPathExt", "fsGlobMatch",
  "FsStat", "fsStatKindCode", "fsStatSize", "fsStatModified", "fsStatMode",
  "UtcTime", "utcTimeOf", "utcTimeMicros", "utcTimeOfMicros", "formatIso8601", "iso8601Parse",
  "Instant", "instantSince",
  "Duration", "durationOf", "durationOfNanos", "durationNanos",
  "ExitCode", "exitCodeOf", "exitCodeClamp", "exitCodeNat",
  "CmdSpec", "cmdSpecOf", "cmdSpec", "cmdWithCwd", "cmdWithEnv", "cmdClearEnv",
  "HttpReq", "httpReqOf", "httpReq", "httpWithHeader",
  "HttpResp", "httpRespStatus", "httpRespHeader", "httpRespBody",
  "TrustAnchors", "trustAnchorsOf", "trustPemParse", "trustAnchorsCount",
  "scriptBind", "bytesDotI16"
};

/* ---- decoder ---- */

static unsigned ex_byte(ExReader *r) {
  if (r->failed || r->pos >= r->len) {
    r->failed = 1;
    return 0;
  }
  return r->bytes[r->pos++];
}

static uint64_t ex_leb(ExReader *r) {
  uint64_t value = 0;
  unsigned shift = 0;
  unsigned b = 0x80u;
  while ((b & 0x80u) != 0 && !r->failed && shift < 64u) {
    b = ex_byte(r);
    value |= (uint64_t)(b & 0x7fu) << shift;
    shift += 7u;
  }
  r->failed |= (b & 0x80u) != 0;
  return value;
}

static uint64_t ex_be64(ExReader *r) {
  uint64_t value = 0;
  unsigned i;
  for (i = 0; i < 8u; i++) value = (value << 8) | ex_byte(r);
  return value;
}

static int ex_room(ExReader *r, uint64_t n) {
  r->failed |= n > (uint64_t)(r->len - r->pos);
  return !r->failed;
}

static const char *ex_text_field(ExReader *r) {
  uint64_t n = ex_leb(r);
  const char *text = NULL;
  if (!ex_room(r, n)) return NULL;
  text = arena_strndup(r->arena, (const char *)r->bytes + r->pos, (size_t)n);
  r->pos += (size_t)n;
  r->failed |= text == NULL;
  return text;
}

static const unsigned char *ex_hash_field(ExReader *r) {
  const unsigned char *h = r->bytes + r->pos;
  if (!ex_room(r, EX_HASH_BYTES)) return NULL;
  r->pos += EX_HASH_BYTES;
  return h;
}

static const ExNode *ex_node(ExReader *r);

/* LEB argc, then the args. Each arg takes at least one byte. */
static void ex_args(ExReader *r, ExNode *n) {
  uint64_t count = ex_leb(r);
  uint32_t i;
  if (!ex_room(r, count)) return;
  n->argc = (uint32_t)count;
  n->args = count == 0 ? NULL : arena_alloc(r->arena, sizeof *n->args * (size_t)count);
  r->failed |= count != 0 && n->args == NULL;
  for (i = 0; i < n->argc && !r->failed; i++) n->args[i] = ex_node(r);
}

static void ex_op(ExReader *r, ExNode *n) {
  n->sub = ex_byte(r);
  switch (n->sub) {
    case EX_OP_FAMILY:
    case EX_OP_CTOR:
    case EX_OP_FOLD:
    case EX_OP_PLAIN:
    case EX_OP_ELIM:
      n->name = ex_text_field(r);
      break;
    case EX_OP_PROJ:
      n->name = ex_text_field(r);
      n->num = ex_leb(r);
      break;
    case EX_OP_CARRIER:
      n->name = ex_text_field(r);
      n->carrier = ex_byte(r);
      break;
    default:
      r->failed = 1;
      return;
  }
  ex_args(r, n);
}

static void ex_fields(ExReader *r, ExNode *n) {
  switch (n->tag) {
    case EX_VAR: n->num = ex_leb(r); return;
    case EX_DEF: n->hash = ex_hash_field(r); return;
    case EX_ITEM: n->name = ex_text_field(r); return;
    case EX_NAT:
    case EX_UNIV: n->num = ex_be64(r); return;
    case EX_LAM:
    case EX_PI:
    case EX_SIGMA:
    case EX_APP:
    case EX_PLAM:
    case EX_IMEET:
    case EX_IJOIN:
      n->a = ex_node(r);
      n->b = ex_node(r);
      return;
    case EX_INEG: n->a = ex_node(r); return;
    case EX_OP: ex_op(r, n); return;
    case EX_PAPP:
    case EX_PATHP:
      n->a = ex_node(r);
      n->b = ex_node(r);
      ex_args(r, n);
      return;
    case EX_IZERO:
    case EX_IONE: return;
    case EX_INT: {
      unsigned sign = ex_byte(r);
      uint64_t len = ex_leb(r);
      if (r->failed || (sign != 0u && sign != 1u) || !ex_room(r, len)) {
        r->failed = 1;
        return;
      }
      if ((len == 0u && sign != 0u) || (len != 0u && r->bytes[r->pos] == 0u)) {
        r->failed = 1;
        return;
      }
      n->neg = (int)sign;
      n->bytes = len == 0u ? NULL : r->bytes + r->pos;
      n->byte_len = (size_t)len;
      r->pos += (size_t)len;
      return;
    }
    case EX_TEXT: {
      uint64_t len = ex_leb(r);
      if (r->failed || !ex_room(r, len) || !utf8_valid(r->bytes + r->pos, (size_t)len)) {
        r->failed = 1;
        return;
      }
      n->bytes = len == 0u ? NULL : r->bytes + r->pos;
      n->byte_len = (size_t)len;
      r->pos += (size_t)len;
      return;
    }
    case EX_BYTES: {
      uint64_t len = ex_leb(r);
      if (r->failed || !ex_room(r, len)) {
        r->failed = 1;
        return;
      }
      n->bytes = len == 0u ? NULL : r->bytes + r->pos;
      n->byte_len = (size_t)len;
      r->pos += (size_t)len;
      return;
    }
    default: r->failed = 1; return;
  }
}

/* NULL for the absent tag; NULL with r->failed set on a bad tree. */
static const ExNode *ex_node(ExReader *r) {
  unsigned tag = ex_byte(r);
  ExNode *n = NULL;
  if (r->failed || tag == EX_NONE) return NULL;
  n = arena_alloc(r->arena, sizeof *n);
  if (n == NULL) {
    r->failed = 1;
    return NULL;
  }
  memset(n, 0, sizeof *n);
  n->tag = tag;
  ex_fields(r, n);
  return r->failed ? NULL : n;
}

static const ExNode *ex_decode(Arena *arena, const void *blob, int size, int *ok) {
  ExReader r;
  unsigned char *copy = size > 0 ? arena_alloc(arena, (size_t)size) : NULL;
  const ExNode *root = NULL;
  *ok = copy != NULL && blob != NULL;
  if (!*ok) return NULL;
  memcpy(copy, blob, (size_t)size);
  r.arena = arena;
  r.bytes = copy;
  r.len = (size_t)size;
  r.pos = 0;
  r.failed = 0;
  root = ex_node(&r);
  *ok = !r.failed && r.pos == r.len && root != NULL;
  return root;
}

/* ---- output buffer ---- */

static int ex_grow(ExBuf *b, size_t want) {
  size_t cap = b->cap == 0 ? 256u : b->cap;
  char *grown = NULL;
  if (want <= b->cap) return 1;
  while (cap < want) cap *= 2u;
  grown = realloc(b->text, cap);
  b->failed |= grown == NULL;
  b->text = grown == NULL ? b->text : grown;
  b->cap = grown == NULL ? b->cap : cap;
  return grown != NULL;
}

static void ex_put(ExBuf *b, const char *s) {
  size_t n = strlen(s);
  if (b->failed || !ex_grow(b, b->len + n + 1u)) return;
  memcpy(b->text + b->len, s, n + 1u);
  b->len += n;
}

/* ---- names ---- */

static int ex_same(const char *a, const char *b) {
  return a != NULL && b != NULL && strcmp(a, b) == 0;
}

static int ex_in_tree(const ExNode *n, const char *name) {
  uint32_t i;
  int hit = 0;
  if (n == NULL) return 0;
  hit = ex_same(n->name, name) || ex_in_tree(n->a, name) || ex_in_tree(n->b, name);
  for (i = 0; i < n->argc && !hit; i++) hit = ex_in_tree(n->args[i], name);
  return hit;
}

static int ex_ctor_has(const CtorInfo *c, const char *name) {
  uint32_t j;
  int hit = ex_same(c->name, name);
  for (j = 0; j < c->field_count && !hit; j++) hit = ex_same(c->fields[j].name, name);
  return hit;
}

static int ex_machine_has(const Machine *m, const char *name) {
  uint32_t i;
  int hit = 0;
  for (i = 0; i < m->def_count && !hit; i++) hit = ex_same(m->defs[i].name, name);
  for (i = 0; i < m->family_count && !hit; i++) hit = ex_same(m->families[i].name, name);
  for (i = 0; i < m->ctor_count && !hit; i++) hit = ex_ctor_has(&m->ctors[i], name);
  return hit;
}

/* Locals resolve first (check.c:2704): a binder name must not hide a name
   that the def uses, and it must not be a word of the lexer or checker. */
static int ex_taken(const ExPrinter *p, const char *name) {
  size_t i;
  int hit = 0;
  for (i = 0; i < sizeof EX_WORDS / sizeof EX_WORDS[0] && !hit; i++) hit = ex_same(EX_WORDS[i], name);
  for (i = 0; i < p->name_count && !hit; i++) hit = ex_same(p->names[i].name, name);
  return hit || ex_machine_has(p->m, name) || ex_in_tree(p->root_term, name) || ex_in_tree(p->root_type, name);
}

static const char *ex_fresh(const ExPrinter *p) {
  static const char letters[] = "xyzw";
  char text[32];
  size_t i;
  for (i = 0; i < 4u; i++) {
    snprintf(text, sizeof text, "%c%u", letters[i], (unsigned)p->depth);
    if (!ex_taken(p, text)) return arena_strndup(p->arena, text, strlen(text));
  }
  return NULL;
}

static const char *ex_name_of(const ExPrinter *p, const unsigned char *hash) {
  uint32_t i;
  for (i = 0; i < p->name_count; i++) {
    if (memcmp(p->names[i].hash, hash, EX_HASH_BYTES) == 0) return p->names[i].name;
  }
  return NULL;
}

static int ex_plain_ok(const char *name) {
  size_t i;
  int hit = 0;
  for (i = 0; i < sizeof EX_PLAIN_OK / sizeof EX_PLAIN_OK[0] && !hit; i++) hit = ex_same(EX_PLAIN_OK[i], name);
  return hit;
}

/* ---- printer ---- */

static int ex_refuse(ExPrinter *p, const char *shape) {
  p->shape = p->shape == NULL ? shape : p->shape;
  return 0;
}

static int ex_refuse_op(ExPrinter *p, const char *what, const char *name) {
  char text[128];
  snprintf(text, sizeof text, "%s %s", what, name == NULL ? "?" : name);
  return ex_refuse(p, arena_strndup(p->arena, text, strlen(text)));
}

static int ex_text(ExPrinter *p, const char *s) {
  ex_put(p->out, s);
  return 1;
}

static int ex_push(ExPrinter *p, const char *name) {
  if (name == NULL || p->depth >= p->binder_cap) return ex_refuse(p, "no fresh binder name");
  p->binders[p->depth++] = name;
  return 1;
}

static int ex_pop(ExPrinter *p, int ok) {
  p->depth -= ok && p->depth > 0 ? 1u : 0u;
  return ok;
}

static int ex_uses(const ExNode *n, uint64_t k) {
  uint32_t i;
  int hit = 0;
  if (n == NULL) return 0;
  switch (n->tag) {
    case EX_VAR: return n->num == k;
    case EX_LAM:
    case EX_PI:
    case EX_SIGMA:
    case EX_PLAM:
    case EX_PATHP:
      hit = ex_uses(n->a, k) || ex_uses(n->b, k + 1u);
      break;
    default:
      hit = ex_uses(n->a, k) || ex_uses(n->b, k);
      break;
  }
  for (i = 0; i < n->argc && !hit; i++) hit = ex_uses(n->args[i], k);
  return hit;
}

static int ex_level(const ExNode *n) {
  switch (n->tag) {
    case EX_LAM:
    case EX_PLAM:
    case EX_PI: return EX_LV_TERM;
    case EX_IJOIN: return EX_LV_JOIN;
    case EX_IMEET: return EX_LV_MEET;
    case EX_PAPP: return EX_LV_PAPP;
    case EX_APP:
    case EX_UNIV:
    case EX_SIGMA:
    case EX_PATHP: return EX_LV_APP;
    case EX_OP: return n->argc == 0 ? EX_LV_ATOM : EX_LV_APP;
    default: return EX_LV_ATOM;
  }
}

static int ex_print(ExPrinter *p, const ExNode *n, int need);

/* A head must infer: a fun with no binder type does not (check.c:3023). */
static int ex_head(ExPrinter *p, const ExNode *n, int need) {
  int bare = n != NULL && (n->tag == EX_LAM || n->tag == EX_PLAM) && n->a == NULL;
  return bare ? ex_refuse(p, "fun with no binder type at a head") : ex_print(p, n, need);
}

/* `(NAME : A)`. */
static int ex_binder(ExPrinter *p, const char *name, const ExNode *a) {
  return ex_text(p, "(") && ex_text(p, name) && ex_text(p, " : ") && ex_print(p, a, EX_LV_TERM) && ex_text(p, ")");
}

static int ex_lam(ExPrinter *p, const ExNode *n) {
  const char *name = ex_fresh(p);
  int ok = name != NULL ? ex_text(p, "fun ") : ex_refuse(p, "no fresh binder name");
  ok = ok && (n->a == NULL ? ex_text(p, name) : ex_binder(p, name, n->a));
  ok = ok && ex_text(p, " => ") && ex_push(p, name);
  return ex_pop(p, ok && ex_print(p, n->b, EX_LV_TERM));
}

static int ex_pi(ExPrinter *p, const ExNode *n) {
  const char *name = ex_fresh(p);
  int ok = name != NULL ? 1 : ex_refuse(p, "no fresh binder name");
  ok = ok && (ex_uses(n->b, 0) ? ex_binder(p, name, n->a) : ex_print(p, n->a, EX_LV_JOIN));
  ok = ok && ex_text(p, " -> ") && ex_push(p, name);
  return ex_pop(p, ok && ex_print(p, n->b, EX_LV_TERM));
}

static int ex_sigma(ExPrinter *p, const ExNode *n) {
  const char *name = ex_fresh(p);
  int ok = name != NULL ? ex_text(p, "Sigma ") : ex_refuse(p, "no fresh binder name");
  ok = ok && ex_binder(p, name, n->a) && ex_text(p, " ") && ex_push(p, name);
  return ex_pop(p, ok && ex_print(p, n->b, EX_LV_ATOM));
}

/* PATHP: a absent, b the line under the binder, args the two ends. Path and
   PathP give the same bytes: print PathP (survey2). */
static int ex_pathp(ExPrinter *p, const ExNode *n) {
  const char *name = ex_fresh(p);
  int ok = n->a == NULL && n->argc == 2u ? 1 : ex_refuse(p, "PathP with a binder type");
  ok = ok && (name != NULL ? 1 : ex_refuse(p, "no fresh binder name"));
  ok = ok && ex_text(p, "PathP (fun ") && ex_text(p, name) && ex_text(p, " => ") && ex_push(p, name);
  ok = ex_pop(p, ok && ex_print(p, n->b, EX_LV_TERM)) && ex_text(p, ") ");
  return ok && ex_print(p, n->args[0], EX_LV_ATOM) && ex_text(p, " ") && ex_print(p, n->args[1], EX_LV_ATOM);
}

static const CtorInfo *ex_ctor_named(const Machine *m, const char *name) {
  uint32_t i;
  for (i = 0; i < m->ctor_count; i++) {
    if (ex_same(m->ctors[i].name, name)) return &m->ctors[i];
  }
  return NULL;
}

static const CtorInfo *ex_ctor_with_field(const Machine *m, const char *field) {
  uint32_t i;
  uint32_t j;
  for (i = 0; i < m->ctor_count; i++) {
    for (j = 0; j < m->ctors[i].field_count; j++) {
      if (ex_same(m->ctors[i].fields[j].name, field)) return &m->ctors[i];
    }
  }
  return NULL;
}

/* PROJ: the field name; find_known takes the first ctor with that field
   name (check.c:2597-2607), so a shared name refuses. */
static int ex_proj_word(ExPrinter *p, const ExNode *n) {
  const CtorInfo *c = ex_ctor_named(p->m, n->name);
  const char *field = c != NULL && n->num < c->field_count ? c->fields[n->num].name : NULL;
  int ok = field != NULL && ex_ctor_with_field(p->m, field) == c;
  return ok ? ex_text(p, field) : ex_refuse_op(p, "projection of", n->name);
}

static const FamilyInfo *ex_family_named(const Machine *m, const char *name) {
  uint32_t i;
  for (i = 0; i < m->family_count; i++) {
    if (ex_same(m->families[i].name, name)) return &m->families[i];
  }
  return NULL;
}

static int ex_fold_print(ExPrinter *p, const ExNode *n) {
  const FamilyInfo *f = ex_family_named(p->m, n->name);
  uint32_t i;
  int ok;
  if (f == NULL || f->block_count != 1u || n->argc != f->ctor_count + 2u)
    return ex_refuse_op(p, "fold of family", n->name);
  ok = ex_text(p, "fold");
  for (i = 0; i < f->ctor_count && ok; i++)
    ok = ex_text(p, " ") && ex_print(p, n->args[i], EX_LV_ATOM);
  return ok && ex_text(p, " ") && ex_print(p, n->args[f->ctor_count + 1u], EX_LV_ATOM);
}

static int ex_op_word(ExPrinter *p, const ExNode *n) {
  int dotted = n->name == NULL || strchr(n->name, '.') != NULL;
  if (dotted) return ex_refuse_op(p, "op name", n->name);
  switch (n->sub) {
    case EX_OP_FAMILY:
    case EX_OP_CTOR: return ex_text(p, n->name);
    case EX_OP_PLAIN:
      if (ex_same(n->name, "foldNat") || ex_same(n->name, "foldList") ||
          ex_same(n->name, "foldPiece"))
        return ex_text(p, "fold");
      return ex_plain_ok(n->name) ? ex_text(p, n->name) : ex_refuse_op(p, "op", n->name);
    case EX_OP_PROJ: return ex_proj_word(p, n);
    case EX_OP_ELIM: return ex_text(p, "elim");
    case EX_OP_FOLD: return ex_refuse_op(p, "fold of family", n->name);
    case EX_OP_CARRIER: return ex_refuse_op(p, "carrier op", n->name);
    default: return ex_refuse(p, "unknown op kind");
  }
}

/* Prints canonical non-empty OP_GMAP_OF pairs as nested mapInsert calls. */
static int ex_gmap_pairs(ExPrinter *p, const ExNode *const *args, uint32_t pairs) {
  if (pairs == 0u) return ex_text(p, "mapEmpty");
  if (pairs == 1u) {
    return ex_text(p, "mapInsert mapEmpty ") && ex_print(p, args[0], EX_LV_ATOM) &&
           ex_text(p, " ") && ex_print(p, args[1], EX_LV_ATOM);
  }
  return ex_text(p, "mapInsert (") && ex_gmap_pairs(p, args, pairs - 1u) && ex_text(p, ") ") &&
         ex_print(p, args[(pairs - 1u) * 2u], EX_LV_ATOM) && ex_text(p, " ") &&
         ex_print(p, args[(pairs - 1u) * 2u + 1u], EX_LV_ATOM);
}

static int ex_op_print(ExPrinter *p, const ExNode *n) {
  uint32_t i;
  int ok;
  if (n->sub == EX_OP_FOLD) {
    if (n->name == NULL || strchr(n->name, '.') != NULL) return ex_refuse_op(p, "op name", n->name);
    return ex_fold_print(p, n);
  }
  if (n->sub == EX_OP_PLAIN && ex_same(n->name, "mapEmpty") && n->argc != 0u) {
    if (n->argc % 2u != 0u) return ex_refuse_op(p, "op", n->name);
    return ex_gmap_pairs(p, n->args, n->argc / 2u);
  }
  ok = ex_op_word(p, n);
  for (i = 0; i < n->argc && ok; i++) ok = ex_text(p, " ") && ex_print(p, n->args[i], EX_LV_ATOM);
  return ok;
}

static int ex_var(ExPrinter *p, uint64_t index) {
  if (index >= p->depth) return ex_refuse(p, "open variable");
  return ex_text(p, p->binders[p->depth - 1u - (uint32_t)index]);
}

static int ex_def_ref(ExPrinter *p, const unsigned char *hash) {
  const char *name = ex_name_of(p, hash);
  return name == NULL ? ex_refuse(p, "ref to a def with no name") : ex_text(p, name);
}

static int ex_nat(ExPrinter *p, uint64_t val) {
  char text[32];
  snprintf(text, sizeof text, "%llu", (unsigned long long)val);
  return ex_text(p, text);
}

static int ex_int(ExPrinter *p, const ExNode *n) {
  BigInt bi;
  char *dec = NULL;
  int oom_flag = 0;
  if (!bigint_from_be_bytes(p->arena, n->neg, n->bytes, n->byte_len, &bi, &oom_flag))
    return ex_refuse(p, oom_flag ? "no memory" : "bad Int encoding");
  if (!bigint_to_dec(p->arena, &bi, &dec, NULL))
    return ex_refuse(p, "no memory");
  return ex_text(p, dec);
}

/* The LitSink of the literal escape printers that `langc fmt` shares
   (front/lexer.h, S8 Q-S8-0 (a)). The pieces hold no NUL byte. */
static void ex_lit_sink(void *ctx, const char *text, size_t len) {
  ExBuf *b = ctx;
  if (b->failed || !ex_grow(b, b->len + len + 1u)) return;
  memcpy(b->text + b->len, text, len);
  b->len += len;
  b->text[b->len] = '\0';
}

static int ex_text_lit(ExPrinter *p, const unsigned char *bytes, size_t len) {
  ex_put(p->out, "\"");
  if (!lit_text_escape(bytes, len, ex_lit_sink, p->out)) return ex_refuse(p, "invalid UTF-8 Text");
  ex_put(p->out, "\"");
  return 1;
}

static int ex_bytes_lit(ExPrinter *p, const unsigned char *bytes, size_t len) {
  ex_put(p->out, "b\"");
  lit_bytes_escape(bytes, len, ex_lit_sink, p->out);
  ex_put(p->out, "\"");
  return 1;
}

static int ex_univ(ExPrinter *p, uint64_t level) {
  char text[32];
  snprintf(text, sizeof text, "Type %llu", (unsigned long long)level);
  return ex_text(p, text);
}

static int ex_shape(ExPrinter *p, const ExNode *n) {
  switch (n->tag) {
    case EX_VAR: return ex_var(p, n->num);
    case EX_DEF: return ex_def_ref(p, n->hash);
    case EX_ITEM: return ex_text(p, n->name);
    case EX_NAT: return ex_nat(p, n->num);
    case EX_INT: return ex_int(p, n);
    case EX_TEXT: return ex_text_lit(p, n->bytes, n->byte_len);
    case EX_BYTES: return ex_bytes_lit(p, n->bytes, n->byte_len);
    case EX_UNIV: return ex_univ(p, n->num);
    case EX_LAM:
    case EX_PLAM: return ex_lam(p, n);
    case EX_PI: return ex_pi(p, n);
    case EX_SIGMA: return ex_sigma(p, n);
    case EX_APP: return ex_head(p, n->a, EX_LV_APP) && ex_text(p, " ") && ex_print(p, n->b, EX_LV_ATOM);
    case EX_OP: return ex_op_print(p, n);
    case EX_PAPP: return ex_head(p, n->a, EX_LV_PAPP) && ex_text(p, " @ ") && ex_print(p, n->b, EX_LV_APP);
    case EX_PATHP: return ex_pathp(p, n);
    case EX_IZERO: return ex_text(p, "i0");
    case EX_IONE: return ex_text(p, "i1");
    case EX_INEG: return ex_text(p, "~") && ex_print(p, n->a, EX_LV_ATOM);
    case EX_IMEET: return ex_print(p, n->a, EX_LV_MEET) && ex_text(p, " /\\ ") && ex_print(p, n->b, EX_LV_PAPP);
    case EX_IJOIN: return ex_print(p, n->a, EX_LV_JOIN) && ex_text(p, " \\/ ") && ex_print(p, n->b, EX_LV_MEET);
    default: return ex_refuse(p, "unknown tag");
  }
}

static int ex_print(ExPrinter *p, const ExNode *n, int need) {
  int wrap = 0;
  int ok = 0;
  if (n == NULL) return ex_refuse(p, "absent child");
  wrap = ex_level(n) < need;
  ex_put(p->out, wrap ? "(" : "");
  ok = ex_shape(p, n);
  ex_put(p->out, wrap ? ")" : "");
  return ok;
}

static int ex_node_eq_shift(const ExNode *a, const ExNode *b, uint64_t depth, uint64_t shift) {
  uint32_t i;
  uint64_t bdepth;
  if (a == NULL && b == NULL) return 1;
  if (a == NULL || b == NULL || a->tag != b->tag || a->argc != b->argc) return 0;
  switch (a->tag) {
    case EX_VAR:
      return a->num == (b->num >= depth ? b->num + shift : b->num);
    case EX_DEF:
      return a->hash != NULL && b->hash != NULL && memcmp(a->hash, b->hash, EX_HASH_BYTES) == 0;
    case EX_ITEM:
      return ex_same(a->name, b->name);
    case EX_NAT:
    case EX_UNIV:
      return a->num == b->num;
    case EX_INT:
      return a->neg == b->neg && a->byte_len == b->byte_len &&
             (a->byte_len == 0u || memcmp(a->bytes, b->bytes, a->byte_len) == 0);
    case EX_TEXT:
    case EX_BYTES:
      return a->byte_len == b->byte_len &&
             (a->byte_len == 0u || memcmp(a->bytes, b->bytes, a->byte_len) == 0);
    case EX_OP:
      if (a->sub != b->sub || a->carrier != b->carrier || a->num != b->num || !ex_same(a->name, b->name))
        return 0;
      break;
    default:
      break;
  }
  bdepth = (a->tag == EX_LAM || a->tag == EX_PI || a->tag == EX_SIGMA || a->tag == EX_PLAM || a->tag == EX_PATHP) ? depth + 1u : depth;
  if (!ex_node_eq_shift(a->a, b->a, depth, shift) || !ex_node_eq_shift(a->b, b->b, bdepth, shift))
    return 0;
  for (i = 0; i < a->argc; i++) {
    if (!ex_node_eq_shift(a->args[i], b->args[i], depth, shift))
      return 0;
  }
  return 1;
}

/* Prints a definition term using its stored type so constant refl bodies
   print as `refl` and keep identical term hashes after export -> add. */
static int ex_print_typed_term(ExPrinter *p, const ExNode *term, const ExNode *ty) {
  if (term != NULL && ty != NULL && term->tag == EX_LAM && ty->tag == EX_PI) {
    const char *name = ex_fresh(p);
    int ok = name != NULL ? ex_text(p, "fun ") : ex_refuse(p, "no fresh binder name");
    ok = ok && (term->a == NULL ? ex_text(p, name) : ex_binder(p, name, term->a));
    ok = ok && ex_text(p, " => ") && ex_push(p, name);
    return ex_pop(p, ok && ex_print_typed_term(p, term->b, ty->b));
  }
  if (term != NULL && ty != NULL && term->tag == EX_PLAM && term->a == NULL && !ex_uses(term->b, 0) &&
      ty->tag == EX_PATHP && ty->a == NULL && ty->argc == 2u && !ex_uses(ty->b, 0) &&
      ex_node_eq_shift(term->b, ty->args[0], 0u, 1u) && ex_node_eq_shift(ty->args[0], ty->args[1], 0u, 0u)) {
    return ex_text(p, "refl");
  }
  return ex_print(p, term, EX_LV_TERM);
}

static uint32_t ex_count(const ExNode *n) {
  uint32_t i;
  uint32_t total = 0;
  if (n == NULL) return 0;
  total = 1u + ex_count(n->a) + ex_count(n->b);
  for (i = 0; i < n->argc; i++) total += ex_count(n->args[i]);
  return total;
}

static int ex_def_line(ExPrinter *p, const ExDef *d, const char *name) {
  p->depth = 0;
  p->root_term = d->term;
  p->root_type = d->type;
  p->binder_cap = ex_count(d->term) + ex_count(d->type) + 1u;
  p->binders = arena_alloc(p->arena, sizeof *p->binders * (size_t)p->binder_cap);
  if (p->binders == NULL) return ex_refuse(p, "no memory");
  return ex_text(p, "def ") && ex_text(p, name) && ex_text(p, " : ") && ex_print(p, d->type, EX_LV_TERM)
      && ex_text(p, " := ") && ex_print_typed_term(p, d->term, d->type) && ex_text(p, "\n");
}

/* ---- db rows and the driver ---- */

/* The fault classes of export (S3 U3, ruling Q-S3-4 (a)). */
static const StoreFaultClass EX_CLASSES[] = {
  {"no surface form", "definition", "export supports guest core forms and non-mutual folds only"},
  {"dependency cycle", "definition", "break cyclic definition references"},
  {"output is the database", "db", "choose an output directory that does not hold the database file"},
  {"names read", "db", "check the database file and retry"},
  {"bad defs row", "db", "restore the database from a backup: a defs row is missing or does not decode"},
  {"begin read", "db", "retry after active writer commits"},
  {"end read", "db", "retry the export"},
};

/* One export fault line on OUT (the shared formatter of store.h). Gives 1. */
static int ex_fault(FILE *out, const unsigned char *hash, const char *name, const char *constraint) {
  store_fault_classed(out, "export", hash, name, constraint, EX_CLASSES, sizeof EX_CLASSES / sizeof EX_CLASSES[0], "check the database file and retry");
  return 1;
}

static int ex_count_names(sqlite3 *db, uint32_t *count) {
  sqlite3_stmt *st = NULL;
  int ok = sqlite3_prepare_v2(db, "SELECT count(*) FROM names WHERE namespace = ?1", -1, &st, NULL) == SQLITE_OK
      && sqlite3_bind_text(st, 1, STORE_NAMESPACE, -1, SQLITE_STATIC) == SQLITE_OK
      && sqlite3_step(st) == SQLITE_ROW;
  *count = ok ? (uint32_t)sqlite3_column_int64(st, 0) : 0u;
  sqlite3_finalize(st);
  return ok;
}

static int ex_name_row(sqlite3_stmt *st, Arena *arena, ExName *out) {
  const unsigned char *text = sqlite3_column_text(st, 0);
  int text_len = sqlite3_column_bytes(st, 0);
  const void *hash = sqlite3_column_blob(st, 1);
  int hash_len = sqlite3_column_bytes(st, 1);
  unsigned char *copy = arena_alloc(arena, EX_HASH_BYTES);
  out->name = text == NULL ? NULL : arena_strndup(arena, (const char *)text, (size_t)text_len);
  out->hash = copy;
  if (copy == NULL || out->name == NULL || hash == NULL || hash_len != (int)EX_HASH_BYTES) return 0;
  memcpy(copy, hash, EX_HASH_BYTES);
  return 1;
}

static int ex_load_names(sqlite3 *db, Arena *arena, ExName *names, uint32_t count) {
  sqlite3_stmt *st = NULL;
  uint32_t i = 0;
  int ok = sqlite3_prepare_v2(db, "SELECT name, hash FROM names WHERE namespace = ?1 ORDER BY name", -1, &st, NULL) == SQLITE_OK
      && sqlite3_bind_text(st, 1, STORE_NAMESPACE, -1, SQLITE_STATIC) == SQLITE_OK;
  int rc = ok ? sqlite3_step(st) : SQLITE_ERROR;
  while (ok && rc == SQLITE_ROW && i < count) {
    ok = ex_name_row(st, arena, &names[i]);
    i++;
    rc = sqlite3_step(st);
  }
  sqlite3_finalize(st);
  return ok && rc == SQLITE_DONE && i == count;
}

/* The tree of the defs row HASH, of kind KIND. TYPE_HASH gets the type hash
   of a 'term' row. */
static const ExNode *ex_tree_row(sqlite3 *db, Arena *arena, const unsigned char *hash, const char *kind, unsigned char type_hash[EX_HASH_BYTES]) {
  sqlite3_stmt *st = NULL;
  const ExNode *tree = NULL;
  int decoded = 0;
  int ok = sqlite3_prepare_v2(db, "SELECT tree, type_hash FROM defs WHERE hash = ?1 AND kind = ?2", -1, &st, NULL) == SQLITE_OK
      && sqlite3_bind_blob(st, 1, hash, (int)EX_HASH_BYTES, SQLITE_STATIC) == SQLITE_OK
      && sqlite3_bind_text(st, 2, kind, -1, SQLITE_STATIC) == SQLITE_OK
      && sqlite3_step(st) == SQLITE_ROW;
  const void *th = ok ? sqlite3_column_blob(st, 1) : NULL;
  int th_ok = th != NULL && sqlite3_column_bytes(st, 1) == (int)EX_HASH_BYTES;
  tree = ok ? ex_decode(arena, sqlite3_column_blob(st, 0), sqlite3_column_bytes(st, 0), &decoded) : NULL;
  ok = ok && decoded && (type_hash == NULL || th_ok);
  if (ok && type_hash != NULL) memcpy(type_hash, th, EX_HASH_BYTES);
  sqlite3_finalize(st);
  return ok ? tree : NULL;
}

/* The distinct hashes of NAMES, in name order. */
static uint32_t ex_collect(const ExName *names, uint32_t count, ExDef *defs) {
  uint32_t i;
  uint32_t j;
  uint32_t n = 0;
  int seen = 0;
  for (i = 0; i < count; i++) {
    seen = 0;
    for (j = 0; j < n && !seen; j++) seen = memcmp(defs[j].hash, names[i].hash, EX_HASH_BYTES) == 0;
    defs[n].hash = names[i].hash;
    defs[n].term = NULL;
    defs[n].type = NULL;
    defs[n].emitted = 0;
    n += seen ? 0u : 1u;
  }
  return n;
}

/* 1 when HASH is one of the KEEP_COUNT hashes at KEEP (KEEP NULL: all). */
static int ex_kept(const unsigned char *keep, uint32_t keep_count, const unsigned char *hash) {
  uint32_t i;
  int hit = keep == NULL;
  for (i = 0; i < keep_count && !hit; i++) hit = memcmp(keep + (size_t)i * EX_HASH_BYTES, hash, EX_HASH_BYTES) == 0;
  return hit;
}

/* Drops the defs whose hash is not kept; gives the new count. */
static uint32_t ex_filter(ExDef *defs, uint32_t count, const unsigned char *keep, uint32_t keep_count) {
  uint32_t i;
  uint32_t n = 0;
  for (i = 0; i < count; i++) {
    defs[n] = defs[i];
    n += ex_kept(keep, keep_count, defs[i].hash) ? 1u : 0u;
  }
  return n;
}

static const char *ex_first_name(const ExName *names, uint32_t count, const unsigned char *hash) {
  uint32_t i;
  for (i = 0; i < count; i++) {
    if (memcmp(names[i].hash, hash, EX_HASH_BYTES) == 0) return names[i].name;
  }
  return "";
}

static int ex_load_def(sqlite3 *db, Arena *arena, ExDef *d, const char *name, FILE *out) {
  unsigned char type_hash[EX_HASH_BYTES];
  d->term = ex_tree_row(db, arena, d->hash, "term", type_hash);
  d->type = d->term == NULL ? NULL : ex_tree_row(db, arena, type_hash, "type", NULL);
  return d->type == NULL ? ex_fault(out, d->hash, name, "bad defs row") : 0;
}

/* 1 when every referenced definition in the output set is emitted. */
static int ex_ready(const ExNode *n, const ExDef *defs, uint32_t count) {
  uint32_t i;
  int ready = 1;
  if (n == NULL) return 1;
  for (i = 0; n->tag == EX_DEF && i < count && ready; i++)
    ready = defs[i].emitted || memcmp(defs[i].hash, n->hash, EX_HASH_BYTES) != 0;
  ready = ready && ex_ready(n->a, defs, count) && ex_ready(n->b, defs, count);
  for (i = 0; i < n->argc && ready; i++) ready = ex_ready(n->args[i], defs, count);
  return ready;
}

static uint32_t ex_next(const ExDef *defs, uint32_t count) {
  uint32_t j;
  for (j = 0; j < count; j++) {
    if (!defs[j].emitted && ex_ready(defs[j].term, defs, count) && ex_ready(defs[j].type, defs, count)) return j;
  }
  return count;
}

static int ex_emit_name(ExPrinter *p, const ExDef *d, const char *name, FILE *out) {
  char constraint[192];
  p->shape = NULL;
  if (ex_def_line(p, d, name)) return 0;
  snprintf(constraint, sizeof constraint, "no surface form: %s", p->shape == NULL ? "?" : p->shape);
  return ex_fault(out, d->hash, name, constraint);
}

static const ExDef *ex_named_def(const ExPrinter *p, const ExDef *defs, uint32_t count, const char *name) {
  for (uint32_t i = 0; i < p->name_count; i++) {
    if (!ex_same(p->names[i].name, name)) continue;
    for (uint32_t j = 0; j < count; j++)
      if (memcmp(p->names[i].hash, defs[j].hash, EX_HASH_BYTES) == 0) return &defs[j];
    break;
  }
  return NULL;
}

/* A selective import can expose act or outcomeSet without its type slots.
   Their checked, normalized types still give Group -> (Member -> Choice)
   -> Member -> Choice and isSet Outcome. Restore missing aliases in the
   text view only, including when printing the closure of one DB entry. */
static int ex_slot_types(ExPrinter *p, const ExDef *defs, uint32_t count, const char ***private_names, FILE *out) {
  const ExDef *act = ex_named_def(p, defs, count, "act");
  const ExDef *set = ex_named_def(p, defs, count, "outcomeSet");
  if (act == NULL && set == NULL) return 0;
  const ExNode *fn = act != NULL && act->type->tag == EX_PI ? act->type->b : NULL;
  const ExNode *config = fn != NULL && fn->tag == EX_PI ? fn->a : NULL;
  if (config != NULL && config->tag != EX_PI) config = NULL;
  const struct { const char *name; const ExNode *type; } slots[] = {
    {"Group", config == NULL ? NULL : act->type->a},
    {"Member", config == NULL ? NULL : config->a},
    {"Choice", config == NULL ? NULL : config->b},
    {"Outcome", set != NULL && set->type->tag == EX_PI ? set->type->a : NULL}
  };
  const size_t n = sizeof slots / sizeof slots[0];
  const char **hidden = NULL;
  size_t used = 0;
  for (size_t i = 0; i < n; i++) {
    const char *name = slots[i].name;
    if (slots[i].type == NULL || ex_named_def(p, defs, count, name) != NULL) continue;
    int bound = 0;
    for (uint32_t j = 0; j < p->m->def_count && !bound; j++)
      bound = def_visible(&p->m->defs[j]) && ex_same(p->m->defs[j].name, name);
    if (bound) continue;
    static const ExNode type0 = {.tag = EX_UNIV};
    ExDef alias = {NULL, slots[i].type, &type0, 0};
    int rc = ex_emit_name(p, &alias, name, out);
    if (rc != 0) return rc;
    if (private_names == NULL) continue;
    if (hidden == NULL) {
      const char **old = *private_names;
      while (old != NULL && old[used] != NULL) used++;
      hidden = arena_alloc(p->arena, sizeof *hidden * (used + n + 1u));
      if (hidden == NULL) return 2;
      if (used > 0) memcpy(hidden, old, used * sizeof *hidden);
      *private_names = hidden;
    }
    hidden[used++] = name;
  }
  return 0;
}

static int ex_emit_next(ExPrinter *p, ExDef *defs, uint32_t count, FILE *out) {
  uint32_t j = ex_next(defs, count);
  uint32_t i;
  int rc = 0;
  if (j == count) return ex_fault(out, NULL, "", "dependency cycle");
  for (i = 0; i < p->name_count && rc == 0; i++)
    rc = memcmp(p->names[i].hash, defs[j].hash, EX_HASH_BYTES) == 0 ? ex_emit_name(p, &defs[j], p->names[i].name, out) : 0;
  defs[j].emitted = 1;
  return rc;
}

static int ex_write(sqlite3 *db, const char *dir, const ExBuf *text, uint32_t names, uint32_t defs, FILE *out) {
  char path[4096];
  char temporary[4096 + sizeof ".XXXXXX"];
  struct stat source, dest;
  int len = snprintf(path, sizeof path, "%s/program.lang", dir);
  if (len < 0 || len >= (int)sizeof path || stat(sqlite3_db_filename(db, "main"), &source) != 0) return 2;
  int exists = stat(path, &dest) == 0;
  if (!exists && errno != ENOENT) return 2;
  if (exists && source.st_dev == dest.st_dev && source.st_ino == dest.st_ino)
    return ex_fault(out, NULL, "", "output is the database");
  if (exists && !S_ISREG(dest.st_mode)) return 2;
  mode_t mask = umask(0);
  umask(mask);
  mode_t mode = exists ? dest.st_mode & 0777 : 0666 & ~mask;

  /* Publish the complete view in one rename after the buffered write succeeds. */
  snprintf(temporary, sizeof temporary, "%s.XXXXXX", path);
  int fd = mkstemp(temporary);
  if (fd < 0) return 2;
  FILE *file = fdopen(fd, "wb");
  if (file == NULL) {
    close(fd);
    unlink(temporary);
    return 2;
  }
  int ok = fwrite(text->text == NULL ? "" : text->text, 1, text->len, file) == text->len
      && fflush(file) == 0 && fchmod(fd, mode) == 0;
  ok = fclose(file) == 0 && ok;
  if (!ok || rename(temporary, path) != 0) {
    unlink(temporary);
    return 2;
  }
  fprintf(out, "{\"names\":%u,\"defs\":%u}\n", (unsigned)names, (unsigned)defs);
  return 0;
}

static int ex_load_closure(sqlite3 *db, ExPrinter *p, ExDef **defs, uint32_t *count,
                           const char ***private_names, FILE *out);

/* Prints the named defs of DB whose hash is kept (KEEP NULL: all) into TEXT.
   COUNT gets the names, DEF_COUNT the printed defs. */
static int ex_run(sqlite3 *db, const Machine *m, Arena *arena, const unsigned char *keep, uint32_t keep_count, ExBuf *text, uint32_t *count, uint32_t *def_count, const char ***private_names, FILE *out) {
  uint32_t i;
  ExName *names = NULL;
  ExDef *defs = NULL;
  ExPrinter p;
  int rc = 0;
  *count = 0;
  *def_count = 0;
  if (!ex_count_names(db, count)) return ex_fault(out, NULL, "", "names read");
  names = arena_alloc(arena, sizeof *names * ((size_t)*count + 1u));
  defs = arena_alloc(arena, sizeof *defs * ((size_t)*count + 1u));
  if (names == NULL || defs == NULL) return 2;
  if (!ex_load_names(db, arena, names, *count)) return ex_fault(out, NULL, "", "names read");
  *def_count = ex_filter(defs, ex_collect(names, *count, defs), keep, keep_count);
  memset(&p, 0, sizeof p);
  p.m = m;
  p.arena = arena;
  p.names = names;
  p.name_count = *count;
  p.out = text;
  rc = ex_load_closure(db, &p, &defs, def_count, private_names, out);
  if (rc == 0) rc = ex_slot_types(&p, defs, *def_count, private_names, out);
  for (i = 0; i < *def_count && rc == 0; i++) rc = ex_emit_next(&p, defs, *def_count, out);
  return rc == 0 && text->failed ? 2 : rc;
}

int export_program(sqlite3 *db, const Machine *m, Arena *arena, const char *dir, FILE *out) {
  uint32_t count = 0;
  uint32_t def_count = 0;
  ExBuf text = {NULL, 0, 0, 0};
  int rc;
  /* Keep the name count, names and definitions in one read snapshot. */
  if (sqlite3_exec(db, "BEGIN", NULL, NULL, NULL) != SQLITE_OK)
    return ex_fault(out, NULL, "", "begin read");
  rc = ex_run(db, m, arena, NULL, 0, &text, &count, &def_count, NULL, out);
  if (sqlite3_exec(db, "ROLLBACK", NULL, NULL, NULL) != SQLITE_OK && rc == 0)
    rc = ex_fault(out, NULL, "", "end read");
  rc = rc == 0 ? ex_write(db, dir, &text, count, def_count, out) : rc;
  free(text.text);
  return rc;
}

int export_text(sqlite3 *db, const Machine *m, Arena *arena, const unsigned char *keep, uint32_t keep_count, char **text, size_t *len, const char ***private_names, FILE *out) {
  uint32_t count = 0;
  uint32_t def_count = 0;
  ExBuf buf = {NULL, 0, 0, 0};
  int rc = ex_run(db, m, arena, keep, keep_count, &buf, &count, &def_count, private_names, out);
  *text = rc == 0 ? buf.text : NULL;
  *len = rc == 0 ? buf.len : 0u;
  if (rc != 0) free(buf.text);
  return rc;
}

int export_type_text(sqlite3 *db, const Machine *m, Arena *arena, const unsigned char type_hash[32], char **text, size_t *len, FILE *out) {
  uint32_t count = 0;
  ExName *names = NULL;
  const ExNode *tree = NULL;
  ExBuf buf = {NULL, 0, 0, 0};
  ExPrinter p;
  char constraint[192];
  *text = NULL;
  *len = 0u;
  tree = ex_tree_row(db, arena, type_hash, "type", NULL);
  if (tree == NULL) return ex_fault(out, type_hash, "", "bad defs row");
  if (!ex_count_names(db, &count)) return ex_fault(out, NULL, "", "names read");
  names = arena_alloc(arena, sizeof *names * ((size_t)count + 1u));
  if (names == NULL) return 2;
  if (!ex_load_names(db, arena, names, count)) return ex_fault(out, NULL, "", "names read");
  memset(&p, 0, sizeof p);
  p.m = m;
  p.arena = arena;
  p.names = names;
  p.name_count = count;
  p.out = &buf;
  p.root_type = tree;
  p.binder_cap = ex_count(tree) + 1u;
  p.binders = arena_alloc(arena, sizeof *p.binders * (size_t)p.binder_cap);
  if (p.binders == NULL) return 2;
  if (!ex_print(&p, tree, EX_LV_TERM)) {
    free(buf.text);
    snprintf(constraint, sizeof constraint, "no surface form: %s", p.shape == NULL ? "?" : p.shape);
    return ex_fault(out, type_hash, "", constraint);
  }
  if (buf.failed || !ex_grow(&buf, buf.len + 1u)) {
    free(buf.text);
    return 2;
  }
  buf.text[buf.len] = '\0';
  *text = buf.text;
  *len = buf.len;
  return 0;
}

/* 1 when each def ref in N is an emitted alias in DEFS. */
static int ex_alias_ready(const ExNode *n, const ExDef *defs, uint32_t count) {
  uint32_t i;
  int ready = 1;
  if (n == NULL) return 1;
  if (n->tag == EX_DEF) {
    ready = 0;
    for (i = 0; i < count && !ready; i++)
      ready = defs[i].emitted == 1 && memcmp(defs[i].hash, n->hash, EX_HASH_BYTES) == 0;
    return ready;
  }
  ready = ex_alias_ready(n->a, defs, count) && ex_alias_ready(n->b, defs, count);
  for (i = 0; i < n->argc && ready; i++) ready = ex_alias_ready(n->args[i], defs, count);
  return ready;
}

int export_type_aliases(sqlite3 *db, const Machine *m, Arena *arena, char **text, size_t *len) {
  uint32_t count = 0;
  uint32_t total = 0;
  uint32_t alias_count = 0;
  uint32_t i;
  ExName *names = NULL;
  ExDef *defs = NULL;
  ExBuf buf = {NULL, 0, 0, 0};
  ExPrinter p;
  *text = NULL;
  *len = 0u;
  if (!ex_count_names(db, &count)) return 1;
  names = arena_alloc(arena, sizeof *names * ((size_t)count + 1u));
  defs = arena_alloc(arena, sizeof *defs * ((size_t)count + 1u));
  if (names == NULL || defs == NULL) return 2;
  if (!ex_load_names(db, arena, names, count)) return 1;
  total = ex_collect(names, count, defs);
  for (i = 0; i < total; i++) {
    unsigned char type_hash[EX_HASH_BYTES];
    const ExNode *term = ex_tree_row(db, arena, defs[i].hash, "term", type_hash);
    const ExNode *type = term == NULL ? NULL : ex_tree_row(db, arena, type_hash, "type", NULL);
    if (type != NULL && type->tag == EX_UNIV) {
      defs[alias_count].hash = defs[i].hash;
      defs[alias_count].term = term;
      defs[alias_count].type = type;
      defs[alias_count].emitted = 0;
      alias_count++;
    }
  }
  memset(&p, 0, sizeof p);
  p.m = m;
  p.arena = arena;
  p.names = names;
  p.name_count = count;
  for (;;) {
    uint32_t j = alias_count;
    ExBuf tmp = {NULL, 0, 0, 0};
    int ok = 1;
    for (i = 0; i < alias_count; i++) {
      if (defs[i].emitted == 0 && ex_alias_ready(defs[i].term, defs, alias_count)
          && ex_alias_ready(defs[i].type, defs, alias_count)) {
        j = i;
        break;
      }
    }
    if (j == alias_count) break;
    p.out = &tmp;
    for (i = 0; i < count && ok; i++) {
      if (memcmp(names[i].hash, defs[j].hash, EX_HASH_BYTES) == 0) {
        p.shape = NULL;
        ok = ex_def_line(&p, &defs[j], names[i].name);
      }
    }
    if (tmp.failed || (!ok && p.shape != NULL && strcmp(p.shape, "no memory") == 0)) {
      free(tmp.text);
      free(buf.text);
      return 2;
    }
    if (ok && tmp.text != NULL) {
      ex_put(&buf, tmp.text);
      defs[j].emitted = 1;
    } else {
      defs[j].emitted = -1;
    }
    free(tmp.text);
    if (buf.failed) {
      free(buf.text);
      return 2;
    }
  }
  if (!ex_grow(&buf, buf.len + 1u)) {
    free(buf.text);
    return 2;
  }
  buf.text[buf.len] = '\0';
  *text = buf.text;
  *len = buf.len;
  return 0;
}

/* errand-lang S6 U7 (Q-S6-15 (a)): db_export_target. */

typedef struct {
  ExDef *defs;
  uint32_t count;
  uint32_t cap;
} ExClosure;

static int ex_closure_has(const ExClosure *c, const unsigned char *hash) {
  uint32_t i;
  int hit = 0;
  for (i = 0; i < c->count && !hit; i++) hit = memcmp(c->defs[i].hash, hash, EX_HASH_BYTES) == 0;
  return hit;
}

/* Adds HASH to C once. Gives 0 on no memory. */
static int ex_closure_add(ExClosure *c, Arena *arena, const unsigned char *hash) {
  ExDef *grown = NULL;
  uint32_t cap = c->cap == 0 ? 16u : c->cap * 2u;
  if (ex_closure_has(c, hash)) return 1;
  if (c->count == c->cap) {
    grown = arena_alloc(arena, sizeof *grown * (size_t)cap);
    if (grown == NULL) return 0;
    if (c->count > 0) memcpy(grown, c->defs, sizeof *grown * (size_t)c->count);
    c->defs = grown;
    c->cap = cap;
  }
  c->defs[c->count].hash = hash;
  c->defs[c->count].term = NULL;
  c->defs[c->count].type = NULL;
  c->defs[c->count].emitted = 0;
  c->count++;
  return 1;
}

/* Adds the hash of each EX_DEF node in N to C. */
static int ex_closure_refs(ExClosure *c, Arena *arena, const ExNode *n) {
  uint32_t i;
  int ok = 1;
  if (n == NULL) return 1;
  if (n->tag == EX_DEF) ok = ex_closure_add(c, arena, n->hash);
  ok = ok && ex_closure_refs(c, arena, n->a) && ex_closure_refs(c, arena, n->b);
  for (i = 0; i < n->argc && ok; i++) ok = ex_closure_refs(c, arena, n->args[i]);
  return ok;
}

static int ex_db_taken(const Machine *m, const ExName *all, uint32_t all_count, const ExName *cn, uint32_t cn_count, const char *name) {
  size_t w;
  uint32_t i;
  int hit = ex_machine_has(m, name);
  for (w = 0; w < sizeof EX_WORDS / sizeof EX_WORDS[0] && !hit; w++) hit = ex_same(EX_WORDS[w], name);
  for (i = 0; i < all_count && !hit; i++) hit = ex_same(all[i].name, name);
  for (i = 0; i < cn_count && !hit; i++) hit = ex_same(cn[i].name, name);
  return hit;
}

/* The next dbHashN (from *NEXT) that no domain, DB or closure name uses. */
static const char *ex_db_fresh(const Machine *m, const ExName *all, uint32_t all_count, const ExName *cn, uint32_t cn_count, uint32_t *next, Arena *arena) {
  char text[32];
  int taken = 1;
  while (taken && *next < UINT32_MAX) {
    snprintf(text, sizeof text, "dbHash%u", (unsigned)*next);
    *next += 1u;
    taken = ex_db_taken(m, all, all_count, cn, cn_count, text);
  }
  return taken ? NULL : arena_strndup(arena, text, strlen(text));
}

/* Include anonymous dependencies without publishing their original file
   names. Named dependencies outside KEEP already have a binding during an
   add recheck, so they need neither a new name nor another declaration. */
static int ex_load_closure(sqlite3 *db, ExPrinter *p, ExDef **defs, uint32_t *count,
                           const char ***private_names, FILE *out) {
  ExClosure c = {*defs, *count, *count};
  uint32_t next = 0, kept = *count;
  if (private_names != NULL) *private_names = NULL;
  for (uint32_t i = 0; i < c.count; i++) {
    const char *name = ex_first_name(p->names, p->name_count, c.defs[i].hash);
    if (i >= *count && name[0] != '\0') continue;
    int rc = ex_load_def(db, p->arena, &c.defs[i], name, out);
    if (rc != 0) return rc;
    if (!ex_closure_refs(&c, p->arena, c.defs[i].term)
        || !ex_closure_refs(&c, p->arena, c.defs[i].type)) return 2;
  }
  for (uint32_t i = *count; i < c.count; i++)
    if (c.defs[i].term != NULL) c.defs[kept++] = c.defs[i];
  *defs = c.defs;
  if (kept == *count) return 0;
  uint32_t extra = kept - *count;
  if (extra > UINT32_MAX - p->name_count) return 2;
  ExName *names = arena_alloc(p->arena, sizeof *names * ((size_t)p->name_count + extra));
  if (names == NULL) return 2;
  memcpy(names, p->names, sizeof *names * p->name_count);
  if (private_names != NULL) {
    *private_names = arena_alloc(p->arena, sizeof **private_names * ((size_t)extra + 1u));
    if (*private_names == NULL) return 2;
  }
  for (uint32_t i = 0; i < extra; i++) {
    ExName *n = &names[p->name_count + i];
    n->hash = c.defs[*count + i].hash;
    n->name = ex_db_fresh(p->m, names, p->name_count + i, NULL, 0, &next, p->arena);
    if (n->name == NULL) return 2;
    if (private_names != NULL) (*private_names)[i] = n->name;
  }
  p->names = names;
  p->name_count += extra;
  *count = kept;
  return 0;
}

static int ex_hex(int c) {
  static const char digits[] = "0123456789abcdef";
  const char *at = c == 0 ? NULL : strchr(digits, tolower((unsigned char)c));
  return at == NULL ? -1 : (int)(at - digits);
}

/* LO and HI bound the hashes whose hex starts with ARG (4 to 64 hex digits,
   any case). An odd digit count fills the low nibble of the last byte with
   0x0 (LO) and 0xf (HI). Gives 0 when ARG is not such a prefix. */
static int ex_prefix_range(const char *arg, unsigned char lo[EX_HASH_BYTES], unsigned char hi[EX_HASH_BYTES]) {
  size_t len = strlen(arg);
  size_t i;
  int ok = len >= 4u && len <= 2u * EX_HASH_BYTES;
  for (i = 0; i < 2u * EX_HASH_BYTES && ok; i++) {
    int v = i < len ? ex_hex(arg[i]) : 0;
    unsigned l = i < len ? (unsigned)(v < 0 ? 0 : v) : 0x0u;
    unsigned h = i < len ? (unsigned)(v < 0 ? 0 : v) : 0xfu;
    ok = v >= 0;
    lo[i / 2u] = i % 2u == 0 ? (unsigned char)(l << 4) : (unsigned char)(lo[i / 2u] | l);
    hi[i / 2u] = i % 2u == 0 ? (unsigned char)(h << 4) : (unsigned char)(hi[i / 2u] | h);
  }
  return ok;
}

/* FOUND gets 1 and OUT the hash when the program name NAME exists. Gives 0
   on a read error. */
static int ex_name_hash(sqlite3 *db, const char *name, unsigned char out[EX_HASH_BYTES], int *found) {
  sqlite3_stmt *st = NULL;
  int ok = sqlite3_prepare_v2(db, "SELECT hash FROM names WHERE namespace = ?1 AND name = ?2", -1, &st, NULL) == SQLITE_OK
      && sqlite3_bind_text(st, 1, STORE_NAMESPACE, -1, SQLITE_STATIC) == SQLITE_OK
      && sqlite3_bind_text(st, 2, name, -1, SQLITE_STATIC) == SQLITE_OK;
  int rc = ok ? sqlite3_step(st) : SQLITE_ERROR;
  const void *h = rc == SQLITE_ROW ? sqlite3_column_blob(st, 0) : NULL;
  int h_ok = h != NULL && sqlite3_column_bytes(st, 0) == (int)EX_HASH_BYTES;
  *found = rc == SQLITE_ROW && h_ok;
  if (*found) memcpy(out, h, EX_HASH_BYTES);
  sqlite3_finalize(st);
  return ok && (rc == SQLITE_DONE || *found);
}

/* HITS gets the count (0, 1 or 2) of the 'term' hashes in [LO, HI], and OUT
   the first. Gives 0 on a read error. */
static int ex_prefix_hits(sqlite3 *db, const unsigned char *lo, const unsigned char *hi, unsigned char out[EX_HASH_BYTES], int *hits) {
  sqlite3_stmt *st = NULL;
  int ok = sqlite3_prepare_v2(db, "SELECT hash FROM defs WHERE kind = 'term' AND hash >= ?1 AND hash <= ?2 ORDER BY hash LIMIT 2", -1, &st, NULL) == SQLITE_OK
      && sqlite3_bind_blob(st, 1, lo, (int)EX_HASH_BYTES, SQLITE_STATIC) == SQLITE_OK
      && sqlite3_bind_blob(st, 2, hi, (int)EX_HASH_BYTES, SQLITE_STATIC) == SQLITE_OK;
  int rc = ok ? sqlite3_step(st) : SQLITE_ERROR;
  *hits = 0;
  while (ok && rc == SQLITE_ROW) {
    const void *h = sqlite3_column_blob(st, 0);
    ok = h != NULL && sqlite3_column_bytes(st, 0) == (int)EX_HASH_BYTES;
    if (ok && *hits == 0) memcpy(out, h, EX_HASH_BYTES);
    *hits += 1;
    rc = sqlite3_step(st);
  }
  sqlite3_finalize(st);
  return ok && rc == SQLITE_DONE;
}

/* The body of db_export_target inside the read snapshot. Gives 1, or 0 with
   DIAG set or one export fault line on MEM. */
static int ex_target_run(sqlite3 *db, const Machine *m, Arena *arena, const char *arg, ExBuf *buf, const char **entry, FILE *mem, Diag *diag) {
  unsigned char lo[EX_HASH_BYTES];
  unsigned char hi[EX_HASH_BYTES];
  unsigned char *target = arena_alloc(arena, EX_HASH_BYTES);
  ExName *all = NULL;
  ExName *cn = NULL;
  ExClosure c = {NULL, 0, 0};
  ExPrinter p;
  uint32_t all_count = 0;
  uint32_t next = 0;
  uint32_t i;
  int found = 0;
  int hits = 0;
  int rc = 0;
  if (target == NULL) return diag_fail(diag, "DB", arg, "no memory");
  if (!ex_count_names(db, &all_count)) return diag_fail(diag, "DB", arg, "cannot read the names");
  all = arena_alloc(arena, sizeof *all * ((size_t)all_count + 1u));
  if (all == NULL || !ex_load_names(db, arena, all, all_count)) return diag_fail(diag, "DB", arg, "cannot read the names");
  if (!ex_name_hash(db, arg, target, &found)) return diag_fail(diag, "DB", arg, "cannot read the names");
  if (!found && !ex_prefix_range(arg, lo, hi)) return diag_fail(diag, "DB", arg, "no definition with this name");
  if (!found && !ex_prefix_hits(db, lo, hi, target, &hits)) return diag_fail(diag, "DB", arg, "cannot read the defs");
  if (!found && hits == 0) return diag_fail(diag, "DB", arg, "no definition matches hash prefix '%s'", arg);
  if (!found && hits > 1) return diag_fail(diag, "DB", arg, "ambiguous hash prefix '%s'", arg);
  if (!ex_closure_add(&c, arena, target)) return diag_fail(diag, "DB", arg, "no memory");
  /* BFS: c.count grows while the loop reads the term and type trees. */
  for (i = 0; i < c.count; i++) {
    if (ex_load_def(db, arena, &c.defs[i], i == 0 && found ? arg : ex_first_name(all, all_count, c.defs[i].hash), mem) != 0) return 0;
    if (!ex_closure_refs(&c, arena, c.defs[i].term) || !ex_closure_refs(&c, arena, c.defs[i].type))
      return diag_fail(diag, "DB", arg, "no memory");
  }
  cn = arena_alloc(arena, sizeof *cn * ((size_t)c.count + 1u));
  if (cn == NULL) return diag_fail(diag, "DB", arg, "no memory");
  for (i = 0; i < c.count; i++) {
    const char *stored = i == 0 && found ? arg : ex_first_name(all, all_count, c.defs[i].hash);
    cn[i].hash = c.defs[i].hash;
    cn[i].name = stored[0] != '\0' ? stored : ex_db_fresh(m, all, all_count, cn, i, &next, arena);
    if (cn[i].name == NULL) return diag_fail(diag, "DB", arg, "no fresh name");
  }
  *entry = cn[0].name;
  memset(&p, 0, sizeof p);
  p.m = m;
  p.arena = arena;
  p.names = cn;
  p.name_count = c.count;
  p.out = buf;
  rc = ex_slot_types(&p, c.defs, c.count, NULL, mem);
  for (i = 0; i < c.count && rc == 0; i++) rc = ex_emit_next(&p, c.defs, c.count, mem);
  if (rc == 0 && buf->failed) return diag_fail(diag, "DB", arg, "no memory");
  return rc == 0;
}

int db_export_target(sqlite3 *db, const Machine *domain, Arena *arena, const char *arg, char **out_text, size_t *out_len, const char **out_entry_name, Diag *diag) {
  char *fault = NULL;
  size_t fault_len = 0;
  ExBuf buf = {NULL, 0, 0, 0};
  FILE *mem = open_memstream(&fault, &fault_len);
  int ok = 0;
  *out_text = NULL;
  *out_len = 0;
  *out_entry_name = NULL;
  if (mem == NULL) return diag_fail(diag, "DB", arg, "no memory");
  if (sqlite3_exec(db, "BEGIN", NULL, NULL, NULL) == SQLITE_OK) {
    ok = ex_target_run(db, domain, arena, arg, &buf, out_entry_name, mem, diag);
    ok = sqlite3_exec(db, "ROLLBACK", NULL, NULL, NULL) == SQLITE_OK && ok;
  }
  fclose(mem);
  /* An export fault line goes to the diag, never to stdout. */
  while (fault != NULL && fault_len > 0 && fault[fault_len - 1u] == '\n') fault[--fault_len] = '\0';
  if (!ok && !diag->set)
    diag_fail(diag, "DB", arg, "%s", fault != NULL && fault_len > 0 ? fault : "cannot read the database");
  free(fault);
  *out_text = ok ? buf.text : NULL;
  *out_len = ok ? buf.len : 0u;
  *out_entry_name = ok ? *out_entry_name : NULL;
  if (!ok) free(buf.text);
  return ok;
}
