#ifndef GATEWAY_COMMANDS_H
#define GATEWAY_COMMANDS_H
#include "gateway_monitor.h"
#include "gateway_ota.h"
#include "mqtt_transport.h"

void gateway_commands_init(void);
void gateway_commands_connected(void);
void gateway_commands_invalidate(void);
void gateway_commands_disconnected(void);
uint32_t gateway_commands_session(void);
void gateway_commands_receive(const MqttMessage *message);
void gateway_commands_complete(const GwCommand *command, uint8_t result, uint8_t state);
bool gateway_commands_window(const GwMonitor *monitor, const OtaGatewayView *ota,
                             bool connected, uint32_t now, GwCommandWindow *copy);
bool gateway_commands_ack(GwCommandAck *ack);

/* Only GatewayUart calls these: pending commands have one execution owner. */
void gateway_commands_reset_pending(void);
void gateway_commands_poll(const GwMonitor *monitor, const OtaGatewayView *ota, uint32_t now);
bool gateway_commands_status(const GwMonitor *monitor, uint32_t now, GwFrame *request);
bool gateway_commands_reply(const GwMonitor *monitor, const GwFrame *frame, uint32_t now);
#endif
