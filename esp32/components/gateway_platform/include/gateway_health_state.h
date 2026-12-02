#ifndef GATEWAY_HEALTH_STATE_H
#define GATEWAY_HEALTH_STATE_H
#include "gateway_health.h"
typedef struct { uint32_t tick[GATEWAY_HEALTH_COUNT], budget[GATEWAY_HEALTH_COUNT]; } GatewayHealthState;
void gateway_health_state_init(GatewayHealthState *state, uint32_t now);
void gateway_health_state_beat(GatewayHealthState *state, GatewayHealthTask task, uint32_t now);
int gateway_health_state_overdue(const GatewayHealthState *state, uint32_t now);
#endif
