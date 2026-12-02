#include "gateway_link.h"
#include "gateway_commands.h"
#include "gateway_runtime.h"
#include "uart_port.h"
#include "gateway_health.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include <stdlib.h>

static portMUX_TYPE monitor_lock = portMUX_INITIALIZER_UNLOCKED;
static GwMonitor monitor;
static uint32_t revision, mqtt_event_drops;
static QueueHandle_t event_queue;

void gateway_link_snapshot(GwMonitor *copy, uint32_t *version, uint32_t *dropped)
{
    portENTER_CRITICAL(&monitor_lock);
    *copy = monitor;
    if (version) *version = revision;
    if (dropped) *dropped = mqtt_event_drops;
    portEXIT_CRITICAL(&monitor_lock);
}

bool gateway_link_event(GwEvent *event) { return xQueueReceive(event_queue, event, 0) == pdTRUE; }

static void uart_worker(void *argument)
{
    GwParser parser = {0};
    GwFrame frame;
    GwMonitor local;
    uint8_t input[128], output[GW_MAX_FRAME];
    uint32_t last_poll = gateway_millis() - GW_POLL_INTERVAL_MS;
    (void)argument;
    gateway_link_snapshot(&local, NULL, NULL);
    for (;;) {
        gateway_health_beat(GATEWAY_HEALTH_UART);
        uint32_t now = gateway_millis();
        uint32_t session = gateway_commands_session();
        if (session != local.session) {
            gw_monitor_init(&local, session);
            last_poll = now - GW_POLL_INTERVAL_MS;
            gateway_commands_reset_pending();
        }
        OtaGatewayView ota;
        ota_gateway_view(&ota, now);
        gateway_commands_poll(&local, &ota, now);
        if (!ota.boot_active && (uint32_t)(now - last_poll) >= GW_POLL_INTERVAL_MS) {
            last_poll = now;
            gw_monitor_poll(&local, now, &frame);
            size_t size = gw_frame_encode(&frame, output, sizeof(output));
            if (uart_port_write(output, size) != (int)size)
                ESP_LOGW("parking_gateway", "UART request could not be queued");
        }
        int count = uart_port_read(input, sizeof(input), 10);
        for (int i = 0; i < count; i++) {
            now = gateway_millis();
            if (!gw_parser_push(&parser, input[i], now, &frame)) continue;
            GwFrame ota_reply;
            int handled = ota_gateway_frame(&frame, &ota_reply, now);
            if (handled) {
                if (handled == 2) {
                    size_t size = gw_frame_encode(&ota_reply, output, sizeof(output));
                    if (size) (void)uart_port_write(output, size);
                }
                continue;
            }
            if (gw_monitor_status(&local, &frame, now)) {
                ota_gateway_application(local.status.firmware);
                portENTER_CRITICAL(&monitor_lock);
                monitor = local; revision++;
                portEXIT_CRITICAL(&monitor_lock);
                if (gateway_commands_status(&local, now, &frame)) {
                    size_t size = gw_frame_encode(&frame, output, sizeof(output));
                    (void)uart_port_write(output, size);
                }
            } else {
                if (gateway_commands_reply(&local, &frame, now)) continue;
                GwEvent event;
                if (gw_monitor_event(&local, &frame, now, &event)) {
                    /* Notifications are best effort; never retain an offline backlog. */
                    if (!mqtt_transport_online() || xQueueSend(event_queue, &event, 0) != pdTRUE) {
                        portENTER_CRITICAL(&monitor_lock); mqtt_event_drops++; portEXIT_CRITICAL(&monitor_lock);
                    }
                }
            }
        }
    }
}

void gateway_link_start(uint32_t session)
{
    event_queue = xQueueCreate(8, sizeof(GwEvent));
    if (!event_queue) abort();
    gw_monitor_init(&monitor, session);
    uart_port_init();
    if (xTaskCreate(uart_worker, "GatewayUart", 4096, NULL, 5, NULL) != pdPASS) abort();
}
