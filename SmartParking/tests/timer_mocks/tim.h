#ifndef TEST_TIMER_H
#define TEST_TIMER_H
#include <stdint.h>
typedef enum { HAL_OK, HAL_ERROR } HAL_StatusTypeDef;
typedef struct { uint32_t PSC, ARR, CNT, EGR, SR; } TIM_TypeDef;
typedef struct { TIM_TypeDef *Instance; } TIM_HandleTypeDef;
typedef struct { uint32_t CFGR, DCKCFGR; } RCC_TypeDef;
extern TIM_TypeDef timer_regs;
extern RCC_TypeDef rcc_regs;
extern TIM_HandleTypeDef htim3;
#define TIM3 (&timer_regs)
#define RCC (&rcc_regs)
#define RCC_CFGR_PPRE1 0x1C00U
#define RCC_CFGR_PPRE1_DIV1 0U
#define RCC_CFGR_PPRE1_DIV2 0x1000U
#define RCC_CFGR_PPRE1_DIV4 0x1400U
#define RCC_CFGR_PPRE1_DIV8 0x1800U
#define RCC_DCKCFGR_TIMPRE 0x01000000U
#define TIM_EGR_UG 1U
#define TIM_FLAG_UPDATE 1U
#define __HAL_TIM_SET_AUTORELOAD(timer, value) ((timer)->Instance->ARR = (value))
#define __HAL_TIM_SET_COUNTER(timer, value) ((timer)->Instance->CNT = (value))
#define __HAL_TIM_CLEAR_FLAG(timer, flags) ((timer)->Instance->SR &= ~(flags))
uint32_t HAL_RCC_GetPCLK1Freq(void);
uint32_t HAL_RCC_GetHCLKFreq(void);
HAL_StatusTypeDef HAL_TIM_Base_Stop_IT(TIM_HandleTypeDef *timer);
HAL_StatusTypeDef HAL_TIM_Base_Start_IT(TIM_HandleTypeDef *timer);
#endif
