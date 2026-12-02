#ifndef BSP_WATCHDOG_H
#define BSP_WATCHDOG_H
#include <stdint.h>
/* 在任何模块清除 RCC 复位标志前调用，保存本次启动原因。 */
void bsp_reset_capture(void);
uint32_t bsp_reset_flags(void);
void bsp_watchdog_init(void);
void bsp_watchdog_refresh(void);
/* 致命故障专用：关中断、直接去励磁并等待IWDG复位；不依赖RTOS/堆栈业务。 */
void bsp_runtime_panic(void);
#endif
