#include "gateway_settings.h"
#include "gateway_health_state.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) { printf("FAIL platform line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
static unsigned groups;
static void pass(const char *s) { groups++; printf("PASS %s\n", s); }
int main(void)
{
    GatewaySettings s = {"parking-f411-01", "", "", "", "", "", "", false, false, false, false};
    GatewayHealthState health;
    char long_ssid[34]; unsigned i;
    CHECK(!gateway_settings_check(&s));
    s.ssid = "hotspot"; s.mqtt_uri = "mqtt://192.168.1.2:1883"; CHECK(!gateway_settings_check(&s));
    s.commands = s.ota = s.key_configured = true;
    s.ota_url = "https://firmware.example.invalid/f411.pkg"; CHECK(!gateway_settings_check(&s));
    pass("UART-only, Wi-Fi/MQTT and existing placeholder OTA development profiles remain valid");
    s.release = true; CHECK(gateway_settings_check(&s));
    s.mqtt_uri = "mqtts://broker.garage.local:8883"; CHECK(gateway_settings_check(&s));
    s.ota_url = "https://firmware.garage.local/f411.pkg"; CHECK(!gateway_settings_check(&s));
    s.mqtt_uri = "mqtts://broker.EXAMPLE.invalid:8883"; CHECK(gateway_settings_check(&s));
    s.mqtt_uri = "mqtts://broker.example.invalid.:8883"; CHECK(gateway_settings_check(&s));
    s.mqtt_uri = "mqtts://[2001:db8::1]:8883"; CHECK(!gateway_settings_check(&s));
    pass("release checks require TLS and reject placeholder hosts while accepting local and IPv6 endpoints");
    s.mqtt_uri = "mqtts://"; CHECK(gateway_settings_check(&s));
    s.mqtt_uri = "mqtts://host:65536"; CHECK(gateway_settings_check(&s));
    s.mqtt_uri = "mqtts://host:abc"; CHECK(gateway_settings_check(&s));
    s.mqtt_uri = "mqtts://host:0"; CHECK(gateway_settings_check(&s));
    s.mqtt_uri = "mqtts://user:secret@host"; CHECK(gateway_settings_check(&s));
    s.mqtt_uri = "mqtts://host\n"; CHECK(gateway_settings_check(&s));
    s.mqtt_uri = "mqtts://host:8883"; CHECK(!gateway_settings_check(&s));
    pass("URI checks reject missing hosts, invalid ports, embedded credentials and control characters");
    s.key_configured = false; CHECK(gateway_settings_check(&s)); s.key_configured = true;
    s.commands = false; CHECK(gateway_settings_check(&s)); s.commands = true;
    s.ssid = ""; CHECK(gateway_settings_check(&s)); s.ssid = "hotspot";
    s.ota_url = "http://host/file"; CHECK(gateway_settings_check(&s)); s.ota_url = "https://host/file";
    s.device_id = "bad/id"; CHECK(gateway_settings_check(&s)); s.device_id = "valid-id";
    pass("incomplete command and OTA dependencies are rejected before hardware or tasks start");
    memset(long_ssid, 'x', 33); long_ssid[33] = 0; s.ssid = long_ssid; CHECK(gateway_settings_check(&s)); s.ssid = "hotspot";
    s.wifi_password = "short"; CHECK(gateway_settings_check(&s));
    s.wifi_password = "12345678"; CHECK(!gateway_settings_check(&s));
    pass("hotspot length and password validation reports configuration errors without revealing credentials");
    gateway_health_state_init(&health, 100);
    CHECK(gateway_health_state_overdue(&health, 30099) == -1 && gateway_health_state_overdue(&health, 30100) == 0);
    for (i = 0; i < GATEWAY_HEALTH_COUNT; i++) gateway_health_state_beat(&health, (GatewayHealthTask)i, 100);
    CHECK(gateway_health_state_overdue(&health, 5099) == -1 && gateway_health_state_overdue(&health, 5100) == GATEWAY_HEALTH_UART);
    pass("supervision grants startup time and detects a stopped UART even when other tasks remain alive");
    for (i = 0; i < 100; i++) {
        gateway_health_state_beat(&health, GATEWAY_HEALTH_UART, 100U + i * 1000U);
        gateway_health_state_beat(&health, GATEWAY_HEALTH_NETWORK, 100U + i * 1000U);
        gateway_health_state_beat(&health, GATEWAY_HEALTH_DOWNLOAD, 100U + i * 1000U);
        CHECK(gateway_health_state_overdue(&health, 100U + i * 1000U) == -1);
    }
    CHECK(gateway_health_state_overdue(&health, 104100) == GATEWAY_HEALTH_UART);
    pass("offline polling and idle download heartbeats remain healthy independent of link success");
    gateway_health_state_init(&health, 0xfffffff0U);
    for (i = 0; i < GATEWAY_HEALTH_COUNT; i++) gateway_health_state_beat(&health, (GatewayHealthTask)i, 0xfffffff0U);
    CHECK(gateway_health_state_overdue(&health, 10) == -1);
    CHECK(gateway_health_state_overdue(&health, 5000) == GATEWAY_HEALTH_UART);
    CHECK(gateway_health_state_overdue(&health, 0xffffffefU) == -1);
    pass("health deadlines handle tick wrap and a heartbeat newer than the sampled clock");
    printf("%u ESP32 platform groups passed\n", groups); return 0;
}
