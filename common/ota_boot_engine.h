#ifndef OTA_BOOT_ENGINE_H
#define OTA_BOOT_ENGINE_H
#include "ota_image.h"
typedef struct {
    OtaStorage storage;
    void *context;
    OtaReader source;
    int (*erase_app)(void *);
    OtaProgress progress;
} OtaBootEngine;
uint32_t ota_boot_install(OtaBootEngine *engine, const uint8_t *header, int allow_same);
uint32_t ota_boot_app_verify(OtaBootEngine *engine, const OtaMeta *meta);
int ota_boot_same_allowed(const OtaMeta *meta, int have, uint8_t corrupt, uint32_t app_error, int physical_recovery);
#endif
