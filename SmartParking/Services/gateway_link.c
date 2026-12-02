#include "app_config.h"
#if APP_ENABLE_GATEWAY
#include "gateway_link.h"
#include "gateway_protocol.h"
#include "gateway_command.h"
#include "parking_maintenance.h"
#if APP_ENABLE_OTA
#include "ota_app.h"
#endif
#include "parking_status.h"
#include "health_watch.h"
#include "usart.h"
#include "cmsis_os.h"
#include "FreeRTOS.h"
#include "task.h"
#include <string.h>

#define RX_BYTES 256U
#define EVENT_COUNT 8U
static uint8_t rx_byte, rx_ring[RX_BYTES];
static volatile uint16_t rx_head, rx_tail;
static volatile uint8_t rx_failed, rx_lost;
static volatile uint32_t rx_errors;
static GwParser parser;
static GwEvent events[EVENT_COUNT];
static uint8_t event_head, event_tail, event_count;
static uint32_t event_id, event_drops, boot_id;
static GwCommandLedger commands;
static uint32_t poll_session, poll_sequence, poll_tick, command_deadline;
static uint8_t command_waiting;
static osThreadId_t gateway_thread;
static const osThreadAttr_t gateway_attributes = {
    .name = "GatewayTask", .stack_size = 3072U, .priority = osPriorityBelowNormal
};

void gateway_receive_complete(void)
{
    uint16_t next = (uint16_t)((rx_head + 1U) % RX_BYTES);
    if (next == rx_tail) { rx_lost = 1U; rx_errors++; }
    else if (!rx_lost) { rx_ring[rx_head] = rx_byte; rx_head = next; }
    if (HAL_UART_Receive_IT(&huart2, &rx_byte, 1U) != HAL_OK) rx_failed = 1U;
}
void gateway_receive_error(void) { rx_failed = 1U; rx_errors++; }

static uint8_t receive(uint8_t *byte)
{
    uint8_t available = 0;
    uint32_t mask = __get_PRIMASK();
    __disable_irq();
    if (rx_lost) {
        rx_tail = rx_head; rx_lost = 0;
        gw_parser_reset(&parser);
    }
    if (rx_tail != rx_head) {
        *byte = rx_ring[rx_tail]; rx_tail = (uint16_t)((rx_tail + 1U) % RX_BYTES); available = 1;
    }
    __set_PRIMASK(mask);
    return available;
}
static uint8_t send_frame(const GwFrame *frame)
{
    uint8_t bytes[GW_MAX_FRAME];
    size_t size = gw_frame_encode(frame, bytes, sizeof(bytes));
    /* 115200: maximum frame <16ms. Only this low-priority task waits for TX. */
    if (!size || HAL_UART_Transmit(&huart2, bytes, (uint16_t)size, 30U) != HAL_OK) {
        rx_errors++; return 0;
    }
    return 1;
}
static void status_frame(GwFrame *frame)
{
    ParkingStatus local;
    GwStatus status = {0};
    uint32_t now = HAL_GetTick();
    unsigned i;
    status.boot_id = boot_id; status.firmware = APP_FIRMWARE_VERSION;
    status.uptime_ms = now; status.selected_slot = 0xFF;
    status.event_drops = event_drops; status.rx_errors = rx_errors + parser.errors;
    if (parking_status_read(&local)) {
        /* ParkingTask can preempt the gateway while the snapshot is copied. */
        now = HAL_GetTick(); status.uptime_ms = now;
        status.sequence = local.sequence; status.tick = local.tick; status.age_ms = now - local.tick;
        status.epoch = local.epoch; status.sensors = local.sensors;
        status.state = (uint8_t)local.state; status.phase = (uint8_t)local.motion_phase;
        status.fault = (uint8_t)local.fault; status.selected_slot = local.selected_slot;
        status.flags = GW_FLAG_READY | (local.pending ? GW_FLAG_PENDING : 0) |
            (local.reconcile_required ? GW_FLAG_RECONCILE : 0) |
            (local.storage_fault ? GW_FLAG_STORAGE_FAULT : 0) |
            (local.maintenance ? GW_FLAG_MAINTENANCE : 0) | (local.upgrading ? GW_FLAG_UPGRADING : 0);
        for (i = 0; i < 2; i++) {
            status.position[i] = local.position[i];
            if (local.homed[i]) status.homed_mask |= (uint8_t)(1U << i);
        }
        for (i = 0; i < GW_SLOT_COUNT; i++) {
            GwSlot *slot = &status.slots[i];
            const SlotInput *input = &local.inputs.slots[i];
            slot->occupied = local.slots[i].occupied; slot->source = (uint8_t)input->source;
            slot->quality = (uint8_t)input->quality; slot->observed = input->occupied;
            slot->time_uncertain = local.slots[i].time_uncertain;
            slot->input_age_ms = now - input->updated_tick;
            slot->start_epoch = local.slots[i].start_epoch;
            if (slot->quality == GW_QUALITY_VALID && slot->input_age_ms > APP_SLOT_INPUT_MAX_AGE_MS)
                slot->quality = GW_QUALITY_STALE;
        }
    } else {
        status.age_ms = UINT32_MAX;
        for (i = 0; i < GW_SLOT_COUNT; i++) status.slots[i].quality = GW_QUALITY_UNKNOWN;
    }
    frame->type = GW_MSG_STATUS; frame->length = GW_STATUS_BYTES;
    gw_status_encode(&status, frame->payload);
}
void gateway_notice(const ParkingContext *ctx, uint8_t kind)
{
    GwEvent event = {0};
    if (!ctx || kind < 1 || kind > 3) return;
    event.tick = HAL_GetTick(); event.kind = kind; event.slot = ctx->selected_slot;
    event.fault = (uint8_t)stepper_get_fault();
    event.quote_cents = kind == 1 ? 0 : ctx->quote_cents;
    event.quote_seconds = kind == 1 ? 0 : ctx->quote_seconds;
    taskENTER_CRITICAL();
    if (!++event_id) ++event_id;
    event.id = event_id;
    if (event_count == EVENT_COUNT) event_drops++;
    else {
        events[event_head] = event; event_head = (event_head + 1U) % EVENT_COUNT; event_count++;
    }
    taskEXIT_CRITICAL();
}
static uint8_t take_event(GwEvent *event)
{
    uint8_t found = 0;
    taskENTER_CRITICAL();
    if (event_count) {
        *event = events[event_tail]; event_tail = (event_tail + 1U) % EVENT_COUNT; event_count--; found = 1;
    }
    taskEXIT_CRITICAL();
    event->boot_id = boot_id;
    return found;
}
static void command_reply(GwFrame *frame, const GwCommandAck *ack)
{
    frame->type = GW_MSG_COMMAND_ACK; frame->length = GW_ACK_BYTES;
    gw_ack_encode(ack, frame->payload); (void)send_frame(frame);
}
static void command_receive(GwFrame *frame)
{
    GwCommand command;
    GwCommandAck ack = {0};
    uint32_t now = HAL_GetTick();
    if (!gw_command_decode(&command, frame->payload, frame->length)) return;
    ack.id = command.id; ack.session = command.session; ack.action = command.action;
    if (frame->session != poll_session || command.session != poll_session || frame->sequence != poll_sequence)
        ack.result = GW_CMD_SESSION;
    else if ((uint32_t)(now - poll_tick) >= GW_REPLY_TIMEOUT_MS) ack.result = GW_CMD_EXPIRED;
    else if (command.boot_id != boot_id) ack.result = GW_CMD_SESSION;
    else {
        taskENTER_CRITICAL();
        if (commands.have && command.id <= commands.command.id) {
            /* Returning a known result never executes again, even if the original
             * action budget has expired while its ACK was lost. */
            (void)gw_command_begin(&commands, &command, &ack);
        } else if (!command.remaining_ms || command.remaining_ms > GW_REPLY_TIMEOUT_MS ||
                   (uint32_t)(now - poll_tick) >= command.remaining_ms) {
            ack.result = GW_CMD_EXPIRED;
        } else if (gw_command_begin(&commands, &command, &ack)) {
            command_waiting = 1;
            command_deadline = poll_tick + command.remaining_ms;
        }
        taskEXIT_CRITICAL();
    }
    /* Pending means queued, not executed. Only ParkingTask may complete it. */
    command_reply(frame, &ack);
}
void gateway_parking_poll(ParkingContext *context, uint8_t motion_idle)
{
    GwCommand command;
    uint8_t result;
    uint32_t deadline;
    taskENTER_CRITICAL();
    if (!command_waiting) { taskEXIT_CRITICAL(); return; }
    command = commands.command; deadline = command_deadline; command_waiting = 0;
    taskEXIT_CRITICAL();
    /* GatewayTask has lower priority than ParkingTask; no task switch/wait occurs
     * between this check, the local state checks, and the synchronous transition. */
    if (command.session != poll_session) result = GW_CMD_SESSION;
    else if ((int32_t)(HAL_GetTick() - deadline) >= 0) result = GW_CMD_EXPIRED;
    else {
#if APP_ENABLE_OTA
        if (command.action == GW_ACTION_OTA_INSTALL) result = ota_app_install(context, motion_idle);
        else
#endif
            result = parking_maintenance_command(context, command.action, motion_idle);
    }
    taskENTER_CRITICAL();
    gw_command_finish(&commands, result, (uint8_t)context->state);
    taskEXIT_CRITICAL();
}
void gateway_link_process(void)
{
    GwFrame frame;
    GwEvent event;
    uint8_t byte;
    unsigned budget = RX_BYTES;
    if (rx_failed) {
        (void)HAL_UART_AbortReceive(&huart2);
        taskENTER_CRITICAL();
        rx_head = rx_tail = 0; rx_lost = rx_failed = 0;
        gw_parser_reset(&parser);
        taskEXIT_CRITICAL();
        __HAL_UART_CLEAR_OREFLAG(&huart2);
        if (HAL_UART_Receive_IT(&huart2, &rx_byte, 1U) != HAL_OK) rx_failed = 1;
    }
    while (budget-- && receive(&byte)) {
        if (!gw_parser_push(&parser, byte, HAL_GetTick(), &frame)) continue;
        if (frame.type == GW_MSG_COMMAND) { command_receive(&frame); continue; }
        if (frame.type != GW_MSG_POLL || frame.length != 0) continue;
        taskENTER_CRITICAL();
        if (poll_session != frame.session) {
            memset(&commands, 0, sizeof(commands)); command_waiting = 0;
        }
        poll_session = frame.session; poll_sequence = frame.sequence; poll_tick = HAL_GetTick();
        taskEXIT_CRITICAL();
        if (!boot_id) {
            /* Per-boot diagnostic label derived from the first fresh gateway challenge.
             * Freshness comes from echoed session/request, not this label or CRC. */
            boot_id = frame.session ^ frame.sequence;
            if (!boot_id) boot_id = 1;
        }
        status_frame(&frame);
        if (!send_frame(&frame)) continue;
#if APP_ENABLE_OTA
        frame.type = OTA_MSG_STATUS; frame.length = 24; ota_app_status(frame.payload); (void)send_frame(&frame);
#endif
        {
            GwCommandAck ack;
            uint8_t have;
            taskENTER_CRITICAL(); have = commands.have; ack = commands.ack; taskEXIT_CRITICAL();
            if (have) command_reply(&frame, &ack);
        }
        /* Bounded best-effort notifications; a failed TX consumes the event and counts it. */
        {
            unsigned count = EVENT_COUNT;
            while (count-- && take_event(&event)) {
                frame.type = GW_MSG_EVENT; frame.length = GW_EVENT_BYTES;
                gw_event_encode(&event, frame.payload);
                if (!send_frame(&frame)) { event_drops++; break; }
            }
        }
    }
}
static void gateway_task(void *argument)
{
    (void)argument;
    for (;;) {
        health_beat(HEALTH_GATEWAY, HAL_GetTick());
        gateway_link_process();
        osDelay(10U);
    }
}
uint8_t gateway_link_init(void)
{
    rx_failed = HAL_UART_Receive_IT(&huart2, &rx_byte, 1U) != HAL_OK;
    gateway_thread = osThreadNew(gateway_task, NULL, &gateway_attributes);
    return gateway_thread != NULL;
}
uint32_t gateway_stack_words(void)
{
    return gateway_thread ? (uint32_t)uxTaskGetStackHighWaterMark(gateway_thread) : 0;
}
#endif
