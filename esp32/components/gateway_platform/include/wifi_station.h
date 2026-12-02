#ifndef WIFI_STATION_H
#define WIFI_STATION_H
#include <stdbool.h>
#include <stdint.h>

typedef void (*WifiStateChanged)(bool online);
bool wifi_station_init(WifiStateChanged changed);
void wifi_station_poll(uint32_t now);
bool wifi_station_online(void);
#endif
