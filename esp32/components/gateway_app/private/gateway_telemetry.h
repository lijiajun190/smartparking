#ifndef GATEWAY_TELEMETRY_H
#define GATEWAY_TELEMETRY_H
#include <stdbool.h>

typedef enum {
    GATEWAY_TOPIC_STATUS, GATEWAY_TOPIC_SLOTS, GATEWAY_TOPIC_EVENT,
    GATEWAY_TOPIC_COMMAND, GATEWAY_TOPIC_ACK, GATEWAY_TOPIC_WINDOW,
    GATEWAY_TOPIC_OTA, GATEWAY_TOPIC_DIAGNOSTICS, GATEWAY_TOPIC_COUNT
} GatewayTopic;

bool gateway_telemetry_init(void);
const char *gateway_telemetry_topic(GatewayTopic topic);
const char *gateway_telemetry_will(void);
void gateway_telemetry_poll(bool connected);
#endif
