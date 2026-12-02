#ifndef FIRMWARE_STORE_H
#define FIRMWARE_STORE_H
#include "ota_format.h"

typedef struct FirmwareSlot FirmwareSlot;
void firmware_store_init(void);
const FirmwareSlot *firmware_store_slot(unsigned index);
int firmware_store_header(const FirmwareSlot *slot, uint8_t *header);
int firmware_store_read(void *context, uint32_t offset, void *data, uint32_t length);
int firmware_store_erase(const FirmwareSlot *slot);
int firmware_store_write(const FirmwareSlot *slot, uint32_t offset, const void *data, uint32_t length);
/* Commit the header only after the service has verified the complete image. */
int firmware_store_commit(const FirmwareSlot *slot, const uint8_t *header);
#endif
