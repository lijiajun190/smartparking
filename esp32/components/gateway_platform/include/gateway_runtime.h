#ifndef GATEWAY_RUNTIME_H
#define GATEWAY_RUNTIME_H
#include <stdbool.h>
#include <stdint.h>

bool gateway_runtime_init(void);
uint32_t gateway_millis(void);
uint32_t gateway_random(void);
void gateway_runtime_sample_resources(void);
#endif
