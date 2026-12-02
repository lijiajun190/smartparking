#include "gateway_health.h"
#include "gateway_runtime.h"
#include "esp_task_wdt.h"
#include "esp_system.h"
#include <setjmp.h>
#include <stdio.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) { printf("FAIL supervisor line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
static uint32_t now;
static unsigned resets, added, initialized, reconfigured, loops, mode, restart_count, groups;
static int wdt_state = ESP_ERR_INVALID_STATE;
static void (*worker)(void *);
static jmp_buf escape;
uint32_t gateway_millis(void) { return now; }
unsigned uxTaskGetStackHighWaterMark(void *task) { CHECK(!task); return 2048; }
int esp_reset_reason(void) { return restart_count ? ESP_RST_SW : ESP_RST_POWERON; }
void esp_restart(void) { restart_count++; longjmp(escape, 2); }
int esp_task_wdt_add(void *task) { CHECK(!task); added++; return ESP_OK; }
int esp_task_wdt_reset(void) { resets++; return ESP_OK; }
int esp_task_wdt_status(void *task) { CHECK(!task); return wdt_state; }
static void check_config(const esp_task_wdt_config_t *c) { CHECK(c->timeout_ms == 10000 && c->idle_core_mask == 3 && c->trigger_panic); }
int esp_task_wdt_init(const esp_task_wdt_config_t *c) { check_config(c); initialized++; wdt_state = ESP_ERR_NOT_FOUND; return ESP_OK; }
int esp_task_wdt_reconfigure(const esp_task_wdt_config_t *c) { check_config(c); reconfigured++; return ESP_OK; }
int xTaskCreate(void (*entry)(void *), const char *name, unsigned stack, void *arg, unsigned priority, void *handle)
{ CHECK(!strcmp(name, "GatewayHealth") && stack >= 3072 && !arg && priority == 6 && !handle); worker = entry; return 1; }
void vTaskDelay(uint32_t ticks)
{
    unsigned i; CHECK(ticks == 500); now += ticks; loops++;
    if (mode == 0) {
        for (i = 0; i < GATEWAY_HEALTH_COUNT; i++) gateway_health_beat((GatewayHealthTask)i);
        if (loops >= 260) longjmp(escape, 1);
    } else {
        for (i = 0; i < GATEWAY_HEALTH_COUNT; i++) if (i != mode - 1) gateway_health_beat((GatewayHealthTask)i);
    }
}
static void run(unsigned scenario)
{
    unsigned i; int result;
    mode = scenario; loops = 0; gateway_health_start();
    for (i = 0; i < GATEWAY_HEALTH_COUNT; i++) gateway_health_beat((GatewayHealthTask)i);
    result = setjmp(escape);
    if (!result) worker(NULL);
    CHECK(result == (scenario ? 2 : 1));
}
static void pass(const char *s) { groups++; printf("PASS %s\n", s); }
int main(void)
{
    run(0); CHECK(initialized == 1 && !reconfigured && !restart_count && resets == 260 && added == 1);
    pass("supervisor configures fatal hardware supervision and healthy offline workers survive more than a download deadline");
    run(2); CHECK(reconfigured == 1 && restart_count == 1 && loops == 10);
    pass("actual supervisor restarts on UART stall while network and download keep progressing");
    run(1); CHECK(restart_count == 2 && loops == 40);
    run(3); CHECK(restart_count == 3 && loops == 40);
    pass("network or download stall independently triggers recovery with the wider socket/flash budget");
    now = 0xfffffff0U; run(0); CHECK(restart_count == 3);
    pass("supervisor integration retains SDK idle checks and does not restart healthy workers on timer wrap");
    printf("%u ESP32 supervisor groups passed\n", groups); return 0;
}
