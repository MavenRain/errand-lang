#include <stdint.h>
static uint64_t bad(uint64_t x, uint64_t d, uint64_t e) { return e == 0u ? 0u : x / d; }
