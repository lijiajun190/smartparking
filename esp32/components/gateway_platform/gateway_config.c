#include "gateway_settings.h"
#include "ota_image.h"
#include "sdkconfig.h"
#include "hal/gpio_types.h"
#include "esp_log.h"

#ifndef CONFIG_PARKING_ENABLE_COMMANDS
#define CONFIG_PARKING_ENABLE_COMMANDS 0
#endif
#ifndef CONFIG_PARKING_ENABLE_OTA
#define CONFIG_PARKING_ENABLE_OTA 0
#endif
#ifndef CONFIG_PARKING_RELEASE_BUILD
#define CONFIG_PARKING_RELEASE_BUILD 0
#endif

/* S3 N16R8: retain the flash/PSRAM pins, strap pins and USB/console wiring. */
#define BOARD_UART_PIN_OK(pin) ((pin) != 0 && (pin) != 3 && (pin) != 45 && (pin) != 46 && \
    ((pin) < 26 || (pin) > 37))
_Static_assert(CONFIG_PARKING_UART_TX != CONFIG_PARKING_UART_RX, "UART TX and RX must differ");
_Static_assert(GPIO_IS_VALID_OUTPUT_GPIO(CONFIG_PARKING_UART_TX), "Invalid UART TX GPIO");
_Static_assert(GPIO_IS_VALID_GPIO(CONFIG_PARKING_UART_RX), "Invalid UART RX GPIO");
_Static_assert(BOARD_UART_PIN_OK(CONFIG_PARKING_UART_TX) && BOARD_UART_PIN_OK(CONFIG_PARKING_UART_RX),
               "UART conflicts with N16R8 memory or boot strap pins");
#if CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG || CONFIG_ESP_CONSOLE_SECONDARY_USB_SERIAL_JTAG || CONFIG_ESP_CONSOLE_USB_CDC
_Static_assert(CONFIG_PARKING_UART_TX != 19 && CONFIG_PARKING_UART_TX != 20 &&
               CONFIG_PARKING_UART_RX != 19 && CONFIG_PARKING_UART_RX != 20, "UART conflicts with USB console");
#endif
#if CONFIG_ESP_CONSOLE_UART_DEFAULT
_Static_assert(CONFIG_PARKING_UART_TX != 43 && CONFIG_PARKING_UART_TX != 44 &&
               CONFIG_PARKING_UART_RX != 43 && CONFIG_PARKING_UART_RX != 44, "UART conflicts with UART0 console");
#endif

bool gateway_config_validate(void)
{
    const GatewaySettings settings = {
        .device_id = CONFIG_PARKING_DEVICE_ID, .ssid = CONFIG_PARKING_WIFI_SSID,
        .wifi_password = CONFIG_PARKING_WIFI_PASSWORD, .mqtt_uri = CONFIG_PARKING_MQTT_URI,
        .mqtt_username = CONFIG_PARKING_MQTT_USERNAME, .mqtt_password = CONFIG_PARKING_MQTT_PASSWORD,
        .ota_url = CONFIG_PARKING_OTA_URL, .commands = CONFIG_PARKING_ENABLE_COMMANDS,
        .ota = CONFIG_PARKING_ENABLE_OTA, .release = CONFIG_PARKING_RELEASE_BUILD,
        .key_configured = ota_key_configured() != 0,
    };
    const char *error = gateway_settings_check(&settings);
    if (error) { ESP_LOGE("gateway_config", "%s", error); return false; }
    ESP_LOGI("gateway_config", "Profile=%s; commands=%s; OTA=%s",
             settings.release ? "release" : "development", settings.commands ? "on" : "off", settings.ota ? "on" : "off");
    return true;
}
