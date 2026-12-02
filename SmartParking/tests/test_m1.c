/* Exercise production buzzer, status publication and fatal-output path. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <setjmp.h>
#include "main.h"
#include "tim.h"
#include "bsp_buzzer.h"
#include "bsp_watchdog.h"
#include "parking_status.h"
#include "bsp_sensors.h"
#include "../Core/Inc/FreeRTOSConfig.h"

#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
TIM_HandleTypeDef htim2;
RCC_TypeDef test_rcc;
GPIO_TypeDef test_motor_pins[8];
static uint32_t irq, epoch = 1800000000U, sensors;
static uint8_t sounding;
static unsigned starts, stops, refreshes;
static jmp_buf fatal_exit;
static uint8_t expect_fatal;
uint32_t __get_PRIMASK(void) { return irq; }
void __disable_irq(void) { irq = 1U; }
void __set_PRIMASK(uint32_t mask) { irq = mask; }
void __NOP(void) { CHECK(expect_fatal); longjmp(fatal_exit, 1); }
HAL_StatusTypeDef HAL_TIM_PWM_Start(TIM_HandleTypeDef *timer, uint32_t channel)
{ CHECK(timer == &htim2 && channel == TIM_CHANNEL_2); sounding = 1U; starts++; return HAL_OK; }
HAL_StatusTypeDef HAL_TIM_PWM_Stop(TIM_HandleTypeDef *timer, uint32_t channel)
{ CHECK(timer == &htim2 && channel == TIM_CHANNEL_2); sounding = 0U; stops++; return HAL_OK; }
HAL_StatusTypeDef HAL_IWDG_Init(IWDG_HandleTypeDef *watchdog)
{ CHECK(watchdog->Instance == IWDG); return HAL_OK; }
HAL_StatusTypeDef HAL_IWDG_Refresh(IWDG_HandleTypeDef *watchdog)
{ (void)watchdog; refreshes++; return HAL_OK; }
uint32_t bsp_clock_now(void) { return epoch; }
uint32_t sensor_read_all(void) { return sensors; }
uint8_t sensor_read(SensorId id) { return (sensors & SENSOR_FLAG(id)) != 0U; }
uint8_t parking_service_sms_status(void) { return 2U; }
MotorFault stepper_get_fault(void) { return MOTOR_FAULT_NONE; }
int32_t stepper_get_position(MotorID motor) { return motor == MOTOR_A ? 42 : -7; }
uint8_t stepper_is_homed(MotorID motor) { return motor == MOTOR_A; }

static void buzzer_tests(void)
{
    unsigned before;
    CHECK(buzzer_beep_short() == HAL_ERROR);
    CHECK(buzzer_init() == HAL_OK);
    before = starts;
    CHECK(buzzer_beep_short() == HAL_OK && starts == before && !sounding);
    CHECK(buzzer_process(100U) == HAL_OK && sounding);
    CHECK(buzzer_process(149U) == HAL_OK && sounding);
    CHECK(buzzer_process(150U) == HAL_OK && !sounding);
    puts("PASS nonblocking prompt duration and single PWM owner");

    CHECK(buzzer_beep_done() == HAL_OK); CHECK(buzzer_process(200U) == HAL_OK);
    CHECK(buzzer_on() == HAL_OK); CHECK(buzzer_process(210U) == HAL_OK && sounding);
    before = stops;
    CHECK(buzzer_beep_error() == HAL_OK && buzzer_beep_short() == HAL_OK);
    CHECK(buzzer_process(1000U) == HAL_OK && sounding && stops == before);
    CHECK(buzzer_off() == HAL_OK); CHECK(buzzer_process(1005U) == HAL_OK && !sounding);
    CHECK(buzzer_process(2000U) == HAL_OK && !sounding);
    puts("PASS emergency preempts prompt and discards queued prompts until release");

    before = starts;
    CHECK(buzzer_beep_error() == HAL_OK); CHECK(buzzer_process(3000U) == HAL_OK && sounding);
    CHECK(buzzer_process(3060U) == HAL_OK && !sounding);
    CHECK(buzzer_process(3100U) == HAL_OK && sounding);
    CHECK(buzzer_process(3160U) == HAL_OK && !sounding);
    CHECK(buzzer_process(3200U) == HAL_OK && sounding);
    CHECK(buzzer_process(3260U) == HAL_OK && !sounding && starts == before + 3U);
    CHECK(buzzer_beep_short() == HAL_OK); CHECK(buzzer_process(0xFFFFFFF0U) == HAL_OK);
    CHECK(buzzer_process(0x21U) == HAL_OK && sounding);
    CHECK(buzzer_process(0x22U) == HAL_OK && !sounding);
    irq = 1U; CHECK(buzzer_beep_done() == HAL_OK && irq == 1U);
    CHECK(buzzer_off() == HAL_OK && irq == 1U); irq = 0U;
    CHECK(buzzer_set_freq(499U) == HAL_ERROR && buzzer_set_freq(3000U) == HAL_OK);
    puts("PASS error pattern, tick rollover and interrupt-mask preservation");
}
static void snapshot_tests(void)
{
    ParkingContext ctx = {0};
    ParkingStatus first, second;
    CHECK(!parking_status_read(&first) && !parking_status_read(NULL));
    CHECK(slot_inputs_init(NULL)); slot_inputs_sample_local(100U);
    ctx.state = PARK_WAIT_PAYMENT; ctx.selected_slot = 2U; ctx.quote_cents = 1250U;
    ctx.slots[2].occupied = 1U; ctx.slots[2].uid[0] = 0xABU;
    sensors = SENSOR_FLAG(SENSOR_IR_1);
    parking_status_publish(&ctx, 100U); CHECK(parking_status_read(&first));
    CHECK(first.sequence == 1U && first.tick == 100U && first.epoch == epoch);
    CHECK(first.state == PARK_WAIT_PAYMENT && first.quote_cents == 1250U && first.selected_slot == 2U);
    CHECK(first.slots[2].occupied && first.slots[2].uid[0] == 0xABU);
    CHECK(first.sensors == sensors && first.position[0] == 42 && first.position[1] == -7);
    ctx.state = PARK_MOVING_OUT; ctx.quote_cents = 0U; ctx.slots[2].uid[0] = 0U;
    CHECK(parking_status_read(&second) && !memcmp(&first, &second, sizeof(first)));
    second.slots[2].occupied = 0U;
    CHECK(parking_status_read(&second) && second.slots[2].occupied);
    parking_status_publish(&ctx, 120U); CHECK(parking_status_read(&second));
    CHECK(second.sequence == 2U && second.state == PARK_MOVING_OUT && second.tick == 120U);
    CHECK(first.state == PARK_WAIT_PAYMENT && first.slots[2].uid[0] == 0xABU);
    puts("PASS status publication identity, copy isolation and all-field update");
}
static void fatal_tests(void)
{
    unsigned i;
    test_rcc.CSR = 0xA0000000U; bsp_reset_capture(); test_rcc.CSR = 0U;
    CHECK(bsp_reset_flags() == 0xA0000000U);
    bsp_watchdog_init(); bsp_watchdog_refresh(); CHECK(refreshes == 1U);
    configASSERT(1);
    expect_fatal = 1U;
    if (!setjmp(fatal_exit)) { configASSERT(0); CHECK(0); }
    CHECK(irq == 1U && refreshes == 1U);
    for (i = 0U; i < 8U; i++) CHECK(test_motor_pins[i].BSRR == (1UL << (16U + i)));
    puts("PASS configASSERT uses production panic, clears eight outputs and never refreshes IWDG");
}
int main(void)
{
    buzzer_tests(); snapshot_tests(); fatal_tests();
    puts("5 M1 service groups passed"); return 0;
}
