/* Bool, List, Text, Bytes, and Map operations extracted from front/eval.c
   (S6 U4, abi-plan.md section 2.1). Each fuel charge matches eval.c. */
#include "front/ops.h"
#include "front/eval_int.h"

#include <string.h>

const Value *ops_bool_not(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  if (ev_blocked(m, a[0], OP_BOOL_NOT, 0, 0, a, n, &out))
    return out;
  if (val_is(a[0], OP_BOOL_TRUE))
    return ev_bool_val(m, 0);
  if (val_is(a[0], OP_BOOL_FALSE))
    return ev_bool_val(m, 1);
  return ev_internal(m, "boolNot of a value that is not a Bool");
}

const Value *ops_bool_and(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  if (ev_blocked(m, a[0], OP_BOOL_AND, 0, 0, a, n, &out))
    return out;
  if (val_is(a[0], OP_BOOL_FALSE))
    return ev_bool_val(m, 0);
  if (val_is(a[0], OP_BOOL_TRUE))
    return a[1];
  return ev_internal(m, "boolAnd of a value that is not a Bool");
}

const Value *ops_bool_or(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  if (ev_blocked(m, a[0], OP_BOOL_OR, 0, 0, a, n, &out))
    return out;
  if (val_is(a[0], OP_BOOL_TRUE))
    return ev_bool_val(m, 1);
  if (val_is(a[0], OP_BOOL_FALSE))
    return a[1];
  return ev_internal(m, "boolOr of a value that is not a Bool");
}

const Value *ops_bool_eq(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  if (ev_blocked(m, a[0], OP_BOOL_EQ, 0, 0, a, n, &out) || ev_blocked(m, a[1], OP_BOOL_EQ, 0, 0, a, n, &out))
    return out;
  if ((!val_is(a[0], OP_BOOL_TRUE) && !val_is(a[0], OP_BOOL_FALSE)) ||
      (!val_is(a[1], OP_BOOL_TRUE) && !val_is(a[1], OP_BOOL_FALSE)))
    return ev_internal(m, "boolEq of a value that is not a Bool");
  return ev_bool_val(m, a[0]->op == a[1]->op);
}

const Value *ops_bool_if(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  if (ev_blocked(m, a[0], OP_BOOL_IF, 0, 0, a, n, &out))
    return out;
  if (val_is(a[0], OP_BOOL_TRUE))
    return a[1];
  if (val_is(a[0], OP_BOOL_FALSE))
    return a[2];
  return ev_internal(m, "boolIf of a value that is not a Bool");
}

/* listLen xs: the cell count of XS. */
const Value *ops_list_len(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  EvSpine s;
  return ev_list_closed(m, OP_LIST_LEN, a[0], a, n, &s, &out) ? val_nat(m, s.count) : out;
}

/* listAppend xs ys: the cells of XS, then YS. */
const Value *ops_list_append(Machine *m, const Value *const *a, uint32_t n) {
  const Value *acc = a[1];
  EvSpine s;
  uint32_t i;
  if (!ev_list_closed(m, OP_LIST_APPEND, a[0], a, n, &s, &acc))
    return acc;
  acc = a[1];
  for (i = s.count; i > 0 && acc != NULL; i--)
    acc = ev_make(m, VAL_OP, OP_CONS, 0, 2, s.cells[i - 1u]->args[0], acc, NULL);
  return acc;
}

/* listGet xs i: some of the item at the index I (from 0), or none when I
   is not below the length (E-4). One fuel step for each cell passed. */
const Value *ops_list_get(Machine *m, const Value *const *a, uint32_t n) {
  const Value *xs = a[0];
  const Value *out;
  uint64_t i;
  if (ev_blocked(m, xs, OP_LIST_GET, 0, 0, a, n, &out) || ev_blocked(m, a[1], OP_LIST_GET, 0, 0, a, n, &out))
    return out;
  for (i = a[1]->nat; i > 0 && val_is(xs, OP_CONS); i--) {
    if (!ev_spend(m, 1))
      return NULL;
    xs = xs->args[1];
  }
  if (val_is(xs, OP_CONS))
    return ev_make(m, VAL_OP, OP_SOME, 0, 1, xs->args[0], NULL, NULL);
  if (ev_blocked(m, xs, OP_LIST_GET, 0, 0, a, n, &out))
    return out;
  return val_is(xs, OP_NIL) ? ev_constant(m, OP_NONE) : ev_internal(m, "a list that does not end in nil");
}

static int bytes_same(const unsigned char *x, const unsigned char *y, size_t len) {
  return len == 0 || memcmp(x, y, len) == 0;
}

/* Unsigned byte order, then the length: the order of the Map keys. For
   Text it is the code point order. */
static int bytes_order(const Value *x, const Value *y) {
  size_t min = x->byte_len < y->byte_len ? x->byte_len : y->byte_len;
  int c = min == 0 ? 0 : memcmp(x->bytes, y->bytes, min);
  if (c != 0)
    return c;
  if (x->byte_len == y->byte_len)
    return 0;
  return x->byte_len < y->byte_len ? -1 : 1;
}

/* The width of the code point of the Text S at POS. A Text is valid
   UTF-8; the width 1 for a bad byte keeps each loop finite. */
static size_t text_width(const unsigned char *s, size_t len, size_t pos) {
  uint32_t cp = 0;
  size_t w = utf8_step(s, len, pos, &cp);
  return w == 0 ? 1u : w;
}

/* The code point count of S[0..LEN). */
static uint64_t text_count(const unsigned char *s, size_t len) {
  uint64_t count = 0;
  size_t pos;
  for (pos = 0; pos < len; pos += text_width(s, len, pos))
    count++;
  return count;
}

/* The byte offset of the code point index CP in S[0..LEN): LEN when CP is
   not below the code point count. */
static size_t text_offset(const unsigned char *s, size_t len, uint64_t cp) {
  size_t pos = 0;
  for (; cp > 0 && pos < len; cp--)
    pos += text_width(s, len, pos);
  return pos;
}

/* The first offset AT at or after FROM where the not-empty NEEDLE is in
   HAY. 1 = found, 0 = not found, -1 = a fuel refusal. A match of valid
   UTF-8 in valid UTF-8 starts at a code point: the first byte of NEEDLE
   is not a continuation byte. */
static int text_search(Machine *m, const Value *hay, const Value *needle, size_t from, size_t *at) {
  size_t i;
  for (i = from; i <= hay->byte_len && needle->byte_len <= hay->byte_len - i; i++) {
    if (hay->bytes[i] != needle->bytes[0])
      continue;
    if (!ev_spend_bytes(m, needle->byte_len))
      return -1;
    if (bytes_same(hay->bytes + i, needle->bytes, needle->byte_len)) {
      *at = i;
      return 1;
    }
  }
  return 0;
}

/* bytesLen b, textByteLen s, textLen s (the code point count). */
const Value *ops_text_len(Machine *m, Op op, const Value *const *a, uint32_t n) {
  const Value *out;
  if (ev_text_blocked(m, op, a, n, &out))
    return out;
  if (a[0]->kind != (op == OP_BYTES_LEN ? VAL_BYTES : VAL_TEXT))
    return ev_internal(m, "a length of a value that is not a Text or a Bytes");
  if (op != OP_TEXT_LEN)
    return val_nat(m, a[0]->byte_len);
  if (!ev_spend_bytes(m, a[0]->byte_len))
    return NULL;
  return val_nat(m, text_count(a[0]->bytes, a[0]->byte_len));
}

/* bytesSlice b start end, textSlice s start end: the range [start, end),
   clamped to the length. textSlice counts code points, so it does not
   split one. The result shares the bytes of the subject. */
const Value *ops_text_slice(Machine *m, Op op, const Value *const *a, uint32_t n) {
  const Value *out;
  const Value *s = a[0];
  size_t lo;
  size_t hi;
  if (ev_text_blocked(m, op, a, n, &out))
    return out;
  if (s->kind != (op == OP_BYTES_SLICE ? VAL_BYTES : VAL_TEXT) || a[1]->kind != VAL_NAT || a[2]->kind != VAL_NAT)
    return ev_internal(m, "a slice with a wrong argument");
  if (op == OP_TEXT_SLICE) {
    if (!ev_spend_bytes(m, s->byte_len))
      return NULL;
    lo = text_offset(s->bytes, s->byte_len, a[1]->nat);
    hi = a[2]->nat <= a[1]->nat ? lo : lo + text_offset(ev_bytes_at(s, lo), s->byte_len - lo, a[2]->nat - a[1]->nat);
    return val_text(m, ev_bytes_at(s, lo), hi - lo);
  }
  lo = a[1]->nat < s->byte_len ? (size_t)a[1]->nat : s->byte_len;
  hi = a[2]->nat < s->byte_len ? (size_t)a[2]->nat : s->byte_len;
  return val_bytes(m, ev_bytes_at(s, lo), hi < lo ? 0u : hi - lo);
}

/* bytesConcat x y, textConcat x y. */
const Value *ops_text_concat(Machine *m, Op op, const Value *const *a, uint32_t n) {
  const Value *out;
  ValKind want = op == OP_BYTES_CONCAT ? VAL_BYTES : VAL_TEXT;
  unsigned char *p;
  size_t len;
  if (ev_text_blocked(m, op, a, n, &out))
    return out;
  if (a[0]->kind != want || a[1]->kind != want)
    return ev_internal(m, "a concatenation of a value that is not a Text or a Bytes");
  if (a[0]->byte_len == 0)
    return a[1];
  if (a[1]->byte_len == 0)
    return a[0];
  if (a[0]->byte_len > SIZE_MAX - a[1]->byte_len)
    return ev_oom(m);
  len = a[0]->byte_len + a[1]->byte_len;
  if (!ev_spend_bytes(m, len))
    return NULL;
  p = ev_text_buf(m, len);
  if (p == NULL)
    return NULL;
  ev_bytes_copy(p, a[0]->bytes, a[0]->byte_len);
  ev_bytes_copy(p + a[0]->byte_len, a[1]->bytes, a[1]->byte_len);
  return want == VAL_TEXT ? val_text(m, p, len) : val_bytes(m, p, len);
}

/* bytesEq, bytesLt, textEq, textLt, textStartsWith prefix s,
   textEndsWith suffix s. */
const Value *ops_text_test(Machine *m, Op op, const Value *const *a, uint32_t n) {
  const Value *out;
  const Value *x = a[0];
  const Value *y = a[1];
  ValKind want = op == OP_BYTES_EQ || op == OP_BYTES_LT ? VAL_BYTES : VAL_TEXT;
  if (ev_text_blocked(m, op, a, n, &out))
    return out;
  if (x->kind != want || y->kind != want)
    return ev_internal(m, "a comparison of a value that is not a Text or a Bytes");
  if (!ev_spend_bytes(m, x->byte_len < y->byte_len ? x->byte_len : y->byte_len))
    return NULL;
  if (op == OP_BYTES_EQ || op == OP_TEXT_EQ)
    return ev_bool_val(m, bytes_order(x, y) == 0);
  if (op == OP_BYTES_LT || op == OP_TEXT_LT)
    return ev_bool_val(m, bytes_order(x, y) < 0);
  if (x->byte_len > y->byte_len)
    return ev_bool_val(m, 0);
  if (op == OP_TEXT_STARTS_WITH)
    return ev_bool_val(m, bytes_same(y->bytes, x->bytes, x->byte_len));
  return ev_bool_val(m, bytes_same(ev_bytes_at(y, y->byte_len - x->byte_len), x->bytes, x->byte_len));
}

/* bytesDotI16 a b: exact dot product of equal-length packed little-endian
   signed 16-bit integer vectors in A and B, or none when lengths differ or
   are odd. UB-free and overflow-proof for arbitrary lengths. */
static int dot_flush(Arena *arena, BigInt *acc, int *have_acc, uint64_t pos, uint64_t neg) {
  BigInt chunk;
  BigInt next;
  if (pos == neg)
    return 1;
  if (pos > neg) {
    if (!bigint_from_u64(arena, pos - neg, &chunk))
      return 0;
  } else {
    if (!bigint_from_u64(arena, neg - pos, &chunk))
      return 0;
    chunk = bigint_neg(&chunk);
  }
  if (!*have_acc) {
    *acc = chunk;
    *have_acc = 1;
    return 1;
  }
  if (!bigint_add(arena, acc, &chunk, &next))
    return 0;
  *acc = next;
  return 1;
}

const Value *ops_bytes_dot_i16(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  const Value *x = a[0];
  const Value *y = a[1];
  const unsigned char *xb;
  const unsigned char *yb;
  size_t len;
  size_t i;
  uint64_t pos = 0u;
  uint64_t neg = 0u;
  BigInt acc = bigint_zero();
  int have_acc = 0;
  if (ev_text_blocked(m, OP_BYTES_DOT_I16, a, n, &out))
    return out;
  if (x->kind != VAL_BYTES || y->kind != VAL_BYTES)
    return ev_internal(m, "bytesDotI16 on a value that is not a Bytes");
  len = x->byte_len;
  if (len != y->byte_len || (len & 1u) != 0u)
    return ev_constant(m, OP_NONE);
  if (len == 0u)
    return ev_some_val(m, val_int(m, bigint_zero()));
  if (!ev_spend_bytes(m, len))
    return NULL;
  xb = x->bytes;
  yb = y->bytes;
  for (i = 0u; i < len; i += 2u) {
    uint32_t ux = (uint32_t)xb[i] | ((uint32_t)xb[i + 1u] << 8u);
    uint32_t uy = (uint32_t)yb[i] | ((uint32_t)yb[i + 1u] << 8u);
    int64_t sx = ux < 32768u ? (int64_t)ux : (int64_t)ux - 65536;
    int64_t sy = uy < 32768u ? (int64_t)uy : (int64_t)uy - 65536;
    int64_t prod = sx * sy;
    if (prod >= 0) {
      uint64_t mag = (uint64_t)prod;
      if (mag > UINT64_MAX - pos) {
        if (!dot_flush(m->arena, &acc, &have_acc, pos, neg))
          return ev_oom(m);
        pos = 0u;
        neg = 0u;
      }
      pos += mag;
    } else {
      uint64_t mag = (uint64_t)(-prod);
      if (mag > UINT64_MAX - neg) {
        if (!dot_flush(m->arena, &acc, &have_acc, pos, neg))
          return ev_oom(m);
        pos = 0u;
        neg = 0u;
      }
      neg += mag;
    }
  }
  if (!dot_flush(m->arena, &acc, &have_acc, pos, neg))
    return ev_oom(m);
  return ev_some_val(m, val_int(m, have_acc ? acc : bigint_zero()));
}

/* textToBytes s. bytesToText b: some when B is valid UTF-8, else none (E-5).
   bytesUtf8Error b: none when valid, else some (pair offset truncated). */
const Value *ops_text_bytes(Machine *m, Op op, const Value *const *a, uint32_t n) {
  const Value *out;
  if (ev_text_blocked(m, op, a, n, &out))
    return out;
  if (a[0]->kind != (op == OP_TEXT_TO_BYTES ? VAL_TEXT : VAL_BYTES))
    return ev_internal(m, "a Text and Bytes bridge on a wrong value");
  if (op == OP_TEXT_TO_BYTES)
    return val_bytes(m, a[0]->bytes, a[0]->byte_len);
  if (!ev_spend_bytes(m, a[0]->byte_len))
    return NULL;
  if (op == OP_BYTES_UTF8_ERROR) {
    size_t off = 0u;
    int trunc = 0;
    if (utf8_check(a[0]->bytes, a[0]->byte_len, &off, &trunc))
      return ev_constant(m, OP_NONE);
    return ev_some_val(m, ev_make(m, VAL_OP, OP_PAIR, 0, 2, val_nat(m, (uint64_t)off), ev_bool_val(m, trunc), NULL));
  }
  if (!utf8_valid(a[0]->bytes, a[0]->byte_len))
    return ev_constant(m, OP_NONE);
  return ev_some_val(m, val_text(m, a[0]->bytes, a[0]->byte_len));
}

/* The ASCII white space of textTrim: space, \t, \n, \v, \f, \r. */
static int ascii_space(unsigned char b) {
  return b == ' ' || (b >= '\t' && b <= '\r');
}

/* textTrim s (ASCII white space at the 2 ends), textUpper s, textLower s
   (ASCII letters only; each other byte stays, so the UTF-8 stays valid). */
const Value *ops_text_map(Machine *m, Op op, const Value *const *a, uint32_t n) {
  const Value *out;
  const Value *s = a[0];
  unsigned char *p;
  size_t lo = 0;
  size_t hi;
  size_t i;
  if (ev_text_blocked(m, op, a, n, &out))
    return out;
  if (s->kind != VAL_TEXT)
    return ev_internal(m, "a Text operation on a value that is not a Text");
  if (!ev_spend_bytes(m, s->byte_len))
    return NULL;
  if (op == OP_TEXT_TRIM) {
    hi = s->byte_len;
    while (lo < hi && ascii_space(s->bytes[lo]))
      lo++;
    while (hi > lo && ascii_space(s->bytes[hi - 1u]))
      hi--;
    return val_text(m, ev_bytes_at(s, lo), hi - lo);
  }
  p = ev_text_buf(m, s->byte_len);
  if (p == NULL)
    return NULL;
  for (i = 0; i < s->byte_len; i++) {
    unsigned char b = s->bytes[i];
    int up = op == OP_TEXT_UPPER && b >= 'a' && b <= 'z';
    int down = op == OP_TEXT_LOWER && b >= 'A' && b <= 'Z';
    p[i] = up ? (unsigned char)(b - 32u) : down ? (unsigned char)(b + 32u) : b;
  }
  return val_text(m, p, s->byte_len);
}

/* textFind needle s: some of the code point index of the first NEEDLE in
   S, or none (E-4). An empty NEEDLE is at the index 0. */
const Value *ops_text_find(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  size_t at = 0;
  int hit;
  if (ev_text_blocked(m, OP_TEXT_FIND, a, n, &out))
    return out;
  if (a[0]->kind != VAL_TEXT || a[1]->kind != VAL_TEXT)
    return ev_internal(m, "textFind on a value that is not a Text");
  if (!ev_spend_bytes(m, a[1]->byte_len))
    return NULL;
  hit = a[0]->byte_len == 0 ? 1 : text_search(m, a[1], a[0], 0, &at);
  if (hit < 0)
    return NULL;
  return hit == 0 ? ev_constant(m, OP_NONE) : ev_some_val(m, val_nat(m, text_count(a[1]->bytes, at)));
}

/* textReplace needle new s: S with each NEEDLE replaced by NEW, from the
   left, with no overlap. An empty NEEDLE gives S. */
const Value *ops_text_replace(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  const Value *nd = a[0];
  const Value *rp = a[1];
  const Value *s = a[2];
  unsigned char *p;
  size_t count = 0;
  size_t pos = 0;
  size_t at = 0;
  size_t w = 0;
  size_t total;
  int hit;
  if (ev_text_blocked(m, OP_TEXT_REPLACE, a, n, &out))
    return out;
  if (nd->kind != VAL_TEXT || rp->kind != VAL_TEXT || s->kind != VAL_TEXT)
    return ev_internal(m, "textReplace on a value that is not a Text");
  if (nd->byte_len == 0)
    return s;
  if (!ev_spend_bytes(m, s->byte_len))
    return NULL;
  for (hit = text_search(m, s, nd, 0, &at); hit > 0; hit = text_search(m, s, nd, at + nd->byte_len, &at))
    count++;
  if (hit < 0)
    return NULL;
  if (count == 0)
    return s;
  if (rp->byte_len != 0 && count > (SIZE_MAX - s->byte_len) / rp->byte_len)
    return ev_oom(m);
  total = s->byte_len - count * nd->byte_len + count * rp->byte_len;
  if (!ev_spend_bytes(m, total))
    return NULL;
  p = ev_text_buf(m, total);
  if (p == NULL)
    return NULL;
  for (hit = text_search(m, s, nd, 0, &at); hit > 0; hit = text_search(m, s, nd, pos, &at)) {
    ev_bytes_copy(p + w, ev_bytes_at(s, pos), at - pos);
    w += at - pos;
    ev_bytes_copy(p + w, rp->bytes, rp->byte_len);
    w += rp->byte_len;
    pos = at + nd->byte_len;
  }
  if (hit < 0)
    return NULL;
  ev_bytes_copy(p + w, ev_bytes_at(s, pos), s->byte_len - pos);
  return val_text(m, p, total);
}

/* textSplit sep s: the parts of S between each SEP, so
   textJoin sep (textSplit sep s) is S. An empty SEP gives the code points
   of S (the empty list for an empty S). A not-empty SEP gives 1 part or
   more ([""] for an empty S). Each part shares the bytes of S. */
const Value *ops_text_split(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  const Value *sep = a[0];
  const Value *s = a[1];
  EvValBuf items;
  size_t pos = 0;
  size_t at = 0;
  int hit = 0;
  if (ev_text_blocked(m, OP_TEXT_SPLIT, a, n, &out))
    return out;
  if (sep->kind != VAL_TEXT || s->kind != VAL_TEXT)
    return ev_internal(m, "textSplit on a value that is not a Text");
  if (!ev_spend_bytes(m, s->byte_len))
    return NULL;
  ev_buf_init(&items);
  if (sep->byte_len == 0) {
    while (pos < s->byte_len) {
      size_t w = text_width(s->bytes, s->byte_len, pos);
      if (!ev_spend(m, 1) || !ev_buf_push(m, &items, val_text(m, s->bytes + pos, w)))
        return NULL;
      pos += w;
    }
    return ev_build_list(m, items.items, items.count, ev_constant(m, OP_NIL));
  }
  for (hit = text_search(m, s, sep, 0, &at); hit > 0; hit = text_search(m, s, sep, pos, &at)) {
    if (!ev_spend(m, 1) || !ev_buf_push(m, &items, val_text(m, ev_bytes_at(s, pos), at - pos)))
      return NULL;
    pos = at + sep->byte_len;
  }
  if (hit < 0 || !ev_buf_push(m, &items, val_text(m, ev_bytes_at(s, pos), s->byte_len - pos)))
    return NULL;
  return ev_build_list(m, items.items, items.count, ev_constant(m, OP_NIL));
}

/* textLines s: the lines of S. A line ends at \n; the \r of a \r\n end is
   not in the line. A last line with no \n is a line; an empty S has no
   line, and a \n at the end adds no empty line. */
const Value *ops_text_lines(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  const Value *s = a[0];
  EvValBuf items;
  size_t pos = 0;
  if (ev_text_blocked(m, OP_TEXT_LINES, a, n, &out))
    return out;
  if (s->kind != VAL_TEXT)
    return ev_internal(m, "textLines on a value that is not a Text");
  if (!ev_spend_bytes(m, s->byte_len))
    return NULL;
  ev_buf_init(&items);
  while (pos < s->byte_len) {
    size_t end = pos;
    size_t stop;
    while (end < s->byte_len && s->bytes[end] != '\n')
      end++;
    stop = end < s->byte_len && end > pos && s->bytes[end - 1u] == '\r' ? end - 1u : end;
    if (!ev_spend(m, 1) || !ev_buf_push(m, &items, val_text(m, s->bytes + pos, stop - pos)))
      return NULL;
    pos = end < s->byte_len ? end + 1u : end;
  }
  return ev_build_list(m, items.items, items.count, ev_constant(m, OP_NIL));
}

/* textJoin sep xs: the items of XS with SEP between them. */
const Value *ops_text_join(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  const Value *sep = a[0];
  EvSpine sp;
  unsigned char *p;
  size_t total = 0;
  size_t w = 0;
  uint32_t i;
  if (ev_blocked(m, sep, OP_TEXT_JOIN, 0, 0, a, n, &out) || !ev_list_closed(m, OP_TEXT_JOIN, a[1], a, n, &sp, &out))
    return out;
  if (sep->kind != VAL_TEXT)
    return ev_internal(m, "textJoin with a separator that is not a Text");
  for (i = 0; i < sp.count; i++) {
    const Value *item = sp.cells[i]->args[0];
    size_t add;
    if (ev_blocked(m, item, OP_TEXT_JOIN, 0, 0, a, n, &out))
      return out;
    if (item->kind != VAL_TEXT)
      return ev_internal(m, "textJoin with an item that is not a Text");
    add = i == 0 ? 0u : sep->byte_len;
    if (item->byte_len > SIZE_MAX - add || total > SIZE_MAX - (item->byte_len + add))
      return ev_oom(m);
    total += item->byte_len + add;
  }
  if (!ev_spend(m, sp.count) || !ev_spend_bytes(m, total))
    return NULL;
  p = ev_text_buf(m, total);
  if (p == NULL)
    return NULL;
  for (i = 0; i < sp.count; i++) {
    const Value *item = sp.cells[i]->args[0];
    if (i != 0) {
      ev_bytes_copy(p + w, sep->bytes, sep->byte_len);
      w += sep->byte_len;
    }
    ev_bytes_copy(p + w, item->bytes, item->byte_len);
    w += item->byte_len;
  }
  return val_text(m, p, total);
}

/* intToText x: the canonical decimal of X ("-" then digits for x < 0). */
const Value *ops_int_to_text(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  char *dec = NULL;
  size_t len = 0;
  if (ev_text_blocked(m, OP_INT_TO_TEXT, a, n, &out))
    return out;
  if (a[0]->kind != VAL_INT)
    return ev_internal(m, "intToText on a value that is not an Int");
  if (!ev_spend_square(m, a[0]->bigint.len))
    return NULL;
  if (!bigint_to_dec(m->arena, &a[0]->bigint, &dec, &len))
    return ev_oom(m);
  return val_text(m, (const unsigned char *)dec, len);
}

/* textToInt s: some of the Int for a strict decimal S (an optional "-",
   then 1 ASCII digit or more; no "+", no white space), else none (E-5). */
const Value *ops_text_to_int(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  const Value *s = a[0];
  BigInt bi;
  size_t i;
  size_t first;
  int no_mem = 0;
  if (ev_text_blocked(m, OP_TEXT_TO_INT, a, n, &out))
    return out;
  if (s->kind != VAL_TEXT)
    return ev_internal(m, "textToInt on a value that is not a Text");
  first = s->byte_len != 0 && s->bytes[0] == '-' ? 1u : 0u;
  if (s->byte_len == first)
    return ev_constant(m, OP_NONE);
  for (i = first; i < s->byte_len; i++)
    if (s->bytes[i] < '0' || s->bytes[i] > '9')
      return ev_constant(m, OP_NONE);
  if (!ev_spend_square(m, s->byte_len / 9u + 1u))
    return NULL;
  if (!bigint_parse_dec(m->arena, (const char *)s->bytes, s->byte_len, &bi, &no_mem))
    return no_mem ? ev_oom(m) : ev_constant(m, OP_NONE);
  return ev_some_val(m, val_int(m, bi));
}

/* Slice K4a0. The zero value of the word type V: a key with no value gives it. */
static const Value *kmap_zero(Machine *m, const Value *v) {
  if (val_is(v, OP_FLAG))
    return ev_flag(m, 0);
  return val_is(v, OP_NAT) ? val_nat(m, 0) : ev_internal(m, "a map value type that is not Nat or Flag");
}

static int kmap_is_zero(const Value *v) {
  return (v->kind == VAL_NAT && v->nat == 0u) || val_is(v, OP_FLAG_NO);
}

/* -1, 0 or 1. A key is a Nat. */
static int kmap_cmp(const Value *a, const Value *b) {
  return a->nat < b->nat ? -1 : a->nat > b->nat ? 1 : 0;
}

/* mapGet V m k: the value at K, or the zero value of V. */
const Value *ops_kmap_get(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  uint32_t i;
  if (ev_blocked(m, a[1], OP_KMAP_GET, 0, 0, a, n, &out) || ev_blocked(m, a[2], OP_KMAP_GET, 0, 0, a, n, &out))
    return out;
  if (!val_is(a[1], OP_KMAP_OF))
    return ev_internal(m, "a mapGet of a value that is not a map");
  for (i = 0; i + 1u < a[1]->argc; i += 2u) {
    if (kmap_cmp(a[1]->args[i], a[2]) == 0)
      return a[1]->args[i + 1u];
  }
  return kmap_zero(m, a[0]);
}

/* mapSet V m k v: the map with V at K. The keys stay in order and a zero
   value removes the key, so the form is canonical and conversion is
   structural. */
const Value *ops_kmap_set(Machine *m, const Value *const *a, uint32_t n) {
  const Value *map = a[1];
  const Value **items;
  const Value *out;
  uint32_t count = 0;
  uint32_t i;
  int placed;
  if (ev_blocked(m, map, OP_KMAP_SET, 0, 0, a, n, &out) || ev_blocked(m, a[2], OP_KMAP_SET, 0, 0, a, n, &out) || ev_blocked(m, a[3], OP_KMAP_SET, 0, 0, a, n, &out))
    return out;
  if (!val_is(map, OP_KMAP_OF))
    return ev_internal(m, "a mapSet of a value that is not a map");
  items = arena_alloc(m->arena, ((size_t)map->argc + 2u) * sizeof *items);
  if (items == NULL)
    return ev_oom(m);
  placed = kmap_is_zero(a[3]);
  for (i = 0; i + 1u < map->argc; i += 2u) {
    int order = kmap_cmp(map->args[i], a[2]);
    if (order > 0 && !placed) {
      items[count++] = a[2];
      items[count++] = a[3];
      placed = 1;
    }
    if (order != 0) {
      items[count++] = map->args[i];
      items[count++] = map->args[i + 1u];
    }
  }
  if (!placed) {
    items[count++] = a[2];
    items[count++] = a[3];
  }
  return val_op(m, VAL_OP, OP_KMAP_OF, 0, 0, items, count);
}

/* Total order on guest Map keys (S4 B2, Q-S4-4 (a)): Nat by u64, Int by
   bigint_cmp, Text and Bytes by unsigned bytes then length. */
int ev_gmap_cmp(const Value *a, const Value *b, int *out) {
  if (a->kind != b->kind)
    return 0;
  if (a->kind == VAL_NAT) {
    *out = a->nat < b->nat ? -1 : a->nat > b->nat ? 1 : 0;
    return 1;
  }
  if (a->kind == VAL_INT) {
    *out = bigint_cmp(&a->bigint, &b->bigint);
    return 1;
  }
  if (a->kind == VAL_TEXT || a->kind == VAL_BYTES) {
    size_t min_len = a->byte_len < b->byte_len ? a->byte_len : b->byte_len;
    int cmp = min_len == 0u ? 0 : memcmp(a->bytes, b->bytes, min_len);
    if (cmp != 0)
      *out = cmp < 0 ? -1 : 1;
    else
      *out = a->byte_len < b->byte_len ? -1 : a->byte_len > b->byte_len ? 1 : 0;
    return 1;
  }
  return 0;
}

/* Binary search for KEY in a sorted OP_GMAP_OF pair array. */
int ev_gmap_find(const Value *map, const Value *key, uint32_t *pos, int *found) {
  uint32_t lo = 0;
  uint32_t hi = map->argc / 2u;
  *found = 0;
  while (lo < hi) {
    uint32_t mid = lo + (hi - lo) / 2u;
    int ord = 0;
    if (!ev_gmap_cmp(map->args[mid * 2u], key, &ord))
      return 0;
    if (ord == 0) {
      *pos = mid;
      *found = 1;
      return 1;
    }
    if (ord < 0)
      lo = mid + 1u;
    else
      hi = mid;
  }
  *pos = lo;
  return 1;
}

/* mapInsert m k v: inserts or replaces K with V, keeping sorted order. */
const Value *ops_map_insert(Machine *m, const Value *const *a, uint32_t n) {
  const Value *map = a[0];
  const Value *out;
  const Value **items;
  uint32_t pos = 0;
  uint32_t new_argc;
  int found = 0;
  if (ev_blocked(m, map, OP_MAP_INSERT, 0, 0, a, n, &out) || ev_blocked(m, a[1], OP_MAP_INSERT, 0, 0, a, n, &out))
    return out;
  if (!val_is(map, OP_GMAP_OF) || map->argc % 2u != 0u)
    return ev_internal(m, "a mapInsert of a value that is not a map");
  if (!ev_spend(m, 1))
    return NULL;
  if (!ev_gmap_find(map, a[1], &pos, &found))
    return ev_internal(m, "a mapInsert with an invalid key");
  new_argc = found ? map->argc : map->argc + 2u;
  items = arena_alloc(m->arena, (size_t)new_argc * sizeof *items);
  if (items == NULL)
    return ev_oom(m);
  if (found) {
    memcpy(items, map->args, (size_t)map->argc * sizeof *items);
    items[pos * 2u] = a[1];
    items[pos * 2u + 1u] = a[2];
  } else {
    uint32_t before = pos * 2u;
    uint32_t after = map->argc - before;
    if (before > 0u)
      memcpy(items, map->args, (size_t)before * sizeof *items);
    items[before] = a[1];
    items[before + 1u] = a[2];
    if (after > 0u)
      memcpy(items + before + 2u, map->args + before, (size_t)after * sizeof *items);
  }
  return val_op(m, VAL_OP, OP_GMAP_OF, 0, 0, items, new_argc);
}

/* mapDelete m k: removes K if present; absent key is a no-op. */
const Value *ops_map_delete(Machine *m, const Value *const *a, uint32_t n) {
  const Value *map = a[0];
  const Value *out;
  const Value **items;
  uint32_t pos = 0;
  uint32_t new_argc;
  uint32_t before;
  uint32_t after;
  int found = 0;
  if (ev_blocked(m, map, OP_MAP_DELETE, 0, 0, a, n, &out) || ev_blocked(m, a[1], OP_MAP_DELETE, 0, 0, a, n, &out))
    return out;
  if (!val_is(map, OP_GMAP_OF) || map->argc % 2u != 0u)
    return ev_internal(m, "a mapDelete of a value that is not a map");
  if (!ev_spend(m, 1))
    return NULL;
  if (!ev_gmap_find(map, a[1], &pos, &found))
    return ev_internal(m, "a mapDelete with an invalid key");
  if (!found)
    return map;
  new_argc = map->argc - 2u;
  if (new_argc == 0u)
    return val_op(m, VAL_OP, OP_GMAP_OF, 0, 0, NULL, 0u);
  items = arena_alloc(m->arena, (size_t)new_argc * sizeof *items);
  if (items == NULL)
    return ev_oom(m);
  before = pos * 2u;
  after = new_argc - before;
  if (before > 0u)
    memcpy(items, map->args, (size_t)before * sizeof *items);
  if (after > 0u)
    memcpy(items + before, map->args + before + 2u, (size_t)after * sizeof *items);
  return val_op(m, VAL_OP, OP_GMAP_OF, 0, 0, items, new_argc);
}

/* mapLookup m k: some v if found, else none (E-4). */
const Value *ops_map_lookup(Machine *m, const Value *const *a, uint32_t n) {
  const Value *map = a[0];
  const Value *out;
  uint32_t pos = 0;
  int found = 0;
  if (ev_blocked(m, map, OP_MAP_LOOKUP, 0, 0, a, n, &out) || ev_blocked(m, a[1], OP_MAP_LOOKUP, 0, 0, a, n, &out))
    return out;
  if (!val_is(map, OP_GMAP_OF) || map->argc % 2u != 0u)
    return ev_internal(m, "a mapLookup of a value that is not a map");
  if (!ev_spend(m, 1))
    return NULL;
  if (!ev_gmap_find(map, a[1], &pos, &found))
    return ev_internal(m, "a mapLookup with an invalid key");
  return found ? ev_make(m, VAL_OP, OP_SOME, 0, 1, map->args[pos * 2u + 1u], NULL, NULL) : ev_constant(m, OP_NONE);
}

/* mapFold f z m: right fold over ascending keys, f k0 v0 (f k1 v1 (... z)),
   matching fold on List so cons k acc yields ascending keys in O(n). */
const Value *ops_map_fold(Machine *m, const Value *const *a, uint32_t n) {
  const Value *map = a[2];
  const Value *out;
  const Value *acc;
  FoldGc gc;
  uint32_t i;
  if (ev_blocked(m, map, OP_MAP_FOLD, 0, 0, a, n, &out))
    return out;
  if (!val_is(map, OP_GMAP_OF) || map->argc % 2u != 0u)
    return ev_internal(m, "a mapFold of a value that is not a map");
  acc = a[1];
  ev_fold_begin(m, &gc);
  for (i = map->argc; i >= 2u && acc != NULL; i -= 2u) {
    const Value *step;
    if (!ev_spend(m, 1))
      return NULL;
    step = apply_value(m, a[0], map->args[i - 2u]);
    if (step == NULL)
      return NULL;
    step = apply_value(m, step, map->args[i - 1u]);
    if (step == NULL)
      return NULL;
    acc = apply_value(m, step, acc);
    if (acc != NULL)
      acc = ev_fold_step(m, &gc, acc);
  }
  return acc;
}

/* mapSize m: number of entries as Nat. */
const Value *ops_map_size(Machine *m, const Value *const *a, uint32_t n) {
  const Value *map = a[0];
  const Value *out;
  if (ev_blocked(m, map, OP_MAP_SIZE, 0, 0, a, n, &out))
    return out;
  if (!val_is(map, OP_GMAP_OF) || map->argc % 2u != 0u)
    return ev_internal(m, "a mapSize of a value that is not a map");
  return val_nat(m, map->argc / 2u);
}
