#ifndef SLOT_INPUTS_H
#define SLOT_INPUTS_H
#include <stdint.h>
#include "parking_config.h"
#include "bsp_sensors.h"

typedef enum { SLOT_SOURCE_NONE, SLOT_SOURCE_LOCAL, SLOT_SOURCE_REMOTE } SlotInputSource;
typedef enum {
    SLOT_INPUT_NO_FEEDBACK, /* Explicitly configured without a sensor. */
    SLOT_INPUT_VALID, SLOT_INPUT_UNKNOWN, SLOT_INPUT_OFFLINE, SLOT_INPUT_STALE
} SlotInputQuality;
typedef struct {
    SlotInputSource source;
    SensorId local_sensor;
    uint8_t node_id, channel;
    uint32_t max_age_ms;
} SlotInputConfig;
typedef struct {
    SlotInputSource source;
    SlotInputQuality quality;
    uint8_t occupied, node_id, channel;
    uint32_t updated_tick, sequence, source_sequence;
} SlotInput;
typedef struct {
    SlotInput slots[PARKING_SLOT_COUNT];
    uint32_t tick;
} SlotInputsSnapshot;

/* Startup only; NULL selects the existing IR1/IR2/NONE/NONE mapping. */
uint8_t slot_inputs_init(const SlotInputConfig *config);
uint8_t slot_inputs_configured(void);
/* ParkingTask samples local inputs; business readers never wait for a bus. */
void slot_inputs_sample_local(uint32_t now);
uint8_t slot_inputs_read(SlotInputsSnapshot *snapshot, uint32_t now);
/* One validated node sample updates all its mapped channels atomically.
 * New source_sequence must be nonzero and newer than the last one.
 * Generic cache interfaces used by fault-injection tests; no external
 * acquisition driver or task is connected in the current firmware. */
uint8_t slot_inputs_remote_update(uint8_t node_id, uint32_t source_sequence,
                                  uint16_t occupied, uint16_t valid, uint32_t now);
void slot_inputs_remote_offline(uint8_t node_id);
/* After a confirmed node restart, invalidate old samples before a fresh read. */
void slot_inputs_remote_restart(uint8_t node_id);

uint8_t slot_inputs_match(const SlotInputsSnapshot *snapshot, uint8_t slot, uint8_t occupied);
uint8_t slot_inputs_all_match(const SlotInputsSnapshot *snapshot, uint8_t occupied_mask);
uint8_t slot_inputs_all_ready(const SlotInputsSnapshot *snapshot);
uint8_t slot_inputs_ready(const SlotInputsSnapshot *snapshot, uint8_t slot);
/* Required feedback must be newly sampled after the transfer checkpoint. */
uint8_t slot_inputs_after(const SlotInputsSnapshot *snapshot, uint8_t slot,
                          uint32_t sequence, uint32_t tick);
const char *slot_input_quality_name(SlotInputQuality quality);
#endif
