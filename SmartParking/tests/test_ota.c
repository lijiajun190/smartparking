#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ota_boot_engine.h"
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
static uint8_t flash[0x80000], baseline[0x80000], package_data[OTA_PACKAGE_MAX], original[OTA_PACKAGE_MAX];
static size_t package_size;
static int budget = -1, writes, erases, app_erases, corrupt_second_pass, pass_reads;
static OtaStorage storage;
static OtaBootEngine engine;
static unsigned groups;
static int operation(void) { if (budget == 0) return 0; if (budget > 0) budget--; return 1; }
static int read_flash(void *ctx, uint32_t address, void *data, uint32_t n)
{ (void)ctx; CHECK(address >= OTA_BOOT_ADDRESS && n <= sizeof(flash) && address - OTA_BOOT_ADDRESS <= sizeof(flash) - n); memcpy(data, flash + address - OTA_BOOT_ADDRESS, n); return 1; }
static int erase_meta(void *ctx, unsigned bank)
{ (void)ctx; CHECK(bank < 2); if (!operation()) return 0; erases++; memset(flash + (bank ? OTA_META_B : OTA_META_A) - OTA_BOOT_ADDRESS, 0xFF, OTA_META_BANK_BYTES); return 1; }
static int program(void *ctx, uint32_t address, uint32_t word)
{
    unsigned i; uint8_t bytes[4]; (void)ctx;
    CHECK(!(address & 3) && address >= OTA_META_A && address <= OTA_JOURNAL_ADDRESS - 4);
    if (!operation()) return 0;
    gw_put_u32(bytes, word);
    for (i = 0; i < 4; i++) flash[address - OTA_BOOT_ADDRESS + i] &= bytes[i];
    writes++; return 1;
}
static int erase_app(void *ctx)
{ (void)ctx; if (!operation()) return 0; app_erases++; memset(flash + OTA_APP_ADDRESS - OTA_BOOT_ADDRESS, 0xFF, OTA_APP_BYTES); return 1; }
static int source(void *ctx, uint32_t offset, void *data, uint32_t n)
{
    (void)ctx; CHECK(offset <= package_size - OTA_HEADER_BYTES && n <= package_size - OTA_HEADER_BYTES - offset);
    if (!offset) pass_reads++;
    if (!operation()) return 0;
    memcpy(data, package_data + OTA_HEADER_BYTES + offset, n);
    if (corrupt_second_pass && pass_reads >= 2 && offset == 128) ((uint8_t *)data)[0] ^= 1;
    return 1;
}
static void load_package(const char *directory, const char *name)
{
    char path[1024]; FILE *file;
    snprintf(path, sizeof(path), "%s/%s", directory, name); file = fopen(path, "rb"); CHECK(file);
    package_size = fread(package_data, 1, sizeof(package_data), file); fclose(file); CHECK(package_size > OTA_HEADER_BYTES);
    pass_reads = 0;
}
static void pass(const char *text) { groups++; printf("PASS %s\n", text); }
int main(int argc, char **argv)
{
    OtaImage image; OtaMeta meta, restored;
    uint8_t bad; int total, cut; unsigned i;
    CHECK(argc == 2); memset(flash, 0xFF, sizeof(flash));
    memset(flash, 0xA6, OTA_BOOT_BYTES); memset(flash + 0x40000, 0x5A, 0x40000);
    storage = (OtaStorage){NULL, read_flash, erase_meta, program};
    memset(&engine, 0, sizeof(engine)); engine.storage = storage; engine.source = source; engine.erase_app = erase_app;
    CHECK(ota_crc32("123456789", 9) == 0xCBF43926U);
    load_package(argv[1], "ota_good.pkg"); memcpy(original, package_data, package_size);
    CHECK(ota_image_header(&image, package_data, OTA_HEADER_BYTES) == OTA_OK);
    CHECK(ota_image_verify(&image, source, NULL, NULL) == OTA_OK);
    pass("Python-generated P256 signature verifies in C with matching SHA256, CRC32 and vectors");
    load_package(argv[1], "ota_bad_signature.pkg"); CHECK(ota_boot_install(&engine, package_data, 0) == OTA_ERR_SIGNATURE);
    load_package(argv[1], "ota_wrong_target.pkg"); CHECK(ota_boot_install(&engine, package_data, 0) == OTA_ERR_TARGET);
    load_package(argv[1], "ota_oversize.pkg"); CHECK(ota_boot_install(&engine, package_data, 0) == OTA_ERR_SIZE);
    load_package(argv[1], "ota_wrong_hash.pkg"); CHECK(ota_boot_install(&engine, package_data, 0) == OTA_ERR_HASH);
    load_package(argv[1], "ota_bad_vector.pkg"); CHECK(ota_boot_install(&engine, package_data, 0) == OTA_ERR_VECTOR);
    CHECK(!app_erases && !writes && !erases);
    pass("bad signatures, target, bounds, vectors and SHA fail before metadata writes or application erase");
    load_package(argv[1], "ota_good.pkg"); package_data[OTA_HEADER_BYTES + 500] ^= 1;
    CHECK(ota_boot_install(&engine, package_data, 0) == OTA_ERR_CRC && !app_erases);
    load_package(argv[1], "ota_good.pkg");
    CHECK(ota_boot_install(&engine, package_data, 0) == OTA_OK);
    CHECK(ota_meta_load(&storage, &meta, &bad) && !bad && meta.state == OTA_META_TRIAL && meta.hold);
    CHECK(!memcmp(flash + OTA_APP_ADDRESS - OTA_BOOT_ADDRESS, original + OTA_HEADER_BYTES, image.size));
    CHECK(flash[OTA_APP_ADDRESS - OTA_BOOT_ADDRESS + image.size] == 0xFF);
    CHECK(ota_boot_app_verify(&engine, &meta) == OTA_OK);
    pass("two-pass install verifies flash readback, handles unaligned final words and enters held TRIAL");
    CHECK(ota_boot_install(&engine, package_data, 0) == OTA_ERR_VERSION);
    CHECK(ota_boot_install(&engine, package_data, 1) == OTA_OK);
    meta.state = OTA_META_CONFIRMED; CHECK(ota_meta_save(&storage, &meta));
    CHECK(!ota_boot_same_allowed(&meta, 1, 0, OTA_OK, 0));
    CHECK(ota_boot_same_allowed(&meta, 1, 0, OTA_ERR_CRC, 0));
    CHECK(!ota_boot_same_allowed(&meta, 1, 1, OTA_ERR_META, 0));
    meta.state = OTA_META_RECOVERY; meta.attempts = 2;
    CHECK(!ota_boot_same_allowed(&meta, 1, 0, OTA_ERR_SELF_TEST, 0));
    CHECK(ota_boot_same_allowed(&meta, 1, 0, OTA_ERR_SELF_TEST, 1));
    meta.state = OTA_META_CONFIRMED; meta.attempts = 0;
    pass("same-version install needs explicit recovery permission; confirmed version is retained in checkpoints");
    memcpy(baseline, flash, sizeof(flash));
    for (cut = 0; cut < 45; cut++) {
        memcpy(flash, baseline, sizeof(flash)); budget = cut;
        meta.state = OTA_META_REQUESTED; meta.hold = 1; (void)ota_meta_save(&storage, &meta); budget = -1;
        CHECK(ota_meta_load(&storage, &restored, &bad) && !bad);
        CHECK(restored.state == OTA_META_CONFIRMED || restored.state == OTA_META_REQUESTED);
        CHECK(ota_boot_app_verify(&engine, &restored) == OTA_OK);
    }
    pass("power cuts at every metadata erase/word/commit keep either the prior or new valid checkpoint");
    memcpy(flash, baseline, sizeof(flash)); writes = erases = app_erases = pass_reads = 0;
    budget = 100000; CHECK(ota_boot_install(&engine, package_data, 1) == OTA_OK); total = 100000 - budget; budget = -1;
    for (cut = 0; cut <= total; cut++) {
        memcpy(flash, baseline, sizeof(flash)); budget = cut; pass_reads = 0;
        (void)ota_boot_install(&engine, package_data, 1); budget = -1;
        CHECK(ota_meta_load(&storage, &restored, &bad) && !bad);
        if (restored.state == OTA_META_CONFIRMED || restored.state == OTA_META_TRIAL)
            CHECK(ota_boot_app_verify(&engine, &restored) == OTA_OK);
        CHECK(ota_boot_install(&engine, package_data, 1) == OTA_OK);
        CHECK(ota_meta_load(&storage, &restored, &bad) && !bad && restored.state == OTA_META_TRIAL);
    }
    pass("every transport, erase, program and checkpoint cut leaves safe recovery and permits complete reinstallation");
    memcpy(flash, baseline, sizeof(flash)); pass_reads = 0; corrupt_second_pass = 1;
    CHECK(ota_boot_install(&engine, package_data, 1) == OTA_ERR_CRC);
    CHECK(ota_meta_load(&storage, &restored, &bad) && restored.state == OTA_META_WRITING);
    corrupt_second_pass = 0; CHECK(ota_boot_install(&engine, package_data, 1) == OTA_OK);
    pass("source changes between preverification and programming never produce a bootable trial checkpoint");
    {
        uint32_t base = gw_get_u32(flash + OTA_META_A - OTA_BOOT_ADDRESS + 168) == OTA_META_COMMIT ? OTA_META_A : OTA_META_B;
        flash[base - OTA_BOOT_ADDRESS + 32] ^= 1;
        (void)ota_meta_load(&storage, &restored, &bad); CHECK(bad);
    }
    pass("committed metadata corruption is reported instead of silently enabling normal startup");
    for (i = 0; i < OTA_BOOT_BYTES; i++) CHECK(flash[i] == 0xA6);
    for (i = 0x40000; i < sizeof(flash); i++) CHECK(flash[i] == 0x5A);
    pass("bootloader and both parking journal sectors survive all fault-injection runs byte-for-byte");
    printf("%u M7 signed boot/storage groups passed (%d install cut points)\n", groups, total + 1); return 0;
}
