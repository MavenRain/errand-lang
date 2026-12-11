#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include "front/base.h"

#define ARENA_CHUNK_BYTES ((size_t)1 << 16)

/* The header is 32 bytes, so data stays 16-byte aligned. */
struct ArenaChunk {
  ArenaChunk *next;
  size_t size;
  size_t used;
  size_t reserved;
  unsigned char data[];
};

void arena_init(Arena *arena, size_t limit_bytes) {
  arena->head = NULL;
  arena->used_bytes = 0;
  arena->limit_bytes = limit_bytes;
  arena->reserve = NULL;
  arena->reserve_left = 0;
}

void arena_reserve(Arena *arena, void *block, size_t bytes) {
  unsigned char *start = block;
  size_t skip = (size_t)(16u - ((uintptr_t)start & 15u)) & 15u;
  if (skip > bytes) skip = bytes;
  arena->reserve = start + skip;
  arena->reserve_left = bytes - skip;
}

void arena_unreserve(Arena *arena) {
  ArenaChunk **link = &arena->head;
  while (*link != NULL) {
    ArenaChunk *chunk = *link;
    if (chunk->reserved) {
      arena->used_bytes -= chunk->size;
      *link = chunk->next;
    } else {
      link = &chunk->next;
    }
  }
  arena->reserve = NULL;
  arena->reserve_left = 0;
}

static int arena_grow(Arena *arena, size_t need) {
  size_t size = need > ARENA_CHUNK_BYTES ? need : ARENA_CHUNK_BYTES;
  ArenaChunk *chunk;
  if (size > arena->limit_bytes - arena->used_bytes) return 0;
  if (arena->reserve != NULL) {
    /* The chunk and its 32-byte header come from the reserved slice, which
       is zeroed. An arena request that does not fit is OOM. */
    if (arena->reserve_left < sizeof(ArenaChunk) || size > arena->reserve_left - sizeof(ArenaChunk)) return 0;
    chunk = (ArenaChunk *)(void *)arena->reserve;
    arena->reserve += sizeof(ArenaChunk) + size;
    arena->reserve_left -= sizeof(ArenaChunk) + size;
    chunk->reserved = 1;
  } else {
    chunk = calloc(1, sizeof(ArenaChunk) + size);
    if (chunk == NULL) return 0;
  }
  chunk->next = arena->head;
  chunk->size = size;
  arena->head = chunk;
  arena->used_bytes += size;
  return 1;
}

void *arena_alloc(Arena *arena, size_t size) {
  size_t need = (size + 15u) & ~(size_t)15u;
  if (need < size) return NULL;
  int fits = arena->head != NULL && arena->head->size - arena->head->used >= need;
  if (!fits && !arena_grow(arena, need)) return NULL;
  void *block = arena->head->data + arena->head->used;
  arena->head->used += need;
  return block;
}

char *arena_strndup(Arena *arena, const char *text, size_t len) {
  char *copy = arena_alloc(arena, len + 1);
  if (copy == NULL) return NULL;
  if (len > 0) memcpy(copy, text, len);
  copy[len] = '\0';
  return copy;
}

void arena_release(Arena *arena) {
  ArenaChunk *chunk = arena->head;
  while (chunk != NULL) {
    ArenaChunk *next = chunk->next;
    if (!chunk->reserved) free(chunk);
    chunk = next;
  }
  arena_init(arena, arena->limit_bytes);
}

ArenaMark arena_mark(const Arena *arena) {
  ArenaMark mark;
  mark.head = arena->head;
  mark.head_used = arena->head != NULL ? arena->head->used : 0u;
  mark.used_bytes = arena->used_bytes;
  mark.reserve = arena->reserve;
  mark.reserve_left = arena->reserve_left;
  return mark;
}

void arena_rewind(Arena *arena, ArenaMark mark) {
  /* Each chunk after the mark comes before mark.head in the list. A chunk
     from the reserved slice goes back to the slice as zero bytes (header and
     used data; the rest of the chunk is still zero). */
  while (arena->head != NULL && arena->head != mark.head) {
    ArenaChunk *chunk = arena->head;
    size_t dirty = sizeof(ArenaChunk) + chunk->used;
    arena->head = chunk->next;
    if (chunk->reserved) {
      memset(chunk, 0, dirty);
    } else {
      free(chunk);
    }
  }
  if (arena->head != NULL && arena->head->used > mark.head_used) {
    memset(arena->head->data + mark.head_used, 0, arena->head->used - mark.head_used);
    arena->head->used = mark.head_used;
  }
  arena->used_bytes = mark.used_bytes;
  arena->reserve = mark.reserve;
  arena->reserve_left = mark.reserve_left;
}

int arena_after_mark(const Arena *arena, const ArenaMark *mark, const void *ptr) {
  uintptr_t p;
  if (arena == NULL || mark == NULL || ptr == NULL) return 0;
  p = (uintptr_t)ptr;
  if (mark->head != NULL) {
    uintptr_t lo = (uintptr_t)(mark->head->data + mark->head_used);
    uintptr_t hi = (uintptr_t)(mark->head->data + mark->head->size);
    if (p >= lo && p < hi) return 1;
  }
  if (mark->reserve != NULL) {
    uintptr_t lo = (uintptr_t)mark->reserve;
    uintptr_t hi = (uintptr_t)(mark->reserve + mark->reserve_left);
    if (p >= lo && p < hi) return 1;
    return 0;
  }
  {
    const ArenaChunk *chunk;
    for (chunk = arena->head; chunk != NULL && chunk != mark->head; chunk = chunk->next) {
      uintptr_t lo = (uintptr_t)chunk->data;
      uintptr_t hi = (uintptr_t)(chunk->data + chunk->size);
      if (p >= lo && p < hi) return 1;
    }
  }
  return 0;
}

int arena_hole_open(Arena *arena, const ArenaMark *mark, const ArenaMark *keep, size_t need, ArenaHole *hole) {
  size_t aligned;
  unsigned char *reserve_end;
  unsigned char *temp_low;
  unsigned char *temp_high;
  size_t head_avail;
  size_t gap;
  void *block;

  if (arena == NULL || mark == NULL || keep == NULL || hole == NULL || need == 0u)
    return 0;
  if (arena->reserve == NULL || mark->reserve == NULL)
    return 0;
  if (keep->head == NULL || keep->head == mark->head || !keep->head->reserved)
    return 0;
  aligned = (need + 15u) & ~(size_t)15u;
  if (aligned < need)
    return 0;
  if (mark->used_bytes > arena->limit_bytes)
    return 0;
  if (mark->head != NULL && (mark->head_used > mark->head->size || mark->head->used < mark->head_used))
    return 0;

  reserve_end = mark->reserve + mark->reserve_left;
  if ((uintptr_t)keep->head < (uintptr_t)mark->reserve ||
      (uintptr_t)keep->head >= (uintptr_t)reserve_end)
    return 0;
  if (keep->head_used > keep->head->size)
    return 0;
  if ((size_t)(reserve_end - (unsigned char *)keep->head) < sizeof(ArenaChunk) + keep->head->size)
    return 0;

  temp_low = (unsigned char *)keep->head + sizeof(ArenaChunk) + keep->head_used;
  temp_high = arena->reserve;
  if ((uintptr_t)temp_high < (uintptr_t)temp_low ||
      (uintptr_t)temp_high > (uintptr_t)reserve_end)
    return 0;

  gap = (size_t)(temp_low - mark->reserve);
  head_avail = mark->head != NULL ? (mark->head->size - mark->head_used) : 0u;
  if (head_avail < aligned) {
    size_t chunk_size = aligned > ARENA_CHUNK_BYTES ? aligned : ARENA_CHUNK_BYTES;
    if (chunk_size > arena->limit_bytes - mark->used_bytes)
      return 0;
    if (gap < sizeof(ArenaChunk) || chunk_size > gap - sizeof(ArenaChunk))
      return 0;
  }

  if (mark->head != NULL && mark->head->used > mark->head_used) {
    memset(mark->head->data + mark->head_used, 0, mark->head->used - mark->head_used);
    mark->head->used = mark->head_used;
  }
  if (gap > 0u)
    memset(mark->reserve, 0, gap);

  arena->head = mark->head;
  arena->used_bytes = mark->used_bytes;
  arena->reserve = mark->reserve;
  arena->reserve_left = gap;

  block = arena_alloc(arena, aligned);
  if (block == NULL)
    return 0;

  hole->block = (unsigned char *)block;
  hole->temp_low = temp_low;
  hole->temp_high = temp_high;
  hole->reserve_end = reserve_end;
  return 1;
}

void arena_hole_close(Arena *arena, const ArenaHole *hole) {
  if (arena == NULL || hole == NULL)
    return;
  if (hole->temp_high > hole->temp_low)
    memset(hole->temp_low, 0, (size_t)(hole->temp_high - hole->temp_low));
  arena->reserve_left = (size_t)(hole->reserve_end - arena->reserve);
}

void diag_init(Diag *diag) {
  memset(diag, 0, sizeof *diag);
}

static int diag_fail_v(Diag *diag, const char *code, const char *def, int line, int col, const char *fmt, va_list args) {
  if (diag->set) return 0;
  diag->set = 1;
  diag->code = code;
  diag->line = line > 0 ? line : 0;
  diag->col = col > 0 ? col : 0;
  snprintf(diag->def, sizeof diag->def, "%s", def == NULL ? "-" : def);
  vsnprintf(diag->msg, sizeof diag->msg, fmt, args);
  return 0;
}

int diag_fail(Diag *diag, const char *code, const char *def, const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  diag_fail_v(diag, code, def, 0, 0, fmt, args);
  va_end(args);
  return 0;
}

int diag_fail_at(Diag *diag, const char *code, const char *def, int line, int col, const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  diag_fail_v(diag, code, def, line, col, fmt, args);
  va_end(args);
  return 0;
}

void diag_print(const Diag *diag, FILE *out) {
  fprintf(out, "langc: %s: %s: %s\n", diag->code, diag->def, diag->msg);
}

size_t utf8_step(const unsigned char *s, size_t len, size_t pos, uint32_t *cp) {
  unsigned char b0;
  if (pos >= len) return 0u;
  b0 = s[pos];
  if (b0 < 0x80u) {
    if (cp != NULL) *cp = b0;
    return 1u;
  }
  if (b0 >= 0xC2u && b0 <= 0xDFu) {
    if (pos + 1u >= len) return 0u;
    if ((s[pos + 1u] & 0xC0u) != 0x80u) return 0u;
    if (cp != NULL) *cp = ((uint32_t)(b0 & 0x1Fu) << 6) | (uint32_t)(s[pos + 1u] & 0x3Fu);
    return 2u;
  }
  if (b0 >= 0xE0u && b0 <= 0xEFu) {
    unsigned char b1;
    unsigned char b2;
    if (pos + 2u >= len) return 0u;
    b1 = s[pos + 1u];
    b2 = s[pos + 2u];
    if ((b2 & 0xC0u) != 0x80u) return 0u;
    if (b0 == 0xE0u && (b1 < 0xA0u || b1 > 0xBFu)) return 0u;
    if (b0 == 0xEDu && (b1 < 0x80u || b1 > 0x9Fu)) return 0u;
    if (b0 != 0xE0u && b0 != 0xEDu && (b1 & 0xC0u) != 0x80u) return 0u;
    if (cp != NULL) {
      *cp = ((uint32_t)(b0 & 0x0Fu) << 12) | ((uint32_t)(b1 & 0x3Fu) << 6) | (uint32_t)(b2 & 0x3Fu);
    }
    return 3u;
  }
  if (b0 >= 0xF0u && b0 <= 0xF4u) {
    unsigned char b1;
    unsigned char b2;
    unsigned char b3;
    if (pos + 3u >= len) return 0u;
    b1 = s[pos + 1u];
    b2 = s[pos + 2u];
    b3 = s[pos + 3u];
    if ((b2 & 0xC0u) != 0x80u || (b3 & 0xC0u) != 0x80u) return 0u;
    if (b0 == 0xF0u && (b1 < 0x90u || b1 > 0xBFu)) return 0u;
    if (b0 == 0xF4u && (b1 < 0x80u || b1 > 0x8Fu)) return 0u;
    if (b0 != 0xF0u && b0 != 0xF4u && (b1 & 0xC0u) != 0x80u) return 0u;
    if (cp != NULL) {
      *cp = ((uint32_t)(b0 & 0x07u) << 18) | ((uint32_t)(b1 & 0x3Fu) << 12) |
            ((uint32_t)(b2 & 0x3Fu) << 6) | (uint32_t)(b3 & 0x3Fu);
    }
    return 4u;
  }
  return 0u;
}

int utf8_check(const unsigned char *s, size_t len, size_t *offset, int *truncated) {
  size_t pos = 0u;
  while (pos < len) {
    size_t w = utf8_step(s, len, pos, NULL);
    if (w != 0u) {
      pos += w;
      continue;
    }
    if (offset != NULL) *offset = pos;
    if (truncated != NULL) {
      unsigned char b0 = s[pos];
      size_t rem = len - pos;
      int trunc = 0;
      if (b0 >= 0xC2u && b0 <= 0xDFu) {
        trunc = rem <= 1u;
      } else if (b0 >= 0xE0u && b0 <= 0xEFu) {
        if (rem <= 1u) {
          trunc = 1;
        } else {
          unsigned char b1 = s[pos + 1u];
          int ok1 = b0 == 0xE0u ? (b1 >= 0xA0u && b1 <= 0xBFu)
                  : b0 == 0xEDu ? (b1 >= 0x80u && b1 <= 0x9Fu)
                  : (b1 & 0xC0u) == 0x80u;
          trunc = ok1 && rem <= 2u;
        }
      } else if (b0 >= 0xF0u && b0 <= 0xF4u) {
        if (rem <= 1u) {
          trunc = 1;
        } else {
          unsigned char b1 = s[pos + 1u];
          int ok1 = b0 == 0xF0u ? (b1 >= 0x90u && b1 <= 0xBFu)
                  : b0 == 0xF4u ? (b1 >= 0x80u && b1 <= 0x8Fu)
                  : (b1 & 0xC0u) == 0x80u;
          if (ok1) {
            if (rem <= 2u)
              trunc = 1;
            else if ((s[pos + 2u] & 0xC0u) == 0x80u && rem <= 3u)
              trunc = 1;
          }
        }
      }
      *truncated = trunc;
    }
    return 0;
  }
  return 1;
}

int utf8_valid(const unsigned char *s, size_t len) {
  return utf8_check(s, len, NULL, NULL);
}

size_t utf8_encode(uint32_t cp, unsigned char out[4]) {
  if (cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu)) return 0u;
  if (cp < 0x80u) {
    out[0] = (unsigned char)cp;
    return 1u;
  }
  if (cp < 0x800u) {
    out[0] = (unsigned char)(0xC0u | (cp >> 6));
    out[1] = (unsigned char)(0x80u | (cp & 0x3Fu));
    return 2u;
  }
  if (cp < 0x10000u) {
    out[0] = (unsigned char)(0xE0u | (cp >> 12));
    out[1] = (unsigned char)(0x80u | ((cp >> 6) & 0x3Fu));
    out[2] = (unsigned char)(0x80u | (cp & 0x3Fu));
    return 3u;
  }
  out[0] = (unsigned char)(0xF0u | (cp >> 18));
  out[1] = (unsigned char)(0x80u | ((cp >> 12) & 0x3Fu));
  out[2] = (unsigned char)(0x80u | ((cp >> 6) & 0x3Fu));
  out[3] = (unsigned char)(0x80u | (cp & 0x3Fu));
  return 4u;
}
