#ifndef GATEWAY_COMMAND_H
#define GATEWAY_COMMAND_H
#include "gateway_protocol.h"
#define GW_COMMAND_BYTES 24U
#define GW_ACK_BYTES 16U
#define GW_COMMAND_WINDOW_MS 5000U
#define GW_COMMAND_JSON_MAX 256U
enum { GW_ACTION_ENTER = 1, GW_ACTION_EXIT = 2, GW_ACTION_OTA_PREPARE = 3, GW_ACTION_OTA_INSTALL = 4 };
typedef enum {
    GW_CMD_PENDING, GW_CMD_OK, GW_CMD_DISABLED, GW_CMD_MALFORMED,
    GW_CMD_SESSION, GW_CMD_EXPIRED, GW_CMD_OFFLINE, GW_CMD_RETAINED,
    GW_CMD_REPLAY, GW_CMD_CONFLICT, GW_CMD_BUSY, GW_CMD_STATE,
    GW_CMD_EMERGENCY, GW_CMD_INPUT, GW_CMD_FAULT, GW_CMD_TIMEOUT,
    GW_CMD_RESULT_COUNT
} GwCommandResult;
typedef struct {
    uint32_t id, session, challenge, boot_id, ttl_ms;
    uint8_t action;
    uint16_t remaining_ms;
} GwCommand;
typedef struct { uint32_t id, session; uint8_t action, result, state; } GwCommandAck;
typedef struct { uint32_t session, challenge, boot_id, issued_tick; uint8_t valid, recovery; } GwCommandWindow;
typedef struct { GwCommand command; GwCommandAck ack; uint8_t have; } GwCommandLedger;
typedef struct { char text[GW_COMMAND_JSON_MAX]; uint16_t used, total; uint8_t active; } GwCommandBuffer;
/* Returns 1 complete, 0 incomplete, -1 invalid; offsets must be contiguous. */
int gw_command_fragment(GwCommandBuffer *buffer, const char *data, size_t length, size_t total, size_t offset);
uint8_t gw_command_parse(GwCommand *command, const char *json, size_t length);
void gw_command_encode(const GwCommand *command, uint8_t *payload);
uint8_t gw_command_decode(GwCommand *command, const uint8_t *payload, size_t length);
void gw_ack_encode(const GwCommandAck *ack, uint8_t *payload);
uint8_t gw_ack_decode(GwCommandAck *ack, const uint8_t *payload, size_t length);
GwCommandResult gw_command_validate(const GwCommandWindow *window, const GwCommand *command, uint32_t now);
uint16_t gw_command_budget(const GwCommandWindow *window, const GwCommand *command, uint32_t now);
/* One monotonically increasing command ID per session; duplicates return the saved result. */
uint8_t gw_command_begin(GwCommandLedger *ledger, const GwCommand *command, GwCommandAck *ack);
void gw_command_finish(GwCommandLedger *ledger, uint8_t result, uint8_t state);
size_t gw_json_ack(char *out, size_t capacity, const GwCommandAck *ack);
size_t gw_json_window(char *out, size_t capacity, const GwCommandWindow *window);
const char *gw_command_result_name(uint8_t result);
#endif
