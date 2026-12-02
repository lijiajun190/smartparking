#ifndef OTA_IMAGE_H
#define OTA_IMAGE_H
#include "ota_format.h"
#include <tinycrypt/sha256.h>
int ota_key_configured(void);
uint32_t ota_image_header(OtaImage *image, const uint8_t *raw, size_t length);
uint32_t ota_image_verify(const OtaImage *image, OtaReader reader, void *context, OtaProgress progress);
uint32_t ota_image_vectors(const OtaImage *image, const uint8_t vector[8]);
#endif
