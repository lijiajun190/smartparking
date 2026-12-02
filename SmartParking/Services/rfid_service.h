#ifndef RFID_SERVICE_H
#define RFID_SERVICE_H
#include <stdint.h>
typedef void (*RfidCardCallback)(const uint8_t *uid);
typedef struct { RfidCardCallback post_card; } RfidServiceConfig;
typedef struct {
    uint32_t initializations, init_failures, read_errors, collisions, cards;
    uint8_t ready, last_status;
} RfidDiagnostics;
/* Init/poll belong exclusively to RfidTask; poll returns the next delay in ms. */
void rfid_service_init(void);
uint32_t rfid_service_poll(uint32_t now, RfidCardCallback post_card);
void rfid_service_diagnostics(RfidDiagnostics *copy);
void rfid_service_task(void *argument);
#endif
