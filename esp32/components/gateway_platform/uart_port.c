#include "uart_port.h"
#include "gateway_diagnostics.h"
#include "sdkconfig.h"
#include "driver/uart.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

#define UART_PORT UART_NUM_1
static QueueHandle_t uart_events;

void uart_port_init(void)
{
    const uart_config_t config = {
        .baud_rate = 115200, .data_bits = UART_DATA_8_BITS, .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1, .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    ESP_ERROR_CHECK(uart_driver_install(UART_PORT, 1024, 512, 16, &uart_events, 0));
    ESP_ERROR_CHECK(uart_param_config(UART_PORT, &config));
    ESP_ERROR_CHECK(uart_set_pin(UART_PORT, CONFIG_PARKING_UART_TX, CONFIG_PARKING_UART_RX,
                               UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
}

int uart_port_read(uint8_t *data, size_t size, uint32_t wait_ms)
{
    int count = uart_read_bytes(UART_PORT, data, size, pdMS_TO_TICKS(wait_ms));
    uart_event_t event;
    unsigned budget = 16;
    /* Observe driver faults without changing the parser, flushing bytes or replaying data. */
    while (budget-- && uart_events && xQueueReceive(uart_events, &event, 0) == pdTRUE) {
        if (event.type == UART_FIFO_OVF || event.type == UART_BUFFER_FULL ||
            event.type == UART_PARITY_ERR || event.type == UART_FRAME_ERR)
            gateway_diagnostics_increment(GD_UART_RX_ERRORS, 1);
    }
    if (count > 0) gateway_diagnostics_increment(GD_UART_RX_BYTES, (uint32_t)count);
    else if (count < 0) gateway_diagnostics_increment(GD_UART_RX_ERRORS, 1);
    return count;
}
int uart_port_write(const uint8_t *data, size_t size)
{
    int count = uart_write_bytes(UART_PORT, data, size);
    if (count > 0) gateway_diagnostics_increment(GD_UART_TX_BYTES, (uint32_t)count);
    if (count != (int)size) gateway_diagnostics_increment(GD_UART_TX_ERRORS, 1);
    return count;
}
