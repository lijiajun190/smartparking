#ifndef GATEWAY_DIAGNOSTICS_H
#define GATEWAY_DIAGNOSTICS_H
#include <stddef.h>
#include <stdint.h>
typedef enum {
    GD_UART_RX_BYTES, GD_UART_TX_BYTES, GD_UART_RX_ERRORS, GD_UART_TX_ERRORS,
    GD_WIFI_DISCONNECTS, GD_MQTT_CONNECTS, GD_MQTT_DISCONNECTS, GD_MQTT_ERRORS,
    GD_MQTT_PUBLISH_FAILURES, GD_COMMAND_ACK_DROPS, GD_DOWNLOAD_FAILURES,
    GD_DOWNLOAD_SUCCESSES, GD_COUNTER_COUNT
} GatewayDiagnosticCounter;
enum { GD_TASK_NETWORK, GD_TASK_UART, GD_TASK_DOWNLOAD, GD_TASK_HEALTH, GD_TASK_COUNT };
typedef struct {
    uint32_t counters[GD_COUNTER_COUNT], stack_bytes[GD_TASK_COUNT];
    uint32_t free_heap, minimum_heap, reset_reason, previous_stalled_task, last_download_error;
    uint32_t heartbeat_age_ms[3], health_failed_mask;
} GatewayDiagnostics;
void gateway_diagnostics_increment(GatewayDiagnosticCounter counter, uint32_t amount);
void gateway_diagnostics_stack(unsigned task, uint32_t bytes);
void gateway_diagnostics_resources(uint32_t free_heap, uint32_t minimum_heap);
void gateway_diagnostics_boot(uint32_t reset_reason, uint32_t previous_task);
void gateway_diagnostics_health(const uint32_t ticks[3], uint32_t now, uint32_t failed_mask);
void gateway_diagnostics_download(uint32_t error);
void gateway_diagnostics_read(GatewayDiagnostics *copy);
size_t gateway_diagnostics_json(char *out, size_t size, const GatewayDiagnostics *snapshot, uint32_t session, uint32_t now);
#endif
