#include "bsp_stepper_timer.h"
#include "tim.h"

uint8_t stepper_timer_start(uint16_t period_us)
{
    uint32_t timer_clock = HAL_RCC_GetPCLK1Freq();
    uint32_t divider = RCC->CFGR & RCC_CFGR_PPRE1;
    if (RCC->DCKCFGR & RCC_DCKCFGR_TIMPRE)
        timer_clock = divider <= RCC_CFGR_PPRE1_DIV4 ? HAL_RCC_GetHCLKFreq() : timer_clock * 4U;
    else if (divider != RCC_CFGR_PPRE1_DIV1) timer_clock *= 2U;
    if (htim3.Instance != TIM3 || period_us == 0U ||
        timer_clock != 1000000U * (htim3.Instance->PSC + 1U)) return 0U;
    (void)HAL_TIM_Base_Stop_IT(&htim3);
    __HAL_TIM_SET_AUTORELOAD(&htim3, (uint32_t)period_us - 1U);
    __HAL_TIM_SET_COUNTER(&htim3, 0U);
    /* Reload PSC and clear UG's UIF: the first interval must also be complete. */
    htim3.Instance->EGR = TIM_EGR_UG;
    __HAL_TIM_CLEAR_FLAG(&htim3, TIM_FLAG_UPDATE);
    return HAL_TIM_Base_Start_IT(&htim3) == HAL_OK;
}
void stepper_timer_stop(void)
{
    if (htim3.Instance != TIM3) return;
    (void)HAL_TIM_Base_Stop_IT(&htim3);
    __HAL_TIM_CLEAR_FLAG(&htim3, TIM_FLAG_UPDATE);
}
