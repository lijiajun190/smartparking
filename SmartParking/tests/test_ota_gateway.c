#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <setjmp.h>
#include "gateway_ota.h"
#include "gateway_runtime.h"
#include "gateway_health.h"
#include "ota_boot_engine.h"
#include "esp_partition.h"
#include "esp_http_client.h"
#include "freertos/FreeRTOS.h"
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
static uint8_t stage[2][0x40000], http_data[OTA_PACKAGE_MAX], old_slot[0x40000], flash[0x80000];
static esp_partition_t partitions[2] = {{0, 0x40000}, {1, 0x40000}};
static uint32_t now, read_at, http_size, erase_calls, write_calls, completed, result;
static int read_limit = -1, write_limit = -1, status_code = 200, chunked, queued;
static GwCommand job;
static void (*worker_fn)(void *);
static jmp_buf worker_exit;
uint32_t gateway_millis(void) { return now; }
void gateway_health_beat(GatewayHealthTask task) { (void)task; }
int esp_crt_bundle_attach(void *x) { (void)x; return 0; }
QueueHandle_t xQueueCreate(unsigned n, unsigned size) { CHECK(n == 1 && size == sizeof(GwCommand)); queued = 0; return (void *)1; }
int xQueueReceive(QueueHandle_t q, void *out, uint32_t wait) { (void)q; (void)wait; if (!queued) longjmp(worker_exit, 1); *(GwCommand *)out = job; queued = 0; return 1; }
int xQueueSend(QueueHandle_t q, const void *input, uint32_t wait) { (void)q; (void)wait; if (queued) return 0; job = *(const GwCommand *)input; queued = 1; return 1; }
int xTaskCreate(void (*fn)(void *), const char *name, unsigned stack, void *arg, unsigned priority, void *handle)
{ (void)name; (void)arg; (void)priority; (void)handle; CHECK(stack >= 8192); worker_fn = fn; return 1; }
static void run_worker(void) { if (!setjmp(worker_exit)) worker_fn(NULL); }
const esp_partition_t *esp_partition_find_first(unsigned type, unsigned subtype, const char *name)
{ CHECK(type == 1 && subtype == 0x40); return !strcmp(name, "stm32_stage0") ? &partitions[0] : &partitions[1]; }
int esp_partition_read(const esp_partition_t *p, uint32_t offset, void *data, uint32_t n)
{ CHECK(offset <= p->size && n <= p->size - offset); memcpy(data, stage[p->id] + offset, n); return 0; }
int esp_partition_write(const esp_partition_t *p, uint32_t offset, const void *data, uint32_t n)
{
    uint32_t i; const uint8_t *bytes = data; CHECK(offset <= p->size && n <= p->size - offset);
    if (!write_limit) return -1; if (write_limit > 0) write_limit--;
    for (i = 0; i < n; i++) stage[p->id][offset + i] &= bytes[i]; write_calls++; return 0;
}
int esp_partition_erase_range(const esp_partition_t *p, uint32_t offset, uint32_t n)
{ CHECK(!offset && n == p->size); memset(stage[p->id], 0xFF, n); erase_calls++; return 0; }
esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t *c)
{ CHECK(!strncmp(c->url, "https://", 8) && c->crt_bundle_attach && c->disable_auto_redirect && c->timeout_ms <= 5000); read_at = 0; return (void *)1; }
int esp_http_client_open(esp_http_client_handle_t c, int length) { (void)c; CHECK(!length); return 0; }
int64_t esp_http_client_fetch_headers(esp_http_client_handle_t c) { (void)c; return http_size; }
int esp_http_client_get_status_code(esp_http_client_handle_t c) { (void)c; return status_code; }
int esp_http_client_is_chunked_response(esp_http_client_handle_t c) { (void)c; return chunked; }
int esp_http_client_read(esp_http_client_handle_t c, char *data, int length)
{
    unsigned n = (unsigned)length; (void)c; now++;
    if (read_limit >= 0 && read_at >= (unsigned)read_limit) return 0;
    if (n > 37) n = 37; if (n > http_size - read_at) n = http_size - read_at;
    memcpy(data, http_data + read_at, n); read_at += n; return (int)n;
}
int esp_http_client_close(esp_http_client_handle_t c) { (void)c; return 0; }
int esp_http_client_cleanup(esp_http_client_handle_t c) { (void)c; return 0; }
static void completion(const GwCommand *c, uint8_t code, uint8_t state) { CHECK(c->id && state == 255); result = code; completed++; }
static void load(const char *root, const char *name)
{ char path[1024]; FILE *f; snprintf(path, sizeof(path), "%s/%s", root, name); f = fopen(path, "rb"); CHECK(f); http_size = (uint32_t)fread(http_data, 1, sizeof(http_data), f); fclose(f); }
static int flash_read(void *ctx, uint32_t address, void *data, uint32_t n) { (void)ctx; CHECK(address >= OTA_META_A && address + n <= OTA_JOURNAL_ADDRESS); memcpy(data, flash + address - OTA_BOOT_ADDRESS, n); return 1; }
static int flash_erase(void *ctx, unsigned bank) { (void)ctx; CHECK(bank < 2); memset(flash + (bank ? OTA_META_B : OTA_META_A) - OTA_BOOT_ADDRESS, 0xFF, OTA_META_BANK_BYTES); return 1; }
static int flash_program(void *ctx, uint32_t address, uint32_t word) { uint8_t bytes[4]; unsigned i; (void)ctx; CHECK(address >= OTA_META_A && address <= OTA_JOURNAL_ADDRESS - 4); gw_put_u32(bytes, word); for (i = 0; i < 4; i++) flash[address - OTA_BOOT_ADDRESS + i] &= bytes[i]; return 1; }
static int app_erase(void *ctx) { (void)ctx; memset(flash + OTA_APP_ADDRESS - OTA_BOOT_ADDRESS, 0xFF, OTA_APP_BYTES); return 1; }
static int uart_source(void *ctx, uint32_t offset, void *data, uint32_t n)
{
    GwFrame f = {0}, reply; (void)ctx; f.type = OTA_MSG_BLOCK_REQUEST; f.session = 99; f.sequence = offset + 1; f.length = 8;
    gw_put_u32(f.payload, offset); gw_put_u32(f.payload + 4, n);
    if (ota_gateway_frame(&f, &reply, now) != 2 || reply.length != n + 4 || gw_get_u32(reply.payload) != offset) return 0;
    memcpy(data, reply.payload + 4, n); return 1;
}
int main(int argc, char **argv)
{
    GwCommand command = {0}; OtaGatewayView v; GwFrame f = {0}, reply; unsigned before, cut;
    OtaBootEngine e; OtaMeta meta; uint8_t bad;
    CHECK(argc == 2); memset(stage, 0xFF, sizeof(stage)); command.id = 1;
    ota_gateway_init(completion); ota_gateway_application(0x10800); load(argv[1], "ota_good.pkg");
    CHECK(ota_gateway_prepare(&command) == GW_CMD_PENDING && ota_gateway_prepare(&command) == GW_CMD_BUSY);
    run_worker(); ota_gateway_view(&v, now); CHECK(v.ready && !v.busy && v.phase == OTA_STAGED && result == GW_CMD_OK);
    CHECK(!memcmp(stage[0], http_data, http_size)); memcpy(old_slot, stage[0], sizeof(old_slot));
    printf("PASS real gateway download handles split HTTP reads and publishes only a fully signed committed slot\n");
    f.type = OTA_MSG_HEADER_REQUEST; f.session = 99; f.sequence = 1; f.length = 8;
    CHECK(ota_gateway_frame(&f, &reply, now) == 2 && reply.length == OTA_HEADER_BYTES);
    CHECK(!memcmp(reply.payload, http_data, OTA_HEADER_BYTES));
    CHECK(ota_gateway_prepare(&command) == GW_CMD_BUSY);
    memset(flash, 0xFF, sizeof(flash)); memset(&e, 0, sizeof(e)); e.storage = (OtaStorage){NULL, flash_read, flash_erase, flash_program};
    e.source = uart_source; e.erase_app = app_erase;
    CHECK(ota_boot_install(&e, reply.payload, 0) == OTA_OK);
    CHECK(ota_meta_load(&e.storage, &meta, &bad) && !bad && meta.state == OTA_META_TRIAL && meta.hold);
    CHECK(!memcmp(flash + OTA_APP_ADDRESS - OTA_BOOT_ADDRESS, http_data + OTA_HEADER_BYTES, http_size - OTA_HEADER_BYTES));
    printf("PASS downloaded persistent package serves the independent boot engine through UART requests without network APIs\n");
    f.type = OTA_MSG_BLOCK_REQUEST; f.length = 8; gw_put_u32(f.payload, OTA_APP_BYTES); gw_put_u32(f.payload + 4, 129);
    CHECK(ota_gateway_frame(&f, &reply, now) == 2 && !reply.length);
    printf("PASS boot block server rejects out-of-range offsets and oversized blocks\n");
    ota_gateway_application(0x10800);
    for (cut = 0; cut <= 3; cut++) {
        write_limit = (int)cut; command.id++;
        CHECK(ota_gateway_prepare(&command) == GW_CMD_PENDING); run_worker();
        CHECK(!memcmp(stage[0], old_slot, sizeof(old_slot)));
        if (cut < 3) CHECK(result == GW_CMD_FAULT);
        else CHECK(result == GW_CMD_OK);
        ota_gateway_init(completion); ota_gateway_view(&v, now); CHECK(v.ready && v.version == 0x10801);
        ota_gateway_application(0x10800);
    }
    write_limit = -1;
    printf("PASS staging interruptions at every payload/header write preserve the previous package across initialization\n");
    before = erase_calls; status_code = 301;
    CHECK(ota_gateway_prepare(&command) == GW_CMD_PENDING); run_worker(); CHECK(result == GW_CMD_FAULT && erase_calls == before);
    status_code = 200; chunked = 1;
    CHECK(ota_gateway_prepare(&command) == GW_CMD_PENDING); run_worker(); CHECK(result == GW_CMD_FAULT && erase_calls == before);
    chunked = 0; load(argv[1], "ota_bad_signature.pkg");
    CHECK(ota_gateway_prepare(&command) == GW_CMD_PENDING); run_worker(); CHECK(result == GW_CMD_FAULT && erase_calls == before);
    printf("PASS redirects, chunked/unknown-size delivery and bad signatures never erase a staging slot\n");
    load(argv[1], "ota_good.pkg"); read_limit = OTA_HEADER_BYTES + 50;
    CHECK(ota_gateway_prepare(&command) == GW_CMD_PENDING); run_worker(); CHECK(result == GW_CMD_FAULT);
    read_limit = -1; http_data[http_size - 1] ^= 1;
    CHECK(ota_gateway_prepare(&command) == GW_CMD_PENDING); run_worker(); CHECK(result == GW_CMD_FAULT);
    ota_gateway_init(completion); ota_gateway_view(&v, now); CHECK(v.ready && !memcmp(stage[0], old_slot, sizeof(old_slot)));
    printf("PASS truncated and corrupted downloads cannot replace the valid persistent package\n");
    printf("6 M8 gateway/staging groups passed\n"); return 0;
}
