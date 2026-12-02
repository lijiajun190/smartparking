#include "gateway_monitor.h"
#include <string.h>
void gw_monitor_init(GwMonitor *m, uint32_t session)
{
    memset(m, 0, sizeof(*m)); m->session = session ? session : 1U;
}
void gw_monitor_poll(GwMonitor *m, uint32_t now, GwFrame *f)
{
    if (!++m->request) ++m->request;
    m->sent_tick = now; m->replied = 0;
    memset(f, 0, sizeof(*f));
    f->type = GW_MSG_POLL; f->session = m->session; f->sequence = m->request;
}
static uint8_t matches(const GwMonitor *m, const GwFrame *f, uint32_t now)
{
    return m->request && f->session == m->session && f->sequence == m->request &&
        (uint32_t)(now - m->sent_tick) <= GW_REPLY_TIMEOUT_MS;
}
uint8_t gw_monitor_status(GwMonitor *m, const GwFrame *f, uint32_t now)
{
    GwStatus next;
    unsigned i;
    if (f->type != GW_MSG_STATUS || m->replied || !matches(m, f, now) ||
        !gw_status_decode(&next, f->payload, f->length)) return 0;
    if (!m->have_status || next.boot_id != m->status.boot_id) m->last_event = 0;
    /* Include the whole request round trip as a conservative transit-age bound. */
    if (UINT32_MAX - next.age_ms < (uint32_t)(now - m->sent_tick)) next.age_ms = UINT32_MAX;
    else next.age_ms += now - m->sent_tick;
    for (i = 0; i < GW_SLOT_COUNT; i++) {
        uint32_t age = next.slots[i].input_age_ms, transit = now - m->sent_tick;
        next.slots[i].input_age_ms = UINT32_MAX - age < transit ? UINT32_MAX : age + transit;
    }
    m->status = next; m->received_tick = now; m->have_status = m->replied = 1;
    return 1;
}
uint8_t gw_monitor_event(GwMonitor *m, const GwFrame *f, uint32_t now, GwEvent *event)
{
    GwEvent next;
    if (f->type != GW_MSG_EVENT || !m->replied || !matches(m, f, now) ||
        !gw_event_decode(&next, f->payload, f->length) || next.boot_id != m->status.boot_id ||
        (m->last_event && (int32_t)(next.id - m->last_event) <= 0)) return 0;
    m->last_event = next.id; *event = next; return 1;
}
uint8_t gw_monitor_online(const GwMonitor *m, uint32_t now)
{
    return m->have_status && (uint32_t)(now - m->received_tick) <= GW_LINK_TIMEOUT_MS;
}
uint32_t gw_monitor_age(const GwMonitor *m, uint32_t now)
{
    uint32_t elapsed;
    if (!m->have_status) return UINT32_MAX;
    elapsed = now - m->received_tick;
    if (UINT32_MAX - m->status.age_ms < elapsed) return UINT32_MAX;
    return m->status.age_ms + elapsed;
}
uint8_t gw_monitor_fresh(const GwMonitor *m, uint32_t now)
{
    return gw_monitor_online(m, now) && (m->status.flags & GW_FLAG_READY) &&
        gw_monitor_age(m, now) <= GW_STATUS_MAX_AGE_MS;
}
