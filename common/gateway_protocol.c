#include "gateway_protocol.h"
#include <string.h>

uint32_t gw_get_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
void gw_put_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
uint16_t gw_crc16(const uint8_t *p, size_t length)
{
    uint16_t crc = 0xFFFFU;
    unsigned bit;
    while (length--) {
        crc ^= (uint16_t)*p++ << 8;
        for (bit = 0; bit < 8; bit++)
            crc = (uint16_t)((crc << 1) ^ ((crc & 0x8000U) ? 0x1021U : 0U));
    }
    return crc;
}
size_t gw_frame_encode(const GwFrame *f, uint8_t *out, size_t capacity)
{
    size_t size;
    uint16_t crc;
    if (!f || !out || !f->session || !f->sequence || f->length > GW_MAX_PAYLOAD) return 0;
    size = f->length + GW_FRAME_OVERHEAD;
    if (capacity < size) return 0;
    out[0] = 0xA5U; out[1] = 0x5AU; out[2] = GW_VERSION; out[3] = f->type;
    out[4] = (uint8_t)f->length; out[5] = (uint8_t)(f->length >> 8);
    gw_put_u32(out + 6, f->sequence); gw_put_u32(out + 10, f->session);
    memcpy(out + 14, f->payload, f->length);
    crc = gw_crc16(out + 2, f->length + 12U);
    out[size - 2] = (uint8_t)crc; out[size - 1] = (uint8_t)(crc >> 8);
    return size;
}
void gw_parser_reset(GwParser *p) { p->used = 0; }
static void discard(GwParser *p)
{
    if (p->used) { p->used--; memmove(p->bytes, p->bytes + 1, p->used); }
}
uint8_t gw_parser_push(GwParser *p, uint8_t byte, uint32_t now, GwFrame *out)
{
    uint16_t length, total, crc;
    if (!p || !out) return 0;
    if (p->used && (uint32_t)(now - p->last_tick) > GW_PARSE_TIMEOUT_MS) {
        p->errors++; p->used = 0;
    }
    p->last_tick = now;
    if (p->used == GW_MAX_FRAME) { p->errors++; discard(p); }
    p->bytes[p->used++] = byte;
    while (p->used) {
        if (p->bytes[0] != 0xA5U) { discard(p); continue; }
        if (p->used < 2) return 0;
        if (p->bytes[1] != 0x5AU) { discard(p); continue; }
        if (p->used < 6) return 0;
        length = (uint16_t)(p->bytes[4] | (uint16_t)p->bytes[5] << 8);
        if (p->bytes[2] != GW_VERSION || length > GW_MAX_PAYLOAD) {
            p->errors++; discard(p); continue;
        }
        total = length + GW_FRAME_OVERHEAD;
        if (p->used < total) return 0;
        crc = (uint16_t)(p->bytes[total - 2] | (uint16_t)p->bytes[total - 1] << 8);
        if (crc != gw_crc16(p->bytes + 2, length + 12U) ||
            !gw_get_u32(p->bytes + 6) || !gw_get_u32(p->bytes + 10)) {
            p->errors++; discard(p); continue;
        }
        out->type = p->bytes[3]; out->length = length;
        out->sequence = gw_get_u32(p->bytes + 6); out->session = gw_get_u32(p->bytes + 10);
        memcpy(out->payload, p->bytes + 14, length);
        p->used -= total; memmove(p->bytes, p->bytes + total, p->used);
        return 1;
    }
    return 0;
}
void gw_status_encode(const GwStatus *s, uint8_t *p)
{
    unsigned i;
    memset(p, 0, GW_STATUS_BYTES);
    gw_put_u32(p, s->boot_id); gw_put_u32(p + 4, s->firmware);
    gw_put_u32(p + 8, s->sequence); gw_put_u32(p + 12, s->tick);
    gw_put_u32(p + 16, s->uptime_ms); gw_put_u32(p + 20, s->age_ms);
    gw_put_u32(p + 24, s->epoch); gw_put_u32(p + 28, s->sensors);
    gw_put_u32(p + 32, s->event_drops); gw_put_u32(p + 36, s->rx_errors);
    gw_put_u32(p + 40, (uint32_t)s->position[0]); gw_put_u32(p + 44, (uint32_t)s->position[1]);
    p[48] = s->state; p[49] = s->phase; p[50] = s->fault; p[51] = s->flags;
    p[52] = s->selected_slot; p[53] = s->homed_mask; p[54] = GW_SLOT_COUNT;
    for (i = 0; i < GW_SLOT_COUNT; i++) {
        uint8_t *q = p + 56 + i * 14;
        const GwSlot *slot = &s->slots[i];
        q[0] = slot->occupied; q[1] = slot->source; q[2] = slot->quality;
        q[3] = slot->observed; q[4] = slot->time_uncertain;
        gw_put_u32(q + 6, slot->input_age_ms); gw_put_u32(q + 10, slot->start_epoch);
    }
}
uint8_t gw_status_decode(GwStatus *s, const uint8_t *p, size_t length)
{
    unsigned i;
    if (!s || !p || length != GW_STATUS_BYTES || p[54] != GW_SLOT_COUNT || p[55] ||
        p[48] > 9 || p[49] > 4 || p[50] > 11 || (p[51] & ~63U) ||
        (p[52] >= GW_SLOT_COUNT && p[52] != 0xFFU) || (p[53] & ~3U)) return 0;
    memset(s, 0, sizeof(*s));
    s->boot_id = gw_get_u32(p); s->firmware = gw_get_u32(p + 4);
    s->sequence = gw_get_u32(p + 8); s->tick = gw_get_u32(p + 12);
    s->uptime_ms = gw_get_u32(p + 16); s->age_ms = gw_get_u32(p + 20);
    s->epoch = gw_get_u32(p + 24); s->sensors = gw_get_u32(p + 28);
    s->event_drops = gw_get_u32(p + 32); s->rx_errors = gw_get_u32(p + 36);
    s->position[0] = (int32_t)gw_get_u32(p + 40); s->position[1] = (int32_t)gw_get_u32(p + 44);
    s->state = p[48]; s->phase = p[49]; s->fault = p[50]; s->flags = p[51];
    s->selected_slot = p[52]; s->homed_mask = p[53];
    for (i = 0; i < GW_SLOT_COUNT; i++) {
        const uint8_t *q = p + 56 + i * 14;
        GwSlot *slot = &s->slots[i];
        if (q[0] > 1 || q[1] > 2 || q[2] > GW_QUALITY_STALE || q[3] > 1 || q[4] > 1 || q[5]) return 0;
        slot->occupied = q[0]; slot->source = q[1]; slot->quality = q[2];
        slot->observed = q[3]; slot->time_uncertain = q[4];
        slot->input_age_ms = gw_get_u32(q + 6); slot->start_epoch = gw_get_u32(q + 10);
    }
    return s->boot_id != 0;
}
void gw_event_encode(const GwEvent *e, uint8_t *p)
{
    memset(p, 0, GW_EVENT_BYTES);
    gw_put_u32(p, e->boot_id); gw_put_u32(p + 4, e->id); gw_put_u32(p + 8, e->tick);
    gw_put_u32(p + 12, e->quote_cents); gw_put_u32(p + 16, e->quote_seconds);
    p[20] = e->kind; p[21] = e->slot; p[22] = e->fault;
}
uint8_t gw_event_decode(GwEvent *e, const uint8_t *p, size_t n)
{
    if (!e || !p || n != GW_EVENT_BYTES || p[20] < 1 || p[20] > 3 ||
        (p[21] >= GW_SLOT_COUNT && p[21] != 0xFFU) || p[22] > 11 || p[23]) return 0;
    e->boot_id = gw_get_u32(p); e->id = gw_get_u32(p + 4); e->tick = gw_get_u32(p + 8);
    e->quote_cents = gw_get_u32(p + 12); e->quote_seconds = gw_get_u32(p + 16);
    e->kind = p[20]; e->slot = p[21]; e->fault = p[22];
    return e->boot_id && e->id;
}
