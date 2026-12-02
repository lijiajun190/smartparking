cmake_minimum_required(VERSION 3.22)
set(CMAKE_C_STANDARD 11)
set(CMAKE_PROJECT_NAME ParkingBootloader)
project(${CMAKE_PROJECT_NAME} C ASM)
set(STM32_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../SmartParking")
set(COMMON_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../common")
set(HAL_ROOT "${STM32_ROOT}/Drivers/STM32F4xx_HAL_Driver")
add_executable(${CMAKE_PROJECT_NAME}
    boot_main.c
    ${STM32_ROOT}/startup_stm32f411xe.s
    ${STM32_ROOT}/Core/Src/system_stm32f4xx.c
    ${COMMON_ROOT}/gateway_protocol.c
    ${COMMON_ROOT}/ota_crc.c ${COMMON_ROOT}/ota_store.c ${COMMON_ROOT}/ota_flash.c
    ${COMMON_ROOT}/ota_image.c ${COMMON_ROOT}/ota_boot_engine.c
    ${COMMON_ROOT}/vendor/micro-ecc/uECC.c
    ${COMMON_ROOT}/vendor/tinycrypt/src/sha256.c
    ${COMMON_ROOT}/ota_crypto_utils.c
    ${HAL_ROOT}/Src/stm32f4xx_hal.c ${HAL_ROOT}/Src/stm32f4xx_hal_cortex.c
    ${HAL_ROOT}/Src/stm32f4xx_hal_rcc.c ${HAL_ROOT}/Src/stm32f4xx_hal_rcc_ex.c
    ${HAL_ROOT}/Src/stm32f4xx_hal_pwr.c ${HAL_ROOT}/Src/stm32f4xx_hal_pwr_ex.c
    ${HAL_ROOT}/Src/stm32f4xx_hal_flash.c ${HAL_ROOT}/Src/stm32f4xx_hal_flash_ex.c
    ${HAL_ROOT}/Src/stm32f4xx_hal_gpio.c ${HAL_ROOT}/Src/stm32f4xx_hal_uart.c
    ${HAL_ROOT}/Src/stm32f4xx_hal_dma.c
)
target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE
    ${COMMON_ROOT} ${COMMON_ROOT}/vendor/micro-ecc ${COMMON_ROOT}/vendor/tinycrypt/include
    ${STM32_ROOT}/Core/Inc ${HAL_ROOT}/Inc
    ${STM32_ROOT}/Drivers/CMSIS/Include ${STM32_ROOT}/Drivers/CMSIS/Device/ST/STM32F4xx/Include)
target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE USE_HAL_DRIVER STM32F411xE
    USER_VECT_TAB_ADDRESS VECT_TAB_OFFSET=0
    uECC_SUPPORTS_secp160r1=0 uECC_SUPPORTS_secp192r1=0 uECC_SUPPORTS_secp224r1=0
    uECC_SUPPORTS_secp256k1=0 uECC_SUPPORT_COMPRESSED_POINT=0)
if(OTA_PUBLIC_KEY_HEADER)
    target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE OTA_PUBLIC_KEY_HEADER="${OTA_PUBLIC_KEY_HEADER}")
endif()
target_compile_options(${CMAKE_PROJECT_NAME} PRIVATE -Os -mthumb -Wall)
target_link_libraries(${CMAKE_PROJECT_NAME} m)
add_custom_command(TARGET ${CMAKE_PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O ihex $<TARGET_FILE:${CMAKE_PROJECT_NAME}> ${CMAKE_CURRENT_BINARY_DIR}/ParkingBootloader.hex
    COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:${CMAKE_PROJECT_NAME}> ${CMAKE_CURRENT_BINARY_DIR}/ParkingBootloader.bin)
