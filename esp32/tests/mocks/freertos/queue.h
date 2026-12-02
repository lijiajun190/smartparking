#include "FreeRTOS.h"
QueueHandle_t xQueueCreate(unsigned capacity, unsigned size);
int xQueueSend(QueueHandle_t queue, const void *data, uint32_t wait);
int xQueueReceive(QueueHandle_t queue, void *data, uint32_t wait);
int xQueueReset(QueueHandle_t queue);
