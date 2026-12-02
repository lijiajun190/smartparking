#ifndef GATEWAY_MONITOR_H
#define GATEWAY_MONITOR_H
#include "gateway_protocol.h"
typedef struct {
    GwStatus status;
    uint32_t session, request, sent_tick, received_tick, last_event;
    uint8_t have_status, replied;
} GwMonitor;
void gw_monitor_init(GwMonitor *monitor, uint32_t session);
void gw_monitor_poll(GwMonitor *monitor, uint32_t now, GwFrame *frame);
uint8_t gw_monitor_status(GwMonitor *monitor, const GwFrame *frame, uint32_t now);
uint8_t gw_monitor_event(GwMonitor *monitor, const GwFrame *frame, uint32_t now, GwEvent *event);
uint8_t gw_monitor_online(const GwMonitor *monitor, uint32_t now);
uint32_t gw_monitor_age(const GwMonitor *monitor, uint32_t now);
uint8_t gw_monitor_fresh(const GwMonitor *monitor, uint32_t now);
#endif
