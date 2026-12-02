#include "mqtt_transport.h"
#include "gateway_health.h"
#include "gateway_diagnostics.h"
#include "sdkconfig.h"
#include "mqtt_client.h"
#include "esp_crt_bundle.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include <stdlib.h>
#include <string.h>

#define MQTT_UP BIT0
#define MQTT_RETRY BIT1
static esp_mqtt_client_handle_t mqtt;
static EventGroupHandle_t state;
static MqttStateChanged notify;
static MqttMessageReceived receive;
static bool started;
static uint32_t retry_delay = 1000, retry_due;
static const char *TAG = "parking_gateway";

static void mqtt_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg; (void)base;
    if (id == MQTT_EVENT_CONNECTED) {
        gateway_diagnostics_increment(GD_MQTT_CONNECTS, 1);
        /* Reset the application session before exposing the new connection. */
        if (notify) notify(true);
        xEventGroupSetBits(state, MQTT_UP);
    } else if (id == MQTT_EVENT_DISCONNECTED || id == MQTT_EVENT_ERROR) {
        gateway_diagnostics_increment(id == MQTT_EVENT_ERROR ? GD_MQTT_ERRORS : GD_MQTT_DISCONNECTS, 1);
        if (notify) notify(false);
        xEventGroupClearBits(state, MQTT_UP);
        xEventGroupSetBits(state, MQTT_RETRY);
    } else if (id == MQTT_EVENT_DATA && receive) {
        esp_mqtt_event_handle_t event = data;
        MqttMessage message = {
            .topic = event->topic, .topic_len = (size_t)event->topic_len,
            .data = event->data, .data_len = (size_t)event->data_len,
            .total_data_len = (size_t)event->total_data_len,
            .current_data_offset = (size_t)event->current_data_offset,
            .retain = event->retain,
        };
        receive(&message);
    }
}

void mqtt_transport_init(const char *status_topic, const char *will,
                         MqttStateChanged changed, MqttMessageReceived received)
{
    notify = changed; receive = received;
    state = xEventGroupCreate();
    if (!state) abort();
    if (!CONFIG_PARKING_MQTT_URI[0]) {
        ESP_LOGI(TAG, "No Broker configured: UART and Wi-Fi only"); return;
    }
    bool tls = strncmp(CONFIG_PARKING_MQTT_URI, "mqtts://", 8) == 0;
    if (!tls && strncmp(CONFIG_PARKING_MQTT_URI, "mqtt://", 7) != 0) {
        ESP_LOGE(TAG, "Broker URI must use mqtt:// or mqtts://"); return;
    }
    esp_mqtt_client_config_t config = {
        .broker.address.uri = CONFIG_PARKING_MQTT_URI,
        .broker.verification.crt_bundle_attach = tls ? esp_crt_bundle_attach : NULL,
        .credentials.client_id = CONFIG_PARKING_DEVICE_ID,
        .credentials.username = CONFIG_PARKING_MQTT_USERNAME[0] ? CONFIG_PARKING_MQTT_USERNAME : NULL,
        .credentials.authentication.password = CONFIG_PARKING_MQTT_PASSWORD[0] ? CONFIG_PARKING_MQTT_PASSWORD : NULL,
        .session.keepalive = 15,
        .session.last_will = { .topic = status_topic, .msg = will, .qos = 1, .retain = 1 },
        .network.disable_auto_reconnect = true,
        .network.timeout_ms = 3000,
        .buffer.size = 2048,
        .outbox.limit = 4096,
    };
    mqtt = esp_mqtt_client_init(&config);
    if (!mqtt) abort();
    ESP_ERROR_CHECK(esp_mqtt_client_register_event(mqtt, ESP_EVENT_ANY_ID, mqtt_event, NULL));
}

bool mqtt_transport_online(void) { return state && (xEventGroupGetBits(state) & MQTT_UP); }
void mqtt_transport_wifi_lost(void) { if (state) xEventGroupClearBits(state, MQTT_UP); }

void mqtt_transport_poll(uint32_t now, bool wifi_online)
{
    if (!state) return;
    EventBits_t bits = xEventGroupGetBits(state);
    if (bits & MQTT_RETRY) {
        xEventGroupClearBits(state, MQTT_RETRY);
        retry_due = now + retry_delay;
        retry_delay = retry_delay < 16000U ? retry_delay * 2U : 30000U;
    }
    if (mqtt && wifi_online && !(bits & MQTT_UP) && (int32_t)(now - retry_due) >= 0) {
        esp_err_t result = started ? esp_mqtt_client_reconnect(mqtt) : esp_mqtt_client_start(mqtt);
        if (result == ESP_OK) started = true;
        else xEventGroupSetBits(state, MQTT_RETRY);
        retry_due = now + 30000;
    }
    if (wifi_online && (bits & MQTT_UP)) retry_delay = 1000;
}

int mqtt_transport_subscribe(const char *topic, int qos)
{
    return mqtt ? esp_mqtt_client_subscribe(mqtt, topic, qos) : -1;
}

int mqtt_transport_publish(const char *topic, const char *data, size_t size, int retain)
{
    gateway_health_beat(GATEWAY_HEALTH_NETWORK);
    /* Finite socket timeout; no telemetry retry outbox. Called by GatewayNetwork. */
    int result = mqtt ? esp_mqtt_client_publish(mqtt, topic, data, (int)size, 0, retain) : -1;
    if (result < 0) gateway_diagnostics_increment(GD_MQTT_PUBLISH_FAILURES, 1);
    return result;
}
