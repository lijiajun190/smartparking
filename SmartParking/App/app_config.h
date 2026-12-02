#ifndef APP_CONFIG_H
#define APP_CONFIG_H

/* 独立编译保留旧默认值；CMake 的新构建默认使用 ESP32 替换 SIM800L。 */
#ifndef APP_ENABLE_GSM
#define APP_ENABLE_GSM 1
#endif
#ifndef APP_ENABLE_GATEWAY
#define APP_ENABLE_GATEWAY 0
#endif
#ifndef APP_ENABLE_OTA
#define APP_ENABLE_OTA 0
#endif
#ifndef APP_FIRMWARE_VERSION
#define APP_FIRMWARE_VERSION 0x00010800UL
#endif
#if (APP_ENABLE_GSM != 0) && (APP_ENABLE_GSM != 1)
#error "APP_ENABLE_GSM must be 0 or 1"
#endif
#if (APP_ENABLE_GATEWAY != 0) && (APP_ENABLE_GATEWAY != 1)
#error "APP_ENABLE_GATEWAY must be 0 or 1"
#endif
#if APP_ENABLE_GATEWAY && APP_ENABLE_GSM
#error "GSM and Gateway cannot share USART2"
#endif

#define APP_LOG_BUFFER_BYTES 2048U
#define APP_LOG_CHUNK_BYTES 128U
/* 本地采样通常每业务循环更新；时效阈值须结合实际采样和调度耗时验证。 */
#define APP_SLOT_INPUT_MAX_AGE_MS 250U

/* 联调默认值：30分钟500分；0秒0分，不足周期向上取整。
 * 短信号码默认留空，可用串口 PHONE 命令配置本次运行的通知接收号码。 */
#define APP_BILLING_UNIT_SECONDS 1800U
#define APP_BILLING_RATE_CENTS 500U
#define APP_SELECTION_TIMEOUT_MS 30000U
#define APP_SMS_PHONE ""
#define APP_SMS_MAX_ATTEMPTS 3U
#define APP_RTC_USE_LSE 0 /* 无32.768kHz晶振时使用LSI；跨整机掉电须LSE+VBAT */
#define APP_CONSOLE_LINE_BYTES 96U
#define APP_SMS_QUEUE_LENGTH 8U
#endif
