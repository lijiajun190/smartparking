#ifndef GATEWAY_PROTOCOL_H
#define GATEWAY_PROTOCOL_H
#include <stdint.h>
#include <stddef.h>

#define GW_VERSION 3U
#define GW_MAX_PAYLOAD 160U
#define GW_FRAME_OVERHEAD 16U
#define GW_MAX_FRAME (GW_MAX_PAYLOAD + GW_FRAME_OVERHEAD)
#define GW_PARSE_TIMEOUT_MS 100U
#define GW_POLL_INTERVAL_MS 200U
#define GW_REPLY_TIMEOUT_MS 500U
#define GW_LINK_TIMEOUT_MS 3000U
#define GW_STATUS_MAX_AGE_MS 1500U
#define GW_SLOT_COUNT 4U
#define GW_STATUS_BYTES 112U
#define GW_EVENT_BYTES 24U
#define GW_FIRMWARE_VERSION 0x00010800UL

enum { GW_MSG_POLL = 1, GW_MSG_STATUS = 2, GW_MSG_EVENT = 3, GW_MSG_COMMAND = 4, GW_MSG_COMMAND_ACK = 5 };
enum { GW_FLAG_READY = 1, GW_FLAG_PENDING = 2, GW_FLAG_RECONCILE = 4,
       GW_FLAG_STORAGE_FAULT = 8, GW_FLAG_MAINTENANCE = 16, GW_FLAG_UPGRADING = 32 };
enum { GW_QUALITY_NO_FEEDBACK, GW_QUALITY_VALID, GW_QUALITY_UNKNOWN,
       GW_QUALITY_OFFLINE, GW_QUALITY_STALE };

typedef struct {
    uint8_t type;
    uint16_t length;
    uint32_t sequence, session;
    uint8_t payload[GW_MAX_PAYLOAD];
} GwFrame;
typedef struct {
    uint8_t bytes[GW_MAX_FRAME];
    uint16_t used;
    uint32_t last_tick, errors;
} GwParser;
typedef struct {
    uint8_t occupied, source, quality, observed, time_uncertain;
    uint32_t input_age_ms, start_epoch;
} GwSlot;
typedef struct {
    uint32_t boot_id, firmware, sequence, tick, uptime_ms, age_ms, epoch, sensors;
    uint32_t event_drops, rx_errors;
    int32_t position[2];
    uint8_t state, phase, fault, flags, selected_slot, homed_mask;
    GwSlot slots[GW_SLOT_COUNT];
} GwStatus;
typedef struct {
    uint32_t boot_id, id, tick, quote_cents, quote_seconds;
    uint8_t kind, slot, fault;
} GwEvent;

uint16_t gw_crc16(const uint8_t *bytes, size_t length);
uint32_t gw_get_u32(const uint8_t *p);
void gw_put_u32(uint8_t *p, uint32_t value);
size_t gw_frame_encode(const GwFrame *frame, uint8_t *output, size_t capacity);
void gw_parser_reset(GwParser *parser);
/* One byte per call, bounded memory/work; output is valid only on return 1. */
uint8_t gw_parser_push(GwParser *parser, uint8_t byte, uint32_t now, GwFrame *output);
void gw_status_encode(const GwStatus *status, uint8_t *payload);
uint8_t gw_status_decode(GwStatus *status, const uint8_t *payload, size_t length);
void gw_event_encode(const GwEvent *event, uint8_t *payload);
uint8_t gw_event_decode(GwEvent *event, const uint8_t *payload, size_t length);
#endif
