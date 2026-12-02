#ifndef OTA_FLASH_H
#define OTA_FLASH_H
#include "ota_format.h"
OtaStorage ota_stm32_storage(void);
int ota_stm32_erase_app(void *context);
void ota_stm32_watchdog_feed(void);
void ota_stm32_reset(void);
#endif
