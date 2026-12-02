#ifndef IO_TEST_TIM_H
#define IO_TEST_TIM_H
#include "main.h"
typedef struct { uint32_t arr, compare, counter; } TIM_HandleTypeDef;
extern TIM_HandleTypeDef htim2;
#define TIM_CHANNEL_2 2U
#define __HAL_TIM_SET_AUTORELOAD(timer, value) ((timer)->arr = (value))
#define __HAL_TIM_SET_COMPARE(timer, channel, value) ((timer)->compare = (value))
#define __HAL_TIM_SET_COUNTER(timer, value) ((timer)->counter = (value))
HAL_StatusTypeDef HAL_TIM_PWM_Start(TIM_HandleTypeDef *, uint32_t);
HAL_StatusTypeDef HAL_TIM_PWM_Stop(TIM_HandleTypeDef *, uint32_t);
#endif
