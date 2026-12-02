#include "gateway_runtime.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "esp_heap_caps.h"
#include "gateway_diagnostics.h"

bool gateway_runtime_init(void)
{
    esp_err_t err = nvs_flash_init();
    if (err != ESP_OK) {
        ESP_LOGE("parking_gateway", "NVS initialization failed (%s); existing data was preserved", esp_err_to_name(err));
        return false;
    }
    return true;
}

uint32_t gateway_millis(void) { return (uint32_t)(esp_timer_get_time() / 1000); }
uint32_t gateway_random(void) { return esp_random(); }
void gateway_runtime_sample_resources(void)
{
    gateway_diagnostics_resources((uint32_t)heap_caps_get_free_size(MALLOC_CAP_8BIT),
                                 (uint32_t)heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT));
}
