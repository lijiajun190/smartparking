#include "FreeRTOS.h"
void vTaskDelay(uint32_t ticks);
int xTaskCreate(void (*entry)(void *), const char *name, unsigned stack, void *arg, unsigned priority, void *handle);
unsigned uxTaskGetStackHighWaterMark(void *task);
