#ifndef BSP_STEPPER_TIMER_H
#define BSP_STEPPER_TIMER_H
#include <stdint.h>
/* TIM3: 1 MHz counter, one update per phase; only the motion driver uses it. */
uint8_t stepper_timer_start(uint16_t period_us);
void stepper_timer_stop(void);
#endif
