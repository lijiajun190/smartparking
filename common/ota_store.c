#include "ota_format.h"
#include <string.h>
void ota_meta_encode(const OtaMeta *m, uint8_t *p)
{
    memset(p, 0xFF, OTA_RECORD_BYTES);
    gw_put_u32(p, OTA_META_MAGIC); gw_put_u32(p + 4, m->sequence);
    gw_put_u32(p + 8, m->state); gw_put_u32(p + 12, m->hold); gw_put_u32(p + 16, m->attempts);
    memset(p + 20, 0, 12); memcpy(p + 32, m->header, OTA_HEADER_BYTES);
    gw_put_u32(p + 164, ota_crc32(p, 164)); gw_put_u32(p + 168, OTA_META_COMMIT);
}
int ota_meta_decode(OtaMeta *m, const uint8_t *p)
{
    if (gw_get_u32(p) != OTA_META_MAGIC || gw_get_u32(p + 168) != OTA_META_COMMIT ||
        gw_get_u32(p + 164) != ota_crc32(p, 164) || !gw_get_u32(p + 4) ||
        gw_get_u32(p + 8) < OTA_META_CONFIRMED || gw_get_u32(p + 8) > OTA_META_RECOVERY || gw_get_u32(p + 12) > 1) return 0;
    m->sequence = gw_get_u32(p + 4); m->state = gw_get_u32(p + 8);
    m->hold = gw_get_u32(p + 12); m->attempts = gw_get_u32(p + 16);
    memcpy(m->header, p + 32, OTA_HEADER_BYTES); return 1;
}
static int load(const OtaStorage *s, OtaMeta *m, uint8_t *bad, int *bank)
{
    uint8_t bytes[OTA_RECORD_BYTES]; OtaMeta candidate;
    unsigned i; int found = 0;
    memset(m, 0, sizeof(*m)); *bad = 0; *bank = -1;
    for (i = 0; i < 2; i++) {
        if (!s->read(s->context, i ? OTA_META_B : OTA_META_A, bytes, sizeof(bytes))) { *bad = 1; continue; }
        if (!ota_meta_decode(&candidate, bytes)) {
            if (gw_get_u32(bytes + 168) == OTA_META_COMMIT) *bad = 1;
            continue;
        }
        if (!found || (int32_t)(candidate.sequence - m->sequence) > 0) { *m = candidate; *bank = (int)i; found = 1; }
    }
    return found;
}
int ota_meta_load(const OtaStorage *s, OtaMeta *m, uint8_t *bad)
{
    int bank; return load(s, m, bad, &bank);
}
int ota_meta_save(const OtaStorage *s, OtaMeta *m)
{
    OtaMeta old, check;
    uint8_t bad, bytes[OTA_RECORD_BYTES], readback[OTA_RECORD_BYTES];
    int bank, found = load(s, &old, &bad, &bank);
    unsigned target = found ? (unsigned)(1 - bank) : 0U;
    uint32_t address = target ? OTA_META_B : OTA_META_A, offset;
    m->sequence = found ? old.sequence + 1U : 1U;
    if (!m->sequence) m->sequence = 1;
    ota_meta_encode(m, bytes);
    if (!s->erase_meta(s->context, target)) return 0;
    /* Commit is a separate final write. Until then the previous checkpoint survives. */
    for (offset = 0; offset < 168; offset += 4)
        if (!s->program(s->context, address + offset, gw_get_u32(bytes + offset))) return 0;
    if (!s->program(s->context, address + 168, OTA_META_COMMIT) ||
        !s->read(s->context, address, readback, sizeof(readback)) ||
        !ota_meta_decode(&check, readback) || check.sequence != m->sequence) return 0;
    /* Clean up only after a verified new checkpoint exists. A cut here is safe. */
    return s->erase_meta(s->context, 1U - target);
}
