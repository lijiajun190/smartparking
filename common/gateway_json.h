#ifndef GATEWAY_JSON_H
#define GATEWAY_JSON_H
#include "gateway_monitor.h"
/* Returns zero on truncation; caller must not publish a partial JSON object. */
size_t gw_json_status(char *out, size_t capacity, const GwMonitor *monitor, uint32_t now);
size_t gw_json_slots(char *out, size_t capacity, const GwMonitor *monitor, uint32_t now);
size_t gw_json_event(char *out, size_t capacity, uint32_t session, const GwEvent *event);
#endif
