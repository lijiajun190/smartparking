#include "gateway_ota.h"
#include "gateway_runtime.h"
#include "firmware_store.h"
#include "https_download.h"
#include "gateway_health.h"
#include "gateway_diagnostics.h"
#include "ota_image.h"
#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include <string.h>
#include <stdlib.h>
#include <stdbool.h>
#ifndef CONFIG_PARKING_ENABLE_OTA
#define CONFIG_PARKING_ENABLE_OTA 0
#endif
#ifndef CONFIG_PARKING_OTA_URL
#define CONFIG_PARKING_OTA_URL ""
#endif
static portMUX_TYPE view_lock = portMUX_INITIALIZER_UNLOCKED;
static OtaGatewayView view;
static const FirmwareSlot *slots[2];
static OtaImage headers[2];
static int active_slot = -1, transfer_slot = -1;
static uint32_t transfer_session, current_version;
static QueueHandle_t jobs;
static OtaPrepareResult completion;
static void update(uint32_t phase, uint32_t error, uint32_t offset, uint32_t total)
{
    portENTER_CRITICAL(&view_lock);
    view.phase = phase; view.error = error; view.offset = offset; view.total = total; view.revision++;
    portEXIT_CRITICAL(&view_lock);
}
int ota_gateway_enabled(void) { return CONFIG_PARKING_ENABLE_OTA && ota_key_configured(); }
void ota_gateway_view(OtaGatewayView *copy, uint32_t now)
{
    portENTER_CRITICAL(&view_lock); *copy = view; portEXIT_CRITICAL(&view_lock);
    copy->boot_active = copy->boot_active && (uint32_t)(now - copy->boot_tick) < 6000U;
}
static uint32_t download(void)
{
    HttpsDownload client = {0};
    OtaImage image; uint8_t header[OTA_HEADER_BYTES], bytes[1024];
    uint32_t offset, count, error = OTA_ERR_NETWORK, started = gateway_millis(), floor;
    int target; int64_t content_length;
    OtaGatewayView state;
    if (strncmp(CONFIG_PARKING_OTA_URL, "https://", 8)) return OTA_ERR_NETWORK;
    if (!ota_key_configured()) return OTA_ERR_NO_KEY;
    ota_gateway_view(&state, started);
    portENTER_CRITICAL(&view_lock); target = active_slot == 0 ? 1 : 0;
    floor = state.boot_active ? view.boot_version : current_version; portEXIT_CRITICAL(&view_lock);
    if (!slots[target]) return OTA_ERR_IO;
    if (!https_download_open(&client, CONFIG_PARKING_OTA_URL, started, &content_length)) goto done;
    if (content_length < OTA_HEADER_BYTES + 8 || content_length > OTA_PACKAGE_MAX) goto done;
    if (!https_download_read(&client, header, sizeof(header))) goto done;
    error = ota_image_header(&image, header, sizeof(header)); if (error) goto done;
    if (content_length != (int64_t)(OTA_HEADER_BYTES + image.size)) { error = OTA_ERR_SIZE; goto done; }
    if (image.version < floor || (!state.boot_active && image.version == floor)) { error = OTA_ERR_VERSION; goto done; }
    portENTER_CRITICAL(&view_lock); view.version = image.version; portEXIT_CRITICAL(&view_lock);
    if (!firmware_store_erase(slots[target])) { error = OTA_ERR_IO; goto done; }
    for (offset = 0; offset < image.size; offset += count) {
        count = image.size - offset; if (count > sizeof(bytes)) count = sizeof(bytes);
        if (!https_download_read(&client, bytes, count)) { error = OTA_ERR_NETWORK; goto done; }
        if (!firmware_store_write(slots[target], offset, bytes, count)) { error = OTA_ERR_IO; goto done; }
        update(OTA_DOWNLOADING, OTA_OK, offset + count, image.size);
    }
    error = ota_image_verify(&image, firmware_store_read, (void *)slots[target], NULL); if (error) goto done;
    /* Header is the final commit: no incomplete slot becomes selectable. */
    if (!firmware_store_commit(slots[target], header)) { error = OTA_ERR_IO; goto done; }
    portENTER_CRITICAL(&view_lock);
    headers[target] = image; active_slot = target; view.ready = 1; view.version = image.version;
    portEXIT_CRITICAL(&view_lock); error = OTA_OK;
done:
    https_download_close(&client); return error;
}
static void worker(void *argument)
{
    GwCommand command; (void)argument;
    for (;;) {
        gateway_health_beat(GATEWAY_HEALTH_DOWNLOAD);
        if (xQueueReceive(jobs, &command, pdMS_TO_TICKS(1000)) != pdTRUE) continue;
        uint32_t error = download();
        gateway_diagnostics_download(error);
        portENTER_CRITICAL(&view_lock);
        view.busy = 0;
        if (error) view.version = active_slot >= 0 ? headers[active_slot].version : 0;
        portEXIT_CRITICAL(&view_lock);
        update(error ? OTA_ERROR : OTA_STAGED, error, 0, 0);
        if (completion) completion(&command, error ? GW_CMD_FAULT : GW_CMD_OK, 255);
    }
}
void ota_gateway_init(OtaPrepareResult result)
{
    uint8_t raw[OTA_HEADER_BYTES]; int i;
    /* Startup-only initialization, also used by cold-start host simulations. */
    memset(&view, 0, sizeof(view)); memset(headers, 0, sizeof(headers));
    active_slot = transfer_slot = -1; transfer_session = current_version = 0;
    completion = result;
    firmware_store_init();
    slots[0] = firmware_store_slot(0);
    slots[1] = firmware_store_slot(1);
    for (i = 0; i < 2; i++) {
        gateway_health_beat(GATEWAY_HEALTH_NETWORK);
        if (!firmware_store_header(slots[i], raw) ||
            ota_image_header(&headers[i], raw, sizeof(raw)) != OTA_OK ||
            ota_image_verify(&headers[i], firmware_store_read, (void *)slots[i], NULL) != OTA_OK) continue;
        if (active_slot < 0 || headers[i].version > headers[active_slot].version) active_slot = i;
    }
    if (active_slot >= 0) { view.ready = 1; view.version = headers[active_slot].version; view.phase = OTA_STAGED; }
    jobs = xQueueCreate(1, sizeof(GwCommand));
    if (!jobs || xTaskCreate(worker, "FirmwareDownload", 8192, NULL, 3, NULL) != pdPASS) abort();
}
void ota_gateway_application(uint32_t version)
{
    portENTER_CRITICAL(&view_lock); current_version = version; view.boot_active = 0; portEXIT_CRITICAL(&view_lock);
}
uint8_t ota_gateway_prepare(const GwCommand *command)
{
    OtaGatewayView state; ota_gateway_view(&state, gateway_millis());
    if (!ota_gateway_enabled()) return GW_CMD_DISABLED;
    if (state.busy || (state.boot_active && state.phase != OTA_RECOVERY && state.phase != OTA_ERROR)) return GW_CMD_BUSY;
    portENTER_CRITICAL(&view_lock); view.busy = 1; portEXIT_CRITICAL(&view_lock);
    if (xQueueSend(jobs, command, 0) != pdTRUE) {
        portENTER_CRITICAL(&view_lock); view.busy = 0; portEXIT_CRITICAL(&view_lock); return GW_CMD_BUSY;
    }
    update(OTA_DOWNLOADING, OTA_OK, 0, 0); return GW_CMD_PENDING;
}
uint8_t ota_gateway_install_ready(uint32_t version)
{
    OtaGatewayView state; ota_gateway_view(&state, gateway_millis());
    if (!ota_gateway_enabled()) return GW_CMD_DISABLED;
    if (state.busy || state.boot_active) return GW_CMD_BUSY;
    return state.ready && state.version > version ? GW_CMD_OK : GW_CMD_STATE;
}
int ota_gateway_frame(const GwFrame *f, GwFrame *reply, uint32_t now)
{
    uint32_t offset, count;
    if ((f->type == OTA_MSG_STATUS || f->type == OTA_MSG_BOOT_HELLO) && f->length == 24) {
        uint32_t phase = gw_get_u32(f->payload), error = gw_get_u32(f->payload + 4);
        if (phase > OTA_ERROR || error > OTA_ERR_NETWORK) return 1;
        portENTER_CRITICAL(&view_lock);
        if (f->type == OTA_MSG_BOOT_HELLO) {
            view.boot_active = 1; view.boot_session = f->session; view.boot_version = gw_get_u32(f->payload + 16);
        }
        if (view.boot_active && view.boot_session == f->session) view.boot_tick = now;
        if (!view.busy) {
            view.phase = phase; view.error = error; view.offset = gw_get_u32(f->payload + 8);
            view.total = gw_get_u32(f->payload + 12); view.revision++;
        }
        portEXIT_CRITICAL(&view_lock); return 1;
    }
    if (f->type == OTA_MSG_HEADER_REQUEST && f->length == 8) {
        *reply = *f; reply->type = OTA_MSG_HEADER; reply->length = 0;
        portENTER_CRITICAL(&view_lock);
        view.boot_active = 1; view.boot_session = f->session; view.boot_tick = now;
        view.boot_version = gw_get_u32(f->payload); transfer_slot = active_slot; transfer_session = f->session;
        if (transfer_slot >= 0 && !view.busy) {
            memcpy(reply->payload, headers[transfer_slot].raw, OTA_HEADER_BYTES); reply->length = OTA_HEADER_BYTES;
            view.phase = OTA_VERIFYING; view.revision++;
        }
        portEXIT_CRITICAL(&view_lock); return 2;
    }
    if (f->type == OTA_MSG_BLOCK_REQUEST && f->length == 8) {
        *reply = *f; reply->type = OTA_MSG_BLOCK; reply->length = 0;
        offset = gw_get_u32(f->payload); count = gw_get_u32(f->payload + 4);
        if (f->session == transfer_session && transfer_slot >= 0 && count && count <= OTA_BLOCK_BYTES &&
            offset <= headers[transfer_slot].size && count <= headers[transfer_slot].size - offset &&
            firmware_store_read((void *)slots[transfer_slot], offset, reply->payload + 4, count)) {
            gw_put_u32(reply->payload, offset); reply->length = (uint16_t)(count + 4);
        }
        portENTER_CRITICAL(&view_lock); view.boot_tick = now; portEXIT_CRITICAL(&view_lock); return 2;
    }
    return 0;
}
