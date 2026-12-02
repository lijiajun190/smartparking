#ifndef BSP_CONSOLE_H
#define BSP_CONSOLE_H
#include <stdint.h>
void bsp_console_init(void);
int bsp_console_write(const char *text, int length);
uint8_t bsp_console_get(char *character);
uint32_t bsp_console_overflows(void);
uint32_t bsp_console_tx_dropped(void); /* 丢弃字节数：拥塞及发送失败 */
uint32_t bsp_console_tx_errors(void);
uint32_t bsp_console_log_stack_words(void);
/* 仅 LogTask 调用；回调由 bsp_uart_dispatch.c 分发。 */
void bsp_console_tx_process(void);
void bsp_console_receive_complete(void);
void bsp_console_receive_error(void);
#endif
