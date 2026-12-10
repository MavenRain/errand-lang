/* The C99 back end: src/c99.c (errand-lang S6 U3). `langc build PROG -o OUT
   --c99`. */
#ifndef LANG_C99_H
#define LANG_C99_H

#include <stdio.h>

#include "ir.h"

/* Writes the C99 source of PROG on OUT. Returns 1, or 0 after a message on
   ERR. */
int c99_write(const IrProgram *prog, FILE *out, FILE *err);

/* Writes the library form of PROG on OUT: no driver, no stdio, and the
   external function errand_ir_call(K, ARGS, STATUS). Returns 1, or 0 after
   a message on ERR. */
int c99_write_lib(const IrProgram *prog, FILE *out, FILE *err);

#endif
