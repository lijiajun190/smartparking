#include "FreeRTOS.h"
QueueHandle_t xQueueCreate(unsigned, unsigned);
int xQueueReceive(QueueHandle_t, void *, uint32_t);
int xQueueSend(QueueHandle_t, const void *, uint32_t);
