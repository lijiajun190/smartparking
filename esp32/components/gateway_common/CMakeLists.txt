# Reference the same pure C sources used by STM32 and the host tests.
set(shared_root "${CMAKE_CURRENT_LIST_DIR}/../../../common")
idf_component_register(
    SRCS "${shared_root}/gateway_protocol.c" "${shared_root}/gateway_monitor.c"
         "${shared_root}/gateway_json.c" "${shared_root}/gateway_command.c"
         "${shared_root}/ota_crc.c" "${shared_root}/ota_image.c"
         "${shared_root}/vendor/micro-ecc/uECC.c"
         "${shared_root}/vendor/tinycrypt/src/sha256.c"
         "${shared_root}/ota_crypto_utils.c"
    INCLUDE_DIRS "${shared_root}" "${shared_root}/vendor/tinycrypt/include"
    PRIV_INCLUDE_DIRS "${shared_root}/vendor/micro-ecc")

target_compile_definitions(${COMPONENT_LIB} PRIVATE
    uECC_PLATFORM=0 uECC_WORD_SIZE=4 uECC_SUPPORTS_secp160r1=0 uECC_SUPPORTS_secp192r1=0
    uECC_SUPPORTS_secp224r1=0 uECC_SUPPORTS_secp256k1=0 uECC_SUPPORT_COMPRESSED_POINT=0)
if(CONFIG_PARKING_OTA_PUBLIC_KEY_HEADER)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE OTA_PUBLIC_KEY_HEADER="${CONFIG_PARKING_OTA_PUBLIC_KEY_HEADER}")
endif()
