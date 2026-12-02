#ifndef PARKING_MAINTENANCE_H
#define PARKING_MAINTENANCE_H
#include "parking_fsm.h"
#include "gateway_command.h"
/* ParkingTask only. idle must include the active and queued motion checks. */
uint8_t parking_maintenance_command(ParkingContext *context, uint8_t action, uint8_t idle);
#endif
