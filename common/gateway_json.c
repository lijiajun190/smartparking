#include "gateway_json.h"
#include <stdio.h>
#include <stdarg.h>

static size_t append(char *out, size_t capacity, size_t used, const char *format, ...)
{
    int size;
    va_list args;
    if (used >= capacity) return capacity;
    va_start(args, format); size = vsnprintf(out + used, capacity - used, format, args); va_end(args);
    if (size < 0 || (size_t)size >= capacity - used) return capacity;
    return used + (size_t)size;
}
static size_t complete(char *out, size_t capacity, size_t used)
{
    if (used < capacity) return used;
    if (capacity) out[0] = 0;
    return 0;
}
size_t gw_json_status(char *out, size_t capacity, const GwMonitor *m, uint32_t now)
{
    const GwStatus *s = &m->status;
    size_t n = append(out, capacity, 0,
        "{\"schema\":1,\"gateway_online\":true,\"gateway_session\":%lu,\"gateway_uptime_ms\":%lu,"
        "\"uart_online\":%s,\"state_valid\":%s,\"main_boot_id\":%lu,\"firmware\":%lu,"
        "\"snapshot_sequence\":%lu,\"main_tick\":%lu,\"main_uptime_ms\":%lu,\"state_age_ms\":%lu,"
        "\"epoch\":%lu,\"state\":%u,\"phase\":%u,\"fault\":%u,\"flags\":%u,"
        "\"selected_slot\":%u,\"sensors\":%lu,\"homed_mask\":%u,\"position\":[%ld,%ld],"
        "\"event_drops\":%lu,\"uart_errors\":%lu}",
        (unsigned long)m->session, (unsigned long)now,
        gw_monitor_online(m, now) ? "true" : "false", gw_monitor_fresh(m, now) ? "true" : "false",
        (unsigned long)s->boot_id, (unsigned long)s->firmware, (unsigned long)s->sequence,
        (unsigned long)s->tick, (unsigned long)s->uptime_ms, (unsigned long)gw_monitor_age(m, now),
        (unsigned long)s->epoch, s->state, s->phase, s->fault, s->flags, s->selected_slot,
        (unsigned long)s->sensors, s->homed_mask, (long)s->position[0], (long)s->position[1],
        (unsigned long)s->event_drops, (unsigned long)s->rx_errors);
    return complete(out, capacity, n);
}
size_t gw_json_slots(char *out, size_t capacity, const GwMonitor *m, uint32_t now)
{
    static const char *names[] = { "NO_FEEDBACK", "VALID", "UNKNOWN", "OFFLINE", "STALE" };
    unsigned i;
    uint8_t fresh = gw_monitor_fresh(m, now);
    uint32_t elapsed = now - m->received_tick;
    size_t n = append(out, capacity, 0,
        "{\"schema\":1,\"gateway_session\":%lu,\"gateway_uptime_ms\":%lu,\"main_boot_id\":%lu,"
        "\"snapshot_sequence\":%lu,\"state_valid\":%s,\"state_age_ms\":%lu,\"slots\":[",
        (unsigned long)m->session, (unsigned long)now, (unsigned long)m->status.boot_id,
        (unsigned long)m->status.sequence, fresh ? "true" : "false", (unsigned long)gw_monitor_age(m, now));
    for (i = 0; i < GW_SLOT_COUNT; i++) {
        const GwSlot *slot = &m->status.slots[i];
        uint32_t age = slot->input_age_ms;
        unsigned quality = m->have_status ? slot->quality : GW_QUALITY_UNKNOWN;
        uint8_t available;
        /* Freshness of individual observations also ages while UART is silent. */
        age = UINT32_MAX - age < elapsed ? UINT32_MAX : age + elapsed;
        if (quality == GW_QUALITY_VALID && (!fresh || age > 250U)) quality = GW_QUALITY_STALE;
        available = fresh && m->status.flags == GW_FLAG_READY && !m->status.fault &&
            m->status.homed_mask == 3 && !slot->occupied &&
            (quality == GW_QUALITY_NO_FEEDBACK || (quality == GW_QUALITY_VALID && !slot->observed));
        n = append(out, capacity, n,
            "%s{\"id\":%u,\"record_occupied\":%s,\"source\":%u,\"quality\":\"%s\","
            "\"observed_occupied\":%s,\"input_age_ms\":%lu,\"available\":%s,\"time_uncertain\":%s,\"start_epoch\":%lu}",
            i ? "," : "", i, m->have_status ? (slot->occupied ? "true" : "false") : "null",
            slot->source, names[quality <= GW_QUALITY_STALE ? quality : GW_QUALITY_UNKNOWN],
            quality == GW_QUALITY_VALID ? (slot->observed ? "true" : "false") : "null",
            (unsigned long)age, available ? "true" : "false", slot->time_uncertain ? "true" : "false",
            (unsigned long)slot->start_epoch);
    }
    n = append(out, capacity, n, "]}");
    return complete(out, capacity, n);
}
size_t gw_json_event(char *out, size_t capacity, uint32_t session, const GwEvent *e)
{
    size_t n = append(out, capacity, 0,
        "{\"schema\":1,\"gateway_session\":%lu,\"main_boot_id\":%lu,\"event_id\":%lu,\"main_tick\":%lu,"
        "\"kind\":%u,\"slot\":%u,\"fault\":%u,\"quote_cents\":%lu,\"quote_seconds\":%lu}",
        (unsigned long)session, (unsigned long)e->boot_id, (unsigned long)e->id, (unsigned long)e->tick,
        e->kind, e->slot, e->fault, (unsigned long)e->quote_cents, (unsigned long)e->quote_seconds);
    return complete(out, capacity, n);
}
