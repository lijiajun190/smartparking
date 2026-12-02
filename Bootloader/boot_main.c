#include "stm32f4xx_hal.h"
#include "ota_boot_engine.h"
#include "ota_flash.h"
#include <string.h>
static UART_HandleTypeDef uart;
static GwParser parser;
static uint32_t session, sequence, last_error, last_progress;
static OtaMeta current;
static OtaBootEngine engine;
void SysTick_Handler(void) { HAL_IncTick(); }

static void safe_outputs(void)
{
    GPIO_InitTypeDef gpio = {0};
    __HAL_RCC_GPIOA_CLK_ENABLE(); __HAL_RCC_GPIOB_CLK_ENABLE(); __HAL_RCC_GPIOC_CLK_ENABLE();
    GPIOC->BSRR = 0x000FU << 16; GPIOB->BSRR = (GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_4 | GPIO_PIN_10) << 16;
    gpio.Mode = GPIO_MODE_OUTPUT_PP; gpio.Pin = GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_2 | GPIO_PIN_3;
    HAL_GPIO_Init(GPIOC, &gpio); gpio.Pin = GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_4 | GPIO_PIN_10; HAL_GPIO_Init(GPIOB, &gpio);
    gpio.Mode = GPIO_MODE_INPUT; gpio.Pull = GPIO_PULLUP; gpio.Pin = GPIO_PIN_0; HAL_GPIO_Init(GPIOA, &gpio);
}
static void init_uart(void)
{
    GPIO_InitTypeDef gpio = {0};
    __HAL_RCC_USART2_CLK_ENABLE();
    gpio.Pin = GPIO_PIN_2 | GPIO_PIN_3; gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH; gpio.Alternate = GPIO_AF7_USART2; HAL_GPIO_Init(GPIOA, &gpio);
    uart.Instance = USART2; uart.Init.BaudRate = 115200; uart.Init.WordLength = UART_WORDLENGTH_8B;
    uart.Init.StopBits = UART_STOPBITS_1; uart.Init.Parity = UART_PARITY_NONE;
    uart.Init.Mode = UART_MODE_TX_RX; uart.Init.HwFlowCtl = UART_HWCONTROL_NONE;
    uart.Init.OverSampling = UART_OVERSAMPLING_16; HAL_UART_Init(&uart);
}
static void send(GwFrame *f)
{
    uint8_t bytes[GW_MAX_FRAME]; size_t n = gw_frame_encode(f, bytes, sizeof(bytes));
    if (n) (void)HAL_UART_Transmit(&uart, bytes, (uint16_t)n, 100);
    ota_stm32_watchdog_feed();
}
static void report(uint8_t type, uint32_t phase, uint32_t error, uint32_t offset, uint32_t total)
{
    GwFrame f = {0};
    f.type = type; f.session = session; f.sequence = sequence ? sequence : 1; f.length = 24;
    gw_put_u32(f.payload, phase); gw_put_u32(f.payload + 4, error); gw_put_u32(f.payload + 8, offset);
    gw_put_u32(f.payload + 12, total); gw_put_u32(f.payload + 16, gw_get_u32(current.header + 16));
    gw_put_u32(f.payload + 20, current.state); send(&f);
}
static void progress(void *ctx, uint32_t phase, uint32_t error, uint32_t offset, uint32_t size)
{
    (void)ctx; ota_stm32_watchdog_feed();
    if (!offset || offset == size || (uint32_t)(HAL_GetTick() - last_progress) >= 250) {
        last_progress = HAL_GetTick(); report(OTA_MSG_STATUS, phase, error, offset, size);
    }
}
static int exchange(GwFrame *request, uint8_t response_type, GwFrame *response)
{
    unsigned attempt; uint8_t byte; uint32_t started;
    if (!++sequence) ++sequence;
    request->session = session; request->sequence = sequence;
    for (attempt = 0; attempt < 3; attempt++) {
        gw_parser_reset(&parser); send(request); started = HAL_GetTick();
        while ((uint32_t)(HAL_GetTick() - started) < 1200U) {
            ota_stm32_watchdog_feed();
            if (HAL_UART_Receive(&uart, &byte, 1, 10) != HAL_OK) continue;
            if (gw_parser_push(&parser, byte, HAL_GetTick(), response) && response->type == response_type &&
                response->session == session && response->sequence == sequence) return 1;
        }
    }
    return 0;
}
static int source_read(void *ctx, uint32_t offset, void *data, uint32_t length)
{
    GwFrame request = {0}, response; (void)ctx;
    if (!length || length > OTA_BLOCK_BYTES || offset > OTA_APP_BYTES || length > OTA_APP_BYTES - offset) return 0;
    request.type = OTA_MSG_BLOCK_REQUEST; request.length = 8;
    gw_put_u32(request.payload, offset); gw_put_u32(request.payload + 4, length);
    if (!exchange(&request, OTA_MSG_BLOCK, &response) || response.length != length + 4 ||
        gw_get_u32(response.payload) != offset) return 0;
    memcpy(data, response.payload + 4, length); return 1;
}
__attribute__((naked, noreturn)) static void branch_app(uint32_t stack, uint32_t reset)
{
    __asm volatile("msr msp, r0\n cpsie i\n bx r1\n");
}
static void launch(void)
{
    unsigned i; uint32_t stack = *(volatile uint32_t *)OTA_APP_ADDRESS;
    uint32_t reset = *(volatile uint32_t *)(OTA_APP_ADDRESS + 4);
    HAL_UART_DeInit(&uart); HAL_RCC_DeInit(); HAL_DeInit(); __disable_irq();
    SysTick->CTRL = 0; SysTick->LOAD = 0; SysTick->VAL = 0;
    for (i = 0; i < 8; i++) { NVIC->ICER[i] = UINT32_MAX; NVIC->ICPR[i] = UINT32_MAX; }
    SCB->ICSR = SCB_ICSR_PENDSVCLR_Msk | SCB_ICSR_PENDSTCLR_Msk;
    SCB->VTOR = OTA_APP_ADDRESS; __set_CONTROL(0); __set_BASEPRI(0); __set_FAULTMASK(0); __DSB(); __ISB();
    branch_app(stack, reset);
}
int main(void)
{
    uint8_t bad; int have, physical_recovery; uint32_t error;
    GwFrame request = {0}, response;
    HAL_Init(); safe_outputs(); init_uart();
    /* Start/reload the same ~8s independent watchdog used by the application. */
    __HAL_RCC_LSI_ENABLE(); while (!__HAL_RCC_GET_FLAG(RCC_FLAG_LSIRDY)) { }
    IWDG->KR = 0x5555; IWDG->PR = 4; IWDG->RLR = 4095; IWDG->KR = 0xCCCC; ota_stm32_watchdog_feed();
    session = HAL_GetUIDw0() ^ HAL_GetUIDw1() ^ HAL_GetTick() ^ 0xB0070100U; if (!session) session = 1;
    memset(&engine, 0, sizeof(engine)); engine.storage = ota_stm32_storage();
    engine.source = source_read; engine.erase_app = ota_stm32_erase_app; engine.progress = progress;
    physical_recovery = HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_0) == GPIO_PIN_RESET;
    have = ota_meta_load(&engine.storage, &current, &bad);
    error = have && !bad ? ota_boot_app_verify(&engine, &current) : OTA_ERR_META;
    if (!physical_recovery && !error && current.state == OTA_META_CONFIRMED) launch();
    if (!physical_recovery && !error && current.state == OTA_META_TRIAL && current.attempts < 2) {
        current.attempts++;
        if (ota_meta_save(&engine.storage, &current)) launch();
    }
    if (have && current.state == OTA_META_TRIAL && current.attempts >= 2) {
        current.state = OTA_META_RECOVERY; current.hold = 1;
        (void)ota_meta_save(&engine.storage, &current); error = OTA_ERR_SELF_TEST;
    }
    last_error = error;
    for (;;) {
        have = ota_meta_load(&engine.storage, &current, &bad);
        report(OTA_MSG_BOOT_HELLO, OTA_RECOVERY, last_error, 0, 0);
        request.type = OTA_MSG_HEADER_REQUEST; request.length = 8;
        gw_put_u32(request.payload, have ? gw_get_u32(current.header + 16) : 0);
        gw_put_u32(request.payload + 4, have ? current.state : 0);
        if (exchange(&request, OTA_MSG_HEADER, &response) && response.length == OTA_HEADER_BYTES) {
            int allow_same = ota_boot_same_allowed(&current, have, bad, error, physical_recovery);
            last_error = ota_boot_install(&engine, response.payload, allow_same);
            if (!last_error && ota_meta_load(&engine.storage, &current, &bad) && !bad) {
                current.attempts = 1;
                report(OTA_MSG_STATUS, OTA_TRIAL, OTA_OK, 0, gw_get_u32(current.header + 20));
                if (ota_meta_save(&engine.storage, &current)) launch();
                last_error = OTA_ERR_META;
            }
        } else last_error = OTA_ERR_IO;
        report(OTA_MSG_STATUS, OTA_RECOVERY, last_error, 0, 0);
        for (unsigned delay = 0; delay < 100; delay++) { ota_stm32_watchdog_feed(); HAL_Delay(10); }
    }
}
