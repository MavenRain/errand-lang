/* The export printer of langc (S3 U3, gate row (5)). `export DIR` reads the
 * named program definitions of the codebase database, decodes their tree
 * bytes (the inverse of tree_encode) and prints guest surface text to
 * DIR/program.lang: one `def NAME : TYPE := BODY` line for each name, in
 * hash-dependency order (rule R3). The binder names are fresh. A shape with
 * no guest surface form gives a JSON fault line and no file. The db holds no
 * domain decls: the domain is the embedded domain file. */
#ifndef ERRAND_DB_EXPORT_H
#define ERRAND_DB_EXPORT_H

#include <stdint.h>
#include <stdio.h>

#include "db/db.h"
#include "front/core.h"

/* Exports the program definitions of DB to DIR/program.lang. M is the
   checked domain with no program: its names are taken. Success: one JSON
   counts line on OUT, gives 0. A shape with no surface form or a bad row:
   one JSON fault line {"fault":"export","hash","name","constraint"} on OUT,
   gives 1. No memory or a write failure: gives 2. */
int export_program(sqlite3 *db, const Machine *m, Arena *arena, const char *dir, FILE *out);

/* notary-lang S3 U3 (Q-S3-6 (a)): export_program on the defs whose hash is
   one of the KEEP_COUNT hashes at KEEP (32 bytes each), into a malloc buffer
   TEXT of LEN bytes (the caller frees it). A ref to a def that is not kept
   prints its stored name. PRIVATE_NAMES receives a NULL-terminated list of
   temporary names given to anonymous dependencies, or NULL if none.
   Gives 0, 1 (one export fault line on OUT, TEXT NULL) or 2 (no memory,
   TEXT NULL). */
int export_text(sqlite3 *db, const Machine *m, Arena *arena, const unsigned char *keep, uint32_t keep_count, char **text, size_t *len, const char ***private_names, FILE *out);

/* Prints the 'type' defs row at TYPE_HASH into a malloc buffer TEXT of LEN
   bytes (the caller frees it). Gives 0 on success, 1 after one export fault
   line on OUT, or 2 on no memory. */
int export_type_text(sqlite3 *db, const Machine *m, Arena *arena, const unsigned char type_hash[32], char **text, size_t *len, FILE *out);

/* Exports named Type aliases (defs whose type tree is EX_UNIV) in dependency
   order into a malloc buffer TEXT of LEN bytes (the caller frees it). Skips
   unexportable or non-alias defs safely. Gives 0, 1 (database read error) or
   2 (no memory). */
int export_type_aliases(sqlite3 *db, const Machine *m, Arena *arena, char **text, size_t *len);

/* errand-lang S6 U7 (Q-S6-15 (a)): resolves ARG in DB and exports the
   transitive closure of its 'term' def in one read snapshot. ARG is an exact
   program name first. Else ARG must be 4 to 64 hex digits (any case) that
   are the prefix of the hash of exactly 1 'term' def. Each closure def gets
   exactly one name: ARG for an exact-name target, else the first stored
   name, else a fresh dbHash0, dbHash1, ... that no domain or DB name uses.
   Success: TEXT is a malloc buffer of LEN bytes (the caller frees it),
   ENTRY_NAME is the target name in ARENA, gives 1. Failure: one DB diag on
   DIAG (no output on stdout), TEXT NULL, gives 0. */
int db_export_target(sqlite3 *db, const Machine *domain, Arena *arena, const char *arg, char **out_text, size_t *out_len, const char **out_entry_name, Diag *diag);

#endif
