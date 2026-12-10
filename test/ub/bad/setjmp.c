#include <stdint.h>
static uint64_t bad(void) { (void)setjmp(0u); return 0u; }
