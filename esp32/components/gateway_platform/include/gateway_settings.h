#ifndef GATEWAY_SETTINGS_H
#define GATEWAY_SETTINGS_H
#include <stdbool.h>
typedef struct {
    const char *device_id, *ssid, *wifi_password, *mqtt_uri, *mqtt_username, *mqtt_password, *ota_url;
    bool commands, ota, release, key_configured;
} GatewaySettings;
/* Pure validation: returns an error description, never credentials. */
const char *gateway_settings_check(const GatewaySettings *settings);
bool gateway_config_validate(void);
#endif
