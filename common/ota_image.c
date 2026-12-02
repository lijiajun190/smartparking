#include "ota_image.h"
#include "uECC.h"
#include <string.h>
#ifndef OTA_PUBLIC_KEY_HEADER
#define OTA_PUBLIC_KEY_HEADER "ota_public_key.h"
#endif
#include OTA_PUBLIC_KEY_HEADER
int ota_key_configured(void)
{
    unsigned i; uint8_t any = 0;
    for (i = 0; i < 64; i++) any |= OTA_TRUSTED_PUBLIC_KEY[i];
    return any != 0;
}
uint32_t ota_image_header(OtaImage *h, const uint8_t *p, size_t n)
{
    struct tc_sha256_state_struct sha;
    uint8_t digest[32];
    if (n != OTA_HEADER_BYTES || gw_get_u32(p) != OTA_MAGIC || p[4] != OTA_FORMAT_VERSION ||
        p[5] || p[6] != OTA_HEADER_BYTES || p[7] || ota_crc32(p, 128) != gw_get_u32(p + 128)) return OTA_ERR_HEADER;
    memset(h, 0, sizeof(*h)); memcpy(h->raw, p, OTA_HEADER_BYTES);
    h->product = gw_get_u32(p + 8); h->hardware = gw_get_u32(p + 12); h->version = gw_get_u32(p + 16);
    h->size = gw_get_u32(p + 20); h->address = gw_get_u32(p + 24); h->crc = gw_get_u32(p + 28);
    memcpy(h->hash, p + 32, 32); memcpy(h->signature, p + 64, 64);
    if (h->product != OTA_PRODUCT || h->hardware != OTA_HARDWARE || h->address != OTA_APP_ADDRESS) return OTA_ERR_TARGET;
    if (!h->version || h->size < 8 || h->size > OTA_APP_BYTES) return OTA_ERR_SIZE;
    if (!ota_key_configured()) return OTA_ERR_NO_KEY;
    tc_sha256_init(&sha); tc_sha256_update(&sha, p, 64); tc_sha256_final(digest, &sha);
    if (!uECC_valid_public_key(OTA_TRUSTED_PUBLIC_KEY, uECC_secp256r1()) ||
        !uECC_verify(OTA_TRUSTED_PUBLIC_KEY, digest, sizeof(digest), h->signature, uECC_secp256r1())) return OTA_ERR_SIGNATURE;
    return OTA_OK;
}
uint32_t ota_image_vectors(const OtaImage *h, const uint8_t p[8])
{
    uint32_t sp = gw_get_u32(p), reset = gw_get_u32(p + 4);
    return sp > 0x20000000UL && sp <= 0x20020000UL && !(sp & 7U) && (reset & 1U) &&
        (reset & ~1U) >= h->address && (reset & ~1U) < h->address + h->size ? OTA_OK : OTA_ERR_VECTOR;
}
uint32_t ota_image_verify(const OtaImage *h, OtaReader read, void *ctx, OtaProgress progress)
{
    struct tc_sha256_state_struct sha;
    uint8_t bytes[OTA_BLOCK_BYTES], digest[32];
    uint32_t offset, count, crc = UINT32_MAX;
    tc_sha256_init(&sha);
    for (offset = 0; offset < h->size; offset += count) {
        count = h->size - offset; if (count > sizeof(bytes)) count = sizeof(bytes);
        if (!read(ctx, offset, bytes, count)) return OTA_ERR_IO;
        if (!offset && ota_image_vectors(h, bytes) != OTA_OK) return OTA_ERR_VECTOR;
        tc_sha256_update(&sha, bytes, count); crc = ota_crc_update(crc, bytes, count);
        if (progress) progress(ctx, OTA_VERIFYING, OTA_OK, offset + count, h->size);
    }
    tc_sha256_final(digest, &sha);
    if ((crc ^ UINT32_MAX) != h->crc) return OTA_ERR_CRC;
    return memcmp(digest, h->hash, sizeof(digest)) ? OTA_ERR_HASH : OTA_OK;
}
