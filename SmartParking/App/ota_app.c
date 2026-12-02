#include "app_config.h"
#if APP_ENABLE_OTA
#include "ota_app.h"
#include "ota_flash.h"
#include "gateway_command.h"
#include "bsp_sensors.h"
#include "health_watch.h"
static OtaStorage storage;
static OtaMeta meta;
static uint8_t valid, initialized, reboot_pending, failed;
static uint32_t started, reboot_started;
static void init(void)
{
    uint8_t corrupt;
    if (initialized) return;
    initialized = 1; started = HAL_GetTick(); storage = ota_stm32_storage();
    valid = ota_meta_load(&storage, &meta, &corrupt) && !corrupt;
}
void ota_app_start(ParkingContext *c)
{
    init();
    if (!valid || meta.hold || meta.state != OTA_META_CONFIRMED || gw_get_u32(meta.header + 16) != APP_FIRMWARE_VERSION) {
        c->maintenance = 1; c->state = PARK_MAINTENANCE; c->motion_phase = MOTION_PHASE_IDLE;
        c->upgrading = !valid || meta.state != OTA_META_CONFIRMED || gw_get_u32(meta.header + 16) != APP_FIRMWARE_VERSION;
        stepper_request_stop(MOTOR_FAULT_STOP);
    }
}
int ota_app_release(void)
{
    init();
    if (!valid || failed || reboot_pending || meta.state != OTA_META_CONFIRMED ||
        gw_get_u32(meta.header + 16) != APP_FIRMWARE_VERSION) return 0;
    if (!meta.hold) return 1;
    meta.hold = 0;
    if (!ota_meta_save(&storage, &meta)) { meta.hold = 1; failed = 1; return 0; }
    return 1;
}
uint8_t ota_app_install(ParkingContext *c, uint8_t idle)
{
    init();
    if (!valid || failed || reboot_pending || meta.state != OTA_META_CONFIRMED) return GW_CMD_FAULT;
    if (!c->maintenance || c->upgrading || c->state != PARK_MAINTENANCE || c->pending || !idle ||
        c->motion_phase != MOTION_PHASE_IDLE) return GW_CMD_STATE;
    if (sensor_emergency_active()) return GW_CMD_EMERGENCY;
    if (c->storage_fault || c->reconcile_required || !parking_inputs_match_records(c)) return GW_CMD_INPUT;
    if (stepper_get_fault() != MOTOR_FAULT_STOP ||
        stepper_get_status(MOTOR_A) == MOTOR_RUNNING || stepper_get_status(MOTOR_B) == MOTOR_RUNNING) return GW_CMD_FAULT;
    meta.state = OTA_META_REQUESTED; meta.hold = 1; meta.attempts = 0;
    if (!ota_meta_save(&storage, &meta)) { failed = 1; return GW_CMD_FAULT; }
    c->upgrading = 1; reboot_pending = 1; reboot_started = HAL_GetTick(); return GW_CMD_OK;
}
void ota_app_poll(ParkingContext *c, uint8_t idle)
{
    uint32_t now = HAL_GetTick(); init();
    if (reboot_pending && (uint32_t)(now - reboot_started) >= 1000U) {
        stepper_request_stop(MOTOR_FAULT_STOP); ota_stm32_reset(); return;
    }
    if (!valid || meta.state != OTA_META_TRIAL) return;
    if ((uint32_t)(now - started) >= 3000U && idle && c->maintenance && !c->storage_fault &&
        !c->reconcile_required && !c->pending && !sensor_emergency_active() && parking_inputs_match_records(c) &&
        gw_get_u32(meta.header + 16) == APP_FIRMWARE_VERSION && health_check(now)) {
        meta.state = OTA_META_CONFIRMED; meta.hold = 1;
        if (ota_meta_save(&storage, &meta)) { c->upgrading = 0; return; }
        meta.state = OTA_META_TRIAL; failed = 1;
    }
    if ((uint32_t)(now - started) >= 15000U) ota_stm32_reset();
}
void ota_app_status(uint8_t *p)
{
    uint32_t phase; init();
    phase = !valid ? OTA_RECOVERY : meta.state == OTA_META_TRIAL ? OTA_TRIAL :
        meta.state == OTA_META_CONFIRMED ? OTA_CONFIRMED : OTA_REQUESTED;
    gw_put_u32(p, phase); gw_put_u32(p + 4, failed ? OTA_ERR_META : OTA_OK);
    gw_put_u32(p + 8, 0); gw_put_u32(p + 12, gw_get_u32(meta.header + 20));
    gw_put_u32(p + 16, APP_FIRMWARE_VERSION); gw_put_u32(p + 20, valid ? meta.state : 0);
}
#endif
