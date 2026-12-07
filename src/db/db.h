/* The codebase database (S3 U2, design item 5, ruling Q-S3-2). db_open
 * opens or makes the SQLite file, runs PRAGMA foreign_keys = ON and reads it
 * back, and makes the schema of probe/sqlite-probe.c when user_version is 0
 * (then user_version = 1). The probe keeps its own copy as the S1 baseline. */
#ifndef ERRAND_DB_DB_H
#define ERRAND_DB_DB_H

#include "sqlite3.h"

#define DB_HASH_BYTES 32
#define DB_USER_VERSION 1
/* S3 U4, ruling Q-S3-9 (a): the wait for a lock before SQLITE_BUSY. */
#define DB_BUSY_MS 1000

/* S3 U4: DB_OPEN_WRITE opens or makes the file and makes the schema;
   DB_OPEN_READ opens an existing file read-only and writes nothing. */
typedef enum {
  DB_OPEN_WRITE,
  DB_OPEN_READ
} DbMode;

typedef enum {
  DB_OK,
  DB_ERR_OPEN,
  DB_ERR_PRAGMA,
  DB_ERR_FK_OFF,
  DB_ERR_SCHEMA,
  DB_ERR_VERSION
} DbStatus;

/* *OUT gets the handle on DB_OK and NULL on each other status. */
DbStatus db_open(sqlite3 **out, const char *path, DbMode mode);
/* The value of PRAGMA foreign_keys, or -1 when the read fails. */
int db_foreign_keys(sqlite3 *db);
/* The text of STATUS for a fault line. */
const char *db_status_text(DbStatus status);
void db_close(sqlite3 *db);

#endif
