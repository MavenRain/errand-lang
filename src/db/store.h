/* The codebase writer of langc (S3 U3). `add` hashes the program definitions
 * of a checked Machine in declaration order and stores them in one
 * transaction. Ruling Q-S3-5: the def hash is p2_hash of the term bytes
 * followed by the 32-byte type hash, so alpha-equal bodies at one type share
 * a hash and one body at two types gets two defs rows. A ref in a tree
 * carries the def hash. The type tree is its own defs row (kind 'type',
 * hash = type_hash, type_hash NULL). */
#ifndef ERRAND_DB_STORE_H
#define ERRAND_DB_STORE_H

#include <stdint.h>
#include <stdio.h>

#include "db/db.h"
#include "db/poseidon2.h"
#include "db/tree.h"

/* The namespace of the names rows of program definitions. */
#define STORE_NAMESPACE "program"

/* The outside dependents of the hash ?1: the named defs that reach it over
   refs, stepping only through named hashes (design u3-recheck `## Rule`).
   ?2 is the namespace; the columns are name, hash. Shared with query.c
   (S3 U4, ruling Q-S3-10 (a)). */
#define STORE_DEPENDENTS_SQL \
  "WITH RECURSIVE dep(h) AS (SELECT r.from_hash FROM refs r JOIN names n ON n.hash = r.from_hash WHERE r.to_hash = ?1" \
  " UNION SELECT r.from_hash FROM refs r JOIN dep ON r.to_hash = dep.h JOIN names n ON n.hash = r.from_hash)" \
  " SELECT DISTINCT n.name, n.hash FROM names n JOIN dep ON n.hash = dep.h WHERE n.namespace = ?2"

/* The canonical bytes of one definition and the hash of its type. */
typedef struct {
  TreeBuf term;
  TreeBuf type;
  unsigned char type_hash[TREE_HASH_BYTES];
} StoreDef;

/* OUT = p2_hash(term bytes ++ TYPE_HASH). Gives 0 when there is no memory. */
int store_def_hash(unsigned char out[TREE_HASH_BYTES], const P2Params *p, const TreeBuf *term, const unsigned char type_hash[TREE_HASH_BYTES]);

/* Encodes and hashes program definition I. REFS points at HASHES and KNOWN.
   Gives 1 on success: then HASHES + I * 32 holds the def hash and KNOWN[I]
   is 1. The caller frees OUT->term and OUT->type in each case. */
int store_hash_def(StoreDef *out, Machine *m, const P2Params *p, const TreeRefs *refs, unsigned char *hashes, unsigned char *known, uint32_t i);

/* The re-check hook of store_add (ruling Q-S3-6 (a)). M is the checked file
   Machine. KEEP holds KEEP_COUNT def hashes (32 bytes each): the outside
   dependents of the repointed names (named defs that reach the old hash and
   whose name is not a program definition of M). The hook checks the file
   text followed by the export print of KEEP and gives that Machine, or gives
   NULL after it printed one JSON fault line on OUT. */
typedef Machine *(*StoreRecheck)(void *ctx, sqlite3 *db, const Machine *m, const unsigned char *keep, uint32_t keep_count, FILE *out);

/* TEXT as a JSON string on OUT (S3 U4: shared with query.c). */
void store_json(FILE *out, const char *text);

/* One class row: a constraint, its fault kind and its hint. A row matches a
   constraint that is equal to MATCH, or that starts with MATCH and a colon. */
typedef struct {
  const char *match;
  const char *kind;
  const char *hint;
} StoreFaultClass;

/* One JSON fault line
   {"fault":VERB,"hash","name","kind","constraint","hint"} on OUT (S3 U3,
   ruling Q-S3-4 (a)). VERB is "add", "export", "rename" or "query". KIND is
   "definition", "contract", "type constraint" or "db". HASH NULL gives an
   empty hash. */
void store_fault_line(FILE *out, const char *verb, const unsigned char *hash, const char *name, const char *kind, const char *constraint, const char *hint);

/* store_fault_line with the kind and the hint of the first of the COUNT ROWS
   that matches CONSTRAINT. No match gives the kind "db" and the hint
   FALLBACK. */
void store_fault_classed(FILE *out, const char *verb, const unsigned char *hash, const char *name, const char *constraint, const StoreFaultClass *rows, size_t count, const char *fallback);

/* Stores the program definitions of M in DB in one BEGIN IMMEDIATE ..
   COMMIT: a 'type' and a 'term' defs row, the refs of the term and the type,
   a names row, a checks row (kind 'typed') for each definition, and one
   txlog row. A name that points at another hash OLD is a repoint. With no
   outside dependents of OLD it moves. With outside dependents at a new type
   the add is refused ("new type repoint with dependents"); at the same type
   RECHECK(CTX, ..) gives the Machine to store (RECHECK NULL: refused,
   "repoint with dependents"). Success: one JSON counts line on OUT, gives 0.
   A failure: ROLLBACK, one JSON fault line on OUT, gives 1. */
int store_add(sqlite3 *db, Machine *m, StoreRecheck recheck, void *ctx, FILE *out);

/* The check hook of store_rename (ruling Q-S3-12 (a)). It runs after the
   UPDATE of the names row, in the same transaction, and checks the new name
   alone (S3 U3, ruling Q-S3-4 (a): the cost does not grow with the
   database). Gives 1 (accepted), 0 (refused: store_rename
   prints the fault "bad name") or -1 (the hook printed one JSON fault line
   on OUT). */
typedef int (*StoreNameCheck)(void *ctx, sqlite3 *db, FILE *out);

/* notary-lang S3 U4: renames the program name OLD to NEW_NAME in DB in one
   BEGIN IMMEDIATE .. COMMIT. Faults in this order, each one JSON fault line
   on OUT and exit 1: "no name" (OLD missing), "same name", "name taken",
   then CHECK refuses: "bad name". Success: one UPDATE of the names row, one
   txlog row (verb 'rename', names [OLD, NEW_NAME]), one JSON counts line on
   OUT, gives 0. Defs, refs and checks do not change. */
int store_rename(sqlite3 *db, const char *old, const char *new_name, StoreNameCheck check, void *ctx, FILE *out);

#endif
