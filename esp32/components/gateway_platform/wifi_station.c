#include "wifi_station.h"
#include "gateway_diagnostics.h"
#include "sdkconfig.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include <stdlib.h>
#include <string.h>

#define WIFI_UP BIT0
#define WIFI_RETRY BIT1
static EventGroupHandle_t state;
static WifiStateChanged notify;
static bool enabled;
static uint32_t retry_delay = 1000, retry_due;
static const char *TAG = "parking_gateway";

static void wifi_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg; (void)data;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        gateway_diagnostics_increment(GD_WIFI_DISCONNECTS, 1);
        if (notify) notify(false);
        xEventGroupClearBits(state, WIFI_UP);
        xEventGroupSetBits(state, WIFI_RETRY);
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        xEventGroupSetBits(state, WIFI_UP);
        if (notify) notify(true);
        ESP_LOGI(TAG, "Hotspot connected; IP acquired");
    }
}

bool wifi_station_init(WifiStateChanged changed)
{
    notify = changed;
    state = xEventGroupCreate();
    if (!state) abort();
    if (!CONFIG_PARKING_WIFI_SSID[0]) {
        ESP_LOGI(TAG, "No hotspot configured: UART-only mode");
        return false;
    }
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    if (!esp_netif_create_default_wifi_sta()) abort();
    esp_sntp_config_t time_config = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    ESP_ERROR_CHECK(esp_netif_sntp_init(&time_config));
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_event, NULL));
    wifi_config_t wifi = {0};
    if (strlen(CONFIG_PARKING_WIFI_SSID) > sizeof(wifi.sta.ssid) ||
        strlen(CONFIG_PARKING_WIFI_PASSWORD) > sizeof(wifi.sta.password)) {
        ESP_LOGE(TAG, "Hotspot SSID/password exceeds supported length");
        return false;
    }
    memcpy(wifi.sta.ssid, CONFIG_PARKING_WIFI_SSID, strlen(CONFIG_PARKING_WIFI_SSID));
    memcpy(wifi.sta.password, CONFIG_PARKING_WIFI_PASSWORD, strlen(CONFIG_PARKING_WIFI_PASSWORD));
    wifi.sta.pmf_cfg.capable = true;
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi));
    ESP_ERROR_CHECK(esp_wifi_start());
    enabled = true;
    xEventGroupSetBits(state, WIFI_RETRY);
    return true;
}

bool wifi_station_online(void) { return state && (xEventGroupGetBits(state) & WIFI_UP); }

void wifi_station_poll(uint32_t now)
{
    EventBits_t bits = xEventGroupGetBits(state);
    if (bits & WIFI_RETRY) {
        xEventGroupClearBits(state, WIFI_RETRY);
        retry_due = now + retry_delay;
        retry_delay = retry_delay < 16000U ? retry_delay * 2U : 30000U;
    }
    if (enabled && !(bits & WIFI_UP) && (int32_t)(now - retry_due) >= 0) {
        retry_due = now + 30000;
        if (esp_wifi_connect() != ESP_OK) xEventGroupSetBits(state, WIFI_RETRY);
    }
    if (bits & WIFI_UP) retry_delay = 1000;
}
