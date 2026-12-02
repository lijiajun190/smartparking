#ifndef PARKING_UI_H
#define PARKING_UI_H
#include "parking_status.h"
#include "app_events.h"
/* Four complete, space-padded lines; formatting has no hardware side effects. */
uint8_t parking_ui_format(char lines[4][17], uint32_t sensors, AppEventType event, const ParkingStatus *snapshot);
#endif
