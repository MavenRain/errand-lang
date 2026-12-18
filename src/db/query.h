/* The read verb of langc (S3 U4, design u4-design `## query`):
 * `langc [--kit] [--db PATH] query FORM ARG` on a database opened read-only.
 * The forms: name NAME, hash HASH, refs HASH, dependents HASH, history NAME,
 * callers ARG, type ARG, find-by-signature SIG. HASH is 64 hex chars in
 * either case; callers and type accept a name or a 64-hex hash. Output
 * (ruling Q-S3-8 (a)): one JSON object per line, lowercase hex, lists sorted
 * by name then hash; an empty list prints no line and exits 0. */
#ifndef ERRAND_DB_QUERY_H
#define ERRAND_DB_QUERY_H

#include <stdio.h>

#include "db/db.h"
#include "front/check.h"

/* 1 when FORM is one of the 8 query forms, else 0. */
int query_form_known(const char *form);

/* Shared by the stdio and HTTP tools. Check the guest domain, run the
   query on a read-only handle and close it before the next request. */
int query_guest(const char *db_path, Arena *arena, const char *form, const char *arg, Diag *diag, FILE *out);

/* Runs FORM with ARG on DB and prints the lines on OUT. M is the checked
   domain Machine and MODE is CHECK_GUEST or CHECK_KIT. Gives 0 (ok, also for
   an empty list), 1 (one JSON fault line on OUT) or 2 (FORM is not known or
   no memory). */
int query_run(sqlite3 *db, const Machine *m, Arena *arena, CheckMode mode, const char *form, const char *arg, FILE *out);

#endif
