/* Standalone pattern compiler core and Pike VM matcher on byte slices
   (S6 U4, abi-plan.md section 2.2). */
#include "front/pattern_core.h"
#include "front/base.h"

#include <limits.h>
#include <string.h>

#define DFS_EMIT_REP0 0x80000000u

typedef struct {
  uint32_t pc;
  size_t start;
  uint64_t rep_lo;
  uint64_t rep_hi;
  uint64_t base_sum;
  const PatTrace *tr;
} PatThread;

typedef struct {
  PatThread *items;
  uint32_t len;
  uint32_t cap;
} ThreadBuf;

static int pc_oom(const PatCoreHooks *h) {
  if (h != NULL && h->oom != NULL)
    h->oom(h->ctx);
  return 0;
}

static int pc_internal(const PatCoreHooks *h, const char *what) {
  if (h != NULL && h->internal != NULL)
    h->internal(h->ctx, what);
  return 0;
}

static int pc_spend(const PatCoreHooks *h, uint64_t steps) {
  if (h == NULL || h->spend == NULL)
    return 1;
  return h->spend(h->ctx, steps);
}

static int pc_spend_bytes(const PatCoreHooks *h, uint64_t len) {
  return pc_spend(h, (len >> 4) + 1u);
}

static int pc_fuel_exceeds(const PatCoreHooks *h, uint64_t need) {
  return h != NULL && h->fuel != NULL && need > h->fuel(h->ctx);
}

static void *pc_alloc_array(const PatCoreHooks *h, size_t count, size_t elem_size) {
  void *p;
  if (elem_size != 0u && count > SIZE_MAX / elem_size) {
    pc_oom(h);
    return NULL;
  }
  p = h->alloc(h->ctx, count == 0u ? 1u : count * elem_size);
  if (p == NULL)
    pc_oom(h);
  return p;
}

static int is_ascii_word(uint32_t cp) {
  return (cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z') || (cp >= '0' && cp <= '9') || cp == '_';
}

static int is_ascii_letter(uint32_t cp) {
  return (cp >= 65u && cp <= 90u) || (cp >= 97u && cp <= 122u);
}

/* ---- PatCharset ---- */

void pat_core_charset_zero(PatCharset *cs) {
  cs->ascii[0] = 0u;
  cs->ascii[1] = 0u;
  cs->ranges = NULL;
  cs->range_count = 0u;
  cs->non_ascii_invert = 0;
}

void pat_core_charset_fold_ascii(PatCharset *cs) {
  uint64_t upper_mask = ((UINT64_C(1) << 26) - UINT64_C(1)) << 1;
  uint64_t lower_mask = ((UINT64_C(1) << 26) - UINT64_C(1)) << 33;
  uint64_t hi = cs->ascii[1];
  uint64_t u = hi & upper_mask;
  uint64_t l = hi & lower_mask;
  cs->ascii[1] = hi | (u << 32) | (l >> 32);
}

void pat_core_charset_set_ascii(PatCharset *cs, uint32_t cp) {
  if (cp < 64u)
    cs->ascii[0] |= ((uint64_t)1u << cp);
  else if (cp < 128u)
    cs->ascii[1] |= ((uint64_t)1u << (cp - 64u));
}

void pat_core_charset_set_ascii_range(PatCharset *cs, uint32_t lo, uint32_t hi) {
  uint32_t c;
  if (lo > hi)
    return;
  if (hi >= 128u)
    hi = 127u;
  for (c = lo; c <= hi; c++)
    pat_core_charset_set_ascii(cs, c);
}

int pat_core_charset_has(const PatCharset *cs, uint32_t cp) {
  uint32_t lo = 0u;
  uint32_t hi = cs->range_count;
  int hit = 0;
  if (cp < 64u)
    return (int)((cs->ascii[0] >> cp) & 1u);
  if (cp < 128u)
    return (int)((cs->ascii[1] >> (cp - 64u)) & 1u);
  while (lo < hi) {
    uint32_t mid = lo + (hi - lo) / 2u;
    if (cp < cs->ranges[mid].lo)
      hi = mid;
    else if (cp > cs->ranges[mid].hi)
      lo = mid + 1u;
    else {
      hit = 1;
      break;
    }
  }
  return cs->non_ascii_invert ? !hit : hit;
}

void pat_core_charset_not(const PatCharset *in, PatCharset *out) {
  out->ascii[0] = ~in->ascii[0];
  out->ascii[1] = ~in->ascii[1];
  out->ranges = in->ranges;
  out->range_count = in->range_count;
  out->non_ascii_invert = !in->non_ascii_invert;
}

static void range_sift_down(PatRange *a, uint32_t start, uint32_t end) {
  uint32_t root = start;
  while (root * 2u + 1u <= end) {
    uint32_t child = root * 2u + 1u;
    uint32_t swap_idx = root;
    if (a[swap_idx].lo < a[child].lo || (a[swap_idx].lo == a[child].lo && a[swap_idx].hi < a[child].hi))
      swap_idx = child;
    if (child + 1u <= end && (a[swap_idx].lo < a[child + 1u].lo || (a[swap_idx].lo == a[child + 1u].lo && a[swap_idx].hi < a[child + 1u].hi)))
      swap_idx = child + 1u;
    if (swap_idx == root)
      return;
    {
      PatRange tmp = a[root];
      a[root] = a[swap_idx];
      a[swap_idx] = tmp;
    }
    root = swap_idx;
  }
}

static void sort_ranges(PatRange *a, uint32_t n) {
  uint32_t start;
  uint32_t end;
  if (n < 2u)
    return;
  start = n / 2u;
  while (start > 0u) {
    start--;
    range_sift_down(a, start, n - 1u);
  }
  end = n - 1u;
  while (end > 0u) {
    PatRange tmp = a[end];
    a[end] = a[0];
    a[0] = tmp;
    end--;
    range_sift_down(a, 0u, end);
  }
}

static uint32_t coalesce_ranges(PatRange *a, uint32_t n) {
  uint32_t out = 0u;
  uint32_t i;
  if (n == 0u)
    return 0u;
  sort_ranges(a, n);
  for (i = 0u; i < n; i++) {
    if (out > 0u && a[i].lo <= a[out - 1u].hi + 1u) {
      if (a[i].hi > a[out - 1u].hi)
        a[out - 1u].hi = a[i].hi;
    } else {
      a[out++] = a[i];
    }
  }
  return out;
}

/* Converts non-ASCII membership of CS into positive disjoint sorted ranges in
   [0x80, 0x10FFFF]. */
static int charset_pos_ranges(const PatCoreHooks *m, const PatCharset *cs, const PatRange **out_ranges, uint32_t *out_count) {
  PatRange *buf;
  uint32_t cur = 0x80u;
  uint32_t count = 0u;
  uint32_t i;
  if (!cs->non_ascii_invert) {
    *out_ranges = cs->ranges;
    *out_count = cs->range_count;
    return 1;
  }
  buf = pc_alloc_array(m, (size_t)cs->range_count + 1u, sizeof *buf);
  if (buf == NULL)
    return 0;
  for (i = 0u; i < cs->range_count; i++) {
    if (cur < cs->ranges[i].lo) {
      buf[count].lo = cur;
      buf[count].hi = cs->ranges[i].lo - 1u;
      count++;
    }
    if (cs->ranges[i].hi >= 0x10FFFFu) {
      cur = 0x110000u;
      break;
    }
    cur = cs->ranges[i].hi + 1u;
  }
  if (cur <= 0x10FFFFu) {
    buf[count].lo = cur;
    buf[count].hi = 0x10FFFFu;
    count++;
  }
  *out_ranges = buf;
  *out_count = count;
  return 1;
}

int pat_core_charset_or(const PatCoreHooks *m, const PatCharset *a, const PatCharset *b, PatCharset *out) {
  const PatRange *ra = NULL;
  const PatRange *rb = NULL;
  uint32_t ca = 0u;
  uint32_t cb = 0u;
  PatRange *merged;
  uint32_t total;
  uint32_t i;
  out->ascii[0] = a->ascii[0] | b->ascii[0];
  out->ascii[1] = a->ascii[1] | b->ascii[1];
  if (a->range_count == 0u && b->range_count == 0u) {
    out->ranges = NULL;
    out->range_count = 0u;
    out->non_ascii_invert = a->non_ascii_invert || b->non_ascii_invert;
    return 1;
  }
  if (!charset_pos_ranges(m, a, &ra, &ca) || !charset_pos_ranges(m, b, &rb, &cb))
    return 0;
  if (ca > UINT32_MAX - cb)
    return pc_oom(m);
  total = ca + cb;
  if (total == 0u) {
    out->ranges = NULL;
    out->range_count = 0u;
    out->non_ascii_invert = 0;
    return 1;
  }
  merged = pc_alloc_array(m, total, sizeof *merged);
  if (merged == NULL)
    return 0;
  for (i = 0u; i < ca; i++)
    merged[i] = ra[i];
  for (i = 0u; i < cb; i++)
    merged[ca + i] = rb[i];
  total = coalesce_ranges(merged, total);
  if (total == 1u && merged[0].lo == 0x80u && merged[0].hi == 0x10FFFFu) {
    out->ranges = NULL;
    out->range_count = 0u;
    out->non_ascii_invert = 1;
  } else {
    out->ranges = merged;
    out->range_count = total;
    out->non_ascii_invert = 0;
  }
  return 1;
}

int pat_core_charset_from_one_of(const PatCoreHooks *m, const unsigned char *bytes, size_t byte_len, PatCharset *out) {
  size_t pos = 0u;
  uint32_t non_ascii = 0u;
  PatRange *ranges = NULL;
  uint32_t ri = 0u;
  pat_core_charset_zero(out);
  if (!pc_spend_bytes(m, byte_len))
    return 0;
  while (pos < byte_len) {
    uint32_t cp = 0u;
    size_t w = utf8_step(bytes, byte_len, pos, &cp);
    if (w == 0u)
      return pc_internal(m, "invalid UTF-8 in a oneOf Text");
    if (cp < 128u)
      pat_core_charset_set_ascii(out, cp);
    else
      non_ascii++;
    pos += w;
  }
  if (non_ascii == 0u)
    return 1;
  ranges = pc_alloc_array(m, non_ascii, sizeof *ranges);
  if (ranges == NULL)
    return 0;
  pos = 0u;
  while (pos < byte_len) {
    uint32_t cp = 0u;
    size_t w = utf8_step(bytes, byte_len, pos, &cp);
    if (cp >= 128u) {
      ranges[ri].lo = cp;
      ranges[ri].hi = cp;
      ri++;
    }
    pos += w;
  }
  out->ranges = ranges;
  out->range_count = coalesce_ranges(ranges, ri);
  return 1;
}

int pat_core_charset_from_in_range(const PatCoreHooks *m, const unsigned char *a_bytes, size_t a_len, const unsigned char *b_bytes, size_t b_len, PatCharset *out) {
  uint32_t lo = 0u;
  uint32_t hi = 0u;
  size_t wa = a_len == 0u ? 0u : utf8_step(a_bytes, a_len, 0u, &lo);
  size_t wb = b_len == 0u ? 0u : utf8_step(b_bytes, b_len, 0u, &hi);
  pat_core_charset_zero(out);
  if (wa == 0u || wa != a_len || wb == 0u || wb != b_len)
    return pc_internal(m, "an inRange bound that is not 1 code point");
  if (lo > hi)
    return 1;
  if (lo < 128u)
    pat_core_charset_set_ascii_range(out, lo, hi);
  if (hi >= 128u) {
    PatRange *r = pc_alloc_array(m, 1u, sizeof *r);
    if (r == NULL)
      return 0;
    r[0].lo = lo > 128u ? lo : 128u;
    r[0].hi = hi;
    out->ranges = r;
    out->range_count = 1u;
  }
  return 1;
}

void pat_core_charset_any(PatCharset *out) {
  out->ascii[0] = ~(uint64_t)0u;
  out->ascii[1] = ~(uint64_t)0u;
  out->ranges = NULL;
  out->range_count = 0u;
  out->non_ascii_invert = 1;
}

void pat_core_charset_builtin(PatBuiltinClass op, PatCharset *out) {
  pat_core_charset_zero(out);
  if (op == PAT_CLS_ANY_CHAR) {
    pat_core_charset_any(out);
  } else if (op == PAT_CLS_NOT_NEWLINE) {
    pat_core_charset_any(out);
    out->ascii[0] &= ~((uint64_t)1u << '\n');
  } else if (op == PAT_CLS_DIGIT) {
    pat_core_charset_set_ascii_range(out, '0', '9');
  } else if (op == PAT_CLS_LETTER) {
    pat_core_charset_set_ascii_range(out, 'A', 'Z');
    pat_core_charset_set_ascii_range(out, 'a', 'z');
  } else if (op == PAT_CLS_WHITESPACE) {
    pat_core_charset_set_ascii(out, ' ');
    pat_core_charset_set_ascii(out, '\t');
    pat_core_charset_set_ascii(out, '\n');
    pat_core_charset_set_ascii(out, '\v');
    pat_core_charset_set_ascii(out, '\f');
    pat_core_charset_set_ascii(out, '\r');
  } else if (op == PAT_CLS_WORD_CHAR) {
    pat_core_charset_set_ascii_range(out, 'A', 'Z');
    pat_core_charset_set_ascii_range(out, 'a', 'z');
    pat_core_charset_set_ascii_range(out, '0', '9');
    pat_core_charset_set_ascii(out, '_');
  }
}

void pat_core_inst_buf_init(PatInstBuf *buf) {
  buf->items = NULL;
  buf->len = 0u;
  buf->cap = 0u;
}

int pat_core_inst_emit(const PatCoreHooks *m, PatInstBuf *buf, PatInst inst, uint32_t *out_pc) {
  if (!pc_spend(m, 1u))
    return 0;
  if (buf->len >= buf->cap) {
    uint32_t cap = buf->cap == 0u ? 16u : buf->cap * 2u;
    PatInst *grown;
    if (cap < buf->cap || cap > (UINT32_MAX / 4u))
      return pc_oom(m);
    grown = pc_alloc_array(m, cap, sizeof *grown);
    if (grown == NULL)
      return 0;
    if (buf->len > 0u)
      memcpy(grown, buf->items, (size_t)buf->len * sizeof *grown);
    buf->items = grown;
    buf->cap = cap;
  }
  if (out_pc != NULL)
    *out_pc = buf->len;
  buf->items[buf->len++] = inst;
  return 1;
}

/* Appends all instructions of SRC into DST, relocating JMP and SPLIT targets. */
int pat_core_inst_append_reloc(const PatCoreHooks *m, PatInstBuf *dst, const PatInstBuf *src) {
  uint32_t base = dst->len;
  uint32_t i;
  for (i = 0u; i < src->len; i++) {
    PatInst ins = src->items[i];
    if (ins.op == PAT_INST_JMP) {
      ins.out1 += base;
    } else if (ins.op == PAT_INST_SPLIT) {
      ins.out1 += base;
      ins.out2 += base;
    }
    if (!pat_core_inst_emit(m, dst, ins, NULL))
      return 0;
  }
  return 1;
}

int pat_core_builder_add_charset(PatCoreBuilder *b, const PatCharset *cs, uint32_t *out_id) {
  if (b->cs_len >= b->cs_cap) {
    uint32_t cap = b->cs_cap == 0u ? 8u : b->cs_cap * 2u;
    PatCharset *grown;
    if (cap < b->cs_cap)
      return pc_oom(&b->hooks);
    grown = pc_alloc_array(&b->hooks, cap, sizeof *grown);
    if (grown == NULL)
      return 0;
    if (b->cs_len > 0u)
      memcpy(grown, b->charsets, (size_t)b->cs_len * sizeof *grown);
    b->charsets = grown;
    b->cs_cap = cap;
  }
  *out_id = b->cs_len;
  b->charsets[b->cs_len++] = *cs;
  return 1;
}

int pat_core_builder_add_look(PatCoreBuilder *b, PatLook lk, uint32_t *out_id) {
  if (b->look_len >= b->look_cap) {
    uint32_t cap = b->look_cap == 0u ? 4u : b->look_cap * 2u;
    PatLook *grown;
    if (cap < b->look_cap)
      return pc_oom(&b->hooks);
    grown = pc_alloc_array(&b->hooks, cap, sizeof *grown);
    if (grown == NULL)
      return 0;
    if (b->look_len > 0u)
      memcpy(grown, b->looks, (size_t)b->look_len * sizeof *grown);
    b->looks = grown;
    b->look_cap = cap;
  }
  *out_id = b->look_len;
  b->looks[b->look_len++] = lk;
  return 1;
}

int pat_core_emit_charset(PatCoreBuilder *b, PatInstBuf *dst, const PatCharset *cs) {
  uint32_t id = 0u;
  PatInst ins;
  if (!pat_core_builder_add_charset(b, cs, &id))
    return 0;
  ins.op = PAT_INST_CHARSET;
  ins.out1 = 0u;
  ins.out2 = 0u;
  ins.arg = id;
  return pat_core_inst_emit(&b->hooks, dst, ins, NULL);
}

int pat_core_emit_test(PatCoreBuilder *b, PatInstBuf *dst, PatTestKind kind, uint32_t look_id) {
  PatInst ins;
  ins.op = PAT_INST_TEST;
  ins.out1 = 0u;
  ins.out2 = (uint32_t)kind;
  ins.arg = look_id;
  return pat_core_inst_emit(&b->hooks, dst, ins, NULL);
}

int pat_core_emit_zero_or_more(PatCoreBuilder *b, PatInstBuf *dst, const PatInstBuf *sub, int fewest) {
  uint32_t l_loop = 0u;
  uint32_t l_body;
  uint32_t l_exit;
  PatInst ins;
  ins.op = PAT_INST_SPLIT;
  ins.out1 = 0u;
  ins.out2 = 0u;
  ins.arg = 0u;
  if (!pat_core_inst_emit(&b->hooks, dst, ins, &l_loop))
    return 0;
  l_body = dst->len;
  if (!pat_core_inst_append_reloc(&b->hooks, dst, sub))
    return 0;
  ins.op = PAT_INST_JMP;
  ins.out1 = l_loop;
  ins.out2 = 0u;
  ins.arg = 0u;
  if (!pat_core_inst_emit(&b->hooks, dst, ins, NULL))
    return 0;
  l_exit = dst->len;
  if (fewest) {
    dst->items[l_loop].out1 = l_exit;
    dst->items[l_loop].out2 = l_body;
  } else {
    dst->items[l_loop].out1 = l_body;
    dst->items[l_loop].out2 = l_exit;
  }
  return 1;
}

int pat_core_builder_add_rep(PatCoreBuilder *b, PatRep rep, uint32_t *out_id) {
  if (b->rep_len >= b->rep_cap) {
    uint32_t cap = b->rep_cap == 0u ? 8u : b->rep_cap * 2u;
    PatRep *grown;
    if (cap < b->rep_cap)
      return pc_oom(&b->hooks);
    grown = pc_alloc_array(&b->hooks, cap, sizeof *grown);
    if (grown == NULL)
      return 0;
    if (b->rep_len > 0u)
      memcpy(grown, b->reps, (size_t)b->rep_len * sizeof *grown);
    b->reps = grown;
    b->rep_cap = cap;
  }
  *out_id = b->rep_len;
  b->reps[b->rep_len++] = rep;
  return 1;
}

int pat_core_emit_literal_cp(PatCoreBuilder *b, PatInstBuf *dst, uint32_t cp) {
  if (b->fold > 0 && is_ascii_letter(cp)) {
    PatCharset cs;
    pat_core_charset_zero(&cs);
    pat_core_charset_set_ascii(&cs, cp);
    pat_core_charset_fold_ascii(&cs);
    return pat_core_emit_charset(b, dst, &cs);
  }
  {
    PatInst ins;
    ins.op = PAT_INST_CHAR;
    ins.out1 = 0u;
    ins.out2 = 0u;
    ins.arg = cp;
    return pat_core_inst_emit(&b->hooks, dst, ins, NULL);
  }
}

int pat_core_emit_literal_bytes(PatCoreBuilder *b, PatInstBuf *dst, const unsigned char *bytes, size_t byte_len, int rev) {
  size_t pos = 0u;
  uint32_t count = 0u;
  uint32_t *cps = NULL;
  uint32_t i;
  if (byte_len == 0u)
    return 1;
  if (!pc_spend_bytes(&b->hooks, byte_len))
    return 0;
  if (!rev) {
    while (pos < byte_len) {
      uint32_t cp = 0u;
      size_t w = utf8_step(bytes, byte_len, pos, &cp);
      if (w == 0u)
        return pc_internal(&b->hooks, "invalid UTF-8 in a literal Text");
      if (!pat_core_emit_literal_cp(b, dst, cp))
        return 0;
      pos += w;
    }
    return 1;
  }
  while (pos < byte_len) {
    uint32_t cp = 0u;
    size_t w = utf8_step(bytes, byte_len, pos, &cp);
    if (w == 0u)
      return pc_internal(&b->hooks, "invalid UTF-8 in a literal Text");
    count++;
    pos += w;
  }
  cps = pc_alloc_array(&b->hooks, count, sizeof *cps);
  if (cps == NULL)
    return 0;
  pos = 0u;
  i = 0u;
  while (pos < byte_len) {
    uint32_t cp = 0u;
    size_t w = utf8_step(bytes, byte_len, pos, &cp);
    cps[i++] = cp;
    pos += w;
  }
  for (i = count; i > 0u; i--) {
    if (!pat_core_emit_literal_cp(b, dst, cps[i - 1u]))
      return 0;
  }
  return 1;
}


void pat_core_builder_init(PatCoreBuilder *b, const PatCoreHooks *h) {
  memset(b, 0, sizeof *b);
  b->hooks = *h;
  pat_core_inst_buf_init(&b->look_insts);
}

int pat_core_finish_look(PatCoreBuilder *b, PatInstBuf *sub, int is_ahead, uint32_t *out_id) {
  PatInst match_ins;
  PatLook lk;
  match_ins.op = PAT_INST_MATCH;
  match_ins.out1 = 0u;
  match_ins.out2 = 0u;
  match_ins.arg = 0u;
  if (!pat_core_inst_emit(&b->hooks, sub, match_ins, NULL))
    return 0;
  lk.is_ahead = is_ahead;
  lk.start_pc = b->look_insts.len;
  if (!pat_core_inst_append_reloc(&b->hooks, &b->look_insts, sub))
    return 0;
  lk.end_pc = b->look_insts.len;
  return pat_core_builder_add_look(b, lk, out_id);
}

int pat_core_emit_repeat_cs(PatCoreBuilder *b, PatInstBuf *dst, const PatCharset *cs, uint64_t lo, uint64_t hi, int unbounded, int fewest) {
  uint32_t cs_id = 0u;
  uint32_t rep_id = 0u;
  PatRep rep;
  PatInst ins;
  if (!pat_core_builder_add_charset(b, cs, &cs_id))
    return 0;
  rep.cs_id = cs_id;
  rep.lo = lo;
  rep.hi = hi;
  rep.unbounded = unbounded;
  rep.fewest = fewest;
  if (!pat_core_builder_add_rep(b, rep, &rep_id))
    return 0;
  ins.op = PAT_INST_REP_CS;
  ins.out1 = 0u;
  ins.out2 = 0u;
  ins.arg = rep_id;
  return pat_core_inst_emit(&b->hooks, dst, ins, NULL);
}

int pat_core_emit_repeat_sub(PatCoreBuilder *b, PatInstBuf *dst, const PatInstBuf *sub, uint64_t lo, uint64_t hi, int unbounded, int fewest) {
  uint64_t i;
  uint64_t extra;
  uint32_t *splits;
  uint32_t l_end;
  if (sub->len == 0u)
    return 1;
  if (lo > 0u) {
    if (pc_fuel_exceeds(&b->hooks, lo))
      return pc_spend(&b->hooks, lo);
    for (i = 0u; i < lo; i++) {
      if (!pat_core_inst_append_reloc(&b->hooks, dst, sub))
        return 0;
    }
  }
  if (unbounded)
    return pat_core_emit_zero_or_more(b, dst, sub, fewest);
  extra = hi - lo;
  if (extra == 0u)
    return 1;
  if (pc_fuel_exceeds(&b->hooks, extra))
    return pc_spend(&b->hooks, extra);
  splits = pc_alloc_array(&b->hooks, (size_t)extra, sizeof *splits);
  if (splits == NULL)
    return 0;
  for (i = 0u; i < extra; i++) {
    uint32_t sp = 0u;
    uint32_t body_pc;
    PatInst ins;
    ins.op = PAT_INST_SPLIT;
    ins.out1 = 0u;
    ins.out2 = 0u;
    ins.arg = 0u;
    if (!pat_core_inst_emit(&b->hooks, dst, ins, &sp))
      return 0;
    splits[i] = sp;
    body_pc = dst->len;
    if (!pat_core_inst_append_reloc(&b->hooks, dst, sub))
      return 0;
    if (fewest)
      dst->items[sp].out2 = body_pc;
    else
      dst->items[sp].out1 = body_pc;
  }
  l_end = dst->len;
  for (i = 0u; i < extra; i++) {
    if (fewest)
      dst->items[splits[i]].out1 = l_end;
    else
      dst->items[splits[i]].out2 = l_end;
  }
  return 1;
}

const PatProg *pat_core_finish_prog(PatCoreBuilder *b, PatInstBuf *main_buf) {
  PatInst match_ins;
  PatProg *prog;
  uint32_t main_start;
  match_ins.op = PAT_INST_MATCH;
  match_ins.out1 = 0u;
  match_ins.out2 = 0u;
  match_ins.arg = 0u;
  if (!pat_core_inst_emit(&b->hooks, main_buf, match_ins, NULL))
    return NULL;
  main_start = b->look_insts.len;
  if (!pat_core_inst_append_reloc(&b->hooks, &b->look_insts, main_buf))
    return NULL;
  prog = pc_alloc_array(&b->hooks, 1u, sizeof *prog);
  if (prog == NULL)
    return NULL;
  prog->insts = b->look_insts.items;
  prog->inst_count = b->look_insts.len;
  prog->main_start = main_start;
  prog->charsets = b->charsets;
  prog->charset_count = b->cs_len;
  prog->reps = b->reps;
  prog->rep_count = b->rep_len;
  prog->looks = b->looks;
  prog->look_count = b->look_len;
  return prog;
}

static uint32_t next_gen(PatCoreCtx *ctx) {
  if (ctx->gen == UINT32_MAX) {
    memset(ctx->seen, 0, (size_t)ctx->prog->inst_count * sizeof *ctx->seen);
    ctx->gen = 1u;
  } else {
    ctx->gen++;
  }
  return ctx->gen;
}

static int pat_eval_test(const PatCoreCtx *ctx, PatInst ins, size_t pos) {
  PatTestKind kind = (PatTestKind)ins.out2;
  switch (kind) {
  case PAT_TEST_TEXT_START:
    return pos == 0u;
  case PAT_TEST_TEXT_END:
    return pos == ctx->cp_len;
  case PAT_TEST_LINE_START:
    return pos == 0u || ctx->cps[pos - 1u] == '\n';
  case PAT_TEST_LINE_END:
    return pos == ctx->cp_len || ctx->cps[pos] == '\n';
  case PAT_TEST_WORD_BOUNDARY: {
    int left = pos > 0u && is_ascii_word(ctx->cps[pos - 1u]);
    int right = pos < ctx->cp_len && is_ascii_word(ctx->cps[pos]);
    return left != right;
  }
  case PAT_TEST_NOT_WORD_BOUNDARY: {
    int left = pos > 0u && is_ascii_word(ctx->cps[pos - 1u]);
    int right = pos < ctx->cp_len && is_ascii_word(ctx->cps[pos]);
    return left == right;
  }
  case PAT_TEST_LOOK_POS:
    return ctx->look_tables[ins.arg][pos] != 0u;
  case PAT_TEST_LOOK_NEG:
    return ctx->look_tables[ins.arg][pos] == 0u;
  }
  return 0;
}

static int pat_inst_matches_cp(const PatProg *prog, PatInst ins, uint32_t cp) {
  if (ins.op == PAT_INST_CHAR)
    return cp == ins.arg;
  return pat_core_charset_has(&prog->charsets[ins.arg], cp);
}

static void tbuf_init(ThreadBuf *tb) {
  tb->items = NULL;
  tb->len = 0u;
  tb->cap = 0u;
}

static int tbuf_push(const PatCoreHooks *m, ThreadBuf *tb, PatThread t) {
  if (tb->len >= tb->cap) {
    uint32_t cap = tb->cap == 0u ? 16u : tb->cap * 2u;
    PatThread *grown;
    if (cap < tb->cap)
      return pc_oom(m);
    grown = pc_alloc_array(m, cap, sizeof *grown);
    if (grown == NULL)
      return 0;
    if (tb->len > 0u)
      memcpy(grown, tb->items, (size_t)tb->len * sizeof *grown);
    tb->items = grown;
    tb->cap = cap;
  }
  tb->items[tb->len++] = t;
  return 1;
}

static PatThread make_thread(uint32_t pc, size_t start, uint64_t rlo, uint64_t rhi, uint64_t bsum, const PatTrace *tr) {
  PatThread t;
  t.pc = pc;
  t.start = start;
  t.rep_lo = rlo;
  t.rep_hi = rhi;
  t.base_sum = bsum;
  t.tr = tr;
  return t;
}

static int look_expand_pc(PatCoreCtx *ctx, uint32_t entry_pc, size_t pos, uint32_t gen, ThreadBuf *active, int *hit) {
  const PatProg *prog = ctx->prog;
  uint32_t dfs_top = 0u;
  ctx->dfs_stack[dfs_top++] = entry_pc;
  while (dfs_top > 0u) {
    uint32_t pc = ctx->dfs_stack[--dfs_top];
    PatInst ins;
    if (ctx->seen[pc] == gen)
      continue;
    ctx->seen[pc] = gen;
    if (!pc_spend(&ctx->hooks, 1u))
      return 0;
    ins = prog->insts[pc];
    switch (ins.op) {
    case PAT_INST_CHAR:
    case PAT_INST_CHARSET:
      if (!tbuf_push(&ctx->hooks, active, make_thread(pc, 0u, 0u, 0u, 0u, NULL)))
        return 0;
      break;
    case PAT_INST_REP_CS: {
      PatRep rep = prog->reps[ins.arg];
      if (rep.lo == 0u)
        ctx->dfs_stack[dfs_top++] = pc + 1u;
      if (!tbuf_push(&ctx->hooks, active, make_thread(pc, 0u, 0u, 0u, 0u, NULL)))
        return 0;
      break;
    }
    case PAT_INST_TEST:
      if (pat_eval_test(ctx, ins, pos))
        ctx->dfs_stack[dfs_top++] = pc + 1u;
      break;
    case PAT_INST_JMP:
      ctx->dfs_stack[dfs_top++] = ins.out1;
      break;
    case PAT_INST_SPLIT:
      ctx->dfs_stack[dfs_top++] = ins.out2;
      ctx->dfs_stack[dfs_top++] = ins.out1;
      break;
    case PAT_INST_MATCH:
      *hit = 1;
      break;
    case PAT_INST_FAIL:
      break;
    }
  }
  return 1;
}

/* Computes lookaround table K using a single forward pass (behind) or backward
   pass (ahead). Layer C only: explores all reachable states at each pos without
   early cutoff on MATCH. */
static int compute_one_look(PatCoreCtx *ctx, uint32_t k) {
  const PatProg *prog = ctx->prog;
  PatLook lk = prog->looks[k];
  uint8_t *table = ctx->look_tables[k];
  ThreadBuf raw;
  ThreadBuf active;
  ThreadBuf next_raw;
  size_t step;
  size_t total_steps = ctx->cp_len + 1u;
  tbuf_init(&raw);
  tbuf_init(&active);
  tbuf_init(&next_raw);
  for (step = 0u; step < total_steps; step++) {
    size_t pos = lk.is_ahead ? (ctx->cp_len - step) : step;
    uint32_t gen = next_gen(ctx);
    uint32_t i;
    int hit = 0;
    active.len = 0u;
    for (i = 0u; i < raw.len; i++) {
      uint32_t pc = raw.items[i].pc;
      if (prog->insts[pc].op == PAT_INST_REP_CS && raw.items[i].rep_lo > 0u) {
        PatRep rep = prog->reps[prog->insts[pc].arg];
        if (!pc_spend(&ctx->hooks, 1u))
          return 0;
        if (raw.items[i].rep_hi >= rep.lo) {
          if (!look_expand_pc(ctx, pc + 1u, pos, gen, &active, &hit))
            return 0;
        }
        if (rep.unbounded || raw.items[i].rep_lo < rep.hi) {
          uint64_t shi = (!rep.unbounded && raw.items[i].rep_hi >= rep.hi) ? (rep.hi - 1u) : raw.items[i].rep_hi;
          if (!tbuf_push(&ctx->hooks, &active, make_thread(pc, 0u, raw.items[i].rep_lo, shi, 0u, NULL)))
            return 0;
        }
      } else {
        if (!look_expand_pc(ctx, pc, pos, gen, &active, &hit))
          return 0;
      }
    }
    if (!look_expand_pc(ctx, lk.start_pc, pos, gen, &active, &hit))
      return 0;
    table[pos] = hit ? 1u : 0u;
    if (step + 1u < total_steps) {
      uint32_t cp = lk.is_ahead ? ctx->cps[pos - 1u] : ctx->cps[pos];
      next_raw.len = 0u;
      for (i = 0u; i < active.len; i++) {
        uint32_t pc = active.items[i].pc;
        PatInst ins = prog->insts[pc];
        if (!pc_spend(&ctx->hooks, 1u))
          return 0;
        if (ins.op == PAT_INST_REP_CS) {
          PatRep rep = prog->reps[ins.arg];
          if (pat_core_charset_has(&prog->charsets[rep.cs_id], cp)) {
            uint64_t nlo = active.items[i].rep_lo + 1u;
            uint64_t nhi = active.items[i].rep_hi + 1u;
            uint32_t j;
            int merged = 0;
            if (rep.unbounded) {
              uint64_t cap = rep.lo > 0u ? rep.lo : 1u;
              if (nlo > cap)
                nlo = cap;
              if (nhi > cap)
                nhi = cap;
            }
            for (j = 0u; j < next_raw.len; j++) {
              if (next_raw.items[j].pc == pc && next_raw.items[j].rep_lo > 0u &&
                  nlo <= next_raw.items[j].rep_hi + 1u && next_raw.items[j].rep_lo <= nhi + 1u) {
                if (nlo < next_raw.items[j].rep_lo)
                  next_raw.items[j].rep_lo = nlo;
                if (nhi > next_raw.items[j].rep_hi)
                  next_raw.items[j].rep_hi = nhi;
                merged = 1;
                break;
              }
            }
            if (!merged && !tbuf_push(&ctx->hooks, &next_raw, make_thread(pc, 0u, nlo, nhi, 0u, NULL)))
              return 0;
          }
        } else if (pat_inst_matches_cp(prog, ins, cp)) {
          if (!tbuf_push(&ctx->hooks, &next_raw, make_thread(pc + 1u, 0u, 0u, 0u, 0u, NULL)))
            return 0;
        }
      }
      {
        ThreadBuf tmp = raw;
        raw = next_raw;
        next_raw = tmp;
      }
    }
  }
  return 1;
}

int pat_core_ctx_init(PatCoreCtx *ctx, const PatCoreHooks *m, const PatProg *prog, const unsigned char *bytes, size_t byte_len) {
  uint32_t *cps;
  size_t *byte_off;
  size_t pos = 0u;
  size_t count = 0u;
  size_t i;
  uint32_t k;
  memset(ctx, 0, sizeof *ctx);
  ctx->hooks = *m;
  ctx->prog = prog;
  if (!pc_spend_bytes(m, byte_len))
    return 0;
  while (pos < byte_len) {
    uint32_t cp = 0u;
    size_t w = utf8_step(bytes, byte_len, pos, &cp);
    if (w == 0u)
      return pc_internal(m, "invalid UTF-8 in a Text value");
    count++;
    pos += w;
  }
  cps = pc_alloc_array(m, count, sizeof *cps);
  byte_off = pc_alloc_array(m, count + 1u, sizeof *byte_off);
  if (cps == NULL || byte_off == NULL)
    return 0;
  pos = 0u;
  i = 0u;
  while (pos < byte_len) {
    uint32_t cp = 0u;
    size_t w = utf8_step(bytes, byte_len, pos, &cp);
    byte_off[i] = pos;
    cps[i] = cp;
    i++;
    pos += w;
  }
  byte_off[count] = byte_len;
  ctx->cps = cps;
  ctx->byte_off = byte_off;
  ctx->cp_len = count;
  ctx->seen = pc_alloc_array(m, prog->inst_count, sizeof *ctx->seen);
  ctx->dfs_stack = pc_alloc_array(m, (size_t)prog->inst_count * 3u + 4u, sizeof *ctx->dfs_stack);
  if (ctx->seen == NULL || ctx->dfs_stack == NULL)
    return 0;
  if (prog->look_count > 0u) {
    ctx->look_tables = pc_alloc_array(m, prog->look_count, sizeof *ctx->look_tables);
    if (ctx->look_tables == NULL)
      return 0;
    for (k = 0u; k < prog->look_count; k++) {
      ctx->look_tables[k] = pc_alloc_array(m, count + 1u, sizeof(uint8_t));
      if (ctx->look_tables[k] == NULL)
        return 0;
      if (!compute_one_look(ctx, k))
        return 0;
    }
  }
  return 1;
}

/* ---- Ordered-thread Pike VM ---- */

static int trace_push(PatCoreCtx *ctx, const PatTrace *prev, PatTrKind kind, uint64_t n, const PatTrace **out) {
  PatTrace *node;
  if (!ctx->trace_on) {
    *out = NULL;
    return 1;
  }
  node = pc_alloc_array(&ctx->hooks, 1u, sizeof *node);
  if (node == NULL)
    return 0;
  node->prev = prev;
  node->kind = (uint32_t)kind;
  node->n = n;
  *out = node;
  return 1;
}

static int vm_add_thread(PatCoreCtx *ctx, uint32_t entry_pc, size_t start, size_t pos, uint32_t gen, int whole_only, const PatTrace *entry_tr, ThreadBuf *active, int *matched_here, size_t *best_start, size_t *best_end) {
  const PatProg *prog = ctx->prog;
  uint32_t dfs_top = 0u;
  ctx->dfs_stack[dfs_top] = entry_pc;
  if (ctx->trace_on)
    ctx->dfs_tr[dfs_top] = entry_tr;
  dfs_top++;
  while (dfs_top > 0u) {
    uint32_t raw_pc;
    const PatTrace *tr;
    uint32_t pc;
    PatInst ins;
    dfs_top--;
    raw_pc = ctx->dfs_stack[dfs_top];
    tr = ctx->trace_on ? ctx->dfs_tr[dfs_top] : NULL;
    if ((raw_pc & DFS_EMIT_REP0) != 0u) {
      pc = raw_pc & ~DFS_EMIT_REP0;
      if (!tbuf_push(&ctx->hooks, active, make_thread(pc, start, 0u, 0u, (uint64_t)start, tr)))
        return 0;
      continue;
    }
    pc = raw_pc;
    if (ctx->seen[pc] == gen)
      continue;
    ctx->seen[pc] = gen;
    if (!pc_spend(&ctx->hooks, 1u))
      return 0;
    ins = prog->insts[pc];
    switch (ins.op) {
    case PAT_INST_CHAR:
    case PAT_INST_CHARSET:
      if (!tbuf_push(&ctx->hooks, active, make_thread(pc, start, 0u, 0u, 0u, tr)))
        return 0;
      break;
    case PAT_INST_REP_CS: {
      PatRep rep = prog->reps[ins.arg];
      if (rep.lo > 0u) {
        if (!tbuf_push(&ctx->hooks, active, make_thread(pc, start, 0u, 0u, (uint64_t)start, tr)))
          return 0;
      } else if (!rep.fewest) {
        const PatTrace *exit_tr = NULL;
        if (!tbuf_push(&ctx->hooks, active, make_thread(pc, start, 0u, 0u, (uint64_t)start, tr)))
          return 0;
        if (!trace_push(ctx, tr, PAT_TR_REP, 0u, &exit_tr))
          return 0;
        ctx->dfs_stack[dfs_top] = pc + 1u;
        if (ctx->trace_on)
          ctx->dfs_tr[dfs_top] = exit_tr;
        dfs_top++;
      } else {
        const PatTrace *exit_tr = NULL;
        if (!trace_push(ctx, tr, PAT_TR_REP, 0u, &exit_tr))
          return 0;
        ctx->dfs_stack[dfs_top] = pc | DFS_EMIT_REP0;
        if (ctx->trace_on)
          ctx->dfs_tr[dfs_top] = tr;
        dfs_top++;
        ctx->dfs_stack[dfs_top] = pc + 1u;
        if (ctx->trace_on)
          ctx->dfs_tr[dfs_top] = exit_tr;
        dfs_top++;
      }
      break;
    }
    case PAT_INST_TEST:
      if (pat_eval_test(ctx, ins, pos)) {
        ctx->dfs_stack[dfs_top] = pc + 1u;
        if (ctx->trace_on)
          ctx->dfs_tr[dfs_top] = tr;
        dfs_top++;
      }
      break;
    case PAT_INST_JMP:
      ctx->dfs_stack[dfs_top] = ins.out1;
      if (ctx->trace_on)
        ctx->dfs_tr[dfs_top] = tr;
      dfs_top++;
      break;
    case PAT_INST_SPLIT: {
      const PatTrace *tr1 = NULL;
      const PatTrace *tr0 = NULL;
      if (!trace_push(ctx, tr, PAT_TR_ARM, 1u, &tr1) || !trace_push(ctx, tr, PAT_TR_ARM, 0u, &tr0))
        return 0;
      ctx->dfs_stack[dfs_top] = ins.out2;
      if (ctx->trace_on)
        ctx->dfs_tr[dfs_top] = tr1;
      dfs_top++;
      ctx->dfs_stack[dfs_top] = ins.out1;
      if (ctx->trace_on)
        ctx->dfs_tr[dfs_top] = tr0;
      dfs_top++;
      break;
    }
    case PAT_INST_MATCH:
      if (!whole_only || pos == ctx->cp_len) {
        *matched_here = 1;
        *best_start = start;
        *best_end = pos;
        if (ctx->trace_on)
          ctx->best_tr = tr;
        return 1;
      }
      break;
    case PAT_INST_FAIL:
      break;
    }
  }
  return 1;
}

int pat_core_vm_run(PatCoreCtx *ctx, PatMode mode, size_t from_pos, int has_limit, size_t stop_pos, int *matched, size_t *out_start, size_t *out_end) {
  const PatProg *prog = ctx->prog;
  ThreadBuf raw;
  ThreadBuf active;
  ThreadBuf next_raw;
  int has_match = 0;
  size_t best_start = 0u;
  size_t best_end = 0u;
  int whole_only = mode == PAT_MODE_WHOLE;
  size_t pos;
  tbuf_init(&raw);
  tbuf_init(&active);
  tbuf_init(&next_raw);
  for (pos = from_pos; pos <= ctx->cp_len; pos++) {
    uint32_t gen = next_gen(ctx);
    int matched_here = 0;
    uint32_t i;
    active.len = 0u;
    for (i = 0u; i < raw.len; i++) {
      PatThread t = raw.items[i];
      if (prog->insts[t.pc].op == PAT_INST_REP_CS && t.rep_lo > 0u) {
        PatRep rep = prog->reps[prog->insts[t.pc].arg];
        size_t front_start = (size_t)(t.base_sum - t.rep_hi);
        if (!pc_spend(&ctx->hooks, 1u))
          return 0;
        if (ctx->trace_on && t.rep_lo != t.rep_hi)
          return pc_internal(&ctx->hooks, "merged repeat thread in trace mode");
        if (t.rep_hi < rep.lo) {
          if (!tbuf_push(&ctx->hooks, &active, make_thread(t.pc, front_start, t.rep_lo, t.rep_hi, t.base_sum, t.tr)))
            return 0;
        } else if (!rep.fewest) {
          if (!rep.unbounded && t.rep_hi == rep.hi) {
            const PatTrace *exit_tr = NULL;
            if (!trace_push(ctx, t.tr, PAT_TR_REP, t.rep_hi, &exit_tr))
              return 0;
            if (!vm_add_thread(ctx, t.pc + 1u, front_start, pos, gen, whole_only, exit_tr, &active, &matched_here, &best_start, &best_end))
              return 0;
            if (matched_here) {
              has_match = 1;
              break;
            }
            if (t.rep_lo < t.rep_hi) {
              uint64_t nhi = t.rep_hi - 1u;
              if (!tbuf_push(&ctx->hooks, &active, make_thread(t.pc, (size_t)(t.base_sum - nhi), t.rep_lo, nhi, t.base_sum, t.tr)))
                return 0;
            }
          } else {
            const PatTrace *exit_tr = NULL;
            if (!tbuf_push(&ctx->hooks, &active, make_thread(t.pc, front_start, t.rep_hi, t.rep_hi, t.base_sum, t.tr)))
              return 0;
            if (!trace_push(ctx, t.tr, PAT_TR_REP, t.rep_hi, &exit_tr))
              return 0;
            if (!vm_add_thread(ctx, t.pc + 1u, front_start, pos, gen, whole_only, exit_tr, &active, &matched_here, &best_start, &best_end))
              return 0;
            if (matched_here) {
              has_match = 1;
              break;
            }
            if (t.rep_lo < t.rep_hi) {
              uint64_t nhi = t.rep_hi - 1u;
              if (!tbuf_push(&ctx->hooks, &active, make_thread(t.pc, (size_t)(t.base_sum - nhi), t.rep_lo, nhi, t.base_sum, t.tr)))
                return 0;
            }
          }
        } else {
          const PatTrace *exit_tr = NULL;
          if (!trace_push(ctx, t.tr, PAT_TR_REP, t.rep_hi, &exit_tr))
            return 0;
          if (!vm_add_thread(ctx, t.pc + 1u, front_start, pos, gen, whole_only, exit_tr, &active, &matched_here, &best_start, &best_end))
            return 0;
          if (matched_here) {
            has_match = 1;
            break;
          }
          {
            uint64_t stay_hi = (!rep.unbounded && t.rep_hi == rep.hi) ? (t.rep_hi - 1u) : t.rep_hi;
            if (t.rep_lo <= stay_hi) {
              if (!tbuf_push(&ctx->hooks, &active, make_thread(t.pc, (size_t)(t.base_sum - stay_hi), t.rep_lo, stay_hi, t.base_sum, t.tr)))
                return 0;
            }
          }
        }
      } else {
        if (!vm_add_thread(ctx, t.pc, t.start, pos, gen, whole_only, t.tr, &active, &matched_here, &best_start, &best_end))
          return 0;
        if (matched_here) {
          has_match = 1;
          break;
        }
      }
    }
    if (!matched_here) {
      int spawn = (mode == PAT_MODE_FIND) ? !has_match : (pos == from_pos);
      if (spawn) {
        if (!vm_add_thread(ctx, prog->main_start, pos, pos, gen, whole_only, NULL, &active, &matched_here, &best_start, &best_end))
          return 0;
        if (matched_here)
          has_match = 1;
      }
    }
    if (has_limit && pos == stop_pos)
      break;
    if (active.len == 0u) {
      if (has_match || mode != PAT_MODE_FIND)
        break;
    }
    if (pos == ctx->cp_len)
      break;
    {
      uint32_t cp = ctx->cps[pos];
      next_raw.len = 0u;
      for (i = 0u; i < active.len; i++) {
        PatThread t = active.items[i];
        PatInst ins = prog->insts[t.pc];
        if (!pc_spend(&ctx->hooks, 1u))
          return 0;
        if (ins.op == PAT_INST_REP_CS) {
          PatRep rep = prog->reps[ins.arg];
          if (pat_core_charset_has(&prog->charsets[rep.cs_id], cp)) {
            uint64_t nlo = t.rep_lo + 1u;
            uint64_t nhi = t.rep_hi + 1u;
            uint64_t nsum = t.base_sum + 1u;
            if (!ctx->trace_on && next_raw.len > 0u) {
              PatThread *prev = &next_raw.items[next_raw.len - 1u];
              if (prev->pc == t.pc && prev->rep_lo > 0u && prev->base_sum == nsum && nhi + 1u == prev->rep_lo) {
                prev->rep_lo = nlo;
                continue;
              }
            }
            if (!tbuf_push(&ctx->hooks, &next_raw, make_thread(t.pc, (size_t)(nsum - nhi), nlo, nhi, nsum, t.tr)))
              return 0;
          }
        } else if (pat_inst_matches_cp(prog, ins, cp)) {
          if (!tbuf_push(&ctx->hooks, &next_raw, make_thread(t.pc + 1u, t.start, 0u, 0u, 0u, t.tr)))
            return 0;
        }
      }
      {
        ThreadBuf tmp = raw;
        raw = next_raw;
        next_raw = tmp;
      }
    }
  }
  *matched = has_match;
  if (out_start != NULL)
    *out_start = best_start;
  if (out_end != NULL)
    *out_end = best_end;
  return 1;
}

int pat_core_run_whole(PatCoreCtx *ctx, int *matched) {
  return pat_core_vm_run(ctx, PAT_MODE_WHOLE, 0u, 0, 0u, matched, NULL, NULL);
}

int pat_core_run_prefix(PatCoreCtx *ctx, int *matched, size_t *end) {
  return pat_core_vm_run(ctx, PAT_MODE_PREFIX, 0u, 0, 0u, matched, NULL, end);
}

int pat_core_run_find_from(PatCoreCtx *ctx, size_t from_pos, int *matched, size_t *start, size_t *end) {
  if (from_pos > ctx->cp_len) {
    *matched = 0;
    return 1;
  }
  return pat_core_vm_run(ctx, PAT_MODE_FIND, from_pos, 0, 0u, matched, start, end);
}


int pat_core_run_trace(PatCoreCtx *ctx, int whole, size_t start, size_t end, int *matched, size_t *got_start, size_t *got_end) {
  int ok;
  if (ctx->dfs_tr == NULL) {
    ctx->dfs_tr = pc_alloc_array(&ctx->hooks, (size_t)ctx->prog->inst_count * 3u + 4u, sizeof *ctx->dfs_tr);
    if (ctx->dfs_tr == NULL)
      return 0;
  }
  ctx->trace_on = 1;
  ctx->best_tr = NULL;
  ok = pat_core_vm_run(ctx, whole ? PAT_MODE_WHOLE : PAT_MODE_PREFIX, start, 1, end, matched, got_start, got_end);
  ctx->trace_on = 0;
  return ok;
}
