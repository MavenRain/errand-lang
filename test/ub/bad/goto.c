#include <stdint.h>
static uint64_t bad(void) { goto end; end: return 0u; }
