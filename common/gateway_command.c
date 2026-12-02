#include "gateway_command.h"
#include <string.h>
#include <stdio.h>

int gw_command_fragment(GwCommandBuffer *b, const char *data, size_t n, size_t total, size_t offset)
{
    if (!offset) { b->used = 0; b->total = 0; b->active = 0; }
    if (!data || !n || !total || total > GW_COMMAND_JSON_MAX || offset > total || n > total - offset ||
        (offset && (!b->active || offset != b->used || total != b->total))) {
        b->active = 0; return -1;
    }
    if (!offset) { b->total = (uint16_t)total; b->active = 1; }
    memcpy(b->text + offset, data, n); b->used = (uint16_t)(offset + n);
    if (b->used == b->total) { b->active = 0; return 1; }
    return 0;
}

/* Deliberately restricted flat JSON: six named fields, uint32 integers and one
 * literal action. Unknown/duplicate keys, escapes, nested values and trailing
 * bytes are rejected. No unbounded strings or heap allocation. */
static void whitespace(const char **p, const char *end)
{
    while (*p < end && (**p == ' ' || **p == '\t' || **p == '\r' || **p == '\n')) ++*p;
}
static uint8_t literal(const char **p, const char *end, const char *value)
{
    size_t n = strlen(value);
    if ((size_t)(end - *p) < n || memcmp(*p, value, n)) return 0;
    *p += n; return 1;
}
static uint8_t integer(const char **p, const char *end, uint32_t *value)
{
    uint32_t n = 0;
    const char *start = *p;
    while (*p < end && **p >= '0' && **p <= '9') {
        unsigned digit = (unsigned)(**p - '0');
        if (n > (UINT32_MAX - digit) / 10U) return 0;
        n = n * 10U + digit; ++*p;
    }
    if (start == *p || (*p - start > 1 && *start == '0')) return 0;
    *value = n; return 1;
}
uint8_t gw_command_parse(GwCommand *c, const char *json, size_t length)
{
    static const char *keys[] = { "\"id\"", "\"session\"", "\"challenge\"", "\"main_boot_id\"", "\"ttl_ms\"", "\"action\"" };
    const char *p = json, *end;
    uint32_t values[5] = {0};
    unsigned mask = 0, key;
    if (!c || !json || !length || length > GW_COMMAND_JSON_MAX) return 0;
    end = json + length; memset(c, 0, sizeof(*c));
    whitespace(&p, end); if (!literal(&p, end, "{")) return 0;
    for (;;) {
        whitespace(&p, end);
        for (key = 0; key < 6; key++) if (literal(&p, end, keys[key])) break;
        if (key == 6 || (mask & (1U << key))) return 0;
        mask |= 1U << key;
        whitespace(&p, end); if (!literal(&p, end, ":")) return 0;
        whitespace(&p, end);
        if (key < 5) { if (!integer(&p, end, &values[key])) return 0; }
        else if (literal(&p, end, "\"maintenance_enter\"")) c->action = GW_ACTION_ENTER;
        else if (literal(&p, end, "\"maintenance_exit\"")) c->action = GW_ACTION_EXIT;
        else if (literal(&p, end, "\"ota_prepare\"")) c->action = GW_ACTION_OTA_PREPARE;
        else if (literal(&p, end, "\"ota_install\"")) c->action = GW_ACTION_OTA_INSTALL;
        else return 0;
        whitespace(&p, end);
        if (literal(&p, end, "}")) break;
        if (!literal(&p, end, ",")) return 0;
    }
    whitespace(&p, end);
    if (p != end || mask != 63U) return 0;
    c->id = values[0]; c->session = values[1]; c->challenge = values[2];
    c->boot_id = values[3]; c->ttl_ms = values[4];
    return c->id && c->session && c->challenge && c->boot_id &&
        c->ttl_ms && c->ttl_ms <= GW_COMMAND_WINDOW_MS;
}
void gw_command_encode(const GwCommand *c, uint8_t *p)
{
    memset(p, 0, GW_COMMAND_BYTES);
    gw_put_u32(p, c->id); gw_put_u32(p + 4, c->session); gw_put_u32(p + 8, c->challenge);
    gw_put_u32(p + 12, c->boot_id); gw_put_u32(p + 16, c->ttl_ms); p[20] = c->action;
    p[21] = (uint8_t)c->remaining_ms; p[22] = (uint8_t)(c->remaining_ms >> 8);
}
uint8_t gw_command_decode(GwCommand *c, const uint8_t *p, size_t n)
{
    if (!c || !p || n != GW_COMMAND_BYTES || p[20] < GW_ACTION_ENTER || p[20] > GW_ACTION_OTA_INSTALL ||
        p[23]) return 0;
    c->id = gw_get_u32(p); c->session = gw_get_u32(p + 4); c->challenge = gw_get_u32(p + 8);
    c->boot_id = gw_get_u32(p + 12); c->ttl_ms = gw_get_u32(p + 16); c->action = p[20];
    c->remaining_ms = (uint16_t)(p[21] | (uint16_t)p[22] << 8);
    return c->id && c->session && c->challenge && c->boot_id && c->ttl_ms && c->ttl_ms <= GW_COMMAND_WINDOW_MS;
}
void gw_ack_encode(const GwCommandAck *a, uint8_t *p)
{
    memset(p, 0, GW_ACK_BYTES); gw_put_u32(p, a->id); gw_put_u32(p + 4, a->session);
    p[8] = a->action; p[9] = a->result; p[10] = a->state;
}
uint8_t gw_ack_decode(GwCommandAck *a, const uint8_t *p, size_t n)
{
    if (!a || !p || n != GW_ACK_BYTES || p[8] > GW_ACTION_OTA_INSTALL || p[9] >= GW_CMD_RESULT_COUNT ||
        (p[10] > 9 && p[10] != 255) || p[11] || p[12] || p[13] || p[14] || p[15]) return 0;
    a->id = gw_get_u32(p); a->session = gw_get_u32(p + 4); a->action = p[8]; a->result = p[9]; a->state = p[10];
    return a->session != 0;
}
GwCommandResult gw_command_validate(const GwCommandWindow *w, const GwCommand *c, uint32_t now)
{
    if (!w->valid) return GW_CMD_OFFLINE;
    if (c->session != w->session || c->challenge != w->challenge || c->boot_id != w->boot_id) return GW_CMD_SESSION;
    if (!c->id || !c->ttl_ms || c->ttl_ms > GW_COMMAND_WINDOW_MS || c->action < 1 || c->action > GW_ACTION_OTA_INSTALL) return GW_CMD_MALFORMED;
    if ((uint32_t)(now - w->issued_tick) >= c->ttl_ms) return GW_CMD_EXPIRED;
    return GW_CMD_OK;
}
uint16_t gw_command_budget(const GwCommandWindow *w, const GwCommand *c, uint32_t now)
{
    uint32_t remaining;
    if (gw_command_validate(w, c, now) != GW_CMD_OK) return 0;
    remaining = c->ttl_ms - (uint32_t)(now - w->issued_tick);
    return (uint16_t)(remaining > GW_REPLY_TIMEOUT_MS ? GW_REPLY_TIMEOUT_MS : remaining);
}
static uint8_t same(const GwCommand *a, const GwCommand *b)
{
    return a->id == b->id && a->session == b->session && a->challenge == b->challenge &&
        a->boot_id == b->boot_id && a->ttl_ms == b->ttl_ms && a->action == b->action;
}
uint8_t gw_command_begin(GwCommandLedger *l, const GwCommand *c, GwCommandAck *a)
{
    memset(a, 0, sizeof(*a)); a->id = c->id; a->session = c->session; a->action = c->action;
    if (l->have && c->session != l->command.session) { a->result = GW_CMD_SESSION; return 0; }
    if (l->have && c->id == l->command.id) {
        *a = l->ack;
        if (!same(c, &l->command)) a->result = GW_CMD_CONFLICT;
        return 0;
    }
    if (l->have && c->id < l->command.id) { a->result = GW_CMD_REPLAY; return 0; }
    if (l->have && l->ack.result == GW_CMD_PENDING) { a->result = GW_CMD_BUSY; return 0; }
    l->command = *c; l->ack = *a; l->have = 1; return 1;
}
void gw_command_finish(GwCommandLedger *l, uint8_t result, uint8_t state)
{
    if (l->have) { l->ack.result = result; l->ack.state = state; }
}
const char *gw_command_result_name(uint8_t code)
{
    static const char *names[] = { "pending", "completed", "disabled", "malformed", "session",
        "expired", "offline", "retained", "replay", "id_conflict", "busy", "state",
        "emergency", "input", "fault", "timeout_unknown" };
    return code < GW_CMD_RESULT_COUNT ? names[code] : "malformed";
}
size_t gw_json_ack(char *out, size_t capacity, const GwCommandAck *a)
{
    int n = snprintf(out, capacity, "{\"id\":%lu,\"session\":%lu,\"action\":%u,\"result\":\"%s\",\"state\":%u}",
        (unsigned long)a->id, (unsigned long)a->session, a->action, gw_command_result_name(a->result), a->state);
    if (n < 0 || (size_t)n >= capacity) { if (capacity) out[0] = 0; return 0; }
    return (size_t)n;
}
size_t gw_json_window(char *out, size_t capacity, const GwCommandWindow *w)
{
    int n = snprintf(out, capacity,
        "{\"session\":%lu,\"challenge\":%lu,\"main_boot_id\":%lu,\"gateway_uptime_ms\":%lu,\"window_ms\":%u,\"enabled\":%s,\"recovery\":%s}",
        (unsigned long)w->session, (unsigned long)w->challenge, (unsigned long)w->boot_id,
        (unsigned long)w->issued_tick, GW_COMMAND_WINDOW_MS, w->valid ? "true" : "false", w->recovery ? "true" : "false");
    if (n < 0 || (size_t)n >= capacity) { if (capacity) out[0] = 0; return 0; }
    return (size_t)n;
}
