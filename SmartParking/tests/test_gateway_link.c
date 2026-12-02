#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "usart.h"
#include "cmsis_os.h"
#include "gateway_link.h"
#include "gateway_monitor.h"
#include "parking_status.h"
#include "health_watch.h"
#include "gateway_command.h"
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
UART_HandleTypeDef huart1 = {USART1}, huart2 = {USART2};
static uint8_t *rx;
static uint32_t now, irq;
static unsigned starts, aborts, tx_count, fail_rx, fail_tx;
static GwFrame transmitted[12];
static ParkingStatus status;
static unsigned stop_calls;
static MotorFault motor_fault;
static uint32_t test_session = 123;
static uint16_t remaining_ms = 500;
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *);
void HAL_UART_ErrorCallback(UART_HandleTypeDef *);
uint32_t HAL_GetTick(void) { return now; }
uint32_t __get_PRIMASK(void) { return irq; }
void __disable_irq(void) { irq = 1; }
void __set_PRIMASK(uint32_t value) { irq = value; }
void bsp_console_receive_complete(void) { CHECK(0); }
void bsp_console_receive_error(void) { CHECK(0); }
void health_beat(HealthTask task, uint32_t tick) { (void)task; (void)tick; }
void osDelay(uint32_t ticks) { now += ticks; }
unsigned uxTaskGetStackHighWaterMark(void *thread) { return thread ? 100 : 0; }
osThreadId_t osThreadNew(void (*fn)(void *), void *arg, const osThreadAttr_t *attr)
{ (void)fn; (void)arg; CHECK(!strcmp(attr->name, "GatewayTask")); return (void *)1; }
HAL_StatusTypeDef HAL_UART_Receive_IT(UART_HandleTypeDef *uart, uint8_t *byte, uint16_t count)
{ CHECK(uart == &huart2 && count == 1); rx = byte; starts++; return fail_rx ? HAL_ERROR : HAL_OK; }
HAL_StatusTypeDef HAL_UART_AbortReceive(UART_HandleTypeDef *uart)
{ CHECK(uart == &huart2); aborts++; return HAL_OK; }
HAL_StatusTypeDef HAL_UART_Transmit(UART_HandleTypeDef *uart, uint8_t *bytes, uint16_t count, uint32_t timeout)
{
    GwParser parser = {0}; unsigned complete = 0;
    unsigned i;
    CHECK(uart == &huart2 && timeout <= 30 && tx_count < 12);
    for (i = 0; i < count; i++) complete += gw_parser_push(&parser, bytes[i], now, &transmitted[tx_count]);
    CHECK(complete == 1); tx_count++;
    return fail_tx ? HAL_ERROR : HAL_OK;
}
uint8_t parking_status_read(ParkingStatus *copy) { *copy = status; return 1; }
MotorFault stepper_get_fault(void) { return motor_fault; }
void stepper_request_stop(MotorFault reason) { motor_fault = reason; stop_calls++; }
MotorStatus stepper_get_status(MotorID motor) { (void)motor; return MOTOR_IDLE; }
uint8_t stepper_is_homed(MotorID motor) { (void)motor; return motor_fault == MOTOR_FAULT_NONE; }
uint8_t sensor_emergency_active(void) { return 0; }
uint8_t parking_inputs_match_records(const ParkingContext *context) { (void)context; return 1; }
static void feed_frame(uint8_t type, uint32_t sequence)
{
    GwFrame request = {0}; uint8_t bytes[GW_MAX_FRAME];
    size_t i;
    request.type = type; request.sequence = sequence; request.session = test_session;
    size_t count = gw_frame_encode(&request, bytes, sizeof(bytes));
    for (i = 0; i < count; i++) { *rx = bytes[i]; HAL_UART_RxCpltCallback(&huart2); }
}
static void feed_command(uint32_t sequence, uint32_t id, uint32_t boot)
{
    GwFrame frame = {0}; GwCommand command = {0};
    uint8_t bytes[GW_MAX_FRAME]; size_t i, count;
    command.id = id; command.session = test_session; command.challenge = 5; command.boot_id = boot;
    command.ttl_ms = 5000; command.action = GW_ACTION_ENTER;
    command.remaining_ms = remaining_ms;
    frame.type = GW_MSG_COMMAND; frame.sequence = sequence; frame.session = test_session; frame.length = GW_COMMAND_BYTES;
    gw_command_encode(&command, frame.payload); count = gw_frame_encode(&frame, bytes, sizeof(bytes));
    for (i = 0; i < count; i++) { *rx = bytes[i]; HAL_UART_RxCpltCallback(&huart2); }
}
int main(void)
{
    GwStatus decoded;
    ParkingContext context = {0};
    unsigned i;
    status.tick = 20; status.sequence = 12; status.selected_slot = 0xFF;
    status.inputs.slots[0].quality = SLOT_INPUT_VALID;
    status.inputs.slots[0].updated_tick = 10;
    now = 40;
    CHECK(gateway_link_init() && gateway_stack_words() == 100);
    feed_frame(GW_MSG_POLL, 1); CHECK(!tx_count);
    gateway_link_process(); CHECK(tx_count == 1);
    CHECK(transmitted[0].session == 123 && transmitted[0].sequence == 1);
    CHECK(gw_status_decode(&decoded, transmitted[0].payload, transmitted[0].length));
    CHECK(decoded.age_ms == 20 && decoded.slots[0].quality == GW_QUALITY_VALID);
    feed_frame(99, 2); gateway_link_process(); CHECK(tx_count == 1);
    printf("PASS USART2 ISR only buffers; task returns a correlated snapshot and ignores commands\n");
    now = 400; context.selected_slot = 2;
    for (i = 0; i < 9; i++) gateway_notice(&context, 1);
    feed_frame(GW_MSG_POLL, 3); gateway_link_process(); CHECK(tx_count == 10);
    CHECK(gw_status_decode(&decoded, transmitted[1].payload, transmitted[1].length));
    CHECK(decoded.event_drops == 1 && decoded.slots[0].quality == GW_QUALITY_STALE);
    CHECK(transmitted[2].type == GW_MSG_EVENT && transmitted[9].type == GW_MSG_EVENT);
    printf("PASS bounded event queue reports drops and ages individual input observations\n");
    tx_count = 0;
    for (i = 0; i < 300; i++) { *rx = 0xA5; HAL_UART_RxCpltCallback(&huart2); }
    gateway_link_process(); CHECK(!tx_count);
    feed_frame(GW_MSG_POLL, 4); gateway_link_process(); CHECK(tx_count == 1);
    HAL_UART_ErrorCallback(&huart2); fail_rx = 1; gateway_link_process();
    fail_rx = 0; gateway_link_process(); CHECK(aborts == 2 && starts > 300);
    tx_count = 0; fail_tx = 1; feed_frame(GW_MSG_POLL, 5); gateway_link_process();
    fail_tx = 0; feed_frame(GW_MSG_POLL, 6); gateway_link_process(); CHECK(tx_count == 2);
    CHECK(gw_status_decode(&decoded, transmitted[1].payload, transmitted[1].length) && decoded.rx_errors >= 3);
    printf("PASS UART overflow, error, failed RX restart and TX timeout recover without business calls\n");
    CHECK(irq == 0);
    printf("3 M5 UART integration groups passed\n");
    tx_count = 0; context.state = PARK_IDLE;
    feed_command(6, 1, decoded.boot_id); gateway_link_process();
    CHECK(tx_count == 1 && !context.maintenance && !stop_calls);
    gateway_parking_poll(&context, 1); CHECK(context.maintenance && stop_calls == 1);
    remaining_ms = 0;
    feed_command(6, 1, decoded.boot_id); gateway_link_process(); gateway_parking_poll(&context, 1);
    CHECK(stop_calls == 1);
    {
        GwCommandAck ack;
        CHECK(gw_ack_decode(&ack, transmitted[tx_count - 1].payload, transmitted[tx_count - 1].length));
        CHECK(ack.result == GW_CMD_OK);
    }
    remaining_ms = 500;
    printf("PASS UART queues maintenance for ParkingTask only; repeated command returns cached completion\n");
    feed_command(5, 2, decoded.boot_id); gateway_link_process(); gateway_parking_poll(&context, 1);
    CHECK(stop_calls == 1);
    now += GW_REPLY_TIMEOUT_MS; feed_command(6, 2, decoded.boot_id); gateway_link_process();
    gateway_parking_poll(&context, 1); CHECK(stop_calls == 1);
    printf("PASS old poll and expired requests cannot execute local transitions\n");
    tx_count = 0; feed_frame(GW_MSG_POLL, 7); gateway_link_process();
    feed_command(7, 2, decoded.boot_id); gateway_link_process();
    now += GW_REPLY_TIMEOUT_MS; gateway_parking_poll(&context, 1); CHECK(stop_calls == 1);
    printf("PASS a request that expires while waiting for ParkingTask is rejected at execution\n");
    tx_count = 0; context.maintenance = 0; context.state = PARK_IDLE; motor_fault = MOTOR_FAULT_NONE;
    feed_frame(GW_MSG_POLL, 8); gateway_link_process();
    feed_command(8, 3, decoded.boot_id); gateway_link_process();
    test_session = 124; feed_frame(GW_MSG_POLL, 1); gateway_link_process();
    gateway_parking_poll(&context, 1); CHECK(!context.maintenance && stop_calls == 1);
    test_session = 123; feed_command(1, 4, decoded.boot_id); gateway_link_process();
    gateway_parking_poll(&context, 1); CHECK(!context.maintenance && stop_calls == 1);
    test_session = 124; feed_command(1, 1, decoded.boot_id); gateway_link_process();
    gateway_parking_poll(&context, 1); CHECK(context.maintenance && stop_calls == 2);
    printf("PASS a new UART session cancels queued old commands and starts a fresh ID scope\n");
    tx_count = 0; remaining_ms = 1; context.maintenance = 0; context.state = PARK_IDLE; motor_fault = MOTOR_FAULT_NONE;
    feed_frame(GW_MSG_POLL, 2); gateway_link_process();
    feed_command(2, 2, decoded.boot_id); gateway_link_process(); now += 2;
    gateway_parking_poll(&context, 1); CHECK(!context.maintenance && stop_calls == 2);
    printf("PASS remaining challenge budget expires during local queuing even inside the 500ms UART limit\n");
    printf("5 M6 UART command integration groups passed\n"); return 0;
}
