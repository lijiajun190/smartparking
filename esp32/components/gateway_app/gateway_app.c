#include "gateway_app.h"
#include "gateway_commands.h"
#include "gateway_link.h"
#include "gateway_telemetry.h"
#include "gateway_runtime.h"
#include "wifi_station.h"
#include "gateway_health.h"
#include "gateway_settings.h"
#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include <inttypes.h>
#include <stdlib.h>

#ifndef CONFIG_PARKING_ENABLE_COMMANDS
#define CONFIG_PARKING_ENABLE_COMMANDS 0
#endif

static void wifi_changed(bool online)
{
    if (!online) {
        gateway_commands_invalidate();
        mqtt_transport_wifi_lost();
    }
}

static void mqtt_changed(bool online)
{
    if (online) {
        gateway_commands_connected();
        if (CONFIG_PARKING_ENABLE_COMMANDS)
            mqtt_transport_subscribe(gateway_telemetry_topic(GATEWAY_TOPIC_COMMAND), 1);
        ESP_LOGI("parking_gateway", "MQTT connected; maintenance commands %s",
                 CONFIG_PARKING_ENABLE_COMMANDS ? "enabled" : "disabled");
    } else gateway_commands_disconnected();
}

static void network_worker(void *argument)
{
    (void)argument;
    if (!gateway_config_validate()) { vTaskDelete(NULL); return; }
    if (!gateway_telemetry_init()) {
        ESP_LOGE("parking_gateway", "Invalid device ID; use 1..48 letters/digits/_/-");
        vTaskDelete(NULL); return;
    }
    if (!gateway_runtime_init()) { vTaskDelete(NULL); return; }
    gateway_health_start();
    gateway_commands_init();
    ota_gateway_init(gateway_commands_complete);
    uint32_t session = gateway_commands_session();
    gateway_link_start(session);
    if (wifi_station_init(wifi_changed)) {
        mqtt_transport_init(gateway_telemetry_topic(GATEWAY_TOPIC_STATUS), gateway_telemetry_will(),
                            mqtt_changed, gateway_commands_receive);
    }
    ESP_LOGI("parking_gateway", "Gateway UART1 TX=%d RX=%d, 115200 8N1; session=%" PRIu32,
             CONFIG_PARKING_UART_TX, CONFIG_PARKING_UART_RX, session);
    for (;;) {
        gateway_health_beat(GATEWAY_HEALTH_NETWORK);
        uint32_t now = gateway_millis();
        wifi_station_poll(now);
        mqtt_transport_poll(now, wifi_station_online());
        gateway_telemetry_poll(wifi_station_online() && mqtt_transport_online());
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}

void gateway_app_start(void)
{
    /* Explicit stack for JSON/network work instead of the SDK's small main-task stack. */
    if (xTaskCreate(network_worker, "GatewayNetwork", 8192, NULL, 4, NULL) != pdPASS) abort();
}
