#include "rfid_service.h"
#include "bsp_rc522.h"
#include "bsp_buzzer.h"
#include "health_watch.h"
#include "cmsis_os.h"
#include "FreeRTOS.h"
#include "task.h"
#include <stdio.h>
#include <string.h>

static RfidDiagnostics diagnostics;
static uint8_t errors;
static uint32_t version_tick;
static void increment(uint32_t *value) { if (*value != UINT32_MAX) (*value)++; }
void rfid_service_init(void)
{
    memset(&diagnostics, 0, sizeof(diagnostics));
    errors = 0; version_tick = 0;
}
void rfid_service_diagnostics(RfidDiagnostics *copy)
{
    if (!copy) return;
    taskENTER_CRITICAL(); *copy = diagnostics; taskEXIT_CRITICAL();
}
uint32_t rfid_service_poll(uint32_t now, RfidCardCallback post_card)
{
    RC522_Status status;
    uint8_t uid[4];
    if (diagnostics.ready && (uint32_t)(now - version_tick) >= 1000U) {
        uint8_t version = rc522_read_version();
        version_tick = now;
        if (version != 0x91U && version != 0x92U && version != 0x88U && version != 0x82U) diagnostics.ready = 0U;
    }
    if (!diagnostics.ready) {
        increment(&diagnostics.initializations);
        diagnostics.ready = rc522_init() == HAL_OK;
        if (!diagnostics.ready) { increment(&diagnostics.init_failures); diagnostics.last_status = RC522_ERR; return 1000U; }
        errors = 0; printf("[RFID] ready\r\n");
    }
    status = rc522_read_with_debounce(uid, 500U);
    diagnostics.last_status = (uint8_t)status;
    if (status != RC522_OK && status != RC522_NOTAG && status != RC522_COLLISION) {
        increment(&diagnostics.read_errors);
        if (++errors >= 5U) diagnostics.ready = 0U;
    } else errors = 0;
    switch (status) {
        case RC522_OK:
            increment(&diagnostics.cards);
            printf("[RFID] Card: %02X:%02X:%02X:%02X\r\n", uid[0], uid[1], uid[2], uid[3]);
            if (post_card) post_card(uid);
            (void)buzzer_beep_short();
            break;
        case RC522_ERR: printf("[RFID] Read error\r\n"); break;
        case RC522_COLLISION: increment(&diagnostics.collisions); printf("[RFID] Collision\r\n"); break;
        case RC522_TIMEOUT: printf("[RFID] Timeout\r\n"); break;
        default: break;
    }
    return 150U;
}
void rfid_service_task(void *argument)
{
    const RfidServiceConfig *config = argument;
    rfid_service_init();
    osDelay(100U);
    printf("[RFID] Task started\r\n");
    for (;;) {
        health_beat(HEALTH_RFID, HAL_GetTick());
        osDelay(rfid_service_poll(HAL_GetTick(), config ? config->post_card : NULL));
    }
}
