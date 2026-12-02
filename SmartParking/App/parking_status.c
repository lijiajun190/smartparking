#include "parking_status.h"
#include "bsp_clock.h"
#include "bsp_sensors.h"
#include "parking_service.h"
#include "FreeRTOS.h"
#include "task.h"
#include <string.h>

static ParkingStatus published;
static uint8_t ready;
void parking_status_publish(const ParkingContext *ctx, uint32_t now)
{
    ParkingStatus next = {0};
    unsigned i;
    if (!ctx) return;
    next.tick = now;
    next.state = ctx->state;
    next.motion_phase = ctx->motion_phase;
    memcpy(next.slots, ctx->slots, sizeof(next.slots));
    next.selected_slot = ctx->selected_slot;
    next.pending = ctx->pending;
    next.reconcile_required = ctx->reconcile_required;
    next.storage_fault = ctx->storage_fault;
    next.maintenance = ctx->maintenance;
    next.upgrading = ctx->upgrading;
    next.quote_cents = ctx->quote_cents;
    next.quote_seconds = ctx->quote_seconds;
    next.quote_uncertain = ctx->quote_uncertain;
    next.epoch = bsp_clock_now();
    next.sensors = sensor_read_all();
    if (!slot_inputs_read(&next.inputs, now)) {
        for (i = 0U; i < PARKING_SLOT_COUNT; i++)
            next.inputs.slots[i].quality = SLOT_INPUT_UNKNOWN;
        next.inputs.tick = now;
    }
    next.sms_status = parking_service_sms_status();
    next.fault = stepper_get_fault();
    for (i = 0U; i < MOTOR_COUNT; i++) {
        next.position[i] = stepper_get_position((MotorID)i);
        next.homed[i] = stepper_is_homed((MotorID)i);
    }
    /* 所有读取者只会看到一次完整发布，不会读到复制一半的车位数据。 */
    taskENTER_CRITICAL();
    next.sequence = published.sequence + 1U;
    published = next;
    ready = 1U;
    taskEXIT_CRITICAL();
}
uint8_t parking_status_read(ParkingStatus *snapshot)
{
    uint8_t valid;
    if (!snapshot) return 0U;
    taskENTER_CRITICAL();
    valid = ready;
    if (valid) *snapshot = published;
    taskEXIT_CRITICAL();
    return valid;
}
