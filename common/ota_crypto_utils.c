#include <stdint.h>
#include <string.h>
#include <tinycrypt/utils.h>
/* SHA-256 only needs TinyCrypt's byte-fill helper. Keep this C89-compatible
 * adapter shared by the MCU and host tools; no cryptographic primitive changes. */
void _set(void *to, uint8_t value, unsigned int length) { memset(to, value, length); }
