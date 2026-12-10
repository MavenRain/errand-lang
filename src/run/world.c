/* World region and ledger for the S5 runner (design section 5.3 and 7.5).
   The backing is the first BUDGET bytes of the sh_mmap reservation of
   section 5.4. src/run/run.c makes the reservation and releases it. */
#include "run/run.h"

static unsigned char WORLD_EMPTY_SENTINEL[1];

void world_init(World *w, unsigned char *base, size_t budget) {
  w->base = budget == 0u ? NULL : base;
  w->budget = budget;
  w->used = 0u;
  w->active_cap = 0u;
  w->active = 0;
}

void world_release(World *w) {
  w->base = NULL;
  w->budget = 0u;
  w->used = 0u;
  w->active_cap = 0u;
  w->active = 0;
}

unsigned char *world_begin(World *w, size_t cap) {
  if (w->active || cap > w->budget - w->used)
    return NULL;
  w->active = 1;
  w->active_cap = cap;
  if (w->base == NULL)
    return WORLD_EMPTY_SENTINEL;
  return w->base + w->used;
}

unsigned char *world_commit(World *w, size_t len) {
  unsigned char *ptr;
  if (!w->active || len > w->active_cap)
    return NULL;
  ptr = w->base == NULL ? WORLD_EMPTY_SENTINEL : w->base + w->used;
  w->used += len;
  w->active = 0;
  w->active_cap = 0u;
  return ptr;
}

void world_abort(World *w) {
  w->active = 0;
  w->active_cap = 0u;
}

size_t world_mark(const World *w) {
  return w->used;
}

int world_rewind(World *w, size_t mark) {
  if (w->active || mark > w->used)
    return 0;
  w->used = mark;
  return 1;
}
