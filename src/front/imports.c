/* File imports are resolved only for explicit CLI source files. The
   embedded prelude and all text-only entry points stay in memory. */
#define _XOPEN_SOURCE 700
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "front/imports.h"

typedef struct {
  SourceFile file;
  DeclList decls;
  Import *imports;
  Decl **exports; /* sorted by name, excludes imports of this file */
  uint64_t opened; /* files already imported in full */
  int done;
} Module;

typedef struct {
  Arena *arena;
  Diag *diag;
  Module files[SOURCE_MAX_FILES];
  Module *order[SOURCE_MAX_FILES];
  size_t count, finished, bytes, declarations;
} Graph;

static int no_space(Graph *g) {
  return diag_fail(g->diag, "OOM", NULL, "no memory for file imports");
}

/* The root already has a bounded source buffer. Allocate just the size of
   each dependency and enforce the same limit over the entire graph. */
static int read_module(Graph *g, Module *m, const Module *parent, const Import *item) {
  const char *path = m->file.path;
  struct stat st;
  char *text;
  size_t len = 0;
  TokenList toks;
  int fd = open(path, O_RDONLY | O_NONBLOCK);
  if (fd < 0 || fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0) {
    if (fd >= 0) close(fd);
    return diag_fail_at(g->diag, "IO", NULL, item->line, item->col,
                        "%s:%d:%d: cannot read regular file %s", parent->file.path, item->line, item->col, path);
  }
  if ((uint64_t)st.st_size > SOURCE_MAX_BYTES - g->bytes) {
    close(fd);
    return diag_fail_at(g->diag, "IO_SIZE", NULL, item->line, item->col,
                        "%s:%d:%d: importing %s exceeds %zu source bytes", parent->file.path,
                        item->line, item->col, path, SOURCE_MAX_BYTES);
  }
  size_t size = (size_t)st.st_size;
  text = arena_alloc(g->arena, size + 1u);
  if (text == NULL) {
    close(fd);
    return no_space(g);
  }
  while (len <= size) {
    ssize_t n = read(fd, text + len, size + 1u - len);
    if (n < 0 && errno == EINTR) continue;
    if (n < 0 || (n == 0 && len != size)) {
      close(fd);
      return diag_fail(g->diag, "IO", NULL, "cannot read %s at its original size", path);
    }
    if (n == 0) break;
    len += (size_t)n;
  }
  close(fd);
  if (len != size) return diag_fail(g->diag, "IO", NULL, "%s changed size during import", path);
  g->bytes += len;
  return lex_source(g->arena, path, text, len, &toks, g->diag)
      && parse_file(g->arena, path, ORIGIN_PROGRAM, &toks, &m->imports, &m->decls, g->diag);
}

static int by_name(const void *a, const void *b) {
  const Decl *const *x = a, *const *y = b;
  return strcmp((*x)->name, (*y)->name);
}

static Decl *lookup(const Module *m, const char *name) {
  size_t lo = 0, hi = m->decls.count;
  while (lo < hi) {
    size_t mid = lo + (hi - lo) / 2u;
    int cmp = strcmp(name, m->exports[mid]->name);
    if (cmp == 0) return m->exports[mid];
    if (cmp < 0) hi = mid;
    else lo = mid + 1u;
  }
  return NULL;
}

/* A second route to the same declaration is harmless. Different
   declarations with the same name must never depend on import order. */
static int expose(Graph *g, Module *to, const Module *from, Decl *d, int line, int col) {
  if ((d->visible_to & to->file.bit) != 0) return 1;
  for (size_t i = 0; i < g->finished; i++) {
    Module *other = g->order[i];
    if (other == from) continue;
    Decl *prev = lookup(other, d->name);
    if (prev != NULL && (prev->visible_to & to->file.bit) != 0)
      return diag_fail_at(g->diag, "REFUSE_NAME", d->name, line, col,
                          "%s:%d:%d: %s is imported from both %s and %s", to->file.path,
                          line, col, d->name, other->file.path, from->file.path);
  }
  d->visible_to |= to->file.bit;
  return 1;
}

static int select_names(Graph *g, Module *to, const Module *from, const Import *item) {
  if (item->count == 0) {
    if ((to->opened & from->file.bit) != 0) return 1;
    to->opened |= from->file.bit;
    for (size_t i = 0; i < from->decls.count; i++)
      if (!expose(g, to, from, &from->decls.items[i], item->line, item->col)) return 0;
  }
  for (size_t i = 0; i < item->count; i++) {
    const ImportName *name = &item->names[i];
    Decl *d = lookup(from, name->name);
    if (d == NULL)
      return diag_fail_at(g->diag, "IMPORT_NAME", name->name, name->line, name->col,
                          "%s:%d:%d: %s does not define %s", to->file.path, name->line,
                          name->col, from->file.path, name->name);
    if (!expose(g, to, from, d, name->line, name->col)) return 0;
  }
  return 1;
}

static int visit(Graph *g, Module *m);

/* Canonical paths give aliases and symlinks a single identity, and make
   relative imports independent of the directory of the invoking process. */
static int resolve(Graph *g, Module *parent, const Import *item) {
  char joined[PATH_MAX], path[PATH_MAX];
  const char *base = parent->file.path;
  const char *name = item->path;
  size_t dir = name[0] == '/' ? 0u : (size_t)(strrchr(base, '/') - base) + 1u;
  size_t len = strlen(name);
  if (dir + len >= sizeof joined)
    return diag_fail_at(g->diag, "IMPORT_PATH", NULL, item->line, item->col,
                        "%s:%d:%d: import path is too long", base, item->line, item->col);
  memcpy(joined, base, dir);
  memcpy(joined + dir, name, len + 1u);
  if (realpath(joined, path) == NULL)
    return diag_fail_at(g->diag, "IO", NULL, item->line, item->col,
                        "%s:%d:%d: cannot resolve import %s", base, item->line, item->col, name);
  for (size_t i = 0; i < g->count; i++) {
    Module *m = &g->files[i];
    if (strcmp(m->file.path, path) != 0) continue;
    if (!m->done)
      return diag_fail_at(g->diag, "IMPORT_CYCLE", NULL, item->line, item->col,
                          "%s:%d:%d: import cycle back to %s", base, item->line, item->col, path);
    return select_names(g, parent, m, item);
  }
  if (g->count == SOURCE_MAX_FILES)
    return diag_fail_at(g->diag, "IMPORT_LIMIT", NULL, item->line, item->col,
                        "%s:%d:%d: more than %u source files", base, item->line, item->col, SOURCE_MAX_FILES);
  Module *m = &g->files[g->count];
  m->file.bit = UINT64_C(1) << g->count++;
  m->file.path = arena_strndup(g->arena, path, strlen(path));
  if (m->file.path == NULL) return no_space(g);
  return read_module(g, m, parent, item) && visit(g, m) && select_names(g, parent, m, item);
}

static int visit(Graph *g, Module *m) {
  for (const Import *item = m->imports; item != NULL; item = item->next)
    if (!resolve(g, m, item)) return 0;
  if (m->decls.count != 0) {
    m->exports = arena_alloc(g->arena, m->decls.count * sizeof *m->exports);
    if (m->exports == NULL) return no_space(g);
  }
  for (size_t i = 0; i < m->decls.count; i++) {
    Decl *d = &m->decls.items[i];
    if (m != g->files && d->kind != DECL_DEF)
      return diag_fail_at(g->diag, d->kind == DECL_AXIOM ? "REFUSE_AXIOM" : "REFUSE_DATA",
                          d->name, d->line, d->col, "%s:%d:%d: imported files may contain only definitions",
                          m->file.path, d->line, d->col);
    d->file = &m->file;
    d->visible_to = m->file.bit;
    m->exports[i] = d;
  }
  if (m->decls.count > 1u) qsort(m->exports, m->decls.count, sizeof *m->exports, by_name);
  m->done = 1;
  g->order[g->finished++] = m;
  g->declarations += m->decls.count;
  return 1;
}

int load_imports(Arena *arena, const char *source, const char *text, size_t len, DeclList *out, Diag *diag) {
  TokenList toks;
  Import *imports;
  size_t first = out->count;
  char path[PATH_MAX];
  if (!lex_source(arena, source, text, len, &toks, diag)
      || !parse_file(arena, source, ORIGIN_PROGRAM, &toks, &imports, out, diag)) return 0;
  if (imports == NULL) return 1;
  if (len > SOURCE_MAX_BYTES) return diag_fail(diag, "IO_SIZE", NULL, "source too large: %s", source);
  if (realpath(source, path) == NULL) return diag_fail(diag, "IO", NULL, "cannot resolve %s", source);
  Graph *g = arena_alloc(arena, sizeof *g);
  if (g == NULL) return diag_fail(diag, "OOM", NULL, "no memory for file imports");
  g->arena = arena;
  g->diag = diag;
  g->bytes = len;
  g->count = 1;
  Module *root = g->files;
  root->file.bit = 1u;
  root->file.path = arena_strndup(arena, path, strlen(path));
  if (root->file.path == NULL) return no_space(g);
  root->imports = imports;
  root->decls.items = out->items + first;
  root->decls.count = out->count - first;
  if (!visit(g, root)) return 0;

  /* Check each module once, dependencies first. Delay copying until all
     edges have contributed their visibility, including diamond imports. */
  size_t count = first;
  Decl *items = arena_alloc(arena, (first + g->declarations) * sizeof *items);
  if (items == NULL) return no_space(g);
  memcpy(items, out->items, first * sizeof *items);
  for (size_t i = 0; i < g->finished; i++) {
    const Module *m = g->order[i];
    size_t offset = m == root ? count - first : count;
    for (size_t j = 0; j < m->decls.count; j++) {
      items[count] = m->decls.items[j];
      items[count++].block_first += offset;
    }
  }
  *out = (DeclList){items, count, count};
  return 1;
}
