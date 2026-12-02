#ifndef OTA_APP_H
#define OTA_APP_H
#include "parking_fsm.h"
#include "ota_format.h"
void ota_app_start(ParkingContext *context);
void ota_app_poll(ParkingContext *context, uint8_t motion_idle);
int ota_app_release(void);
uint8_t ota_app_install(ParkingContext *context, uint8_t motion_idle);
void ota_app_status(uint8_t *payload);
#endif
