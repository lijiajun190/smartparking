#ifndef OTA_FORMAT_H
#define OTA_FORMAT_H
#include <stdint.h>
#include <stddef.h>
#include "gateway_protocol.h"
#define OTA_BOOT_ADDRESS 0x08000000UL
#define OTA_BOOT_BYTES 0x8000UL
#define OTA_META_A 0x08008000UL
#define OTA_META_B 0x0800C000UL
#define OTA_META_BANK_BYTES 0x4000UL
#define OTA_APP_ADDRESS 0x08010000UL
#define OTA_APP_BYTES 0x30000UL
#define OTA_JOURNAL_ADDRESS 0x08040000UL
#define OTA_HEADER_BYTES 132U
#define OTA_RECORD_BYTES 192U
#define OTA_BLOCK_BYTES 128U
#define OTA_PACKAGE_MAX (OTA_HEADER_BYTES + OTA_APP_BYTES)
#define OTA_MAGIC 0x34465053UL
#define OTA_PRODUCT 0x53504634UL
#define OTA_HARDWARE 1U
#define OTA_FORMAT_VERSION 1U
#define OTA_META_MAGIC 0x3241544FUL
#define OTA_META_COMMIT 0x434F4D54UL
enum { OTA_META_CONFIRMED = 1, OTA_META_REQUESTED, OTA_META_WRITING, OTA_META_TRIAL, OTA_META_RECOVERY };
enum { OTA_IDLE, OTA_DOWNLOADING, OTA_STAGED, OTA_REQUESTED, OTA_VERIFYING, OTA_PROGRAMMING,
       OTA_TRIAL, OTA_CONFIRMED, OTA_RECOVERY, OTA_ERROR };
enum { OTA_OK, OTA_ERR_IO, OTA_ERR_HEADER, OTA_ERR_TARGET, OTA_ERR_SIZE, OTA_ERR_CRC,
       OTA_ERR_SIGNATURE, OTA_ERR_HASH, OTA_ERR_VECTOR, OTA_ERR_VERSION, OTA_ERR_META,
       OTA_ERR_SELF_TEST, OTA_ERR_NO_KEY, OTA_ERR_STATE, OTA_ERR_NETWORK };
enum { OTA_MSG_HEADER_REQUEST = 16, OTA_MSG_HEADER = 17, OTA_MSG_BLOCK_REQUEST = 18,
       OTA_MSG_BLOCK = 19, OTA_MSG_CANCEL = 20, OTA_MSG_STATUS = 21, OTA_MSG_BOOT_HELLO = 22 };
typedef struct {
    uint32_t product, hardware, version, size, address, crc;
    uint8_t hash[32], signature[64], raw[OTA_HEADER_BYTES];
} OtaImage;
typedef struct {
    uint32_t sequence, state, hold, attempts;
    uint8_t header[OTA_HEADER_BYTES];
} OtaMeta;
typedef struct {
    void *context;
    int (*read)(void *, uint32_t address, void *, uint32_t length);
    int (*erase_meta)(void *, unsigned bank);
    int (*program)(void *, uint32_t address, uint32_t word);
} OtaStorage;
typedef int (*OtaReader)(void *, uint32_t offset, void *, uint32_t length);
typedef void (*OtaProgress)(void *, uint32_t phase, uint32_t error, uint32_t offset, uint32_t size);
uint32_t ota_crc_update(uint32_t crc, const void *data, size_t size);
uint32_t ota_crc32(const void *data, size_t size);
int ota_meta_load(const OtaStorage *storage, OtaMeta *meta, uint8_t *corrupt);
int ota_meta_save(const OtaStorage *storage, OtaMeta *meta);
void ota_meta_encode(const OtaMeta *meta, uint8_t *record);
int ota_meta_decode(OtaMeta *meta, const uint8_t *record);
#endif
