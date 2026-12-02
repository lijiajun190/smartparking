#include "ota_format.h"
uint32_t ota_crc_update(uint32_t crc, const void *data, size_t size)
{
    const uint8_t *p = data;
    unsigned bit;
    while (size--) {
        crc ^= *p++;
        for (bit = 0; bit < 8; bit++) crc = (crc >> 1) ^ ((crc & 1U) ? 0xEDB88320UL : 0U);
    }
    return crc;
}
uint32_t ota_crc32(const void *data, size_t size) { return ota_crc_update(UINT32_MAX, data, size) ^ UINT32_MAX; }
