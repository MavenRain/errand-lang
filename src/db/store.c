/* The codebase writer of langc (S3 U3). See store.h. */
#include <stdlib.h>
#include <string.h>

#include "db/store.h"
#include "front/check.h"

#define STORE_TEXT_BYTES 200u

/* One bound value: TEXT when not NULL, else the LEN bytes at BLOB, else NULL. */
typedef struct {
  const unsigned char *blob;
  size_t len;
  const char *text;
} StoreArg;

typedef struct {
  sqlite3 *db;
  const char *verb;       /* the txlog verb and the fault tag (S3 U4) */
  sqlite3_str *named;     /* JSON array of the names inserted, moved or renamed */
  sqlite3_str *repointed; /* JSON array of the moved names */
  sqlite3_str *fresh;     /* JSON array of the new term hashes */
  char *counts;           /* the txlog counts text, also the success line */
  unsigned defs;
  unsigned types;
  unsigned refs;
  unsigned names;
  unsigned moved;
  int faulted;
  int printed; /* the re-check hook printed the fault line */
  int fault_has_hash;
  unsigned char fault_hash[TREE_HASH_BYTES];
  char fault_name[STORE_TEXT_BYTES];
  char fault_constraint[STORE_TEXT_BYTES];
} StoreRun;

/* A growable set of def hashes (32 bytes each). */
typedef struct {
  unsigned char *hashes;
  uint32_t count;
  uint32_t cap;
} StoreKeep;

int store_def_hash(unsigned char out[TREE_HASH_BYTES], const P2Params *p, const TreeBuf *term, const unsigned char type_hash[TREE_HASH_BYTES]) {
  unsigned char *joined = malloc(term->len + TREE_HASH_BYTES);
  if (joined == NULL) return 0;
  if (term->len != 0) memcpy(joined, term->bytes, term->len);
  memcpy(joined + term->len, type_hash, TREE_HASH_BYTES);
  p2_hash(out, p, joined, term->len + TREE_HASH_BYTES);
  free(joined);
  return 1;
}

int store_hash_def(StoreDef *out, Machine *m, const P2Params *p, const TreeRefs *refs, unsigned char *hashes, unsigned char *known, uint32_t i) {
  tree_buf_init(&out->term);
  tree_buf_init(&out->type);
  tree_encode(&out->term, refs, m->defs[i].body);
  tree_encode(&out->type, refs, m->defs[i].type == NULL ? NULL : quote_value(m, 0, m->defs[i].type));
  if (out->term.failed || out->type.failed) return 0;
  p2_hash(out->type_hash, p, out->type.bytes, out->type.len);
  if (!store_def_hash(hashes + (size_t)i * TREE_HASH_BYTES, p, &out->term, out->type_hash)) return 0;
  known[i] = 1;
  return 1;
}

static StoreArg store_blob(const unsigned char *blob, size_t len) {
  StoreArg a;
  a.blob = blob;
  a.len = len;
  a.text = NULL;
  return a;
}

static StoreArg store_text(const char *text) {
  StoreArg a;
  a.blob = NULL;
  a.len = 0;
  a.text = text;
  return a;
}

/* The constraint text of the last SQLite error of DB: "busy" for a lock
   held past DB_BUSY_MS (ruling Q-S3-9 (a)), else the error message. */
static const char *store_db_text(sqlite3 *db) {
  return (sqlite3_errcode(db) & 0xff) == SQLITE_BUSY ? "busy" : sqlite3_errmsg(db);
}

/* Keeps the first fault. CONSTRAINT NULL takes the SQLite error text. */
static int store_fault(StoreRun *run, const unsigned char *hash, const char *name, const char *constraint) {
  if (run->faulted) return 0;
  run->faulted = 1;
  run->fault_has_hash = hash != NULL;
  if (hash != NULL) memcpy(run->fault_hash, hash, TREE_HASH_BYTES);
  snprintf(run->fault_name, sizeof run->fault_name, "%s", name == NULL ? "" : name);
  snprintf(run->fault_constraint, sizeof run->fault_constraint, "%s", constraint != NULL ? constraint : store_db_text(run->db));
  return 0;
}

/* Prepares SQL, binds ARGS, steps once. Gives SQLITE_ROW, SQLITE_DONE,
   SQLITE_MISMATCH (column 0 is not a 32-byte blob) or the extended error
   code. On a row, BLOB_OUT and INT_OUT (when not NULL) get column 0. */
static int store_step(sqlite3 *db, const char *sql, const StoreArg *args, int n, unsigned char *blob_out, sqlite3_int64 *int_out) {
  sqlite3_stmt *stmt = NULL;
  int rc = sqlite3_prepare_v2(db, sql, -1, &stmt, NULL);
  int k;
  for (k = 0; k < n && rc == SQLITE_OK; k++)
    rc = args[k].text != NULL ? sqlite3_bind_text(stmt, k + 1, args[k].text, -1, SQLITE_STATIC)
         : args[k].blob != NULL ? sqlite3_bind_blob(stmt, k + 1, args[k].blob, (int)args[k].len, SQLITE_STATIC)
                                : sqlite3_bind_null(stmt, k + 1);
  if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
  if (rc == SQLITE_ROW && blob_out != NULL) {
    if (sqlite3_column_bytes(stmt, 0) == (int)TREE_HASH_BYTES && sqlite3_column_blob(stmt, 0) != NULL)
      memcpy(blob_out, sqlite3_column_blob(stmt, 0), TREE_HASH_BYTES);
    else
      rc = SQLITE_MISMATCH;
  }
  if (rc == SQLITE_ROW && int_out != NULL) *int_out = sqlite3_column_int64(stmt, 0);
  if (rc != SQLITE_ROW && rc != SQLITE_DONE && rc != SQLITE_MISMATCH) rc = sqlite3_extended_errcode(db);
  sqlite3_finalize(stmt);
  return rc;
}

static int store_exec(StoreRun *run, const char *sql) {
  return sqlite3_exec(run->db, sql, NULL, NULL, NULL) == SQLITE_OK ? 1 : store_fault(run, NULL, "", NULL);
}

static void store_hex(sqlite3_str *s, const unsigned char *hash) {
  unsigned i;
  for (i = 0; i < TREE_HASH_BYTES; i++)
    sqlite3_str_appendf(s, "%02x", hash[i]);
}

/* A comma before each item but the first ("[" is the first char). */
static void store_comma(sqlite3_str *s) {
  if (sqlite3_str_length(s) > 1) sqlite3_str_appendchar(s, 1, ',');
}

/* Appends "NAME" to the JSON array S (NAME is an identifier). */
static void store_name_item(sqlite3_str *s, const char *name) {
  store_comma(s);
  sqlite3_str_appendf(s, "\"%s\"", name);
}

static int store_insert_def(StoreRun *run, const unsigned char *hash, const char *kind, const TreeBuf *tree, const unsigned char *type_hash, const char *name) {
  StoreArg a[4];
  int rc;
  a[0] = store_blob(hash, TREE_HASH_BYTES);
  a[1] = store_text(kind);
  a[2] = store_blob(tree->bytes, tree->len);
  a[3] = store_blob(type_hash, TREE_HASH_BYTES);
  rc = store_step(run->db, "INSERT OR IGNORE INTO defs (hash, kind, tree, type_hash) VALUES (?1, ?2, ?3, ?4)", a, 4, NULL, NULL);
  if (rc != SQLITE_DONE) return store_fault(run, hash, name, NULL);
  if (sqlite3_changes(run->db) == 0) return 1;
  if (strcmp(kind, "term") != 0) {
    run->types++;
    return 1;
  }
  run->defs++;
  store_comma(run->fresh);
  sqlite3_str_appendchar(run->fresh, 1, '"');
  store_hex(run->fresh, hash);
  sqlite3_str_appendchar(run->fresh, 1, '"');
  return 1;
}

static int store_check(StoreRun *run, const unsigned char *hash, const char *name) {
  StoreArg a = store_blob(hash, TREE_HASH_BYTES);
  int rc = store_step(run->db, "INSERT OR IGNORE INTO checks (hash, kind, verdict, cost) VALUES (?1, 'typed', 'ok', 0)", &a, 1, NULL, NULL);
  return rc == SQLITE_DONE ? 1 : store_fault(run, hash, name, NULL);
}

static int store_ref(StoreRun *run, const unsigned char *from, const unsigned char *to, const char *name) {
  StoreArg a[2];
  int rc;
  a[0] = store_blob(from, TREE_HASH_BYTES);
  a[1] = store_blob(to, TREE_HASH_BYTES);
  rc = store_step(run->db, "INSERT OR IGNORE INTO refs (from_hash, to_hash) VALUES (?1, ?2)", a, 2, NULL, NULL);
  if (rc != SQLITE_DONE) return store_fault(run, from, name, NULL);
  run->refs += (unsigned)sqlite3_changes(run->db);
  return 1;
}

/* 1 when NAME is the name of a program definition of M. */
static int store_in_machine(const Machine *m, const char *name) {
  uint32_t i;
  int hit = 0;
  for (i = 0; i < m->def_count && !hit; i++)
    hit = m->defs[i].origin == ORIGIN_PROGRAM && def_visible(&m->defs[i]) && strcmp(m->defs[i].name, name) == 0;
  return hit;
}

/* USERS gets the count of the named defs that refer to OLD and whose name is
   not a program definition of M. Gives 0 on an SQLite failure. */
static int store_users(sqlite3 *db, const Machine *m, const unsigned char *old, sqlite3_int64 *users) {
  sqlite3_stmt *st = NULL;
  int ok = sqlite3_prepare_v2(db, "SELECT names.name FROM refs JOIN names ON names.hash = refs.from_hash WHERE refs.to_hash = ?1", -1, &st, NULL) == SQLITE_OK
      && sqlite3_bind_blob(st, 1, old, (int)TREE_HASH_BYTES, SQLITE_STATIC) == SQLITE_OK;
  int rc = ok ? sqlite3_step(st) : SQLITE_ERROR;
  const unsigned char *text;
  *users = 0;
  while (ok && rc == SQLITE_ROW) {
    text = sqlite3_column_text(st, 0);
    *users += text == NULL || !store_in_machine(m, (const char *)text) ? 1 : 0;
    rc = sqlite3_step(st);
  }
  sqlite3_finalize(st);
  return ok && rc == SQLITE_DONE;
}

/* A new name gets a row. A name at another hash moves when no named
   definition outside M refers to the old hash; else the add is refused. */
static int store_name(StoreRun *run, const Machine *m, const unsigned char *hash, const char *name) {
  unsigned char old[TREE_HASH_BYTES];
  sqlite3_int64 users = 0;
  StoreArg a[3];
  int rc;
  a[0] = store_text(STORE_NAMESPACE);
  a[1] = store_text(name);
  a[2] = store_blob(hash, TREE_HASH_BYTES);
  rc = store_step(run->db, "SELECT hash FROM names WHERE namespace = ?1 AND name = ?2", a, 2, old, NULL);
  if (rc == SQLITE_MISMATCH) return store_fault(run, hash, name, "stored hash size");
  if (rc == SQLITE_DONE) {
    rc = store_step(run->db, "INSERT INTO names (namespace, name, hash) VALUES (?1, ?2, ?3)", a, 3, NULL, NULL);
    if (rc != SQLITE_DONE) return store_fault(run, hash, name, NULL);
    run->names++;
    store_name_item(run->named, name);
    return 1;
  }
  if (rc != SQLITE_ROW) return store_fault(run, hash, name, NULL);
  if (memcmp(old, hash, TREE_HASH_BYTES) == 0) return 1;
  if (!store_users(run->db, m, old, &users)) return store_fault(run, hash, name, NULL);
  if (users != 0) return store_fault(run, hash, name, "repoint with dependents");
  rc = store_step(run->db, "UPDATE names SET hash = ?3 WHERE namespace = ?1 AND name = ?2", a, 3, NULL, NULL);
  if (rc != SQLITE_DONE) return store_fault(run, hash, name, NULL);
  run->moved++;
  store_name_item(run->named, name);
  store_name_item(run->repointed, name);
  return 1;
}

static int store_one(StoreRun *run, Machine *m, const P2Params *p, const TreeRefs *refs, unsigned char *hashes, unsigned char *known, unsigned char *used, uint32_t i) {
  const char *name = m->defs[i].name;
  const unsigned char *hash = hashes + (size_t)i * TREE_HASH_BYTES;
  StoreDef d;
  uint32_t j;
  int ok;
  memset(used, 0, m->def_count);
  ok = store_hash_def(&d, m, p, refs, hashes, known, i) ? 1 : store_fault(run, NULL, name, "no canonical bytes");
  ok = ok && store_insert_def(run, d.type_hash, "type", &d.type, NULL, name);
  ok = ok && store_insert_def(run, hash, "term", &d.term, d.type_hash, name);
  ok = ok && store_check(run, hash, name);
  for (j = 0; ok && j < m->def_count; j++)
    ok = !used[j] || store_ref(run, hash, hashes + (size_t)j * TREE_HASH_BYTES, name);
  if (def_visible(&m->defs[i])) ok = ok && store_name(run, m, hash, name);
  tree_buf_free(&d.term);
  tree_buf_free(&d.type);
  return ok;
}

/* The text of the JSON array *S with its "]"; *S becomes NULL. */
static char *store_array_finish(sqlite3_str **s) {
  char *text;
  sqlite3_str_appendchar(*s, 1, ']');
  text = sqlite3_str_finish(*s);
  *s = NULL;
  return text;
}

static int store_txlog(StoreRun *run) {
  char *named = store_array_finish(&run->named);
  char *repointed = store_array_finish(&run->repointed);
  char *fresh = store_array_finish(&run->fresh);
  StoreArg a[5];
  int rc = SQLITE_NOMEM;
  run->counts = sqlite3_mprintf("{\"defs\":%u,\"types\":%u,\"refs\":%u,\"names\":%u,\"repointed\":%u}", run->defs, run->types, run->refs, run->names, run->moved);
  if (named != NULL && repointed != NULL && fresh != NULL && run->counts != NULL) {
    a[0] = store_text(run->verb);
    a[1] = store_text(named);
    a[2] = store_text(repointed);
    a[3] = store_text(fresh);
    a[4] = store_text(run->counts);
    rc = store_step(run->db, "INSERT INTO txlog (verb, names, repointed, new_hashes, counts) VALUES (?1, ?2, ?3, ?4, ?5)", a, 5, NULL, NULL);
  }
  sqlite3_free(named);
  sqlite3_free(repointed);
  sqlite3_free(fresh);
  if (rc == SQLITE_NOMEM) return store_fault(run, NULL, "", "memory");
  return rc == SQLITE_DONE ? 1 : store_fault(run, NULL, "", NULL);
}

/* TEXT as a JSON string (see store.h). */
void store_json(FILE *out, const char *text) {
  const unsigned char *c;
  fputc('"', out);
  for (c = (const unsigned char *)text; *c != '\0'; c++) {
    if (*c == '"' || *c == '\\') fputc('\\', out);
    if (*c < 0x20u)
      fprintf(out, "\\u%04x", (unsigned)*c);
    else
      fputc(*c, out);
  }
  fputc('"', out);
}

void store_fault_line(FILE *out, const char *verb, const unsigned char *hash, const char *name, const char *kind, const char *constraint, const char *hint) {
  unsigned i;
  fputs("{\"fault\":", out);
  store_json(out, verb);
  fputs(",\"hash\":\"", out);
  for (i = 0; hash != NULL && i < TREE_HASH_BYTES; i++)
    fprintf(out, "%02x", hash[i]);
  fputs("\",\"name\":", out);
  store_json(out, name == NULL ? "" : name);
  fputs(",\"kind\":", out);
  store_json(out, kind);
  fputs(",\"constraint\":", out);
  store_json(out, constraint == NULL ? "" : constraint);
  fputs(",\"hint\":", out);
  store_json(out, hint == NULL ? "" : hint);
  fputs("}\n", out);
}

/* CONSTRAINT is MATCH, or MATCH then a colon (see store.h). */
static int store_class_hit(const char *match, const char *constraint) {
  size_t n = strlen(match);
  return strncmp(constraint, match, n) == 0 && (constraint[n] == '\0' || constraint[n] == ':');
}

void store_fault_classed(FILE *out, const char *verb, const unsigned char *hash, const char *name, const char *constraint, const StoreFaultClass *rows, size_t count, const char *fallback) {
  const char *text = constraint == NULL ? "" : constraint;
  size_t i = 0;
  while (i < count && !store_class_hit(rows[i].match, text)) i++;
  store_fault_line(out, verb, hash, name, i < count ? rows[i].kind : "db", text, i < count ? rows[i].hint : fallback);
}

/* The fault classes of add and rename (ruling Q-S3-4 (a)). All other
   constraints are SQLite messages: the kind "db". */
static const StoreFaultClass STORE_CLASSES[] = {
  {"new type repoint with dependents", "type constraint", "include updated dependents in the same add file"},
  {"repoint with dependents", "definition", "provide a re-check hook or update dependents together"},
  {"no canonical bytes", "definition", "check definition uses encodable core forms"},
  {"no name", "definition", "check existing name with langc query name"},
  {"same name", "definition", "choose a new name distinct from the old name"},
  {"name taken", "definition", "choose an unused name or rename the existing target first"},
  {"bad name", "definition", "use a valid non-reserved identifier"},
  {"busy", "db", "retry after active writer commits"},
  {"memory", "db", "free memory and retry"},
  {"stored hash size", "db", "restore the database from a backup: a stored hash has the wrong size"},
  {"no defs row of the old hash", "db", "restore the database from a backup: a name points to no defs row"},
};

static void store_print_fault(const StoreRun *run, FILE *out) {
  store_fault_classed(out, run->verb, run->fault_has_hash ? run->fault_hash : NULL, run->fault_name, run->fault_constraint, STORE_CLASSES, sizeof STORE_CLASSES / sizeof STORE_CLASSES[0], "check the database file and retry");
}

/* Adds HASH to KEEP once. Gives 0 when there is no memory. */
static int store_keep_add(StoreKeep *keep, const unsigned char *hash) {
  uint32_t i;
  int seen = 0;
  for (i = 0; i < keep->count && !seen; i++)
    seen = memcmp(keep->hashes + (size_t)i * TREE_HASH_BYTES, hash, TREE_HASH_BYTES) == 0;
  if (seen) return 1;
  if (keep->count == keep->cap) {
    uint32_t cap = keep->cap == 0 ? 8u : keep->cap * 2u;
    unsigned char *grown = realloc(keep->hashes, (size_t)cap * TREE_HASH_BYTES);
    if (grown == NULL) return 0;
    keep->hashes = grown;
    keep->cap = cap;
  }
  memcpy(keep->hashes + (size_t)keep->count * TREE_HASH_BYTES, hash, TREE_HASH_BYTES);
  keep->count++;
  return 1;
}

/* Adds to KEEP the dependents of OLD whose name is not a program definition
   of M. FOUND gets their count (before the dedup). */
static int store_dependents(StoreRun *run, const Machine *m, const unsigned char *old, const char *name, StoreKeep *keep, uint32_t *found) {
  sqlite3_stmt *st = NULL;
  int ok = sqlite3_prepare_v2(run->db, STORE_DEPENDENTS_SQL, -1, &st, NULL) == SQLITE_OK
      && sqlite3_bind_blob(st, 1, old, (int)TREE_HASH_BYTES, SQLITE_STATIC) == SQLITE_OK
      && sqlite3_bind_text(st, 2, STORE_NAMESPACE, -1, SQLITE_STATIC) == SQLITE_OK;
  int rc = ok ? sqlite3_step(st) : SQLITE_ERROR;
  int grown = 1;
  const unsigned char *text;
  const void *hash;
  *found = 0;
  while (ok && grown && rc == SQLITE_ROW) {
    text = sqlite3_column_text(st, 0);
    hash = sqlite3_column_blob(st, 1);
    ok = text != NULL && hash != NULL && sqlite3_column_bytes(st, 1) == (int)TREE_HASH_BYTES;
    grown = !ok || store_in_machine(m, (const char *)text) || store_keep_add(keep, hash);
    *found += ok && !store_in_machine(m, (const char *)text) ? 1u : 0u;
    rc = sqlite3_step(st);
  }
  ok = !grown ? store_fault(run, old, name, "memory") : ok && rc == SQLITE_DONE ? 1 : store_fault(run, old, name, NULL);
  sqlite3_finalize(st);
  return ok;
}

/* Hashes program definition I of M. When its name points at another hash
   OLD, adds the outside dependents of OLD to KEEP. Outside dependents at a
   new type, or with no hook, refuse the add. */
static int store_scan_one(StoreRun *run, Machine *m, const P2Params *p, const TreeRefs *refs, unsigned char *hashes, unsigned char *known, int has_hook, StoreKeep *keep, uint32_t i) {
  const char *name = m->defs[i].name;
  const unsigned char *hash = hashes + (size_t)i * TREE_HASH_BYTES;
  unsigned char old[TREE_HASH_BYTES];
  unsigned char old_type[TREE_HASH_BYTES];
  uint32_t found = 0;
  StoreDef d;
  StoreArg a[2];
  StoreArg b;
  int ok = store_hash_def(&d, m, p, refs, hashes, known, i) ? 1 : store_fault(run, NULL, name, "no canonical bytes");
  int rc;
  tree_buf_free(&d.term);
  tree_buf_free(&d.type);
  if (!ok || !def_visible(&m->defs[i])) return ok;
  a[0] = store_text(STORE_NAMESPACE);
  a[1] = store_text(name);
  rc = store_step(run->db, "SELECT hash FROM names WHERE namespace = ?1 AND name = ?2", a, 2, old, NULL);
  if (rc == SQLITE_MISMATCH) return store_fault(run, hash, name, "stored hash size");
  if (rc != SQLITE_ROW && rc != SQLITE_DONE) return store_fault(run, hash, name, NULL);
  if (rc == SQLITE_DONE || memcmp(old, hash, TREE_HASH_BYTES) == 0) return 1;
  b = store_blob(old, TREE_HASH_BYTES);
  rc = store_step(run->db, "SELECT type_hash FROM defs WHERE hash = ?1 AND kind = 'term'", &b, 1, old_type, NULL);
  if (rc != SQLITE_ROW) return store_fault(run, old, name, rc == SQLITE_DONE ? "no defs row of the old hash" : rc == SQLITE_MISMATCH ? "stored hash size" : NULL);
  if (!store_dependents(run, m, old, name, keep, &found)) return 0;
  if (found == 0) return 1;
  if (memcmp(old_type, d.type_hash, TREE_HASH_BYTES) != 0) return store_fault(run, hash, name, "new type repoint with dependents");
  return has_hook ? 1 : store_fault(run, hash, name, "repoint with dependents");
}

static void mark_refs(const Core *c, unsigned char *needed) {
  if (c == NULL) return;
  if (c->kind == CORE_GLOBAL) needed[c->index] = 1;
  mark_refs(c->a, needed);
  mark_refs(c->b, needed);
  for (uint32_t i = 0; i < c->argc; i++) mark_refs(c->args[i], needed);
}

/* Only public definitions get names. Store private dependencies by hash.
   Quoted types are normalized and contain no CORE_GLOBAL. Bodies refer
   only to earlier definitions, so one reverse pass closes the set. */
static int store_needed(StoreRun *run, Machine *m, unsigned char **out) {
  unsigned char *needed = arena_alloc(m->arena, (size_t)m->def_count + 1u);
  if (needed == NULL) return store_fault(run, NULL, "", "memory");
  *out = needed;
  int has_private = 0;
  for (uint32_t i = 0; i < m->def_count; i++) {
    needed[i] = m->defs[i].origin == ORIGIN_PROGRAM && def_visible(&m->defs[i]);
    if (!def_visible(&m->defs[i])) has_private = 1;
  }
  if (has_private) {
    for (uint32_t end = m->def_count; end != 0u; end--) {
      uint32_t i = end - 1u;
      if (m->defs[i].origin != ORIGIN_PROGRAM) needed[i] = 0;
      if (needed[i]) mark_refs(m->defs[i].body, needed);
    }
  }
  return 1;
}

static int store_scan(StoreRun *run, Machine *m, const P2Params *p, const TreeRefs *refs, unsigned char *hashes, unsigned char *known, int has_hook, StoreKeep *keep, const unsigned char *needed) {
  uint32_t i;
  int ok = 1;
  for (i = 0; ok && i < m->def_count; i++)
    ok = !needed[i] || store_scan_one(run, m, p, refs, hashes, known, has_hook, keep, i);
  return ok;
}

/* Fresh HASHES, KNOWN and USED slots for M (the old ones are freed); REFS
   points at them. */
static int store_slots(StoreRun *run, Machine *m, TreeRefs *refs, unsigned char **hashes, unsigned char **known, unsigned char **used) {
  size_t slots = m->def_count == 0 ? 1u : (size_t)m->def_count;
  free(*hashes);
  free(*known);
  free(*used);
  *hashes = calloc(slots, TREE_HASH_BYTES);
  *known = calloc(slots, 1);
  *used = calloc(slots, 1);
  refs->m = m;
  refs->hashes = *hashes;
  refs->known = *known;
  refs->used = *used;
  return *hashes != NULL && *known != NULL && *used != NULL ? 1 : store_fault(run, NULL, "", "memory");
}

/* The hook refused and printed its own fault line. */
static int store_hook_refused(StoreRun *run) {
  store_fault(run, NULL, "", "re-check");
  run->printed = 1;
  return 0;
}

/* A run of VERB on DB: no fault, zero counts, three JSON arrays "[". */
static void store_run_init(StoreRun *run, sqlite3 *db, const char *verb) {
  memset(run, 0, sizeof *run);
  run->db = db;
  run->verb = verb;
  run->named = sqlite3_str_new(db);
  run->repointed = sqlite3_str_new(db);
  run->fresh = sqlite3_str_new(db);
  sqlite3_str_appendchar(run->named, 1, '[');
  sqlite3_str_appendchar(run->repointed, 1, '[');
  sqlite3_str_appendchar(run->fresh, 1, '[');
}

/* OK: the txlog row, then COMMIT. A failure: ROLLBACK. Then the counts line
   or the fault line on OUT (no line when the hook printed one), and the
   strings of RUN are freed. Gives 0 after a COMMIT, else 1. */
static int store_run_end(StoreRun *run, int ok, FILE *out) {
  ok = ok && store_txlog(run);
  ok = ok && store_exec(run, "COMMIT");
  if (!ok) sqlite3_exec(run->db, "ROLLBACK", NULL, NULL, NULL);
  if (ok)
    fprintf(out, "%s\n", run->counts);
  else if (!run->printed)
    store_print_fault(run, out);
  if (run->named != NULL) sqlite3_free(sqlite3_str_finish(run->named));
  if (run->repointed != NULL) sqlite3_free(sqlite3_str_finish(run->repointed));
  if (run->fresh != NULL) sqlite3_free(sqlite3_str_finish(run->fresh));
  sqlite3_free(run->counts);
  run->counts = NULL;
  return ok ? 0 : 1;
}

int store_add(sqlite3 *db, Machine *m, StoreRecheck recheck, void *ctx, FILE *out) {
  unsigned char *needed = NULL;
  unsigned char *hashes = NULL;
  unsigned char *known = NULL;
  unsigned char *used = NULL;
  StoreKeep keep = {NULL, 0, 0};
  Machine *stored = m;
  StoreRun run;
  P2Params p;
  TreeRefs refs;
  uint32_t i;
  int ok;
  int rc;
  store_run_init(&run, db, "add");
  p2_params(&p);
  ok = store_slots(&run, m, &refs, &hashes, &known, &used);
  ok = ok && store_exec(&run, "BEGIN IMMEDIATE");
  ok = ok && store_needed(&run, m, &needed);
  ok = ok && store_scan(&run, m, &p, &refs, hashes, known, recheck != NULL, &keep, needed);
  stored = ok && keep.count > 0 && recheck != NULL ? recheck(ctx, db, m, keep.hashes, keep.count, out) : m;
  ok = ok && (stored != NULL || store_hook_refused(&run));
  ok = ok && (stored == m || store_slots(&run, stored, &refs, &hashes, &known, &used));
  ok = ok && (stored == m || store_needed(&run, stored, &needed));
  for (i = 0; ok && i < stored->def_count; i++)
    ok = !needed[i] || store_one(&run, stored, &p, &refs, hashes, known, used, i);
  rc = store_run_end(&run, ok, out);
  free(hashes);
  free(known);
  free(used);
  free(keep.hashes);
  return rc;
}

/* HASH gets the hash of the program name NAME; FOUND gets 1 for a row and 0
   for no row. Gives 1, or 0 after a fault (an SQLite error or a bad row). */
static int store_name_hash(StoreRun *run, const char *name, unsigned char *hash, int *found) {
  StoreArg a[2];
  int rc;
  a[0] = store_text(STORE_NAMESPACE);
  a[1] = store_text(name);
  rc = store_step(run->db, "SELECT hash FROM names WHERE namespace = ?1 AND name = ?2", a, 2, hash, NULL);
  *found = rc == SQLITE_ROW;
  return rc == SQLITE_ROW || rc == SQLITE_DONE ? 1 : store_fault(run, NULL, name, rc == SQLITE_MISMATCH ? "stored hash size" : NULL);
}

int store_rename(sqlite3 *db, const char *old, const char *new_name, StoreNameCheck check, void *ctx, FILE *out) {
  unsigned char hash[TREE_HASH_BYTES];
  unsigned char other[TREE_HASH_BYTES];
  StoreArg a[3];
  StoreRun run;
  int found = 0;
  int taken = 0;
  int verdict;
  int ok;
  store_run_init(&run, db, "rename");
  ok = store_exec(&run, "BEGIN IMMEDIATE");
  ok = ok && store_name_hash(&run, old, hash, &found);
  ok = ok && (found || store_fault(&run, NULL, old, "no name"));
  ok = ok && (strcmp(old, new_name) != 0 || store_fault(&run, hash, new_name, "same name"));
  ok = ok && store_name_hash(&run, new_name, other, &taken);
  ok = ok && (!taken || store_fault(&run, hash, new_name, "name taken"));
  a[0] = store_text(new_name);
  a[1] = store_text(STORE_NAMESPACE);
  a[2] = store_text(old);
  ok = ok && (store_step(db, "UPDATE names SET name = ?1 WHERE namespace = ?2 AND name = ?3", a, 3, NULL, NULL) == SQLITE_DONE || store_fault(&run, hash, new_name, NULL));
  verdict = ok && check != NULL ? check(ctx, db, out) : 1;
  ok = ok && (verdict == 1 || (verdict < 0 ? store_hook_refused(&run) : store_fault(&run, hash, new_name, "bad name")));
  if (ok) {
    run.names = 1;
    store_name_item(run.named, old);
    store_name_item(run.named, new_name);
  }
  return store_run_end(&run, ok, out);
}
