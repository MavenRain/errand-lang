/* The canonical bytes of a checked core tree (S3 U2). See tree.h. The tag
 * values are fixed here, not the CoreKind or Op ordinals, so that a new
 * enum member does not change a hash. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "db/tree.h"

enum {
  TREE_TAG_NONE = 0x00,
  TREE_TAG_VAR = 0x01,
  TREE_TAG_DEF = 0x02,
  TREE_TAG_ITEM = 0x03,
  TREE_TAG_NAT = 0x04,
  TREE_TAG_UNIV = 0x05,
  TREE_TAG_LAM = 0x06,
  TREE_TAG_PI = 0x07,
  TREE_TAG_SIGMA = 0x08,
  TREE_TAG_APP = 0x09,
  TREE_TAG_OP = 0x0a,
  TREE_TAG_PLAM = 0x0b,
  TREE_TAG_PAPP = 0x0c,
  TREE_TAG_PATHP = 0x0d,
  TREE_TAG_IZERO = 0x0e,
  TREE_TAG_IONE = 0x0f,
  TREE_TAG_INEG = 0x10,
  TREE_TAG_IMEET = 0x11,
  TREE_TAG_IJOIN = 0x12,
  TREE_TAG_INT = 0x13,
  TREE_TAG_TEXT = 0x14,
  TREE_TAG_BYTES = 0x15
};

/* The sub-tag of an OP node: how the op names its item. */
typedef enum {
  TREE_OP_FAMILY = 0x01,  /* the family name */
  TREE_OP_CTOR = 0x02,    /* the constructor name */
  TREE_OP_PROJ = 0x03,    /* the constructor name + LEB128 field number */
  TREE_OP_FOLD = 0x04,    /* the family name */
  TREE_OP_CARRIER = 0x05, /* the op name + the carrier byte */
  TREE_OP_PLAIN = 0x06,   /* the op name */
  TREE_OP_ELIM = 0x07     /* the family name, or empty text for Unit and Sum */
} TreeOpKind;

void tree_buf_init(TreeBuf *buf) {
  buf->bytes = NULL;
  buf->len = 0;
  buf->cap = 0;
  buf->failed = 0;
}

void tree_buf_free(TreeBuf *buf) {
  free(buf->bytes);
  tree_buf_init(buf);
}

/* Gives 1 when BUF has room for N more bytes. */
static int tree_grow(TreeBuf *buf, size_t n) {
  size_t cap = buf->cap == 0 ? 256u : buf->cap;
  unsigned char *grown;
  while (cap - buf->len < n) {
    if (cap > SIZE_MAX / 2u) return 0;
    cap *= 2u;
  }
  grown = realloc(buf->bytes, cap);
  if (grown == NULL) return 0;
  buf->bytes = grown;
  buf->cap = cap;
  return 1;
}

static void tree_put(TreeBuf *buf, const void *src, size_t n) {
  if (buf->failed || n == 0) return;
  if (n > buf->cap - buf->len && !tree_grow(buf, n)) {
    buf->failed = 1;
    return;
  }
  memcpy(buf->bytes + buf->len, src, n);
  buf->len += n;
}

static void tree_byte(TreeBuf *buf, unsigned value) {
  unsigned char b = (unsigned char)value;
  tree_put(buf, &b, 1);
}

static void tree_leb(TreeBuf *buf, uint64_t value) {
  unsigned char b[10];
  size_t n = 0;
  do {
    b[n] = (unsigned char)(value & 0x7fu);
    value >>= 7;
    if (value != 0) b[n] |= 0x80u;
    n++;
  } while (value != 0);
  tree_put(buf, b, n);
}

static void tree_be64(TreeBuf *buf, uint64_t value) {
  unsigned char b[8];
  unsigned i;
  for (i = 0; i < 8u; i++)
    b[i] = (unsigned char)(value >> (56u - 8u * i));
  tree_put(buf, b, 8);
}

/* A name: LEB128 byte count, then the bytes. op_name gives "?" for an
   index outside its table; that fails the buffer. */
static void tree_text(TreeBuf *buf, const char *text) {
  size_t n;
  if (text == NULL || strcmp(text, "?") == 0) {
    buf->failed = 1;
    return;
  }
  n = strlen(text);
  tree_leb(buf, n);
  tree_put(buf, text, n);
}

static void tree_global(TreeBuf *buf, const TreeRefs *refs, uint32_t index) {
  const DefInfo *def;
  if (index >= refs->m->def_count) {
    buf->failed = 1;
    return;
  }
  def = &refs->m->defs[index];
  if (def->origin != ORIGIN_PROGRAM) {
    tree_byte(buf, TREE_TAG_ITEM);
    tree_text(buf, def->name);
    return;
  }
  if (refs->known == NULL || !refs->known[index]) {
    buf->failed = 1;
    return;
  }
  tree_byte(buf, TREE_TAG_DEF);
  tree_put(buf, refs->hashes + (size_t)index * TREE_HASH_BYTES, TREE_HASH_BYTES);
  if (refs->used != NULL) refs->used[index] = 1;
}

static TreeOpKind tree_op_kind(Op op) {
  if (op == OP_FAMILY) return TREE_OP_FAMILY;
  if (op == OP_CTOR) return TREE_OP_CTOR;
  if (op == OP_PROJ) return TREE_OP_PROJ;
  if (op == OP_FOLD_FAMILY) return TREE_OP_FOLD;
  if (op == OP_ELIM) return TREE_OP_ELIM;
  if (op == OP_PURE || op == OP_MAP || op == OP_BIND || op == OP_FILTER) return TREE_OP_CARRIER;
  return TREE_OP_PLAIN;
}

/* Distinguishes foldNat and foldList, which share the OP_NAMES text "fold". */
static const char *tree_plain_name(const Machine *m, Op op) {
  if (op == OP_FOLD_NAT) return "foldNat";
  if (op == OP_FOLD_LIST) return "foldList";
  if (op == OP_FOLD_PIECE) return "foldPiece";
  return op_name(m, op, 0, 0);
}

/* The carrier byte of pure, map, bind and filter (Core.inst). */
static void tree_carrier(TreeBuf *buf, uint32_t inst) {
  if (inst > (uint32_t)CARRIER_SUM) {
    buf->failed = 1;
    return;
  }
  switch ((Carrier)inst) {
    case CARRIER_OPTION: tree_byte(buf, 0x01); return;
    case CARRIER_LIST: tree_byte(buf, 0x02); return;
    case CARRIER_SUM: tree_byte(buf, 0x03); return;
  }
  buf->failed = 1;
}

static void tree_args(TreeBuf *buf, const TreeRefs *refs, const Core *const *args, uint32_t argc) {
  uint32_t i;
  tree_leb(buf, argc);
  if (argc != 0 && args == NULL) {
    buf->failed = 1;
    return;
  }
  for (i = 0; i < argc; i++)
    tree_encode(buf, refs, args[i]);
}

static void tree_op(TreeBuf *buf, const TreeRefs *refs, const Core *c) {
  TreeOpKind kind = tree_op_kind(c->op);
  tree_byte(buf, TREE_TAG_OP);
  tree_byte(buf, (unsigned)kind);
  switch (kind) {
    case TREE_OP_FAMILY:
    case TREE_OP_CTOR:
      tree_text(buf, op_name(refs->m, c->op, c->inst, 0));
      break;
    case TREE_OP_PROJ:
      tree_text(buf, op_name(refs->m, OP_CTOR, c->inst, 0));
      tree_leb(buf, c->field);
      break;
    case TREE_OP_FOLD:
      tree_text(buf, op_name(refs->m, OP_FAMILY, c->inst, 0));
      break;
    case TREE_OP_CARRIER:
      tree_text(buf, op_name(refs->m, c->op, 0, 0));
      tree_carrier(buf, c->inst);
      break;
    case TREE_OP_PLAIN:
      tree_text(buf, tree_plain_name(refs->m, c->op));
      break;
    case TREE_OP_ELIM:
      tree_text(buf, c->field == 0u ? "" : op_name(refs->m, OP_FAMILY, c->field - 1u, 0));
      break;
  }
  tree_args(buf, refs, c->args, c->argc);
}

/* TAG, then the children a and b (an absent child gives the absent tag). */
static void tree_pair(TreeBuf *buf, const TreeRefs *refs, unsigned tag, const Core *c) {
  tree_byte(buf, tag);
  tree_encode(buf, refs, c->a);
  tree_encode(buf, refs, c->b);
}

/* Canonical Int: TREE_TAG_INT, sign byte (0 or 1), LEB128 byte length,
   minimal big-endian magnitude bytes (empty for 0, first byte nonzero else). */
static void tree_int(TreeBuf *buf, const BigInt *a) {
  tree_byte(buf, TREE_TAG_INT);
  if (a->len == 0u) {
    tree_byte(buf, 0u);
    tree_leb(buf, 0u);
    return;
  }
  {
    uint32_t top = a->limbs[a->len - 1u];
    size_t top_bytes = (top >> 24) != 0u ? 4u : (top >> 16) != 0u ? 3u : (top >> 8) != 0u ? 2u : 1u;
    size_t total = ((size_t)(a->len - 1u) * 4u) + top_bytes;
    uint32_t i;
    tree_byte(buf, a->neg ? 1u : 0u);
    tree_leb(buf, total);
    for (i = (uint32_t)top_bytes; i > 0u; i--)
      tree_byte(buf, (top >> ((i - 1u) * 8u)) & 0xFFu);
    for (i = a->len - 1u; i > 0u; i--) {
      uint32_t w = a->limbs[i - 1u];
      tree_byte(buf, (w >> 24) & 0xFFu);
      tree_byte(buf, (w >> 16) & 0xFFu);
      tree_byte(buf, (w >> 8) & 0xFFu);
      tree_byte(buf, w & 0xFFu);
    }
  }
}

void tree_encode(TreeBuf *buf, const TreeRefs *refs, const Core *c) {
  if (buf->failed) return;
  if (c == NULL) {
    tree_byte(buf, TREE_TAG_NONE);
    return;
  }
  switch (c->kind) {
    case CORE_VAR:
      tree_byte(buf, TREE_TAG_VAR);
      tree_leb(buf, c->index);
      return;
    case CORE_GLOBAL: tree_global(buf, refs, c->index); return;
    case CORE_NAT:
      tree_byte(buf, TREE_TAG_NAT);
      tree_be64(buf, c->nat);
      return;
    case CORE_INT:
      tree_int(buf, &c->bigint);
      return;
    case CORE_TEXT:
      tree_byte(buf, TREE_TAG_TEXT);
      tree_leb(buf, c->byte_len);
      tree_put(buf, c->bytes, c->byte_len);
      return;
    case CORE_BYTES:
      tree_byte(buf, TREE_TAG_BYTES);
      tree_leb(buf, c->byte_len);
      tree_put(buf, c->bytes, c->byte_len);
      return;
    case CORE_UNIV:
      tree_byte(buf, TREE_TAG_UNIV);
      tree_be64(buf, c->nat);
      return;
    case CORE_LAM: tree_pair(buf, refs, TREE_TAG_LAM, c); return;
    case CORE_PI: tree_pair(buf, refs, TREE_TAG_PI, c); return;
    case CORE_SIGMA: tree_pair(buf, refs, TREE_TAG_SIGMA, c); return;
    case CORE_APP: tree_pair(buf, refs, TREE_TAG_APP, c); return;
    case CORE_OP: tree_op(buf, refs, c); return;
    case CORE_PLAM: tree_pair(buf, refs, TREE_TAG_PLAM, c); return;
    case CORE_PAPP:
      tree_pair(buf, refs, TREE_TAG_PAPP, c);
      tree_args(buf, refs, c->args, c->argc);
      return;
    case CORE_PATHP:
      tree_pair(buf, refs, TREE_TAG_PATHP, c);
      tree_args(buf, refs, c->args, c->argc);
      return;
    case CORE_IZERO: tree_byte(buf, TREE_TAG_IZERO); return;
    case CORE_IONE: tree_byte(buf, TREE_TAG_IONE); return;
    case CORE_INEG:
      tree_byte(buf, TREE_TAG_INEG);
      tree_encode(buf, refs, c->a);
      return;
    case CORE_IMEET: tree_pair(buf, refs, TREE_TAG_IMEET, c); return;
    case CORE_IJOIN: tree_pair(buf, refs, TREE_TAG_IJOIN, c); return;
  }
  buf->failed = 1;
}
