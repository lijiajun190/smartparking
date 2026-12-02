#ifndef GATEWAY_LINK_H
#define GATEWAY_LINK_H
#include <stdint.h>
#include "parking_fsm.h"
uint8_t gateway_link_init(void);
/* ISR only queues one byte; all parsing and HAL error recovery run in GatewayTask. */
void gateway_receive_complete(void);
void gateway_receive_error(void);
void gateway_link_process(void);
void gateway_parking_poll(ParkingContext *context, uint8_t motion_idle);
void gateway_notice(const ParkingContext *context, uint8_t kind);
uint32_t gateway_stack_words(void);
#endif
