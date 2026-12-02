#include "usart.h"
#include "bsp_console.h"
#include "cmsis_os.h"
#include "FreeRTOS.h"
#include "task.h"
#include "app_config.h"
#include "health_watch.h"
#include <string.h>
/* USART1单字节中断写入，ParkingTask读取；溢出时丢弃整段直到换行。
 * 缓冲区已满且主任务没读到换行时，主任务检测overflow计数并丢弃当前命令。 */
static uint8_t byte, ring[256];
static volatile uint16_t head, tail;
static volatile uint32_t overflows;
static uint8_t discarding;
static uint8_t tx_ring[APP_LOG_BUFFER_BYTES];
static uint16_t tx_head, tx_tail, tx_count;
static uint32_t tx_dropped, tx_errors;
static uint8_t initialized;
static osThreadId_t log_thread;
static const osThreadAttr_t log_attributes = {
    .name = "LogTask", .stack_size = 1024U, .priority = osPriorityLow
};
static void log_task(void *argument)
{
    (void)argument;
    for (;;) {
        health_beat(HEALTH_LOG, HAL_GetTick());
        bsp_console_tx_process();
        osDelay(5U);
    }
}
void bsp_console_init(void)
{
    if (initialized) return;
    log_thread = osThreadNew(log_task, NULL, &log_attributes);
    if (!log_thread) Error_Handler();
    if (HAL_UART_Receive_IT(&huart1, &byte, 1U) != HAL_OK) Error_Handler();
    initialized = 1U;
}
int bsp_console_write(const char *text, int length)
{
    uint32_t mask;
    unsigned first;
    if (__get_IPSR() || !text || length < 0 || length > 65535) return -1;
    if (!length) return 0;
    /* 调度前保留启动输出；运行期只有 LogTask 等待 UART。 */
    if (xTaskGetSchedulerState() == taskSCHEDULER_NOT_STARTED)
        return HAL_UART_Transmit(&huart1, (uint8_t *)text, (uint16_t)length, 200U) == HAL_OK ? length : -1;
    if (!initialized) return -1;
    mask = __get_PRIMASK();
    __disable_irq();
    if ((unsigned)length > sizeof(tx_ring) - tx_count) tx_dropped += (uint32_t)length;
    else {
        first = sizeof(tx_ring) - tx_head;
        if (first > (unsigned)length) first = (unsigned)length;
        memcpy(&tx_ring[tx_head], text, first);
        memcpy(tx_ring, text + first, (unsigned)length - first);
        tx_head = (tx_head + (unsigned)length) % sizeof(tx_ring);
        tx_count += (uint16_t)length;
    }
    __set_PRIMASK(mask);
    /* 满时按策略丢弃，返回已消费长度，避免 printf 自动重试。 */
    return length;
}
void bsp_console_tx_process(void)
{
    uint8_t chunk[APP_LOG_CHUNK_BYTES];
    unsigned count = 0U;
    uint32_t mask = __get_PRIMASK();
    __disable_irq();
    while (tx_count && count < sizeof(chunk)) {
        chunk[count++] = tx_ring[tx_tail];
        tx_tail = (tx_tail + 1U) % sizeof(tx_ring);
        tx_count--;
    }
    __set_PRIMASK(mask);
    /* 115200 下 128 字节约 11ms；失败丢弃该块，下轮继续，不无限重试。 */
    if (count && HAL_UART_Transmit(&huart1, chunk, (uint16_t)count, 20U) != HAL_OK) {
        mask = __get_PRIMASK(); __disable_irq();
        tx_errors++;
        tx_dropped += count;
        __set_PRIMASK(mask);
    }
}
uint32_t bsp_console_tx_dropped(void) { return tx_dropped; }
uint32_t bsp_console_tx_errors(void) { return tx_errors; }
uint32_t bsp_console_log_stack_words(void)
{
    return log_thread ? (uint32_t)uxTaskGetStackHighWaterMark(log_thread) : 0U;
}
void bsp_console_receive_complete(void)
{
    uint16_t next;
    next = (head + 1U) & 255U;
    if (next == tail) { overflows++; discarding = 1U; head = tail = 0U; }
    else if (discarding) {
        if (byte == '\n' || byte == '\r') { ring[head] = '\n'; head = next; discarding = 0U; }
    } else { ring[head] = byte; head = next; }
    (void)HAL_UART_Receive_IT(&huart1, &byte, 1U);
}
uint8_t bsp_console_get(char *character)
{
    uint32_t mask = __get_PRIMASK();
    uint8_t available = 0U;
    __disable_irq();
    if (head != tail) {
        *character = (char)ring[tail]; tail = (tail + 1U) & 255U; available = 1U;
    }
    __set_PRIMASK(mask);
    return available;
}
uint32_t bsp_console_overflows(void) { return overflows; }
void bsp_console_receive_error(void)
{
    overflows++; head = tail = 0U; discarding = 1U;
    (void)HAL_UART_AbortReceive(&huart1);
    __HAL_UART_CLEAR_OREFLAG(&huart1);
    (void)HAL_UART_Receive_IT(&huart1, &byte, 1U);
}
