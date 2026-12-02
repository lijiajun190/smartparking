#include "usart.h"
#include "app_config.h"
#include "bsp_console.h"
#if APP_ENABLE_GSM
#include "bsp_sim800.h"
#endif
#if APP_ENABLE_GATEWAY
#include "gateway_link.h"
#endif

/* 所有 HAL UART 回调只在这里定义；未分配的 UART 不交给其他模块。 */
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *uart)
{
    if (uart == &huart1) bsp_console_receive_complete();
#if APP_ENABLE_GATEWAY
    else if (uart == &huart2) gateway_receive_complete();
#endif
}

void HAL_UARTEx_RxEventCallback(UART_HandleTypeDef *uart, uint16_t size)
{
#if APP_ENABLE_GSM
    if (uart == &huart2) gsm_receive_event(size);
#else
    (void)uart;
    (void)size;
#endif
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *uart)
{
    if (uart == &huart1) bsp_console_receive_error();
#if APP_ENABLE_GSM
    else if (uart == &huart2) gsm_receive_error();
#endif
#if APP_ENABLE_GATEWAY
    else if (uart == &huart2) gateway_receive_error();
#endif
}
