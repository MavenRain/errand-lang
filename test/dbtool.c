/* The test tool of the codebase database, S3 U2. Usage:
 *   dbtool kat       the Poseidon2 permutation of (0, 1, 2): 3 lines of 64
 *                    lowercase hex digits (gate row (1)).
 *   dbtool hash [--kit] FILE
 *                    parse and check FILE in guest mode (or kit mode with
 *                    --kit), then one line for each program definition in
 *                    order: the def hash (S3 U3, Q-S3-5: the term bytes +
 *                    the type hash), the type hash and the name (gate rows
 *                    (2) and (3)).
 *   dbtool fk DB     open DB with db_open, print `foreign_keys N`, then try
 *                    an insert of a ref to a missing hash and print
 *                    `fk refused` (exit 0) or `fk accepted` (exit 1)
 *                    (gate row (4)).
 *   dbtool hold DB MS open DB with db_open (write mode), run BEGIN
 *                    IMMEDIATE, print `held`, sleep MS milliseconds (0 to
 *                    60000), COMMIT and print `released` (gate row (11),
 *                    S3 U4, ruling Q-S3-9 (a)).
 *   dbtool tx DB     open DB with db_open (write mode), run one refused
 *                    store_rename and one accepted store_rename on the same
 *                    connection, and print `tx refused rc N` and
 *                    `tx after rc N` (gate row (13), S3 U5).
 * A usage error gives exit 2. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "db/db.h"
#include "db/fr.h"
#include "db/poseidon2.h"
#include "db/store.h"
#include "db/tree.h"
#include "front/check.h"
#include "front/front.h"

/* Fixed test bytes of the fk row. They are not the hash of a definition. */
static const unsigned char DBTOOL_FROM[DB_HASH_BYTES] = {0x01};
static const unsigned char DBTOOL_TO[DB_HASH_BYTES] = {0x02};

static void dbtool_hex_word(const unsigned char b[32]) {
  unsigned i;
  for (i = 0; i < 32u; i++)
    printf("%02x", b[i]);
}

static void dbtool_hex(const unsigned char b[32]) {
  dbtool_hex_word(b);
  putchar('\n');
}

static int dbtool_kat(void) {
  P2Params p;
  Fe s[P2_WIDTH];
  unsigned char b[32];
  unsigned i;
  p2_params(&p);
  for (i = 0; i < P2_WIDTH; i++)
    fr_from_u64(&s[i], i);
  p2_perm(s, &p);
  for (i = 0; i < P2_WIDTH; i++) {
    fr_to_be32(b, &s[i]);
    dbtool_hex(b);
  }
  return 0;
}

/* *OUT gets the bytes of PATH plus a NUL (at most SOURCE_MAX_BYTES). */
static int dbtool_read(const char *path, char **out, size_t *len) {
  FILE *f = fopen(path, "rb");
  char *text;
  size_t n;
  if (f == NULL) return 0;
  text = malloc(SOURCE_MAX_BYTES + 1u);
  if (text == NULL) {
    fclose(f);
    return 0;
  }
  n = fread(text, 1, SOURCE_MAX_BYTES + 1u, f);
  fclose(f);
  if (n > SOURCE_MAX_BYTES) {
    free(text);
    return 0;
  }
  text[n] = '\0';
  *out = text;
  *len = n;
  return 1;
}

/* Hashes the program definition I and prints its line. */
static int dbtool_hash_def(Machine *m, const P2Params *p, const TreeRefs *refs, unsigned char *hashes, unsigned char *known, uint32_t i) {
  StoreDef d;
  int ok = store_hash_def(&d, m, p, refs, hashes, known, i);
  if (ok) {
    dbtool_hex_word(hashes + (size_t)i * TREE_HASH_BYTES);
    putchar(' ');
    dbtool_hex_word(d.type_hash);
    printf(" %s\n", m->defs[i].name);
  } else {
    fprintf(stderr, "dbtool: %s: no canonical bytes\n", m->defs[i].name);
  }
  tree_buf_free(&d.term);
  tree_buf_free(&d.type);
  return ok ? 0 : 1;
}

static int dbtool_hash_defs(Machine *m) {
  size_t slots = m->def_count == 0 ? 1u : (size_t)m->def_count;
  unsigned char *hashes = calloc(slots, TREE_HASH_BYTES);
  unsigned char *known = calloc(slots, 1);
  P2Params p;
  TreeRefs refs;
  uint32_t i;
  int rc = 0;
  if (hashes == NULL || known == NULL) {
    free(hashes);
    free(known);
    fprintf(stderr, "dbtool: out of memory\n");
    return 1;
  }
  p2_params(&p);
  refs.m = m;
  refs.hashes = hashes;
  refs.known = known;
  refs.used = NULL;
  for (i = 0; i < m->def_count && rc == 0; i++)
    if (m->defs[i].origin == ORIGIN_PROGRAM)
      rc = dbtool_hash_def(m, &p, &refs, hashes, known, i);
  free(hashes);
  free(known);
  return rc;
}

static int dbtool_hash(const char *path, CheckMode mode) {
  Arena arena;
  DeclList decls;
  Machine m;
  Diag diag;
  char *text = NULL;
  size_t len = 0;
  int rc = 1;
  if (!dbtool_read(path, &text, &len)) {
    fprintf(stderr, "dbtool: %s: cannot read\n", path);
    return 1;
  }
  arena_init(&arena, (size_t)128 << 20);
  diag_init(&diag);
  if (front_load(&arena, path, text, len, &decls, &diag) && check_program(&arena, &decls, &m, &diag, mode))
    rc = dbtool_hash_defs(&m);
  else
    diag_print(&diag, stderr);
  arena_release(&arena);
  free(text);
  return rc;
}

/* Runs SQL with the 32-byte blobs A and B. Gives SQLITE_DONE, the extended
   error code of the step, or -1 when the prepare or a bind fails. */
static int dbtool_insert(sqlite3 *db, const char *sql, const unsigned char *a, const unsigned char *b) {
  sqlite3_stmt *stmt = NULL;
  int rc;
  if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) return -1;
  if (sqlite3_bind_blob(stmt, 1, a, DB_HASH_BYTES, SQLITE_STATIC) != SQLITE_OK ||
      sqlite3_bind_blob(stmt, 2, b, DB_HASH_BYTES, SQLITE_STATIC) != SQLITE_OK) {
    sqlite3_finalize(stmt);
    return -1;
  }
  rc = sqlite3_step(stmt);
  rc = rc == SQLITE_DONE ? SQLITE_DONE : sqlite3_extended_errcode(db);
  sqlite3_finalize(stmt);
  return rc;
}

static int dbtool_fk(const char *path) {
  sqlite3 *db = NULL;
  DbStatus status = db_open(&db, path, DB_OPEN_WRITE);
  int rc;
  if (status != DB_OK) {
    fprintf(stderr, "dbtool: %s: %s\n", path, db_status_text(status));
    return 1;
  }
  printf("foreign_keys %d\n", db_foreign_keys(db));
  rc = dbtool_insert(db, "INSERT OR IGNORE INTO defs (hash, kind, tree, type_hash) VALUES (?1, 'term', ?2, NULL)", DBTOOL_FROM, DBTOOL_FROM);
  if (rc != SQLITE_DONE) {
    printf("fk error def %d\n", rc);
    db_close(db);
    return 1;
  }
  rc = dbtool_insert(db, "INSERT INTO refs (from_hash, to_hash) VALUES (?1, ?2)", DBTOOL_FROM, DBTOOL_TO);
  db_close(db);
  if (rc == SQLITE_CONSTRAINT_FOREIGNKEY) {
    printf("fk refused\n");
    return 0;
  }
  printf(rc == SQLITE_DONE ? "fk accepted\n" : "fk error ref\n");
  return 1;
}

/* Holds the RESERVED lock of PATH for MS_TEXT milliseconds: other handles
   can read, and a write waits DB_BUSY_MS, then gets SQLITE_BUSY. */
static int dbtool_hold(const char *path, const char *ms_text) {
  sqlite3 *db = NULL;
  char *end = NULL;
  long ms = strtol(ms_text, &end, 10);
  DbStatus status;
  int ok;
  if (end == ms_text || *end != '\0' || ms < 0 || ms > 60000) {
    fprintf(stderr, "dbtool: hold: MS '%s' is not 0 to 60000\n", ms_text);
    return 2;
  }
  status = db_open(&db, path, DB_OPEN_WRITE);
  if (status != DB_OK) {
    fprintf(stderr, "dbtool: %s: %s\n", path, db_status_text(status));
    return 1;
  }
  ok = sqlite3_exec(db, "BEGIN IMMEDIATE", NULL, NULL, NULL) == SQLITE_OK;
  if (ok) {
    printf("held\n");
    fflush(stdout);
    sqlite3_sleep((int)ms);
  }
  ok = ok && sqlite3_exec(db, "COMMIT", NULL, NULL, NULL) == SQLITE_OK;
  if (!ok) fprintf(stderr, "dbtool: hold: %s\n", sqlite3_errmsg(db));
  db_close(db);
  if (ok) printf("released\n");
  return ok ? 0 : 1;
}

/* Checks ROLLBACK on a refused verb: two store_rename calls on one handle.
   Without ROLLBACK the second BEGIN IMMEDIATE fails with an open tx. */
static int dbtool_tx(const char *path) {
  sqlite3 *db = NULL;
  DbStatus status = db_open(&db, path, DB_OPEN_WRITE);
  int r1;
  int r2;
  if (status != DB_OK) {
    fprintf(stderr, "dbtool: %s: %s\n", path, db_status_text(status));
    return 1;
  }
  r1 = store_rename(db, "nosuch", "x", NULL, NULL, stdout);
  printf("tx refused rc %d\n", r1);
  r2 = store_rename(db, "swap", "swapTx", NULL, NULL, stdout);
  printf("tx after rc %d\n", r2);
  db_close(db);
  return r1 == 1 && r2 == 0 ? 0 : 1;
}

int main(int argc, char **argv) {
  if (argc == 2 && strcmp(argv[1], "kat") == 0)
    return dbtool_kat();
  if (argc == 3 && strcmp(argv[1], "hash") == 0)
    return dbtool_hash(argv[2], CHECK_GUEST);
  if (argc == 4 && strcmp(argv[1], "hash") == 0 && strcmp(argv[2], "--kit") == 0)
    return dbtool_hash(argv[3], CHECK_KIT);
  if (argc == 3 && strcmp(argv[1], "fk") == 0)
    return dbtool_fk(argv[2]);
  if (argc == 4 && strcmp(argv[1], "hold") == 0)
    return dbtool_hold(argv[2], argv[3]);
  if (argc == 3 && strcmp(argv[1], "tx") == 0)
    return dbtool_tx(argv[2]);
  fprintf(stderr, "usage: dbtool kat | dbtool hash [--kit] FILE | dbtool fk DB | dbtool hold DB MS | dbtool tx DB\n");
  return 2;
}
