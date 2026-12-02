#include "firmware_store.h"
#include "esp_partition.h"

struct FirmwareSlot { const esp_partition_t *partition; };
static FirmwareSlot slots[2];

void firmware_store_init(void)
{
    slots[0].partition = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, 0x40, "stm32_stage0");
    slots[1].partition = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, 0x40, "stm32_stage1");
}

const FirmwareSlot *firmware_store_slot(unsigned index)
{
    return index < 2 && slots[index].partition && slots[index].partition->size >= OTA_PACKAGE_MAX ? &slots[index] : NULL;
}

int firmware_store_header(const FirmwareSlot *slot, uint8_t *header)
{
    return slot && esp_partition_read(slot->partition, 0, header, OTA_HEADER_BYTES) == ESP_OK;
}

int firmware_store_read(void *context, uint32_t offset, void *data, uint32_t length)
{
    const FirmwareSlot *slot = context;
    return slot && offset <= OTA_APP_BYTES && length <= OTA_APP_BYTES - offset &&
        esp_partition_read(slot->partition, OTA_HEADER_BYTES + offset, data, length) == ESP_OK;
}

int firmware_store_erase(const FirmwareSlot *slot)
{
    return slot && esp_partition_erase_range(slot->partition, 0, slot->partition->size) == ESP_OK;
}

int firmware_store_write(const FirmwareSlot *slot, uint32_t offset, const void *data, uint32_t length)
{
    return slot && offset <= OTA_APP_BYTES && length <= OTA_APP_BYTES - offset &&
        esp_partition_write(slot->partition, OTA_HEADER_BYTES + offset, data, length) == ESP_OK;
}

int firmware_store_commit(const FirmwareSlot *slot, const uint8_t *header)
{
    return slot && esp_partition_write(slot->partition, 0, header, OTA_HEADER_BYTES) == ESP_OK;
}
