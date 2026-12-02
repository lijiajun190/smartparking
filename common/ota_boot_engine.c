#include "ota_boot_engine.h"
#include <string.h>
int ota_boot_same_allowed(const OtaMeta *m, int have, uint8_t corrupt, uint32_t app_error, int physical)
{
    return physical || !have || m->state == OTA_META_WRITING ||
        (!corrupt && m->state == OTA_META_CONFIRMED && app_error != OTA_OK);
}
static int application_read(void *context, uint32_t offset, void *data, uint32_t length)
{
    OtaBootEngine *e = context;
    return offset <= OTA_APP_BYTES && length <= OTA_APP_BYTES - offset &&
        e->storage.read(e->storage.context, OTA_APP_ADDRESS + offset, data, length);
}
uint32_t ota_boot_app_verify(OtaBootEngine *e, const OtaMeta *m)
{
    OtaImage h; uint32_t error = ota_image_header(&h, m->header, sizeof(m->header));
    return error ? error : ota_image_verify(&h, application_read, e, NULL);
}
uint32_t ota_boot_install(OtaBootEngine *e, const uint8_t *header, int allow_same)
{
    OtaImage h; OtaMeta meta;
    uint8_t bad, bytes[OTA_BLOCK_BYTES];
    uint32_t offset, count, i, word, floor = 0, error;
    error = ota_image_header(&h, header, OTA_HEADER_BYTES); if (error) return error;
    if (ota_meta_load(&e->storage, &meta, &bad)) floor = gw_get_u32(meta.header + 16);
    if (h.version < floor || (!allow_same && h.version == floor)) return OTA_ERR_VERSION;
    /* Complete first pass, including signature/SHA/CRC/vector checks, BEFORE any app erase. */
    error = ota_image_verify(&h, e->source, e->context, e->progress); if (error) return error;
    memset(&meta, 0, sizeof(meta)); meta.state = OTA_META_WRITING; meta.hold = 1;
    memcpy(meta.header, header, OTA_HEADER_BYTES);
    if (!ota_meta_save(&e->storage, &meta)) return OTA_ERR_META;
    if (e->progress) e->progress(e->context, OTA_PROGRAMMING, OTA_OK, 0, h.size);
    if (!e->erase_app(e->context)) return OTA_ERR_IO;
    for (offset = 0; offset < h.size; offset += count) {
        count = h.size - offset; if (count > sizeof(bytes)) count = sizeof(bytes);
        memset(bytes, 0xFF, sizeof(bytes));
        if (!e->source(e->context, offset, bytes, count)) return OTA_ERR_IO;
        for (i = 0; i < count; i += 4) {
            word = gw_get_u32(bytes + i);
            if (!e->storage.program(e->storage.context, OTA_APP_ADDRESS + offset + i, word)) return OTA_ERR_IO;
        }
        if (e->progress) e->progress(e->context, OTA_PROGRAMMING, OTA_OK, offset + count, h.size);
    }
    error = ota_boot_app_verify(e, &meta); if (error) return error;
    meta.state = OTA_META_TRIAL; meta.attempts = 0;
    return ota_meta_save(&e->storage, &meta) ? OTA_OK : OTA_ERR_META;
}
