#include "gateway_telemetry.h"
#include "gateway_commands.h"
#include "gateway_link.h"
#include "gateway_runtime.h"
#include "gateway_diagnostics.h"
#include "gateway_json.h"
#include "sdkconfig.h"
#include "esp_log.h"
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

static char topics[GATEWAY_TOPIC_COUNT][100];
static const char will[] = "{\"schema\":1,\"gateway_online\":false,\"state_valid\":false}";
static bool was_connected, previous_uart, previous_fresh;
static uint32_t last_publish, seen_revision, last_ota_publish, ota_revision;
static uint32_t last_diagnostics;
static const char *TAG = "parking_gateway";

bool gateway_telemetry_init(void)
{
    const char *id = CONFIG_PARKING_DEVICE_ID;
    size_t length = strlen(id);
    size_t i;
    if (!length || length > 48) return false;
    for (i = 0; i < length; i++) {
        char c = id[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-')) return false;
    }
    static const char *const suffixes[GATEWAY_TOPIC_COUNT] = {
        "status", "slots", "event", "command", "command_ack", "command_window", "ota/status", "diagnostics"
    };
    for (i = 0; i < GATEWAY_TOPIC_COUNT; i++)
        snprintf(topics[i], sizeof(topics[i]), "garage/%s/%s", id, suffixes[i]);
    last_publish = gateway_millis() - 1000U;
    last_ota_publish = gateway_millis() - 1000U;
    ota_revision = UINT32_MAX;
    last_diagnostics = gateway_millis() - 5000U;
    return true;
}

const char *gateway_telemetry_topic(GatewayTopic topic) { return topics[topic]; }
const char *gateway_telemetry_will(void) { return will; }

static void publish(GatewayTopic topic, const char *json, size_t size, int retain)
{
    if (!size) { ESP_LOGE(TAG, "JSON buffer too small"); return; }
    if (mqtt_transport_publish(topics[topic], json, size, retain) < 0)
        ESP_LOGW(TAG, "MQTT send failed; telemetry dropped");
}

void gateway_telemetry_poll(bool connected)
{
    char json[1536];
    GwMonitor copy;
    uint32_t current_revision, dropped;
    gateway_link_snapshot(&copy, &current_revision, &dropped);
    /* UART can publish a later tick while this task is preempted. */
    uint32_t now = gateway_millis();
    OtaGatewayView ota;
    ota_gateway_view(&ota, now);
    GwCommandWindow window;
    bool window_changed = gateway_commands_window(&copy, &ota, connected, now, &window);
    if (connected && window_changed) {
        size_t n = gw_json_window(json, sizeof(json), &window);
        publish(GATEWAY_TOPIC_WINDOW, json, n, 0);
    }
    if (connected && (ota.revision != ota_revision || (uint32_t)(now - last_ota_publish) >= 1000U)) {
        int n = snprintf(json, sizeof(json),
            "{\"gateway_session\":%lu,\"gateway_uptime_ms\":%lu,\"phase\":%lu,\"error\":%lu,"
            "\"offset\":%lu,\"total\":%lu,\"version\":%lu,\"staged\":%s,\"downloading\":%s,\"bootloader\":%s}",
            (unsigned long)copy.session, (unsigned long)now, (unsigned long)ota.phase, (unsigned long)ota.error,
            (unsigned long)ota.offset, (unsigned long)ota.total, (unsigned long)ota.version,
            ota.ready ? "true" : "false", ota.busy ? "true" : "false", ota.boot_active ? "true" : "false");
        if (n > 0 && (size_t)n < sizeof(json)) publish(GATEWAY_TOPIC_OTA, json, (size_t)n, 1);
        ota_revision = ota.revision; last_ota_publish = now;
    }
    GwCommandAck ack;
    while (gateway_commands_ack(&ack)) {
        if (connected) {
            size_t n = gw_json_ack(json, sizeof(json), &ack);
            publish(GATEWAY_TOPIC_ACK, json, n, 0);
        }
    }
    if (connected) {
        bool uart_online = gw_monitor_online(&copy, now);
        bool state_valid = gw_monitor_fresh(&copy, now);
        if (!was_connected || uart_online != previous_uart || state_valid != previous_fresh) {
            int n = snprintf(json, sizeof(json),
                "{\"schema\":1,\"type\":\"link\",\"gateway_session\":%lu,\"gateway_uptime_ms\":%lu,"
                "\"uart_online\":%s,\"state_valid\":%s}",
                (unsigned long)copy.session, (unsigned long)now,
                uart_online ? "true" : "false", state_valid ? "true" : "false");
            if (n > 0 && (size_t)n < sizeof(json)) publish(GATEWAY_TOPIC_EVENT, json, (size_t)n, 0);
        }
        previous_uart = uart_online; previous_fresh = state_valid;
        if (!was_connected || seen_revision != current_revision || (uint32_t)(now - last_publish) >= 1000) {
            gateway_link_snapshot(&copy, NULL, NULL);
            now = gateway_millis();
            size_t n = gw_json_status(json, sizeof(json), &copy, now);
            publish(GATEWAY_TOPIC_STATUS, json, n, 1);
            gateway_link_snapshot(&copy, NULL, NULL);
            now = gateway_millis();
            n = gw_json_slots(json, sizeof(json), &copy, now);
            publish(GATEWAY_TOPIC_SLOTS, json, n, 1);
            seen_revision = current_revision; last_publish = now;
        }
    }
    GwEvent event;
    while (gateway_link_event(&event)) {
        if (connected) {
            size_t n = gw_json_event(json, sizeof(json), copy.session, &event);
            publish(GATEWAY_TOPIC_EVENT, json, n, 0);
        }
    }
    if ((uint32_t)(now - last_publish) >= 1000 && !connected) {
        ESP_LOGI(TAG, "UART=%s state=%s age=%" PRIu32 "ms MQTT=offline event_drops=%" PRIu32,
                 gw_monitor_online(&copy, now) ? "online" : "offline",
                 gw_monitor_fresh(&copy, now) ? "fresh" : "invalid", gw_monitor_age(&copy, now), dropped);
        last_publish = now;
    }
    was_connected = connected;
    /* Optional diagnostics follow all command, status and event publication. */
    uint32_t diagnostic_now = gateway_millis();
    if ((uint32_t)(diagnostic_now - last_diagnostics) >= 5000U) {
        GatewayDiagnostics diagnostic;
        gateway_runtime_sample_resources();
        gateway_diagnostics_read(&diagnostic);
        size_t n = gateway_diagnostics_json(json, sizeof(json), &diagnostic, gateway_commands_session(), diagnostic_now);
        if (n) {
            if (connected) publish(GATEWAY_TOPIC_DIAGNOSTICS, json, n, 0);
            else ESP_LOGI(TAG, "DIAG %s", json);
        }
        last_diagnostics = diagnostic_now;
    }
}
