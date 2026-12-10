/* The interface of the target back end. One file defines these names:
   src/c99.c (errand-lang S6 U3). Shared files get each target fact from
   here, never from #ifdef. */
#ifndef LANG_TARGET_H
#define LANG_TARGET_H

#include <stdio.h>

#include "ir.h"

extern const char target_name[];

/* Writes one `langc abi` line for FN: the name. Returns 1, or 0 after a
   message on ERR. */
int target_abi_line(const IrFunc *fn, FILE *out, FILE *err);

/* Writes the C99 source of PROG. Returns 1, or 0 after a message on ERR. */
int target_write(const IrProgram *prog, FILE *out, FILE *err);

#endif
