#ifndef UART_PORT_H
#define UART_PORT_H
#include <stddef.h>
#include <stdint.h>

/* All reads and writes belong to the single GatewayUart task. */
void uart_port_init(void);
int uart_port_read(uint8_t *data, size_t size, uint32_t wait_ms);
int uart_port_write(const uint8_t *data, size_t size);
#endif
