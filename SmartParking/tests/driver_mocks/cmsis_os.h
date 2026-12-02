#include <stdint.h>
enum { osKernelInactive, osKernelRunning };
enum { osOK, osError };
typedef void *osMessageQueueId_t;
int osMessageQueueGet(osMessageQueueId_t, void *, void *, uint32_t);
int osKernelGetState(void);
uint32_t osKernelGetTickFreq(void);
int osDelay(uint32_t);
