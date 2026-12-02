#include "parking_maintenance.h"
#include "bsp_sensors.h"
#include "app_config.h"
#if APP_ENABLE_OTA
#include "ota_app.h"
#endif
uint8_t parking_maintenance_command(ParkingContext *c, uint8_t action, uint8_t idle)
{
    if (!c || (action != GW_ACTION_ENTER && action != GW_ACTION_EXIT)) return GW_CMD_MALFORMED;
    if (sensor_emergency_active()) return GW_CMD_EMERGENCY;
    if (!idle || stepper_get_status(MOTOR_A) == MOTOR_RUNNING || stepper_get_status(MOTOR_B) == MOTOR_RUNNING)
        return GW_CMD_BUSY;
    if (action == GW_ACTION_EXIT) {
        if (!c->maintenance || c->upgrading) return GW_CMD_STATE;
#if APP_ENABLE_OTA
        if (!ota_app_release()) return GW_CMD_FAULT;
#endif
        c->maintenance = 0; c->state = PARK_FAULT;
        /* Keep the stop latch, faults and invalid homing. Local recovery must rehome. */
        return GW_CMD_OK;
    }
    if (c->maintenance || (c->state != PARK_IDLE && c->state != PARK_FULL) ||
        c->pending || c->motion_phase != MOTION_PHASE_IDLE || c->expected_command_id) return GW_CMD_STATE;
    if (c->storage_fault || c->reconcile_required || stepper_get_fault() != MOTOR_FAULT_NONE ||
        !stepper_is_homed(MOTOR_A) || !stepper_is_homed(MOTOR_B)) return GW_CMD_FAULT;
    if (!parking_inputs_match_records(c)) return GW_CMD_INPUT;
    c->maintenance = 1; c->state = PARK_MAINTENANCE;
    stepper_request_stop(MOTOR_FAULT_STOP);
    return GW_CMD_OK;
}
