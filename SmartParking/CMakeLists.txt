cmake_minimum_required(VERSION 3.22)

#
# This file is generated only once,
# and is not re-generated if converter is called multiple times.
#
# User is free to modify the file as much as necessary
#

# Setup compiler settings
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)

# Define the build type
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE "Debug")
endif()

# Set the project name
set(CMAKE_PROJECT_NAME SmartParking)

# Enable compile command to ease indexing with e.g. clangd
set(CMAKE_EXPORT_COMPILE_COMMANDS TRUE)

# Core project settings
project(${CMAKE_PROJECT_NAME})
message("Build type: " ${CMAKE_BUILD_TYPE})

# Enable CMake support for ASM and C languages
enable_language(C ASM)

# Create an executable object type
add_executable(${CMAKE_PROJECT_NAME})

# Add STM32CubeMX generated sources
add_subdirectory(cmake/stm32cubemx)

# RTC/IWDG 由 BSP 手动初始化；保持 HAL 开关，避免 CubeMX 重新生成时禁用。
# 使用公共接口让应用与 STM32 HAL 驱动源文件看到相同定义。
target_compile_definitions(stm32cubemx INTERFACE
    HAL_RTC_MODULE_ENABLED
    HAL_IWDG_MODULE_ENABLED
    USER_VECT_TAB_ADDRESS
    VECT_TAB_OFFSET=0x10000
)

# ============================================================
# 用户自定义源文件
# ============================================================

# 收集应用层源文件
file(GLOB_RECURSE APP_SOURCES
    CONFIGURE_DEPENDS
    "App/*.c"
)

# 收集BSP层源文件
file(GLOB_RECURSE BSP_SOURCES
    CONFIGURE_DEPENDS
    "BSP/*.c"
)

# 添加用户源文件到项目
target_sources(${CMAKE_PROJECT_NAME} PRIVATE
    ${APP_SOURCES}
    ${BSP_SOURCES}
    Services/gateway_link.c
    Services/ui_service.c
    Services/rfid_service.c
    ../common/gateway_protocol.c
    ../common/gateway_command.c
    ../common/ota_crc.c
    ../common/ota_store.c
    ../common/ota_flash.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_iwdg.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_rtc.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_rtc_ex.c
)

# ============================================================
# 用户自定义头文件包含路径
# ============================================================

# 添加用户头文件路径
target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE
    App                  # 应用层头文件
    BSP                  # 板级支持包头文件
    Services
    ../common
)

# ============================================================
# 链接配置
# ============================================================

# Link directories setup
target_link_directories(${CMAKE_PROJECT_NAME} PRIVATE
    # Add user defined library search paths
)

# Add project symbols (macros)
option(APP_ENABLE_GSM "Enable SIM800L task and USART2 callback routing" OFF)
option(APP_ENABLE_GATEWAY "Enable ESP32 read-only gateway on USART2" ON)
option(APP_ENABLE_OTA "Enable bootloader metadata and safe OTA startup" ON)
option(APP_RC522_DEBUG "Enable verbose RC522 register and request logs" OFF)
set(APP_FIRMWARE_VERSION "0x00010800" CACHE STRING "Monotonic signed firmware version")
if(APP_ENABLE_GSM AND APP_ENABLE_GATEWAY)
    message(FATAL_ERROR "SIM800L and ESP32 cannot share USART2; disable one")
endif()
target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE
    APP_ENABLE_GSM=$<BOOL:${APP_ENABLE_GSM}>
    APP_ENABLE_GATEWAY=$<BOOL:${APP_ENABLE_GATEWAY}>
    APP_ENABLE_OTA=$<BOOL:${APP_ENABLE_OTA}>
    RC522_DEBUG=$<BOOL:${APP_RC522_DEBUG}>
    APP_FIRMWARE_VERSION=${APP_FIRMWARE_VERSION}
    # Add user defined symbols
)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/firmware_version.txt" "${APP_FIRMWARE_VERSION}\n")

# Remove wrong libob.a library dependency when using cpp files
list(REMOVE_ITEM CMAKE_C_IMPLICIT_LINK_LIBRARIES ob)

# Add linked libraries
target_link_libraries(${CMAKE_PROJECT_NAME}
    stm32cubemx
    # Add user defined libraries
)

# 生成可直接下载的镜像；链接脚本将停车日志扇区排除在固件之外。
add_custom_command(TARGET ${CMAKE_PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O ihex $<TARGET_FILE:${CMAKE_PROJECT_NAME}>
        ${CMAKE_CURRENT_BINARY_DIR}/${CMAKE_PROJECT_NAME}.hex
    COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:${CMAKE_PROJECT_NAME}>
        ${CMAKE_CURRENT_BINARY_DIR}/${CMAKE_PROJECT_NAME}.bin
    COMMAND ${CMAKE_COMMAND}
        "-DIMAGE=${CMAKE_CURRENT_BINARY_DIR}/${CMAKE_PROJECT_NAME}.bin"
        "-DVERSION=${APP_FIRMWARE_VERSION}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/../tools/write_build_identity.cmake"
    VERBATIM
)
