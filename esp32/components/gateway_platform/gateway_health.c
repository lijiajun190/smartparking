#include "gateway_health_state.h"
#include "gateway_runtime.h"
#include "gateway_diagnostics.h"
#include "sdkconfig.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_task_wdt.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdlib.h>

static GatewayHealthState state;
static portMUX_TYPE state_lock = portMUX_INITIALIZER_UNLOCKED;
static uint32_t last_stack_sample[GATEWAY_HEALTH_COUNT];
static const char *const names[] = { "GatewayNetwork", "GatewayUart", "FirmwareDownload" };
static RTC_NOINIT_ATTR uint32_t last_failure_magic, last_failure;
#define HEALTH_FAILURE_MAGIC 0x47574831U

void gateway_health_beat(GatewayHealthTask task)
{
    uint32_t now = gateway_millis();
    bool sample = false;
    portENTER_CRITICAL(&state_lock);
    gateway_health_state_beat(&state, task, now);
    if ((unsigned)task < GATEWAY_HEALTH_COUNT && (uint32_t)(now - last_stack_sample[task]) >= 1000U) {
        last_stack_sample[task] = now; sample = true;
    }
    portEXIT_CRITICAL(&state_lock);
    if (sample) gateway_diagnostics_stack((unsigned)task, (uint32_t)uxTaskGetStackHighWaterMark(NULL));
}

static void supervisor(void *arg)
{
    (void)arg;
    ESP_ERROR_CHECK(esp_task_wdt_add(NULL));
    for (;;) {
        GatewayHealthState copy;
        portENTER_CRITICAL(&state_lock); copy = state; portEXIT_CRITICAL(&state_lock);
        uint32_t now = gateway_millis();
        int overdue = gateway_health_state_overdue(&copy, now);
        gateway_diagnostics_health(copy.tick, now, overdue < 0 ? 0U : 1U << overdue);
        if (overdue >= 0) {
            last_failure = (uint32_t)overdue; last_failure_magic = HEALTH_FAILURE_MAGIC;
            ESP_LOGE("gateway_health", "%s stopped progressing; restarting gateway", names[overdue]);
            esp_restart();
        }
        ESP_ERROR_CHECK(esp_task_wdt_reset());
        gateway_diagnostics_stack(GD_TASK_HEALTH, (uint32_t)uxTaskGetStackHighWaterMark(NULL));
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}

void gateway_health_start(void)
{
    uint32_t previous = UINT32_MAX;
    if (esp_reset_reason() == ESP_RST_SW && last_failure_magic == HEALTH_FAILURE_MAGIC && last_failure < GATEWAY_HEALTH_COUNT)
    {
        previous = last_failure;
        ESP_LOGW("gateway_health", "Previous restart: %s stopped progressing", names[last_failure]);
    }
    gateway_diagnostics_boot((uint32_t)esp_reset_reason(), previous);
    last_failure_magic = 0;
    ESP_LOGI("gateway_health", "Reset reason=%d", (int)esp_reset_reason());
    gateway_health_state_init(&state, gateway_millis());
    esp_task_wdt_config_t config = { .timeout_ms = 10000, .idle_core_mask = 0, .trigger_panic = true };
#if CONFIG_ESP_TASK_WDT_CHECK_IDLE_TASK_CPU0
    config.idle_core_mask |= 1U;
#endif
#if CONFIG_ESP_TASK_WDT_CHECK_IDLE_TASK_CPU1
    config.idle_core_mask |= 2U;
#endif
    /* Keep SDK idle-task supervision, add a fatal deadline for the supervisor itself. */
    if (esp_task_wdt_status(NULL) == ESP_ERR_INVALID_STATE) ESP_ERROR_CHECK(esp_task_wdt_init(&config));
    else ESP_ERROR_CHECK(esp_task_wdt_reconfigure(&config));
    if (xTaskCreate(supervisor, "GatewayHealth", 3072, NULL, 6, NULL) != pdPASS) abort();
}
