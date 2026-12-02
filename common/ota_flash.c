#include "stm32f4xx_hal.h"
#include "ota_flash.h"
#include <string.h>
void ota_stm32_watchdog_feed(void) { IWDG->KR = 0xAAAAU; }
void ota_stm32_reset(void) { NVIC_SystemReset(); }
static int read_flash(void *ctx, uint32_t address, void *data, uint32_t n)
{
    (void)ctx;
    if (address < OTA_META_A || address > OTA_JOURNAL_ADDRESS || n > OTA_JOURNAL_ADDRESS - address) return 0;
    memcpy(data, (const void *)address, n); return 1;
}
static void clear_errors(void)
{
    __HAL_FLASH_CLEAR_FLAG(FLASH_FLAG_EOP | FLASH_FLAG_OPERR | FLASH_FLAG_WRPERR |
        FLASH_FLAG_PGAERR | FLASH_FLAG_PGPERR | FLASH_FLAG_PGSERR);
}
static int erase_sector(uint32_t sector, uint32_t count)
{
    FLASH_EraseInitTypeDef erase = {0}; uint32_t failed;
    HAL_StatusTypeDef status;
    ota_stm32_watchdog_feed();
    if (HAL_FLASH_Unlock() != HAL_OK) return 0;
    clear_errors(); erase.TypeErase = FLASH_TYPEERASE_SECTORS; erase.Sector = sector;
    erase.NbSectors = count; erase.VoltageRange = FLASH_VOLTAGE_RANGE_3;
    status = HAL_FLASHEx_Erase(&erase, &failed); HAL_FLASH_Lock(); ota_stm32_watchdog_feed();
    return status == HAL_OK;
}
static int erase_meta(void *ctx, unsigned bank)
{
    (void)ctx; return bank < 2 && erase_sector(bank ? FLASH_SECTOR_3 : FLASH_SECTOR_2, 1);
}
int ota_stm32_erase_app(void *ctx) { (void)ctx; return erase_sector(FLASH_SECTOR_4, 2); }
static int program(void *ctx, uint32_t address, uint32_t word)
{
    HAL_StatusTypeDef status; (void)ctx;
    if ((address & 3U) || address < OTA_META_A || address > OTA_JOURNAL_ADDRESS - 4U) return 0;
    if (HAL_FLASH_Unlock() != HAL_OK) return 0;
    clear_errors(); status = HAL_FLASH_Program(FLASH_TYPEPROGRAM_WORD, address, word);
    HAL_FLASH_Lock();
    /* F4 Flash data/instruction caches must not retain pre-programmed contents. */
    FLASH_FlushCaches(); __DSB(); __ISB(); ota_stm32_watchdog_feed();
    return status == HAL_OK && *(volatile uint32_t *)address == word;
}
OtaStorage ota_stm32_storage(void)
{
    OtaStorage s = {NULL, read_flash, erase_meta, program}; return s;
}
