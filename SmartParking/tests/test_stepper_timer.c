/* Register-level adapter uses real production source, simulated HAL/registers. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tim.h"
#include "bsp_stepper_timer.h"
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
TIM_TypeDef timer_regs;
RCC_TypeDef rcc_regs;
TIM_HandleTypeDef htim3;
static uint32_t pclk, hclk;
static unsigned starts, stops;
static uint8_t enabled, fail_start;
uint32_t HAL_RCC_GetPCLK1Freq(void) { return pclk; }
uint32_t HAL_RCC_GetHCLKFreq(void) { return hclk; }
HAL_StatusTypeDef HAL_TIM_Base_Stop_IT(TIM_HandleTypeDef *timer)
{ CHECK(timer == &htim3); enabled = 0U; stops++; return HAL_OK; }
HAL_StatusTypeDef HAL_TIM_Base_Start_IT(TIM_HandleTypeDef *timer)
{ CHECK(timer == &htim3); starts++; enabled = !fail_start; return fail_start ? HAL_ERROR : HAL_OK; }
static void reset(void)
{
    memset(&timer_regs, 0, sizeof(timer_regs)); memset(&rcc_regs, 0, sizeof(rcc_regs));
    htim3.Instance = TIM3; timer_regs.PSC = 99U;
    hclk = 100000000U; pclk = 50000000U; rcc_regs.CFGR = RCC_CFGR_PPRE1_DIV2;
    enabled = fail_start = 0U; starts = stops = 0U;
}
int main(void)
{
    reset(); timer_regs.CNT = 1923U; timer_regs.SR = 3U;
    CHECK(stepper_timer_start(2000U) && starts == 1U && stops == 1U && enabled);
    CHECK(timer_regs.ARR == 1999U && timer_regs.CNT == 0U && timer_regs.EGR == TIM_EGR_UG);
    CHECK(timer_regs.SR == 2U);
    puts("PASS APB1 x2 clock, complete first interval, PSC reload and stale update-flag clearing");

    timer_regs.CNT = 1500U; CHECK(stepper_timer_start(2500U));
    CHECK(timer_regs.ARR == 2499U && timer_regs.CNT == 0U);
    timer_regs.SR |= TIM_FLAG_UPDATE; stepper_timer_stop();
    CHECK(!enabled && !(timer_regs.SR & TIM_FLAG_UPDATE));
    puts("PASS period changes reset phase timing and stop disables updates");

    reset(); rcc_regs.CFGR = RCC_CFGR_PPRE1_DIV1; pclk = 100000000U;
    CHECK(stepper_timer_start(800U) && timer_regs.ARR == 799U);
    rcc_regs.CFGR = RCC_CFGR_PPRE1_DIV4; rcc_regs.DCKCFGR = RCC_DCKCFGR_TIMPRE;
    pclk = 25000000U; CHECK(stepper_timer_start(5000U) && timer_regs.ARR == 4999U);
    rcc_regs.CFGR = RCC_CFGR_PPRE1_DIV8; timer_regs.PSC = 49U; pclk = 12500000U;
    CHECK(stepper_timer_start(2500U));
    puts("PASS APB1 divider-one and both TIMPRE clock branches use a 1MHz counter");

    reset(); timer_regs.PSC = 98U; CHECK(!stepper_timer_start(2000U) && !starts);
    timer_regs.PSC = 99U; CHECK(!stepper_timer_start(0U) && !starts);
    htim3.Instance = NULL; CHECK(!stepper_timer_start(2000U) && !starts);
    stepper_timer_stop(); CHECK(!stops);
    puts("PASS invalid prescaler, zero period and uninitialized handle fail closed");

    reset(); fail_start = 1U;
    CHECK(!stepper_timer_start(2000U) && !enabled && starts == 1U);
    stepper_timer_stop(); CHECK(!enabled);
    puts("PASS HAL timer-start failure is returned to the motion driver");
    puts("5 timer adapter groups passed"); return 0;
}
