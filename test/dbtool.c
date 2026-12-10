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
 *   dbtool target    run db_export_target unit tests in memory (S6 U7).
 *   dbtool collide DB
 *                    write a 2-row colliding-prefix DB at DB (hashes
 *                    aabb01.. named collideOne and aabb02.. unnamed, S6 U7).
 * A usage error gives exit 2. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "db/db.h"
#include "db/export.h"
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

/* ---- S6 U7 db_export_target tests and colliding-prefix fixture ---- */

static int dbtool_load_domain(Arena *arena, Machine *m, Diag *diag) {
  DeclList decls;
  arena_init(arena, (size_t)64 << 20);
  diag_init(diag);
  return front_load(arena, "domain", "", 0u, &decls, diag) &&
         check_program(arena, &decls, m, diag, CHECK_GUEST);
}

static int dbtool_add_src(sqlite3 *db, const char *src) {
  Arena arena;
  DeclList decls;
  Machine m;
  Diag diag;
  FILE *sink = fopen("/dev/null", "w");
  int ok = 0;
  if (sink == NULL) return 0;
  arena_init(&arena, (size_t)64 << 20);
  diag_init(&diag);
  if (front_load(&arena, "test.lang", src, strlen(src), &decls, &diag) &&
      check_program(&arena, &decls, &m, &diag, CHECK_GUEST)) {
    ok = store_add(db, &m, NULL, NULL, sink) == 0;
  } else {
    diag_print(&diag, stderr);
  }
  arena_release(&arena);
  fclose(sink);
  return ok;
}

static int dbtool_recheck_entry(const char *text, size_t len, const char *entry) {
  Arena arena;
  DeclList decls;
  Machine m;
  Diag diag;
  uint32_t i;
  int found = 0;
  arena_init(&arena, (size_t)64 << 20);
  diag_init(&diag);
  if (front_load(&arena, "export.lang", text, len, &decls, &diag) &&
      check_program(&arena, &decls, &m, &diag, CHECK_GUEST)) {
    for (i = 0; i < m.def_count; i++) {
      if (m.defs[i].origin == ORIGIN_PROGRAM && strcmp(m.defs[i].name, entry) == 0) {
        found = 1;
        break;
      }
    }
  } else {
    diag_print(&diag, stderr);
  }
  arena_release(&arena);
  return found;
}

static int dbtool_query_hex(sqlite3 *db, const char *sql, const char *name, char out[65]) {
  static const char HEX[] = "0123456789abcdef";
  sqlite3_stmt *st = NULL;
  const unsigned char *blob = NULL;
  int ok = sqlite3_prepare_v2(db, sql, -1, &st, NULL) == SQLITE_OK &&
           sqlite3_bind_text(st, 1, name, -1, SQLITE_STATIC) == SQLITE_OK &&
           sqlite3_step(st) == SQLITE_ROW;
  if (ok) {
    blob = sqlite3_column_blob(st, 0);
    ok = blob != NULL && sqlite3_column_bytes(st, 0) == DB_HASH_BYTES;
  }
  if (ok) {
    int i;
    for (i = 0; i < DB_HASH_BYTES; i++) {
      out[i * 2] = HEX[blob[i] >> 4];
      out[i * 2 + 1] = HEX[blob[i] & 0x0f];
    }
    out[64] = '\0';
  }
  sqlite3_finalize(st);
  return ok;
}

static void dbtool_mix_prefix(const char *hex, size_t len, char *out) {
  size_t i;
  for (i = 0; i < len; i++) {
    char c = hex[i];
    if ((i & 1u) == 0 && c >= 'a' && c <= 'f') c = (char)(c - 'a' + 'A');
    out[i] = c;
  }
  out[len] = '\0';
}

/* Encodes each program def in SRC (no cross-refs between them) and inserts it
   under SYNTH[k] with optional name NAMES[k] (NULL leaves the def unnamed). */
static int dbtool_insert_synth(sqlite3 *db, const char *src, const unsigned char (*synth)[DB_HASH_BYTES], const char *const *names, uint32_t want) {
  Arena arena;
  DeclList decls;
  Machine m;
  Diag diag;
  P2Params p;
  TreeRefs refs;
  unsigned char *hashes = NULL;
  unsigned char *known = NULL;
  uint32_t i;
  uint32_t k = 0;
  int ok = 0;
  arena_init(&arena, (size_t)64 << 20);
  diag_init(&diag);
  if (!front_load(&arena, "synth.lang", src, strlen(src), &decls, &diag) ||
      !check_program(&arena, &decls, &m, &diag, CHECK_GUEST)) {
    diag_print(&diag, stderr);
    arena_release(&arena);
    return 0;
  }
  hashes = calloc((size_t)m.def_count + 1u, TREE_HASH_BYTES);
  known = calloc((size_t)m.def_count + 1u, 1u);
  if (hashes == NULL || known == NULL) {
    free(hashes);
    free(known);
    arena_release(&arena);
    return 0;
  }
  p2_params(&p);
  refs.m = &m;
  refs.hashes = hashes;
  refs.known = known;
  refs.used = NULL;
  ok = sqlite3_exec(db, "BEGIN IMMEDIATE", NULL, NULL, NULL) == SQLITE_OK;
  for (i = 0; i < m.def_count && ok; i++) {
    StoreDef d;
    sqlite3_stmt *st = NULL;
    if (m.defs[i].origin != ORIGIN_PROGRAM) continue;
    if (k >= want) { ok = 0; break; }
    ok = store_hash_def(&d, &m, &p, &refs, hashes, known, i);
    if (ok) {
      ok = sqlite3_prepare_v2(db, "INSERT OR IGNORE INTO defs (hash, kind, tree, type_hash) VALUES (?1, 'type', ?2, NULL)", -1, &st, NULL) == SQLITE_OK &&
           sqlite3_bind_blob(st, 1, d.type_hash, DB_HASH_BYTES, SQLITE_STATIC) == SQLITE_OK &&
           sqlite3_bind_blob(st, 2, d.type.bytes, (int)d.type.len, SQLITE_STATIC) == SQLITE_OK &&
           sqlite3_step(st) == SQLITE_DONE;
      sqlite3_finalize(st);
      st = NULL;
    }
    if (ok) {
      ok = sqlite3_prepare_v2(db, "INSERT INTO defs (hash, kind, tree, type_hash) VALUES (?1, 'term', ?2, ?3)", -1, &st, NULL) == SQLITE_OK &&
           sqlite3_bind_blob(st, 1, synth[k], DB_HASH_BYTES, SQLITE_STATIC) == SQLITE_OK &&
           sqlite3_bind_blob(st, 2, d.term.bytes, (int)d.term.len, SQLITE_STATIC) == SQLITE_OK &&
           sqlite3_bind_blob(st, 3, d.type_hash, DB_HASH_BYTES, SQLITE_STATIC) == SQLITE_OK &&
           sqlite3_step(st) == SQLITE_DONE;
      sqlite3_finalize(st);
      st = NULL;
    }
    if (ok && names[k] != NULL) {
      ok = sqlite3_prepare_v2(db, "INSERT INTO names (namespace, name, hash) VALUES (?1, ?2, ?3)", -1, &st, NULL) == SQLITE_OK &&
           sqlite3_bind_text(st, 1, STORE_NAMESPACE, -1, SQLITE_STATIC) == SQLITE_OK &&
           sqlite3_bind_text(st, 2, names[k], -1, SQLITE_STATIC) == SQLITE_OK &&
           sqlite3_bind_blob(st, 3, synth[k], DB_HASH_BYTES, SQLITE_STATIC) == SQLITE_OK &&
           sqlite3_step(st) == SQLITE_DONE;
      sqlite3_finalize(st);
      st = NULL;
    }
    tree_buf_free(&d.term);
    tree_buf_free(&d.type);
    k++;
  }
  ok = ok && k == want;
  if (ok)
    ok = sqlite3_exec(db, "COMMIT", NULL, NULL, NULL) == SQLITE_OK;
  else
    sqlite3_exec(db, "ROLLBACK", NULL, NULL, NULL);
  free(hashes);
  free(known);
  arena_release(&arena);
  return ok;
}

static int dbtool_check_ok(const char *label, sqlite3 *db, const Machine *dom, const char *arg, const char *want_entry, const char *want_sub, const char *forbid_sub) {
  Arena arena;
  Diag diag;
  char *text = NULL;
  size_t len = 0;
  const char *entry = NULL;
  int ok;
  arena_init(&arena, (size_t)32 << 20);
  diag_init(&diag);
  ok = db_export_target(db, dom, &arena, arg, &text, &len, &entry, &diag);
  if (!ok || text == NULL || entry == NULL || diag.set) {
    fprintf(stderr, "FAIL %s: expected ok for '%s', got ok=%d diag=%s:%s\n",
            label, arg, ok, diag.code ? diag.code : "-", diag.msg);
    free(text);
    arena_release(&arena);
    return 0;
  }
  if (strcmp(entry, want_entry) != 0) {
    fprintf(stderr, "FAIL %s: entry want '%s', got '%s'\n", label, want_entry, entry);
    free(text);
    arena_release(&arena);
    return 0;
  }
  if (want_sub != NULL && strstr(text, want_sub) == NULL) {
    fprintf(stderr, "FAIL %s: exported text missing '%s'\n", label, want_sub);
    free(text);
    arena_release(&arena);
    return 0;
  }
  if (forbid_sub != NULL && strstr(text, forbid_sub) != NULL) {
    fprintf(stderr, "FAIL %s: exported text contains forbidden '%s'\n", label, forbid_sub);
    free(text);
    arena_release(&arena);
    return 0;
  }
  if (!dbtool_recheck_entry(text, len, want_entry)) {
    fprintf(stderr, "FAIL %s: exported text failed recheck for '%s'\n", label, want_entry);
    free(text);
    arena_release(&arena);
    return 0;
  }
  free(text);
  arena_release(&arena);
  return 1;
}

static int dbtool_check_fail(const char *label, sqlite3 *db, const Machine *dom, const char *arg, const char *want_msg) {
  Arena arena;
  Diag diag;
  char *text = NULL;
  size_t len = 0;
  const char *entry = NULL;
  int ok;
  arena_init(&arena, (size_t)32 << 20);
  diag_init(&diag);
  ok = db_export_target(db, dom, &arena, arg, &text, &len, &entry, &diag);
  if (ok || text != NULL || entry != NULL || !diag.set ||
      strcmp(diag.code, "DB") != 0 || strstr(diag.msg, want_msg) == NULL) {
    fprintf(stderr, "FAIL %s: expected fail '%s' for '%s', got ok=%d code=%s msg='%s'\n",
            label, want_msg, arg, ok, diag.code ? diag.code : "-", diag.msg);
    free(text);
    arena_release(&arena);
    return 0;
  }
  arena_release(&arena);
  return 1;
}

/* Unit tests for db_export_target (S6 U7, Q-S6-15 (a), Q-S6-16 (a), R6). */
static int dbtool_target(void) {
  static const char SRC_BASE[] =
    "def helper : Int := 7\n"
    "def mainVal : Int := intAdd helper 1\n"
    "def deadbeef : Int := 42\n"
    "def sumNat : Nat -> Int := fun (n : Nat) => fold (fun (acc : Int) => intAdd acc 1) 0 n\n"
    "def countList : List Bytes -> Int := fun (xs : List Bytes) => fold (fun (_ : Bytes) (acc : Int) => intAdd acc 1) 0 xs\n";
  static const char SRC_COLLIDE[] =
    "def alpha : Int := 11\n"
    "def beta : Int := 22\n"
    "def gamma : Int := 33\n";
  static const unsigned char COLLIDE_HASHES[3][DB_HASH_BYTES] = {
    {0xaa, 0xbb, 0x01},
    {0xaa, 0xbb, 0x02},
    {0xaa, 0xbb, 0x10}
  };
  static const char *const COLLIDE_NAMES[3] = {"alpha", NULL, "gamma"};
  static const char SRC_HIST_V1[] =
    "def sub : Int := 10\n"
    "def top : Int := intAdd sub 5\n";
  static const char SRC_HIST_V2[] =
    "def sub : Int := 20\n"
    "def top : Int := intAdd sub 9\n";
  static const char SRC_TAKE_HASH0[] =
    "def dbHash0 : Int := 99\n";
  static const char SRC_ALIAS[] =
    "def aliasZ : Int := 123\n"
    "def aliasA : Int := 123\n";
  Arena dom_arena;
  Machine dom;
  Diag dom_diag;
  sqlite3 *db = NULL;
  char hex[65];
  char hex2[65];
  char p4[5];
  char p5[6];
  char p7mix[8];
  char p8[9];
  char over65[66];
  int ok = 1;

  if (!dbtool_load_domain(&dom_arena, &dom, &dom_diag)) {
    diag_print(&dom_diag, stderr);
    arena_release(&dom_arena);
    return 1;
  }

  /* 1. Exact name, even/odd/mixed/full hex prefixes, refusals, foldNat/foldList. */
  if (db_open(&db, ":memory:", DB_OPEN_WRITE) != DB_OK || !dbtool_add_src(db, SRC_BASE)) {
    fprintf(stderr, "FAIL target setup base\n");
    if (db != NULL) db_close(db);
    arena_release(&dom_arena);
    return 1;
  }
  ok = ok && dbtool_check_ok("exact-name", db, &dom, "mainVal", "mainVal", "def helper", NULL);
  ok = ok && dbtool_check_ok("exact-beats-hex", db, &dom, "deadbeef", "deadbeef", "42", NULL);
  ok = ok && dbtool_check_ok("foldNat", db, &dom, "sumNat", "sumNat", "fold", NULL);
  ok = ok && dbtool_check_ok("foldList", db, &dom, "countList", "countList", "fold", NULL);
  if (!dbtool_query_hex(db, "SELECT hash FROM names WHERE namespace = 'program' AND name = ?1", "mainVal", hex)) {
    fprintf(stderr, "FAIL query mainVal hash\n");
    ok = 0;
  } else {
    memcpy(p4, hex, 4u); p4[4] = '\0';
    memcpy(p5, hex, 5u); p5[5] = '\0';
    dbtool_mix_prefix(hex, 7u, p7mix);
    ok = ok && dbtool_check_ok("hex-even-4", db, &dom, p4, "mainVal", "def mainVal", NULL);
    ok = ok && dbtool_check_ok("hex-odd-5", db, &dom, p5, "mainVal", "def mainVal", NULL);
    ok = ok && dbtool_check_ok("hex-mixed-7", db, &dom, p7mix, "mainVal", "def mainVal", NULL);
    ok = ok && dbtool_check_ok("hex-full-64", db, &dom, hex, "mainVal", "def mainVal", NULL);
  }
  ok = ok && dbtool_check_fail("short-3", db, &dom, "abc", "no definition with this name");
  ok = ok && dbtool_check_fail("empty", db, &dom, "", "no definition with this name");
  ok = ok && dbtool_check_fail("non-hex", db, &dom, "zzzz", "no definition with this name");
  memset(over65, 'a', 65u); over65[65] = '\0';
  ok = ok && dbtool_check_fail("over-64", db, &dom, over65, "no definition with this name");
  ok = ok && dbtool_check_fail("no-match", db, &dom, "ffffffff", "no definition matches hash prefix 'ffffffff'");
  if (!dbtool_query_hex(db, "SELECT d.type_hash FROM defs d JOIN names n ON d.hash = n.hash WHERE n.name = ?1", "mainVal", hex2)) {
    fprintf(stderr, "FAIL query type_hash\n");
    ok = 0;
  } else {
    memcpy(p8, hex2, 8u); p8[8] = '\0';
    ok = ok && dbtool_check_fail("type-row-ignored", db, &dom, p8, "no definition matches hash prefix");
  }
  db_close(db);
  db = NULL;

  /* 2. Deterministic colliding-prefix DB (aabb01, aabb02 unnamed, aabb10). */
  if (db_open(&db, ":memory:", DB_OPEN_WRITE) != DB_OK ||
      !dbtool_insert_synth(db, SRC_COLLIDE, COLLIDE_HASHES, COLLIDE_NAMES, 3u)) {
    fprintf(stderr, "FAIL target setup collide\n");
    if (db != NULL) db_close(db);
    arena_release(&dom_arena);
    return 1;
  }
  ok = ok && dbtool_check_fail("collide-aabb", db, &dom, "aabb", "ambiguous hash prefix 'aabb'");
  ok = ok && dbtool_check_fail("collide-AABB", db, &dom, "AABB", "ambiguous hash prefix 'AABB'");
  ok = ok && dbtool_check_fail("collide-odd-aabb0", db, &dom, "aabb0", "ambiguous hash prefix 'aabb0'");
  ok = ok && dbtool_check_ok("unique-odd-aabb1", db, &dom, "aabb1", "gamma", "33", NULL);
  ok = ok && dbtool_check_ok("unique-aabb01", db, &dom, "aabb01", "alpha", "11", NULL);
  ok = ok && dbtool_check_ok("unique-AaBb02-unnamed", db, &dom, "AaBb02", "dbHash0", "22", NULL);
  db_close(db);
  db = NULL;

  /* 3. Unnamed historical hash transitive closure (dbHash0 + dbHash1) and fresh-name skip. */
  if (db_open(&db, ":memory:", DB_OPEN_WRITE) != DB_OK || !dbtool_add_src(db, SRC_HIST_V1) ||
      !dbtool_query_hex(db, "SELECT hash FROM names WHERE namespace = 'program' AND name = ?1", "top", hex) ||
      !dbtool_add_src(db, SRC_HIST_V2)) {
    fprintf(stderr, "FAIL target setup history\n");
    if (db != NULL) db_close(db);
    arena_release(&dom_arena);
    return 1;
  }
  memcpy(p8, hex, 8u); p8[8] = '\0';
  ok = ok && dbtool_check_ok("hist-closure", db, &dom, p8, "dbHash0", "def dbHash1", "20");
  if (!dbtool_add_src(db, SRC_TAKE_HASH0)) {
    fprintf(stderr, "FAIL target add dbHash0\n");
    ok = 0;
  } else {
    ok = ok && dbtool_check_ok("hist-skip-taken", db, &dom, p8, "dbHash1", "def dbHash2", "def dbHash0");
  }
  db_close(db);
  db = NULL;

  /* 4. Multi-alias name: exact alias wins; hex prefix uses first alphabetical name. */
  if (db_open(&db, ":memory:", DB_OPEN_WRITE) != DB_OK || !dbtool_add_src(db, SRC_ALIAS) ||
      !dbtool_query_hex(db, "SELECT hash FROM names WHERE namespace = 'program' AND name = ?1", "aliasZ", hex) ||
      !dbtool_query_hex(db, "SELECT hash FROM names WHERE namespace = 'program' AND name = ?1", "aliasA", hex2)) {
    fprintf(stderr, "FAIL target setup alias\n");
    if (db != NULL) db_close(db);
    arena_release(&dom_arena);
    return 1;
  }
  if (strcmp(hex, hex2) != 0) {
    fprintf(stderr, "FAIL alias hashes differ\n");
    ok = 0;
  }
  memcpy(p8, hex, 8u); p8[8] = '\0';
  ok = ok && dbtool_check_ok("alias-exact-Z", db, &dom, "aliasZ", "aliasZ", "def aliasZ", "def aliasA");
  ok = ok && dbtool_check_ok("alias-exact-A", db, &dom, "aliasA", "aliasA", "def aliasA", "def aliasZ");
  ok = ok && dbtool_check_ok("alias-hex-first", db, &dom, p8, "aliasA", "def aliasA", "def aliasZ");
  db_close(db);

  arena_release(&dom_arena);
  if (ok) printf("dbtool target: passed\n");
  return ok ? 0 : 1;
}

/* Writes a 2-row colliding-prefix DB at PATH (aabb01.. named collideOne prints
   "one\n", aabb02.. unnamed prints "two\n") for gate CLI tests (S6 U7). */
static int dbtool_collide(const char *path) {
  static const char SRC_ENTRIES[] =
    "def collideOne : Entry :=\n"
    "  entryOf 0 0\n"
    "    (scriptBind (Result StdioErr Unit) ExitCode\n"
    "      (writeStdout b\"one\\n\")\n"
    "      (fun (_ : Result StdioErr Unit) => scriptPure ExitCode (exitCodeOf 0)))\n"
    "    (fun (_ : Interrupt) => exit ExitCode (exitCodeOf 130))\n"
    "def collideTwo : Entry :=\n"
    "  entryOf 0 0\n"
    "    (scriptBind (Result StdioErr Unit) ExitCode\n"
    "      (writeStdout b\"two\\n\")\n"
    "      (fun (_ : Result StdioErr Unit) => scriptPure ExitCode (exitCodeOf 0)))\n"
    "    (fun (_ : Interrupt) => exit ExitCode (exitCodeOf 130))\n";
  static const unsigned char HASHES[2][DB_HASH_BYTES] = {
    {0xaa, 0xbb, 0x01},
    {0xaa, 0xbb, 0x02}
  };
  static const char *const NAMES[2] = {"collideOne", NULL};
  sqlite3 *db = NULL;
  DbStatus status = db_open(&db, path, DB_OPEN_WRITE);
  int ok;
  if (status != DB_OK) {
    fprintf(stderr, "dbtool: %s: %s\n", path, db_status_text(status));
    return 1;
  }
  ok = dbtool_insert_synth(db, SRC_ENTRIES, HASHES, NAMES, 2u);
  db_close(db);
  return ok ? 0 : 1;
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
  if (argc == 2 && strcmp(argv[1], "target") == 0)
    return dbtool_target();
  if (argc == 3 && strcmp(argv[1], "collide") == 0)
    return dbtool_collide(argv[2]);
  fprintf(stderr, "usage: dbtool kat | dbtool hash [--kit] FILE | dbtool fk DB | dbtool hold DB MS | dbtool tx DB | dbtool target | dbtool collide DB\n");
  return 2;
}
