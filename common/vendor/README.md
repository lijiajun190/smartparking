# Cryptographic source provenance

Copied unchanged from local ESP-IDF v6.1.1 on 2026-11-23:

- micro-ecc: `components/bootloader/subproject/components/micro-ecc/micro-ecc`, Kenneth MacKay, BSD-2-Clause. Only P-256 is enabled.
- TinyCrypt SHA-256/utils: `components/bt/common/tinycrypt`, Intel/Espressif, license and source notices preserved.

These copies make the STM32 Bootloader and host tests independent of ESP-IDF paths. `ota_image.c` uses SHA-256 and ECDSA-P256 verification; private keys never enter firmware. The default public-key header is an invalid all-zero placeholder and rejects every update. Configure a generated release public header before provisioning.

Only SHA-256 is linked from TinyCrypt. Its `_set` byte-fill dependency is supplied by `common/ota_crypto_utils.c` so the same SHA source builds with the project's older host C compiler; the vendor sources remain unchanged.
