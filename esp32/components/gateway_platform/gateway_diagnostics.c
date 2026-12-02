#include "gateway_diagnostics.h"
#include "freertos/FreeRTOS.h"
#include <stdio.h>

static GatewayDiagnostics diagnostics;
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static uint32_t saturate(uint32_t value, uint32_t add) { return UINT32_MAX - value < add ? UINT32_MAX : value + add; }
void gateway_diagnostics_increment(GatewayDiagnosticCounter counter, uint32_t amount)
{
    if ((unsigned)counter >= GD_COUNTER_COUNT) return;
    portENTER_CRITICAL(&lock);
    diagnostics.counters[counter] = saturate(diagnostics.counters[counter], amount);
    portEXIT_CRITICAL(&lock);
}
void gateway_diagnostics_stack(unsigned task, uint32_t bytes)
{
    if (task >= GD_TASK_COUNT) return;
    portENTER_CRITICAL(&lock); diagnostics.stack_bytes[task] = bytes; portEXIT_CRITICAL(&lock);
}
void gateway_diagnostics_resources(uint32_t free_heap, uint32_t minimum_heap)
{
    portENTER_CRITICAL(&lock);
    diagnostics.free_heap = free_heap; diagnostics.minimum_heap = minimum_heap;
    portEXIT_CRITICAL(&lock);
}
void gateway_diagnostics_boot(uint32_t reset_reason, uint32_t previous_task)
{
    portENTER_CRITICAL(&lock);
    diagnostics.reset_reason = reset_reason; diagnostics.previous_stalled_task = previous_task;
    portEXIT_CRITICAL(&lock);
}
void gateway_diagnostics_download(uint32_t error)
{
    unsigned counter = error ? GD_DOWNLOAD_FAILURES : GD_DOWNLOAD_SUCCESSES;
    portENTER_CRITICAL(&lock);
    diagnostics.last_download_error = error;
    diagnostics.counters[counter] = saturate(diagnostics.counters[counter], 1);
    portEXIT_CRITICAL(&lock);
}
void gateway_diagnostics_health(const uint32_t ticks[3], uint32_t now, uint32_t failed_mask)
{
    unsigned i;
    portENTER_CRITICAL(&lock);
    for (i = 0; i < 3; i++) {
        int32_t elapsed = (int32_t)(now - ticks[i]);
        diagnostics.heartbeat_age_ms[i] = elapsed < 0 ? 0 : (uint32_t)elapsed;
    }
    diagnostics.health_failed_mask = failed_mask;
    portEXIT_CRITICAL(&lock);
}
void gateway_diagnostics_read(GatewayDiagnostics *copy)
{
    if (!copy) return;
    portENTER_CRITICAL(&lock); *copy = diagnostics; portEXIT_CRITICAL(&lock);
}
size_t gateway_diagnostics_json(char *out, size_t size, const GatewayDiagnostics *s, uint32_t session, uint32_t now)
{
    int n;
    if (!out || !size) return 0;
    out[0] = '\0';
    if (!s) return 0;
    n = snprintf(out, size,
        "{\"schema\":1,\"source\":\"esp32\",\"gateway_session\":%lu,\"gateway_uptime_ms\":%lu,"
        "\"reset_reason\":%lu,\"previous_stalled_task\":%lu,\"heap_free_bytes\":%lu,\"heap_min_bytes\":%lu,"
        "\"stack_min_bytes\":[%lu,%lu,%lu,%lu],\"uart_rx_bytes\":%lu,\"uart_tx_bytes\":%lu,"
        "\"uart_rx_errors\":%lu,\"uart_tx_errors\":%lu,\"wifi_disconnects\":%lu,\"mqtt_connects\":%lu,"
        "\"mqtt_disconnects\":%lu,\"mqtt_errors\":%lu,\"mqtt_publish_failures\":%lu,\"command_ack_drops\":%lu,"
        "\"download_failures\":%lu,\"download_successes\":%lu,\"last_download_error\":%lu,"
        "\"heartbeat_age_ms\":[%lu,%lu,%lu],\"health_failed_mask\":%lu}",
        (unsigned long)session, (unsigned long)now, (unsigned long)s->reset_reason, (unsigned long)s->previous_stalled_task,
        (unsigned long)s->free_heap, (unsigned long)s->minimum_heap,
        (unsigned long)s->stack_bytes[0], (unsigned long)s->stack_bytes[1], (unsigned long)s->stack_bytes[2], (unsigned long)s->stack_bytes[3],
        (unsigned long)s->counters[0], (unsigned long)s->counters[1], (unsigned long)s->counters[2], (unsigned long)s->counters[3],
        (unsigned long)s->counters[4], (unsigned long)s->counters[5], (unsigned long)s->counters[6], (unsigned long)s->counters[7],
        (unsigned long)s->counters[8], (unsigned long)s->counters[9], (unsigned long)s->counters[10], (unsigned long)s->counters[11],
        (unsigned long)s->last_download_error, (unsigned long)s->heartbeat_age_ms[0],
        (unsigned long)s->heartbeat_age_ms[1], (unsigned long)s->heartbeat_age_ms[2], (unsigned long)s->health_failed_mask);
    if (n < 0 || (size_t)n >= size) { out[0] = '\0'; return 0; }
    return (size_t)n;
}
