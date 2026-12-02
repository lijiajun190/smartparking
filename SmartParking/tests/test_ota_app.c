#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ota_app.h"
#include "ota_flash.h"
#include "gateway_command.h"
#include "health_watch.h"
#include "bsp_sensors.h"
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
static uint8_t flash[2][OTA_META_BANK_BYTES], input_ok = 1, healthy = 1;
static uint32_t now, resets, stops;
static int fail_write;
static MotorFault fault;
uint32_t HAL_GetTick(void) { return now; }
uint8_t sensor_emergency_active(void) { return 0; }
uint8_t parking_inputs_match_records(const ParkingContext *c) { (void)c; return input_ok; }
MotorFault stepper_get_fault(void) { return fault; }
MotorStatus stepper_get_status(MotorID motor) { (void)motor; return MOTOR_STOPPED; }
void stepper_request_stop(MotorFault code) { fault = code; stops++; }
uint8_t health_check(uint32_t tick) { (void)tick; return healthy; }
void ota_stm32_reset(void) { resets++; }
static int read_flash(void *ctx, uint32_t address, void *data, uint32_t length)
{
    unsigned bank = address >= OTA_META_B; uint32_t offset = address - (bank ? OTA_META_B : OTA_META_A); (void)ctx;
    CHECK(offset <= OTA_META_BANK_BYTES && length <= OTA_META_BANK_BYTES - offset);
    memcpy(data, flash[bank] + offset, length); return 1;
}
static int erase(void *ctx, unsigned bank) { (void)ctx; CHECK(bank < 2); if (fail_write) return 0; memset(flash[bank], 0xFF, sizeof(flash[bank])); return 1; }
static int program(void *ctx, uint32_t address, uint32_t word)
{
    uint8_t bytes[4]; unsigned i, bank = address >= OTA_META_B;
    uint32_t offset = address - (bank ? OTA_META_B : OTA_META_A); (void)ctx;
    if (fail_write) return 0;
    CHECK(offset <= OTA_META_BANK_BYTES - 4); gw_put_u32(bytes, word);
    for (i = 0; i < 4; i++) flash[bank][offset + i] &= bytes[i]; return 1;
}
OtaStorage ota_stm32_storage(void) { OtaStorage s = {NULL, read_flash, erase, program}; return s; }
int main(int argc, char **argv)
{
    OtaMeta meta = {0}, saved; OtaStorage s = ota_stm32_storage(); ParkingContext c = {0};
    uint8_t bad; FILE *file; int scenario;
    CHECK(argc == 3); scenario = atoi(argv[2]); memset(flash, 0xFF, sizeof(flash));
    file = fopen(argv[1], "rb"); CHECK(file && fread(meta.header, 1, OTA_HEADER_BYTES, file) == OTA_HEADER_BYTES); fclose(file);
    meta.state = scenario == 2 || scenario == 3 ? OTA_META_TRIAL : OTA_META_CONFIRMED; meta.hold = 1;
    if (scenario == 7) gw_put_u32(meta.header + 16, 0x99999);
    if (scenario != 6) CHECK(ota_meta_save(&s, &meta));
    ota_app_start(&c); CHECK(c.maintenance && c.state == PARK_MAINTENANCE && stops == 1);
    if (scenario == 1) {
        CHECK(!c.upgrading && ota_app_release());
        CHECK(ota_meta_load(&s, &saved, &bad) && !saved.hold && saved.state == OTA_META_CONFIRMED);
        printf("PASS confirmed persistent hold blocks startup homing until an explicit release is committed\n");
    } else if (scenario == 2) {
        CHECK(c.upgrading && !ota_app_release()); now = 3001; ota_app_poll(&c, 1);
        CHECK(!c.upgrading && !resets && ota_meta_load(&s, &saved, &bad) && saved.state == OTA_META_CONFIRMED && saved.hold);
        CHECK(ota_app_release());
        printf("PASS trial self-test confirms after health/input checks while preserving the maintenance hold\n");
    } else if (scenario == 3) {
        healthy = input_ok = 0; now = 15001; ota_app_poll(&c, 1);
        CHECK(resets == 1 && c.upgrading && ota_meta_load(&s, &saved, &bad) && saved.state == OTA_META_TRIAL);
        printf("PASS failed trial self-test resets without confirming or clearing the hold\n");
    } else if (scenario == 4) {
        CHECK(ota_app_install(&c, 1) == GW_CMD_OK && c.upgrading && !ota_app_release());
        CHECK(ota_meta_load(&s, &saved, &bad) && saved.state == OTA_META_REQUESTED && saved.hold);
        now = 999; ota_app_poll(&c, 1); CHECK(!resets);
        now = 1000; ota_app_poll(&c, 1); CHECK(resets == 1);
        printf("PASS install persists REQUESTED before reset and leaves a finite ACK delivery interval\n");
    } else if (scenario == 5) {
        fail_write = 1; CHECK(ota_app_install(&c, 1) == GW_CMD_FAULT && !resets && !ota_app_release());
        CHECK(c.maintenance && ota_meta_load(&s, &saved, &bad) && saved.state == OTA_META_CONFIRMED);
        printf("PASS metadata failure cannot reboot or release the locked application\n");
    } else if (scenario == 6) {
        CHECK(c.upgrading && !ota_app_release() && ota_app_install(&c, 1) == GW_CMD_FAULT && !resets);
        printf("PASS missing metadata fails closed instead of treating an unprovisioned app as confirmed\n");
    } else {
        CHECK(c.upgrading && !ota_app_release() && !resets);
        printf("PASS package/build version mismatch cannot release the persistent maintenance hold\n");
    }
    return 0;
}
