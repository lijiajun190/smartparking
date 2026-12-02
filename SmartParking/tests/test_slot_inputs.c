/* Real input service/FSM with cached remote observations and deterministic time. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "slot_inputs.h"
#include "parking_fsm.h"
#include "app_config.h"
#include "motion_config.h"
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
static uint32_t now, irq, requests, saves, notices, tests;
static uint8_t local[2], emergency;
static MotorFault fault;
static uint32_t persistence_delay;
static SlotInputConfig config[PARKING_SLOT_COUNT];
uint32_t HAL_GetTick(void) { return now; }
uint32_t __get_PRIMASK(void) { return irq; }
void __disable_irq(void) { irq = 1U; }
void __set_PRIMASK(uint32_t mask) { irq = mask; }
uint8_t sensor_read(SensorId id) { return id <= SENSOR_IR_2 ? local[id] : 0U; }
uint8_t sensor_emergency_active(void) { return emergency; }
MotorStatus stepper_get_status(MotorID motor) { (void)motor; return MOTOR_IDLE; }
void stepper_request_stop(MotorFault reason) { if (!fault) fault = reason; }
static uint8_t save(const ParkingContext *ctx) { (void)ctx; saves++; now += persistence_delay; return 1U; }
static void notice(const ParkingContext *ctx, uint8_t kind) { (void)ctx; if (kind == 1U || kind == 2U) notices++; }
static uint8_t move(ParkingMotionType type, MotorID motor, uint32_t steps, MotorDirection dir, uint32_t id)
{ (void)type; (void)motor; (void)steps; (void)dir; CHECK(id); requests++; return 1U; }
static void pass(const char *name) { tests++; printf("PASS %s\n", name); }
static void remote_config(uint8_t all)
{
    unsigned i;
    for (i = 0U; i < PARKING_SLOT_COUNT; i++)
        config[i] = (SlotInputConfig){SLOT_SOURCE_NONE, SENSOR_ID_COUNT, 0U, 0U, 0U};
    for (i = 0U; i < (all ? PARKING_SLOT_COUNT : 2U); i++)
        config[i] = (SlotInputConfig){SLOT_SOURCE_REMOTE, SENSOR_ID_COUNT, 1U, (uint8_t)i, 250U};
    CHECK(slot_inputs_init(config));
}
static void context(ParkingContext *ctx)
{
    parking_init(ctx); ctx->state = PARK_IDLE; ctx->persist = save; ctx->notice = notice;
    now = 100U; irq = requests = saves = notices = 0U; emergency = 0U; fault = MOTOR_FAULT_NONE;
    persistence_delay = 0U;
}
static void event(ParkingContext *ctx, AppEventType type)
{
    AppEvent e = {0};
    e.type = type; e.tick = now; e.uid[0] = 42U;
    e.value = ctx->expected_motor; e.command_id = ctx->expected_command_id;
    e.command_type = ctx->expected_command_type;
    parking_handle_event(ctx, &e, move);
}
static void sample(uint32_t sequence, uint16_t occupied, uint16_t valid)
{ CHECK(slot_inputs_remote_update(1U, sequence, occupied, valid, now)); }
static void start_transfer(ParkingContext *ctx)
{
    context(ctx); remote_config(1U); sample(1U, 0U, 15U);
    event(ctx, APP_EVENT_CARD_DETECTED); CHECK(ctx->state == PARK_SELECT_ACTION && ctx->selected_slot == 0U);
    event(ctx, APP_EVENT_KEY_PRESS); CHECK(ctx->pending == 1U && ctx->state == PARK_MOVING_IN && saves == 1U);
}
static void through_transfer(ParkingContext *ctx)
{
    event(ctx, APP_EVENT_MOTION_DONE); /* horizontal -> vertical */
    event(ctx, APP_EVENT_MOTION_DONE); /* vertical -> HOME B; feedback checkpoint */
    CHECK(ctx->motion_phase == MOTION_PHASE_RETURN_V);
    event(ctx, APP_EVENT_MOTION_DONE); /* HOME B -> HOME A */
}
static void cache_tests(void)
{
    SlotInputsSnapshot a, b;
    uint32_t baseline;
    CHECK(!slot_inputs_configured() && !slot_inputs_read(&a, 0U));
    CHECK(slot_inputs_init(NULL));
    CHECK(slot_inputs_read(&a, 0U) && !slot_inputs_all_ready(&a));
    CHECK(a.slots[0].quality == SLOT_INPUT_UNKNOWN && a.slots[2].quality == SLOT_INPUT_NO_FEEDBACK);
    local[0] = 1U; local[1] = 0U; slot_inputs_sample_local(10U);
    CHECK(slot_inputs_read(&a, 10U) && slot_inputs_all_ready(&a));
    CHECK(slot_inputs_match(&a, 0U, 1U) && !slot_inputs_match(&a, 0U, 0U));
    CHECK(slot_inputs_match(&a, 1U, 0U) && slot_inputs_match(&a, 2U, 1U));
    local[0] = 0U; CHECK(slot_inputs_read(&b, 10U) && b.slots[0].occupied == 1U);
    slot_inputs_sample_local(11U); CHECK(slot_inputs_read(&b, 11U) && !b.slots[0].occupied);
    CHECK(a.slots[0].occupied == 1U && b.slots[0].sequence != a.slots[0].sequence);
    CHECK(a.slots[0].sequence == a.slots[1].sequence && b.slots[2].quality == SLOT_INPUT_NO_FEEDBACK);
    pass("default mapping, explicit no-feedback, cache reads, atomic local sampling and copy isolation");

    remote_config(0U); CHECK(slot_inputs_read(&a, 100U));
    CHECK(a.slots[0].quality == SLOT_INPUT_UNKNOWN && !slot_inputs_match(&a, 0U, 0U));
    CHECK(!slot_inputs_remote_update(2U, 1U, 0U, 3U, 100U));
    CHECK(!slot_inputs_remote_update(1U, 0U, 0U, 3U, 100U));
    CHECK(slot_inputs_remote_update(1U, 10U, 1U, 3U, 100U));
    CHECK(slot_inputs_read(&a, 100U) && slot_inputs_all_ready(&a));
    CHECK(a.slots[0].occupied && !a.slots[1].occupied && a.slots[0].sequence == a.slots[1].sequence);
    CHECK(!slot_inputs_remote_update(1U, 10U, 0U, 3U, 200U));
    CHECK(!slot_inputs_remote_update(1U, 9U, 0U, 3U, 200U));
    CHECK(slot_inputs_read(&b, 200U) && b.slots[0].occupied && b.slots[0].updated_tick == 100U);
    pass("node snapshots update together; duplicate, older and unmapped samples never refresh freshness");

    CHECK(slot_inputs_read(&a, 350U) && a.slots[0].quality == SLOT_INPUT_VALID);
    CHECK(slot_inputs_read(&a, 351U) && a.slots[0].quality == SLOT_INPUT_STALE);
    CHECK(!slot_inputs_all_match(&a, 0U) && !slot_inputs_match(&a, 0U, 1U));
    CHECK(slot_inputs_read(&a, 100U) && a.slots[0].quality == SLOT_INPUT_STALE);
    CHECK(slot_inputs_remote_update(1U, 11U, 0U, 3U, 400U));
    CHECK(slot_inputs_read(&a, 400U) && slot_inputs_all_match(&a, 0U));
    pass("age boundary, stale latch and fresh-sample recovery cannot reinterpret expired occupancy as empty");

    CHECK(slot_inputs_remote_update(1U, 12U, 3U, 1U, 410U));
    CHECK(slot_inputs_read(&a, 410U) && a.slots[1].quality == SLOT_INPUT_UNKNOWN);
    CHECK(!slot_inputs_match(&a, 1U, 0U) && !slot_inputs_match(&a, 1U, 1U));
    slot_inputs_remote_offline(1U); CHECK(slot_inputs_read(&a, 420U));
    CHECK(a.slots[0].quality == SLOT_INPUT_OFFLINE && a.slots[1].quality == SLOT_INPUT_OFFLINE);
    CHECK(!slot_inputs_remote_update(1U, 12U, 0U, 3U, 420U));
    slot_inputs_remote_restart(1U); CHECK(slot_inputs_read(&a, 420U) && !slot_inputs_all_ready(&a));
    CHECK(slot_inputs_remote_update(1U, 1U, 0U, 3U, 421U));
    CHECK(slot_inputs_read(&a, 421U) && slot_inputs_all_match(&a, 0U));
    pass("invalid channel, offline and confirmed restart remain unknown until a complete new sample");

    remote_config(0U);
    CHECK(slot_inputs_remote_update(1U, UINT32_MAX, 0U, 3U, 0xFFFFFFF0U));
    CHECK(slot_inputs_read(&a, 0x20U) && slot_inputs_all_ready(&a));
    baseline = a.slots[0].sequence;
    CHECK(slot_inputs_remote_update(1U, 1U, 0U, 3U, 0x21U));
    CHECK(slot_inputs_read(&a, 0x21U) && slot_inputs_after(&a, 0U, baseline, 0xFFFFFFF0U));
    CHECK(!slot_inputs_after(&a, 0U, a.slots[0].sequence, 0xFFFFFFF0U));
    CHECK(!slot_inputs_after(&a, 0U, baseline, 0x22U));
    CHECK(slot_inputs_read(&a, 0x21U + 251U) && !slot_inputs_all_ready(&a));
    pass("tick rollover, source sequence rollover and transfer-checkpoint freshness");

    remote_config(0U); config[1] = config[0]; CHECK(!slot_inputs_init(config));
    CHECK(!slot_inputs_configured() && !slot_inputs_read(&a, 0U));
    CHECK(slot_inputs_init(NULL));
    config[0] = (SlotInputConfig){SLOT_SOURCE_LOCAL, SENSOR_LIMIT_1, 0U, 0U, 100U};
    CHECK(!slot_inputs_init(config));
    remote_config(0U); config[0].max_age_ms = 0U; CHECK(!slot_inputs_init(config));
    remote_config(0U); config[0].channel = 16U; CHECK(!slot_inputs_init(config));
    remote_config(0U); config[0].node_id = 248U; CHECK(!slot_inputs_init(config));
    remote_config(0U); config[0].max_age_ms = 0x80000000UL; CHECK(!slot_inputs_init(config));
    CHECK(!slot_inputs_match(NULL, 0U, 0U) && !slot_inputs_after(NULL, 0U, 0U, 0U));
    CHECK(slot_inputs_init(NULL)); irq = 1U; slot_inputs_sample_local(0U);
    CHECK(irq == 1U && slot_inputs_read(&a, 0U) && irq == 1U); irq = 0U;
    pass("invalid bindings fail closed, axes cannot be occupancy sensors, and interrupt masks are preserved");
}
static void business_tests(void)
{
    ParkingContext ctx;
    ParkingSlot empty[PARKING_SLOT_COUNT] = {{0}};
    unsigned before;
    context(&ctx); remote_config(1U);
    event(&ctx, APP_EVENT_CARD_DETECTED); CHECK(ctx.state == PARK_FULL && !requests);
    sample(1U, 0U, 15U); event(&ctx, APP_EVENT_CARD_DETECTED);
    CHECK(ctx.state == PARK_SELECT_ACTION && ctx.selected_slot == 0U);
    slot_inputs_remote_offline(1U); event(&ctx, APP_EVENT_KEY_PRESS);
    CHECK(ctx.state == PARK_IDLE && !requests && !ctx.pending && !saves);
    pass("unknown inputs are unassignable and loss after selection rejects confirmation before persistence");

    context(&ctx); remote_config(0U);
    event(&ctx, APP_EVENT_CARD_DETECTED); CHECK(ctx.state == PARK_SELECT_ACTION && ctx.selected_slot == 2U);
    event(&ctx, APP_EVENT_KEY_PRESS); CHECK(ctx.pending == 1U && requests == 1U);
    pass("explicit no-feedback lower slots keep legacy eligibility without treating a remote failure as no sensor");

    context(&ctx); remote_config(1U); ctx.slots[0].occupied = 1U; ctx.slots[0].uid[0] = 42U;
    event(&ctx, APP_EVENT_CARD_DETECTED); CHECK(ctx.state == PARK_WAIT_PAYMENT);
    event(&ctx, APP_EVENT_KEY_LONG_PRESS); CHECK(!ctx.pending && !requests);
    sample(1U, 1U, 15U); event(&ctx, APP_EVENT_KEY_LONG_PRESS);
    CHECK(ctx.state == PARK_MOVING_OUT && requests == 1U);
    pass("retrieval requires valid occupied feedback before starting its persisted transaction");

    start_transfer(&ctx); sample(2U, 1U, 15U); through_transfer(&ctx);
    event(&ctx, APP_EVENT_MOTION_DONE);
    CHECK(ctx.state == PARK_FAULT && ctx.pending == 1U && !ctx.slots[0].occupied);
    CHECK(ctx.reconcile_required && fault == MOTOR_FAULT_INPUT && saves == 1U && !notices);
    pass("matching feedback sampled before transfer completion cannot commit occupancy or emit success");

    start_transfer(&ctx); through_transfer(&ctx); now++;
    sample(2U, 1U, 15U); event(&ctx, APP_EVENT_MOTION_DONE);
    CHECK(ctx.state == PARK_IDLE && ctx.slots[0].occupied && !ctx.pending && saves == 2U && notices == 1U);
    event(&ctx, APP_EVENT_MOTION_DONE); CHECK(saves == 2U && notices == 1U);
    pass("new valid post-transfer observation commits exactly once with the original command matching");

    start_transfer(&ctx); before = requests; slot_inputs_remote_offline(1U);
    parking_poll(&ctx, now); CHECK(ctx.state == PARK_FAULT && ctx.pending && ctx.reconcile_required);
    CHECK(fault == MOTOR_FAULT_INPUT && requests == before);
    sample(2U, 0U, 15U); event(&ctx, APP_EVENT_KEY_LONG_PRESS);
    CHECK(ctx.state == PARK_FAULT && requests == before);
    pass("in-flight input loss stops and latches; communication recovery cannot resume the old transaction");

    start_transfer(&ctx); now += 251U; parking_poll(&ctx, now);
    CHECK(ctx.state == PARK_FAULT && fault == MOTOR_FAULT_INPUT && saves == 1U);
    pass("periodic polling catches stale feedback without relying on any new event");

    context(&ctx); remote_config(1U);
    CHECK(!parking_inputs_match_records(&ctx) && !parking_inputs_match_slots(empty));
    parking_begin_home(&ctx, move, 0U);
    CHECK(ctx.state == PARK_FAULT && ctx.reconcile_required && !requests);
    CHECK(!parking_reconcile(&ctx, empty));
    sample(1U, 0U, 15U); CHECK(parking_reconcile(&ctx, empty) && !ctx.reconcile_required);
    parking_begin_home(&ctx, move, 1U); CHECK(ctx.state == PARK_MOVING_HOME && requests == 1U);
    slot_inputs_remote_offline(1U); parking_poll(&ctx, now);
    CHECK(ctx.state == PARK_FAULT && requests == 1U && ctx.reconcile_required);
    pass("startup, reconciliation and homing share readiness rules; homing input loss cannot advance");

    context(&ctx); remote_config(1U); ctx.state = PARK_FAULT;
    sample(1U, 0U, 15U); now += 251U;
    CHECK(!parking_reconcile(&ctx, empty) && !parking_inputs_match_slots(empty));
    sample(2U, 1U, 15U); CHECK(!parking_reconcile(&ctx, empty));
    empty[0].occupied = 1U; empty[0].uid[0] = 0xAAU;
    CHECK(parking_reconcile(&ctx, empty) && ctx.slots[0].occupied);
    pass("stale and contradictory observations block reconciliation; valid observation never overwrites UID records itself");

    context(&ctx); remote_config(1U); sample(1U, 0U, 15U);
    event(&ctx, APP_EVENT_CARD_DETECTED); persistence_delay = 251U;
    event(&ctx, APP_EVENT_KEY_PRESS);
    CHECK(ctx.state == PARK_FAULT && ctx.pending && ctx.reconcile_required && !requests && saves == 1U);
    CHECK(fault == MOTOR_FAULT_INPUT);
    pass("input freshness is rechecked after a slow pending-record write before any movement starts");
}
int main(void)
{
    cache_tests(); business_tests(); printf("%lu M3 input/business groups passed\n", (unsigned long)tests); return 0;
}
