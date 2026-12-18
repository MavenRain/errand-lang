/* The read verb of langc (S3 U4). See query.h. */
#include <stdlib.h>
#include <string.h>

#include "db/export.h"
#include "db/poseidon2.h"
#include "db/query.h"
#include "db/store.h"
#include "db/tree.h"
#include "front/front.h"

/* `langc --db DB_PATH query FORM ARG`: loads the domain, then opens the
   database read-only. Gives the exit code of the CLI. */
int query_guest(const char *db_path, Arena *arena, const char *form, const char *arg, Diag *diag, FILE *out) {
  DeclList decls;
  Machine m;
  sqlite3 *db = NULL;
  DbStatus status;
  int rc;
  if (!front_load(arena, form, "", 0u, &decls, diag) || !check_program(arena, &decls, &m, diag, CHECK_GUEST)) return 1;
  status = db_open(&db, db_path, DB_OPEN_READ);
  if (status != DB_OK) return diag_fail(diag, "DB", NULL, "%s: %s", db_path, db_status_text(status)) + 2;
  rc = query_run(db, &m, arena, CHECK_GUEST, form, arg, out);
  db_close(db);
  return rc;
}

/* The name ?1 in namespace ?2 with its hash and kind. */
#define QUERY_NAME_SQL \
  "SELECT n.name, n.hash, d.kind FROM names n JOIN defs d ON d.hash = n.hash WHERE n.name = ?1 AND n.namespace = ?2"
/* The defs row ?1 and its names in namespace ?2, sorted, as one row. */
#define QUERY_HASH_SQL \
  "SELECT d.hash, d.kind, d.type_hash, (SELECT json_group_array(n.name ORDER BY n.name) FROM names n" \
  " WHERE n.hash = d.hash AND n.namespace = ?2) FROM defs d WHERE d.hash = ?1"
/* The refs from ?1, each target with its name in namespace ?2 ('' for none). */
#define QUERY_REFS_SQL \
  "SELECT coalesce(n.name, ''), r.to_hash FROM refs r LEFT JOIN names n ON n.hash = r.to_hash AND n.namespace = ?2" \
  " WHERE r.from_hash = ?1 ORDER BY 1, 2"
/* Ruling Q-S3-10 (a): the transitive named dependents of ?1. */
#define QUERY_DEPENDENTS_SQL STORE_DEPENDENTS_SQL " ORDER BY n.name, n.hash"
/* Direct 1-hop named callers of ?1 in namespace ?2. */
#define QUERY_CALLERS_SQL \
  "SELECT n.name, r.from_hash FROM refs r JOIN names n ON n.hash = r.from_hash AND n.namespace = ?2" \
  " WHERE r.to_hash = ?1 ORDER BY n.name, r.from_hash"
/* Named term defs whose type_hash is ?1 in namespace ?2 (uses defs_type). */
#define QUERY_SIG_SQL \
  "SELECT n.name, d.hash FROM defs d CROSS JOIN names n ON n.hash = d.hash AND n.namespace = ?2" \
  " WHERE d.type_hash = ?1 AND d.kind = 'term' ORDER BY n.name, d.hash"
/* The txlog rows whose names array holds ?1, oldest first. */
#define QUERY_HISTORY_SQL \
  "SELECT t.id, t.verb, t.names, t.counts FROM txlog t" \
  " WHERE EXISTS (SELECT 1 FROM json_each(t.names) j WHERE j.value = ?1) ORDER BY t.id"

/* Context passed to query forms that print or check types. */
typedef struct {
  const Machine *m;
  Arena *arena;
  CheckMode mode;
} QueryCtx;

/* One bound value: a 32-byte blob when HASH is not NULL, else TEXT. */
typedef struct {
  const unsigned char *hash;
  const char *text;
} QueryArg;

/* Prints one result row of ST on OUT. */
typedef void (*QueryRow)(sqlite3_stmt *st, FILE *out);

/* One form: prints the lines of ARG on OUT; gives the exit code 0, 1 or 2. */
typedef int (*QueryForm)(sqlite3 *db, const QueryCtx *ctx, const char *arg, FILE *out);

/* The fault classes of query (S3 U3, ruling Q-S3-4 (a)). All other
   constraints are SQLite messages: the kind "db". */
static const StoreFaultClass QUERY_CLASSES[] = {
  {"no name", "definition", "check available names in the database"},
  {"bad hash", "definition", "pass a 64-character hex hash"},
  {"no def", "definition", "verify the hash exists in defs"},
  {"busy", "db", "retry after active writer commits"},
};

/* One query fault line on OUT (the shared formatter of store.h). */
static void query_fault(FILE *out, const unsigned char *hash, const char *name, const char *constraint) {
  store_fault_classed(out, "query", hash, name, constraint, QUERY_CLASSES, sizeof QUERY_CLASSES / sizeof QUERY_CLASSES[0], "check the database file and retry");
}

/* Column COL of ST as a JSON string of lowercase hex ("" for NULL). */
static void query_hex(FILE *out, sqlite3_stmt *st, int col) {
  const unsigned char *b = sqlite3_column_blob(st, col);
  int n = b != NULL ? sqlite3_column_bytes(st, col) : 0;
  int i;
  fputc('"', out);
  for (i = 0; i < n; i++)
    fprintf(out, "%02x", b[i]);
  fputc('"', out);
}

/* Column COL of ST as a JSON string ("" for NULL). */
static void query_text(FILE *out, sqlite3_stmt *st, int col) {
  const unsigned char *t = sqlite3_column_text(st, col);
  store_json(out, t != NULL ? (const char *)t : "");
}

/* Column COL of ST (JSON text as stored) as is ("null" for NULL). */
static void query_raw(FILE *out, sqlite3_stmt *st, int col) {
  const unsigned char *t = sqlite3_column_text(st, col);
  fputs(t != NULL ? (const char *)t : "null", out);
}

/* {"name":..,"hash":..,"kind":..} from the columns name, hash, kind. */
static void query_name_row(sqlite3_stmt *st, FILE *out) {
  fputs("{\"name\":", out);
  query_text(out, st, 0);
  fputs(",\"hash\":", out);
  query_hex(out, st, 1);
  fputs(",\"kind\":", out);
  query_text(out, st, 2);
  fputs("}\n", out);
}

/* {"hash":..,"kind":..,"type":..,"names":[..]} from the columns hash,
   kind, type_hash, names (a JSON array). */
static void query_def_row(sqlite3_stmt *st, FILE *out) {
  fputs("{\"hash\":", out);
  query_hex(out, st, 0);
  fputs(",\"kind\":", out);
  query_text(out, st, 1);
  fputs(",\"type\":", out);
  query_hex(out, st, 2);
  fputs(",\"names\":", out);
  query_raw(out, st, 3);
  fputs("}\n", out);
}

/* {"name":..,"hash":..} from the columns name, hash (refs, dependents). */
static void query_pair_row(sqlite3_stmt *st, FILE *out) {
  fputs("{\"name\":", out);
  query_text(out, st, 0);
  fputs(",\"hash\":", out);
  query_hex(out, st, 1);
  fputs("}\n", out);
}

/* {"id":N,"verb":..,"names":[..],"counts":{..}} (names, counts as stored). */
static void query_tx_row(sqlite3_stmt *st, FILE *out) {
  fprintf(out, "{\"id\":%lld,\"verb\":", (long long)sqlite3_column_int64(st, 0));
  query_text(out, st, 1);
  fputs(",\"names\":", out);
  query_raw(out, st, 2);
  fputs(",\"counts\":", out);
  query_raw(out, st, 3);
  fputs("}\n", out);
}

/* Prepares SQL, binds the N values of ARGS as ?1.., and calls ROW (when not
   NULL) for each result row. Gives the row count, or -1 after one fault
   line on OUT. */
static int query_rows(sqlite3 *db, const char *sql, const QueryArg *args, int n, QueryRow row, FILE *out) {
  sqlite3_stmt *st = NULL;
  int rc = sqlite3_prepare_v2(db, sql, -1, &st, NULL);
  int count = 0;
  int k;
  for (k = 0; k < n && rc == SQLITE_OK; k++)
    rc = args[k].hash != NULL ? sqlite3_bind_blob(st, k + 1, args[k].hash, DB_HASH_BYTES, SQLITE_STATIC)
                              : sqlite3_bind_text(st, k + 1, args[k].text, -1, SQLITE_STATIC);
  for (rc = rc == SQLITE_OK ? sqlite3_step(st) : rc; rc == SQLITE_ROW; rc = sqlite3_step(st)) {
    if (row != NULL) row(st, out);
    count++;
  }
  if (rc != SQLITE_DONE)
    query_fault(out, NULL, "", (sqlite3_errcode(db) & 0xff) == SQLITE_BUSY ? "busy" : sqlite3_errmsg(db));
  sqlite3_finalize(st);
  return rc == SQLITE_DONE ? count : -1;
}

/* HASH gets the 32 bytes of TEXT when TEXT is 64 hex chars (either case).
   Gives 1 if valid 64 hex, else 0 without printing a fault. */
static int query_is_hex64(const char *text, unsigned char hash[DB_HASH_BYTES]) {
  static const char digits[] = "0123456789abcdef0123456789ABCDEF";
  size_t i;
  if (strlen(text) != 2u * DB_HASH_BYTES) return 0;
  memset(hash, 0, DB_HASH_BYTES);
  for (i = 0; i < 2u * DB_HASH_BYTES; i++) {
    const char *d = strchr(digits, text[i]);
    if (text[i] == '\0' || d == NULL) return 0;
    hash[i / 2u] = (unsigned char)((hash[i / 2u] << 4) | ((d - digits) % 16));
  }
  return 1;
}

/* HASH gets the 32 bytes of TEXT (64 hex chars, either case), and the defs
   row of HASH must exist. Gives 1, or 0 after one fault line on OUT. */
static int query_hash_arg(sqlite3 *db, const char *text, unsigned char hash[DB_HASH_BYTES], FILE *out) {
  QueryArg arg = {hash, NULL};
  int rows;
  if (!query_is_hex64(text, hash)) {
    query_fault(out, NULL, "", "bad hash");
    return 0;
  }
  rows = query_rows(db, "SELECT 1 FROM defs WHERE hash = ?1", &arg, 1, NULL, out);
  if (rows == 0) query_fault(out, hash, "", "no def");
  return rows > 0;
}

/* Resolves ARG as a 64-hex hash in defs or a name in names into HASH.
   Gives 1, or 0 after one fault line on OUT. */
static int query_resolve_arg(sqlite3 *db, const char *arg, unsigned char hash[DB_HASH_BYTES], FILE *out) {
  sqlite3_stmt *st = NULL;
  int rc;
  if (query_is_hex64(arg, hash)) {
    QueryArg a = {hash, NULL};
    int rows = query_rows(db, "SELECT 1 FROM defs WHERE hash = ?1", &a, 1, NULL, out);
    if (rows == 0) query_fault(out, hash, "", "no def");
    return rows > 0;
  }
  rc = sqlite3_prepare_v2(db, "SELECT hash FROM names WHERE namespace = ?1 AND name = ?2", -1, &st, NULL);
  if (rc == SQLITE_OK) rc = sqlite3_bind_text(st, 1, STORE_NAMESPACE, -1, SQLITE_STATIC);
  if (rc == SQLITE_OK) rc = sqlite3_bind_text(st, 2, arg, -1, SQLITE_STATIC);
  if (rc == SQLITE_OK) rc = sqlite3_step(st);
  if (rc == SQLITE_ROW) {
    const void *b = sqlite3_column_blob(st, 0);
    int n = sqlite3_column_bytes(st, 0);
    if (b != NULL && n == DB_HASH_BYTES) {
      memcpy(hash, b, DB_HASH_BYTES);
      sqlite3_finalize(st);
      return 1;
    }
    sqlite3_finalize(st);
    query_fault(out, NULL, arg, "bad defs row");
    return 0;
  }
  if (rc == SQLITE_DONE) {
    sqlite3_finalize(st);
    query_fault(out, NULL, arg, "no name");
    return 0;
  }
  query_fault(out, NULL, arg, (sqlite3_errcode(db) & 0xff) == SQLITE_BUSY ? "busy" : sqlite3_errmsg(db));
  sqlite3_finalize(st);
  return 0;
}

/* Prints 32 bytes as a JSON string of lowercase hex. */
static void query_hex_bytes(FILE *out, const unsigned char hash[DB_HASH_BYTES]) {
  int i;
  fputc('"', out);
  for (i = 0; i < DB_HASH_BYTES; i++)
    fprintf(out, "%02x", hash[i]);
  fputc('"', out);
}

/* A form on a HASH arg: the hash check, then SQL with ?1 = the hash and
   ?2 = the namespace, ROW for each row. */
static int query_on_hash(sqlite3 *db, const char *arg, const char *sql, QueryRow row, FILE *out) {
  unsigned char hash[DB_HASH_BYTES];
  QueryArg args[2] = {{hash, NULL}, {NULL, STORE_NAMESPACE}};
  return query_hash_arg(db, arg, hash, out) && query_rows(db, sql, args, 2, row, out) >= 0 ? 0 : 1;
}

static int query_name(sqlite3 *db, const QueryCtx *ctx, const char *arg, FILE *out) {
  QueryArg args[2] = {{NULL, arg}, {NULL, STORE_NAMESPACE}};
  int rows = query_rows(db, QUERY_NAME_SQL, args, 2, query_name_row, out);
  (void)ctx;
  if (rows == 0) query_fault(out, NULL, arg, "no name");
  return rows > 0 ? 0 : 1;
}

static int query_hash(sqlite3 *db, const QueryCtx *ctx, const char *arg, FILE *out) {
  (void)ctx;
  return query_on_hash(db, arg, QUERY_HASH_SQL, query_def_row, out);
}

static int query_refs(sqlite3 *db, const QueryCtx *ctx, const char *arg, FILE *out) {
  (void)ctx;
  return query_on_hash(db, arg, QUERY_REFS_SQL, query_pair_row, out);
}

static int query_dependents(sqlite3 *db, const QueryCtx *ctx, const char *arg, FILE *out) {
  (void)ctx;
  return query_on_hash(db, arg, QUERY_DEPENDENTS_SQL, query_pair_row, out);
}

static int query_history(sqlite3 *db, const QueryCtx *ctx, const char *arg, FILE *out) {
  QueryArg args[1] = {{NULL, arg}};
  (void)ctx;
  return query_rows(db, QUERY_HISTORY_SQL, args, 1, query_tx_row, out) >= 0 ? 0 : 1;
}

static int query_callers(sqlite3 *db, const QueryCtx *ctx, const char *arg, FILE *out) {
  unsigned char hash[DB_HASH_BYTES];
  QueryArg args[2] = {{hash, NULL}, {NULL, STORE_NAMESPACE}};
  (void)ctx;
  return query_resolve_arg(db, arg, hash, out) && query_rows(db, QUERY_CALLERS_SQL, args, 2, query_pair_row, out) >= 0 ? 0 : 1;
}

static int query_type(sqlite3 *db, const QueryCtx *ctx, const char *arg, FILE *out) {
  unsigned char hash[DB_HASH_BYTES];
  unsigned char type_hash[DB_HASH_BYTES];
  sqlite3_stmt *st = NULL;
  char *names_json = NULL;
  char *type_text = NULL;
  size_t type_len = 0u;
  int rc;
  if (!query_resolve_arg(db, arg, hash, out)) return 1;
  rc = sqlite3_prepare_v2(db, QUERY_HASH_SQL, -1, &st, NULL);
  if (rc == SQLITE_OK) rc = sqlite3_bind_blob(st, 1, hash, DB_HASH_BYTES, SQLITE_STATIC);
  if (rc == SQLITE_OK) rc = sqlite3_bind_text(st, 2, STORE_NAMESPACE, -1, SQLITE_STATIC);
  if (rc == SQLITE_OK) rc = sqlite3_step(st);
  if (rc != SQLITE_ROW) {
    if (rc == SQLITE_DONE)
      query_fault(out, hash, "", "no def");
    else
      query_fault(out, hash, "", (sqlite3_errcode(db) & 0xff) == SQLITE_BUSY ? "busy" : sqlite3_errmsg(db));
    sqlite3_finalize(st);
    return 1;
  }
  {
    const char *kind = (const char *)sqlite3_column_text(st, 1);
    const void *th = sqlite3_column_blob(st, 2);
    int th_len = sqlite3_column_bytes(st, 2);
    const char *names_col = (const char *)sqlite3_column_text(st, 3);
    int kind_ok = 0;
    if (kind != NULL && strcmp(kind, "type") == 0) {
      memcpy(type_hash, hash, DB_HASH_BYTES);
      kind_ok = 1;
    } else if (kind != NULL && strcmp(kind, "term") == 0 && th != NULL && th_len == DB_HASH_BYTES) {
      memcpy(type_hash, th, DB_HASH_BYTES);
      kind_ok = 1;
    }
    if (kind_ok) {
      const char *ns = names_col != NULL ? names_col : "[]";
      names_json = arena_strndup(ctx->arena, ns, strlen(ns));
    }
    sqlite3_finalize(st);
    if (!kind_ok) {
      query_fault(out, hash, "", "bad defs row");
      return 1;
    }
    if (names_json == NULL) return 2;
  }
  rc = export_type_text(db, ctx->m, ctx->arena, type_hash, &type_text, &type_len, out);
  (void)type_len;
  if (rc != 0) return rc;
  fputs("{\"hash\":", out);
  query_hex_bytes(out, hash);
  fputs(",\"type_hash\":", out);
  query_hex_bytes(out, type_hash);
  fputs(",\"type\":", out);
  store_json(out, type_text);
  fputs(",\"names\":", out);
  fputs(names_json, out);
  fputs("}\n", out);
  free(type_text);
  return 0;
}

/* Prints one bad-signature fault line on OUT from DIAG. Gives 1. */
static int query_sig_fault(FILE *out, const Diag *diag) {
  char constraint[192];
  const char *code = diag->code != NULL ? diag->code : "ERROR";
  const char *hint = diag->msg[0] != '\0' ? diag->msg : "invalid type signature";
  snprintf(constraint, sizeof constraint, "bad signature: %s", code);
  store_fault_line(out, "query", NULL, "", "type constraint", constraint, hint);
  return 1;
}

/* Checks signature ARG against the domain and DB Type aliases, quotes and
   hashes its normalized type into SIG_HASH. Gives 0, 1 (fault printed) or 2. */
static int query_sig_hash(sqlite3 *db, const QueryCtx *ctx, const char *arg, unsigned char sig_hash[DB_HASH_BYTES], FILE *out) {
  char *aliases = NULL;
  size_t aliases_len = 0u;
  Machine m2;
  Diag sig_diag;
  const Value *val;
  const Core *quoted;
  TreeBuf buf;
  TreeRefs refs;
  P2Params p2;
  int rc;
  int have_m2 = 0;

  rc = export_type_aliases(db, ctx->m, ctx->arena, &aliases, &aliases_len);
  if (rc == 2) return 2;
  if (rc != 0) {
    query_fault(out, NULL, "", (sqlite3_errcode(db) & 0xff) == SQLITE_BUSY ? "busy" : sqlite3_errmsg(db));
    return 1;
  }
  if (aliases_len > 0u) {
    DeclList decls;
    Diag alias_diag;
    diag_init(&alias_diag);
    if (front_load(ctx->arena, "db:aliases", aliases, aliases_len, &decls, &alias_diag)
        && check_program(ctx->arena, &decls, &m2, &alias_diag, ctx->mode)) {
      have_m2 = 1;
    }
  }
  if (!have_m2) m2 = *ctx->m;

  diag_init(&sig_diag);
  m2.diag = &sig_diag;
  m2.fuel = EVAL_FUEL_STEPS;
  m2.depth = 0u;
  val = check_type_text(&m2, "signature", arg, strlen(arg), ctx->mode);
  quoted = val == NULL ? NULL : quote_value(&m2, 0u, val);
  if (quoted == NULL) {
    free(aliases);
    return query_sig_fault(out, &sig_diag);
  }
  tree_buf_init(&buf);
  refs.m = &m2;
  refs.hashes = NULL;
  refs.known = NULL;
  refs.used = NULL;
  tree_encode(&buf, &refs, quoted);
  free(aliases);
  if (buf.failed) {
    tree_buf_free(&buf);
    store_fault_line(out, "query", NULL, "", "type constraint", "bad signature: ENCODE", "cannot encode signature type");
    return 1;
  }
  p2_params(&p2);
  p2_hash(sig_hash, &p2, buf.bytes, buf.len);
  tree_buf_free(&buf);
  return 0;
}

static int query_find_by_sig(sqlite3 *db, const QueryCtx *ctx, const char *arg, FILE *out) {
  unsigned char sig_hash[DB_HASH_BYTES];
  QueryArg args[2] = {{sig_hash, NULL}, {NULL, STORE_NAMESPACE}};
  int rc = query_sig_hash(db, ctx, arg, sig_hash, out);
  if (rc != 0) return rc;
  return query_rows(db, QUERY_SIG_SQL, args, 2, query_pair_row, out) >= 0 ? 0 : 1;
}

static const struct {
  const char *word;
  QueryForm form;
} QUERY_FORMS[] = {
  {"name", query_name},
  {"hash", query_hash},
  {"refs", query_refs},
  {"dependents", query_dependents},
  {"history", query_history},
  {"callers", query_callers},
  {"type", query_type},
  {"find-by-signature", query_find_by_sig},
};

static QueryForm query_find(const char *word) {
  size_t i;
  for (i = 0; i < sizeof QUERY_FORMS / sizeof QUERY_FORMS[0]; i++)
    if (strcmp(QUERY_FORMS[i].word, word) == 0) return QUERY_FORMS[i].form;
  return NULL;
}

int query_form_known(const char *form) {
  return query_find(form) != NULL;
}

int query_run(sqlite3 *db, const Machine *m, Arena *arena, CheckMode mode, const char *form, const char *arg, FILE *out) {
  QueryForm run = query_find(form);
  QueryCtx ctx;
  if (run == NULL) return 2;
  ctx.m = m;
  ctx.arena = arena;
  ctx.mode = mode;
  return run(db, &ctx, arg, out);
}
