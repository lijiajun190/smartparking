#ifndef GATEWAY_OTA_H
#define GATEWAY_OTA_H
#include "gateway_command.h"
#include "ota_format.h"
#define PARKING_OTA_STATE_MAINTENANCE 9U
typedef struct {
    uint32_t phase, error, offset, total, version, boot_session, boot_tick, boot_version, revision;
    uint8_t ready, busy, boot_active;
} OtaGatewayView;
typedef void (*OtaPrepareResult)(const GwCommand *, uint8_t result, uint8_t state);
void ota_gateway_init(OtaPrepareResult result);
void ota_gateway_view(OtaGatewayView *view, uint32_t now);
int ota_gateway_frame(const GwFrame *input, GwFrame *reply, uint32_t now);
void ota_gateway_application(uint32_t version);
uint8_t ota_gateway_prepare(const GwCommand *command);
uint8_t ota_gateway_install_ready(uint32_t version);
int ota_gateway_enabled(void);
#endif
