#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "parking_maintenance.h"
#include "slot_inputs.h"
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
static uint32_t now = 100, irq, moves, stops;
static uint8_t emergency, local[2], homed = 1;
static MotorFault fault;
static MotorStatus motor_status;
uint32_t HAL_GetTick(void) { return now; }
uint32_t __get_PRIMASK(void) { return irq; }
void __disable_irq(void) { irq = 1; }
void __set_PRIMASK(uint32_t mask) { irq = mask; }
uint8_t sensor_read(SensorId id) { return id <= SENSOR_IR_2 ? local[id] : 0; }
uint8_t sensor_emergency_active(void) { return emergency; }
MotorFault stepper_get_fault(void) { return fault; }
MotorStatus stepper_get_status(MotorID motor) { (void)motor; return motor_status; }
uint8_t stepper_is_homed(MotorID motor) { (void)motor; return homed; }
void stepper_request_stop(MotorFault reason) { if (!fault) fault = reason; homed = 0; stops++; }
static uint8_t move(ParkingMotionType type, MotorID motor, uint32_t steps, MotorDirection dir, uint32_t id)
{ (void)type; (void)motor; (void)steps; (void)dir; (void)id; moves++; return 1; }
static void setup(ParkingContext *c)
{
    parking_init(c); c->state = PARK_IDLE; emergency = 0; fault = MOTOR_FAULT_NONE;
    homed = 1; motor_status = MOTOR_IDLE; moves = stops = 0;
    now = 100; local[0] = local[1] = 0; CHECK(slot_inputs_init(NULL)); slot_inputs_sample_local(now);
}
int main(void)
{
    ParkingContext c;
    ParkingSlot before[PARKING_SLOT_COUNT];
    AppEvent event = {0};
    unsigned i;
    setup(&c); c.slots[2].occupied = 1; c.slots[2].uid[0] = 42; c.slots[2].elapsed_ms = 1000; c.slots[2].start_tick = now;
    memcpy(before, c.slots, sizeof(before));
    CHECK(parking_maintenance_command(&c, GW_ACTION_ENTER, 1) == GW_CMD_OK);
    CHECK(c.maintenance && c.state == PARK_MAINTENANCE && stops == 1 && !homed && !moves);
    CHECK(!memcmp(before, c.slots, sizeof(before)) && !c.pending);
    printf("PASS maintenance stops output, invalidates homing and preserves parking records\n");
    for (i = 0; i < 4; i++) {
        event.type = i == 0 ? APP_EVENT_CARD_DETECTED : i == 1 ? APP_EVENT_KEY_PRESS :
                     i == 2 ? APP_EVENT_MOTION_DONE : APP_EVENT_SENSOR_CHANGED;
        parking_handle_event(&c, &event, move); CHECK(c.state == PARK_MAINTENANCE && !moves);
    }
    parking_begin_home(&c, move, 1); CHECK(c.state == PARK_MAINTENANCE && !moves);
    parking_poll(&c, now + 1000); CHECK(c.maintenance && c.state == PARK_MAINTENANCE);
    CHECK(c.slots[2].elapsed_ms == 2000);
    printf("PASS card/button/late motion events and direct home cannot bypass maintenance; billing continues\n");
    CHECK(parking_maintenance_command(&c, GW_ACTION_EXIT, 1) == GW_CMD_OK);
    CHECK(!c.maintenance && c.state == PARK_FAULT && fault == MOTOR_FAULT_STOP && !homed && !moves);
    event.type = APP_EVENT_KEY_LONG_PRESS; slot_inputs_sample_local(now);
    parking_handle_event(&c, &event, move); CHECK(c.state == PARK_MOVING_HOME && moves == 1);
    printf("PASS remote exit does not move or clear faults; a subsequent local recovery initiates homing\n");
    setup(&c); CHECK(parking_maintenance_command(&c, GW_ACTION_ENTER, 1) == GW_CMD_OK);
    event.type = APP_EVENT_EMERGENCY_ON; emergency = 1;
    parking_handle_event(&c, &event, move); CHECK(c.maintenance && c.state == PARK_MAINTENANCE && !moves);
    CHECK(parking_maintenance_command(&c, GW_ACTION_EXIT, 1) == GW_CMD_EMERGENCY);
    event.type = APP_EVENT_KEY_LONG_PRESS; parking_handle_event(&c, &event, move); CHECK(c.maintenance);
    emergency = 0; parking_handle_event(&c, &event, move);
    CHECK(!c.maintenance && c.state == PARK_FAULT && !moves);
    printf("PASS emergency remains latched; local long press exits without network and never auto-resumes\n");
    setup(&c); CHECK(parking_maintenance_command(&c, GW_ACTION_ENTER, 0) == GW_CMD_BUSY);
    motor_status = MOTOR_RUNNING; CHECK(parking_maintenance_command(&c, GW_ACTION_ENTER, 1) == GW_CMD_BUSY);
    motor_status = MOTOR_IDLE;
    for (i = 1; i <= 8; i++) {
        if (i == PARK_FULL) continue;
        c.state = (ParkingState)i; CHECK(parking_maintenance_command(&c, GW_ACTION_ENTER, 1) == GW_CMD_STATE);
    }
    c.state = PARK_IDLE; c.pending = 1; CHECK(parking_maintenance_command(&c, GW_ACTION_ENTER, 1) == GW_CMD_STATE);
    c.pending = 0; c.expected_command_id = 7; CHECK(parking_maintenance_command(&c, GW_ACTION_ENTER, 1) == GW_CMD_STATE);
    CHECK(!stops);
    printf("PASS active/queued motion, user selection, payment, fault and unfinished transactions reject entry\n");
    setup(&c); c.reconcile_required = 1; CHECK(parking_maintenance_command(&c, 1, 1) == GW_CMD_FAULT);
    c.reconcile_required = 0; c.storage_fault = 1; CHECK(parking_maintenance_command(&c, 1, 1) == GW_CMD_FAULT);
    c.storage_fault = 0; homed = 0; CHECK(parking_maintenance_command(&c, 1, 1) == GW_CMD_FAULT);
    homed = 1; now = 400; CHECK(parking_maintenance_command(&c, 1, 1) == GW_CMD_INPUT);
    local[0] = 1; slot_inputs_sample_local(now); CHECK(parking_maintenance_command(&c, 1, 1) == GW_CMD_INPUT);
    CHECK(!stops && !c.maintenance);
    printf("PASS storage/reconciliation, invalid homing, stale and contradictory inputs block entry\n");
    printf("6 M6 maintenance groups passed\n"); return 0;
}
