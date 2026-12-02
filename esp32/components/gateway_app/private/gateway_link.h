#ifndef GATEWAY_LINK_H
#define GATEWAY_LINK_H
#include "gateway_monitor.h"
#include <stdbool.h>

void gateway_link_start(uint32_t session);
void gateway_link_snapshot(GwMonitor *copy, uint32_t *revision, uint32_t *dropped);
bool gateway_link_event(GwEvent *event);
#endif
