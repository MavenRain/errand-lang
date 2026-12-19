#ifndef LANG_FRONT_IMPORTS_H
#define LANG_FRONT_IMPORTS_H

#include "front/front.h"

/* Append a CLI program and its imports after the prelude in OUT. */
int load_imports(Arena *arena, const char *source, const char *text, size_t len, DeclList *out, Diag *diag);

#endif
