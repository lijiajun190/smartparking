#ifndef GATEWAY_HEALTH_H
#define GATEWAY_HEALTH_H
#include <stdint.h>
typedef enum { GATEWAY_HEALTH_NETWORK, GATEWAY_HEALTH_UART, GATEWAY_HEALTH_DOWNLOAD, GATEWAY_HEALTH_COUNT } GatewayHealthTask;
void gateway_health_start(void);
void gateway_health_beat(GatewayHealthTask task);
#endif
