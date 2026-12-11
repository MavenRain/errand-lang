/* Arena allocation and the diagnostic sink. SHARED by the tcc kits. */
#ifndef LANG_FRONT_BASE_H
#define LANG_FRONT_BASE_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

typedef struct ArenaChunk ArenaChunk;

/* Every compiler object lives in one arena. The arena frees all at once. */
typedef struct {
  ArenaChunk *head;
  size_t used_bytes;
  size_t limit_bytes;
  /* Reserved slice (S5 section 5.2). NULL when chunks come from calloc. */
  unsigned char *reserve;
  size_t reserve_left;
} Arena;

void arena_init(Arena *arena, size_t limit_bytes);
/* Attaches the zeroed block [BLOCK, BLOCK + BYTES). After this call each new
   chunk comes from the block, and the arena does not call calloc. */
void arena_reserve(Arena *arena, void *block, size_t bytes);
/* Removes each chunk of the reserved slice from the arena, so the caller can
   release the block. Values in those chunks are not valid after this call. */
void arena_unreserve(Arena *arena);
/* Returns zeroed memory, or NULL when the limit is reached. */
void *arena_alloc(Arena *arena, size_t size);
char *arena_strndup(Arena *arena, const char *text, size_t len);
void arena_release(Arena *arena);

/* A record of the arena state (S7 per-step reclaim, Q-S7-4 (a)). */
typedef struct {
  ArenaChunk *head;
  size_t head_used;
  size_t used_bytes;
  unsigned char *reserve;
  size_t reserve_left;
} ArenaMark;

/* Records the arena state, so arena_rewind can reclaim later bytes. */
ArenaMark arena_mark(const Arena *arena);
/* Reclaims each byte that the arena gave after MARK. The bytes become zero
   again, so arena_alloc still returns zeroed memory. Values in those bytes
   are not valid after this call. */
void arena_rewind(Arena *arena, ArenaMark mark);
/* Returns 1 when PTR lies in bytes that the arena gave after MARK, else 0. */
int arena_after_mark(const Arena *arena, const ArenaMark *mark, const void *ptr);

/* Reclaimed hole inside a reserved-slice arena for fold compaction (S9 U3). */
typedef struct {
  unsigned char *block;       /* NEED zero bytes at the mark */
  unsigned char *temp_low;    /* first byte of the kept pass 1 data */
  unsigned char *temp_high;   /* end of the old carved region */
  unsigned char *reserve_end; /* end of the reserved slice at the mark */
} ArenaHole;

/* Rewinds a reserved-slice arena to MARK while keeping the pass 1 bytes
   allocated after KEEP, zeroes the garbage below KEEP, and gives NEED zero
   bytes in HOLE->block. Returns 0 without changing ARENA if the hole cannot
   be opened. */
int arena_hole_open(Arena *arena, const ArenaMark *mark, const ArenaMark *keep, size_t need, ArenaHole *hole);
/* Zeroes the kept pass 1 bytes of HOLE and restores the full reserved tail. */
void arena_hole_close(Arena *arena, const ArenaHole *hole);

/* The first failure wins. Later failures do not overwrite it. */
typedef struct {
  int set;
  const char *code;
  char def[64];
  char msg[512];
  int line; /* 1-based source line, or 0 when unset */
  int col;  /* 1-based source column, or 0 when unset */
} Diag;

void diag_init(Diag *diag);
/* Records the failure and returns 0, so a caller can write
   `return diag_fail(...)`. DEF is NULL when no definition applies. */
int diag_fail(Diag *diag, const char *code, const char *def, const char *fmt, ...);
/* Records the failure at 1-based (LINE, COL) (0 when unset) and returns 0. */
int diag_fail_at(Diag *diag, const char *code, const char *def, int line, int col, const char *fmt, ...);
/* Prints `langc: CODE: DEF: message`. */
void diag_print(const Diag *diag, FILE *out);

/* RFC 3629 UTF-8 helpers (S4 U2, Q-S4-3 (a)). */
/* Returns byte width 1..4 of the valid UTF-8 scalar at S[POS], or 0 on error. */
size_t utf8_step(const unsigned char *s, size_t len, size_t pos, uint32_t *cp);
/* Returns 1 when S[0..LEN) is valid UTF-8, else 0. */
int utf8_valid(const unsigned char *s, size_t len);
/* Checks S[0..LEN) for valid UTF-8. On failure, sets *OFFSET to the first bad
   byte offset and *TRUNCATED to 1 when a suffix could complete valid UTF-8. */
int utf8_check(const unsigned char *s, size_t len, size_t *offset, int *truncated);
/* Encodes valid Unicode scalar CP into OUT[0..4). Returns width 1..4, or 0 on invalid scalar. */
size_t utf8_encode(uint32_t cp, unsigned char out[4]);

#endif
