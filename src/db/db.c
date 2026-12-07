/* The codebase database (S3 U2). See db.h. */
#include <stddef.h>

#include "db/db.h"

/* The schema of probe/sqlite-probe.c lines 15-34, in one transaction with
 * the user_version write. */
static const char DB_SCHEMA[] =
  "CREATE TABLE defs (hash BLOB PRIMARY KEY CHECK (typeof(hash) = 'blob' AND length(hash) = 32),"
  "  kind TEXT NOT NULL CHECK (kind IN ('term','type','test','contract','proof')),"
  "  tree BLOB NOT NULL,"
  "  type_hash BLOB CHECK (type_hash IS NULL OR"
  "    (typeof(type_hash) = 'blob' AND length(type_hash) = 32))) WITHOUT ROWID;"
  "CREATE TABLE refs (from_hash BLOB NOT NULL REFERENCES defs(hash),"
  "  to_hash BLOB NOT NULL REFERENCES defs(hash),"
  "  PRIMARY KEY (from_hash, to_hash)) WITHOUT ROWID;"
  "CREATE TABLE names (namespace TEXT NOT NULL, name TEXT NOT NULL,"
  "  hash BLOB NOT NULL REFERENCES defs(hash),"
  "  PRIMARY KEY (namespace, name)) WITHOUT ROWID;"
  "CREATE TABLE checks (hash BLOB NOT NULL REFERENCES defs(hash),"
  "  kind TEXT NOT NULL CHECK (kind IN ('typed','test','contract','law')),"
  "  verdict TEXT NOT NULL, cost INTEGER NOT NULL,"
  "  PRIMARY KEY (hash, kind)) WITHOUT ROWID;"
  "CREATE TABLE txlog (id INTEGER PRIMARY KEY,"
  "  verb TEXT NOT NULL CHECK (verb IN ('add','rename')), names TEXT NOT NULL,"
  "  repointed TEXT NOT NULL, new_hashes TEXT NOT NULL, counts TEXT NOT NULL);"
  "CREATE INDEX defs_type ON defs(type_hash);"
  "PRAGMA user_version = 1;";

/* The integer of the one-row PRAGMA SQL, or -1 when the read fails. */
static int db_pragma_int(sqlite3 *db, const char *sql) {
  sqlite3_stmt *stmt = NULL;
  int value = -1;
  if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) return -1;
  if (sqlite3_step(stmt) == SQLITE_ROW) value = sqlite3_column_int(stmt, 0);
  return sqlite3_finalize(stmt) == SQLITE_OK ? value : -1;
}

int db_foreign_keys(sqlite3 *db) {
  return db_pragma_int(db, "PRAGMA foreign_keys");
}

/* Makes the schema when the file is new (user_version 0). DB_OPEN_READ
   writes no schema: user_version 0 there is DB_ERR_VERSION. */
static DbStatus db_schema(sqlite3 *db, DbMode mode) {
  int version = db_pragma_int(db, "PRAGMA user_version");
  if (version == DB_USER_VERSION) return DB_OK;
  if (version != 0 || mode == DB_OPEN_READ) return DB_ERR_VERSION;
  if (sqlite3_exec(db, "BEGIN IMMEDIATE", NULL, NULL, NULL) != SQLITE_OK) return DB_ERR_SCHEMA;
  /* Another writer may have made the schema while this connection waited. */
  version = db_pragma_int(db, "PRAGMA user_version");
  DbStatus status = DB_OK;
  if (version == 0 && sqlite3_exec(db, DB_SCHEMA, NULL, NULL, NULL) != SQLITE_OK)
    status = DB_ERR_SCHEMA;
  if (version != 0 && version != DB_USER_VERSION) status = DB_ERR_VERSION;
  if (status == DB_OK && sqlite3_exec(db, "COMMIT", NULL, NULL, NULL) == SQLITE_OK) return DB_OK;
  sqlite3_exec(db, "ROLLBACK", NULL, NULL, NULL);
  return status == DB_OK ? DB_ERR_SCHEMA : status;
}

/* Ruling Q-S3-9 (a): the busy timeout comes before the pragmas. */
static DbStatus db_setup(sqlite3 *db, DbMode mode) {
  sqlite3_busy_timeout(db, DB_BUSY_MS);
  if (sqlite3_exec(db, "PRAGMA foreign_keys = ON", NULL, NULL, NULL) != SQLITE_OK) return DB_ERR_PRAGMA;
  if (db_foreign_keys(db) != 1) return DB_ERR_FK_OFF;
  return db_schema(db, mode);
}

DbStatus db_open(sqlite3 **out, const char *path, DbMode mode) {
  sqlite3 *db = NULL;
  DbStatus status = DB_ERR_OPEN;
  int flags = mode == DB_OPEN_READ ? SQLITE_OPEN_READONLY : SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE;
  *out = NULL;
  if (sqlite3_open_v2(path, &db, flags, NULL) == SQLITE_OK)
    status = db_setup(db, mode);
  if (status != DB_OK) {
    sqlite3_close(db);
    return status;
  }
  *out = db;
  return DB_OK;
}

const char *db_status_text(DbStatus status) {
  switch (status) {
    case DB_OK: return "ok";
    case DB_ERR_OPEN: return "open failed";
    case DB_ERR_PRAGMA: return "PRAGMA foreign_keys = ON failed";
    case DB_ERR_FK_OFF: return "foreign_keys does not read back 1";
    case DB_ERR_SCHEMA: return "schema failed";
    case DB_ERR_VERSION: return "unknown user_version";
  }
  return "unknown status";
}

void db_close(sqlite3 *db) {
  sqlite3_close(db);
}
