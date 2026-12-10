#include <stdint.h>
static uint64_t bad(void) { (void)malloc(8u); return 0u; }
