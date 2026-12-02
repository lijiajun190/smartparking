#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#define ESP_OK 0
#define ESP_ERR_INVALID_STATE 1
#define ESP_ERR_NOT_FOUND 2
#define ESP_ERROR_CHECK(call) do { if ((call) != ESP_OK) abort(); } while (0)
typedef struct { uint32_t timeout_ms, idle_core_mask; bool trigger_panic; } esp_task_wdt_config_t;
int esp_task_wdt_add(void *task);
int esp_task_wdt_reset(void);
int esp_task_wdt_status(void *task);
int esp_task_wdt_init(const esp_task_wdt_config_t *config);
int esp_task_wdt_reconfigure(const esp_task_wdt_config_t *config);
