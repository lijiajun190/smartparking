#include "slot_inputs.h"
#include "app_config.h"
#include <string.h>

static const SlotInputConfig defaults[PARKING_SLOT_COUNT] = {
    { SLOT_SOURCE_LOCAL, SENSOR_IR_1, 0U, 0U, APP_SLOT_INPUT_MAX_AGE_MS },
    { SLOT_SOURCE_LOCAL, SENSOR_IR_2, 0U, 0U, APP_SLOT_INPUT_MAX_AGE_MS },
    { SLOT_SOURCE_NONE, SENSOR_ID_COUNT, 0U, 0U, 0U },
    { SLOT_SOURCE_NONE, SENSOR_ID_COUNT, 0U, 0U, 0U }
};
static SlotInputConfig bindings[PARKING_SLOT_COUNT];
static SlotInput cache[PARKING_SLOT_COUNT];
static uint8_t initialized;
static uint32_t publication;

static uint32_t next_sequence(void)
{
    if (++publication == 0U) ++publication;
    return publication;
}
static uint8_t valid_config(const SlotInputConfig *config)
{
    unsigned i, j;
    for (i = 0U; i < PARKING_SLOT_COUNT; i++) {
        const SlotInputConfig *c = &config[i];
        if (c->source == SLOT_SOURCE_NONE) {
            if (c->local_sensor != SENSOR_ID_COUNT || c->node_id || c->channel || c->max_age_ms) return 0U;
        } else {
            if (!c->max_age_ms || c->max_age_ms >= 0x80000000UL) return 0U;
            if (c->source == SLOT_SOURCE_LOCAL) {
                if ((c->local_sensor != SENSOR_IR_1 && c->local_sensor != SENSOR_IR_2) ||
                    c->node_id || c->channel) return 0U;
            } else if (c->source == SLOT_SOURCE_REMOTE) {
                if (c->local_sensor != SENSOR_ID_COUNT || !c->node_id || c->node_id > 247U || c->channel >= 16U)
                    return 0U;
            } else return 0U;
        }
        for (j = 0U; j < i; j++) {
            if (c->source == SLOT_SOURCE_LOCAL && config[j].source == SLOT_SOURCE_LOCAL &&
                c->local_sensor == config[j].local_sensor) return 0U;
            if (c->source == SLOT_SOURCE_REMOTE && config[j].source == SLOT_SOURCE_REMOTE &&
                c->node_id == config[j].node_id && c->channel == config[j].channel) return 0U;
        }
    }
    return 1U;
}
uint8_t slot_inputs_init(const SlotInputConfig *config)
{
    unsigned i;
    uint32_t mask = __get_PRIMASK();
    if (!config) config = defaults;
    __disable_irq();
    initialized = 0U;
    memset(cache, 0, sizeof(cache));
    publication = 0U;
    if (valid_config(config)) {
        memcpy(bindings, config, sizeof(bindings));
        for (i = 0U; i < PARKING_SLOT_COUNT; i++) {
            cache[i].source = bindings[i].source;
            cache[i].node_id = bindings[i].node_id;
            cache[i].channel = bindings[i].channel;
            cache[i].quality = bindings[i].source == SLOT_SOURCE_NONE ? SLOT_INPUT_NO_FEEDBACK : SLOT_INPUT_UNKNOWN;
        }
        initialized = 1U;
    }
    __set_PRIMASK(mask);
    return initialized;
}
uint8_t slot_inputs_configured(void) { return initialized; }
void slot_inputs_sample_local(uint32_t now)
{
    unsigned i;
    uint32_t sequence, mask = __get_PRIMASK();
    __disable_irq();
    if (initialized) {
        sequence = next_sequence();
        for (i = 0U; i < PARKING_SLOT_COUNT; i++) {
            if (bindings[i].source != SLOT_SOURCE_LOCAL) continue;
            cache[i].occupied = sensor_read(bindings[i].local_sensor) != 0U;
            cache[i].updated_tick = now;
            cache[i].source_sequence = cache[i].sequence = sequence;
            cache[i].quality = SLOT_INPUT_VALID;
        }
    }
    __set_PRIMASK(mask);
}
uint8_t slot_inputs_read(SlotInputsSnapshot *snapshot, uint32_t now)
{
    unsigned i;
    uint32_t mask;
    if (!snapshot) return 0U;
    mask = __get_PRIMASK(); __disable_irq();
    if (!initialized) { __set_PRIMASK(mask); return 0U; }
    memcpy(snapshot->slots, cache, sizeof(cache));
    snapshot->tick = now;
    for (i = 0U; i < PARKING_SLOT_COUNT; i++) {
        if (snapshot->slots[i].quality == SLOT_INPUT_VALID &&
            (int32_t)(now - snapshot->slots[i].updated_tick) > (int32_t)bindings[i].max_age_ms) {
            snapshot->slots[i].quality = SLOT_INPUT_STALE;
            /* A stale sample cannot become valid again on a later tick wrap. */
            cache[i].quality = SLOT_INPUT_STALE;
        }
    }
    __set_PRIMASK(mask);
    return 1U;
}
uint8_t slot_inputs_remote_update(uint8_t node_id, uint32_t source_sequence,
                                  uint16_t occupied, uint16_t valid, uint32_t now)
{
    unsigned i;
    uint8_t matched = 0U;
    uint32_t sequence, mask = __get_PRIMASK();
    if (!node_id || node_id > 247U || !source_sequence) return 0U;
    __disable_irq();
    if (!initialized) goto reject;
    for (i = 0U; i < PARKING_SLOT_COUNT; i++) {
        if (bindings[i].source != SLOT_SOURCE_REMOTE || bindings[i].node_id != node_id) continue;
        matched = 1U;
        if (cache[i].source_sequence && (int32_t)(source_sequence - cache[i].source_sequence) <= 0) goto reject;
    }
    if (!matched) goto reject;
    sequence = next_sequence();
    for (i = 0U; i < PARKING_SLOT_COUNT; i++) {
        SlotInput *input = &cache[i];
        if (bindings[i].source != SLOT_SOURCE_REMOTE || bindings[i].node_id != node_id) continue;
        input->quality = (valid & (1U << bindings[i].channel)) ? SLOT_INPUT_VALID : SLOT_INPUT_UNKNOWN;
        if (input->quality == SLOT_INPUT_VALID) input->occupied = (occupied >> bindings[i].channel) & 1U;
        input->updated_tick = now;
        input->sequence = sequence;
        input->source_sequence = source_sequence;
    }
    __set_PRIMASK(mask);
    return 1U;
reject:
    __set_PRIMASK(mask);
    return 0U;
}
static void invalidate_node(uint8_t node_id, uint8_t restart)
{
    unsigned i;
    uint32_t mask = __get_PRIMASK();
    __disable_irq();
    if (initialized) {
        for (i = 0U; i < PARKING_SLOT_COUNT; i++) {
            if (bindings[i].source != SLOT_SOURCE_REMOTE || bindings[i].node_id != node_id) continue;
            cache[i].quality = restart ? SLOT_INPUT_UNKNOWN : SLOT_INPUT_OFFLINE;
            if (restart) cache[i].source_sequence = 0U;
        }
    }
    __set_PRIMASK(mask);
}
void slot_inputs_remote_offline(uint8_t node_id) { invalidate_node(node_id, 0U); }
void slot_inputs_remote_restart(uint8_t node_id) { invalidate_node(node_id, 1U); }

static uint8_t no_feedback(const SlotInput *input)
{
    return input->source == SLOT_SOURCE_NONE && input->quality == SLOT_INPUT_NO_FEEDBACK;
}
uint8_t slot_inputs_match(const SlotInputsSnapshot *snapshot, uint8_t slot, uint8_t occupied)
{
    const SlotInput *input;
    if (!snapshot || slot >= PARKING_SLOT_COUNT || occupied > 1U) return 0U;
    input = &snapshot->slots[slot];
    return no_feedback(input) || (input->source != SLOT_SOURCE_NONE &&
        input->quality == SLOT_INPUT_VALID && input->occupied == occupied);
}
uint8_t slot_inputs_all_match(const SlotInputsSnapshot *snapshot, uint8_t occupied_mask)
{
    unsigned i;
    if (!snapshot) return 0U;
    for (i = 0U; i < PARKING_SLOT_COUNT; i++)
        if (!slot_inputs_match(snapshot, (uint8_t)i, (occupied_mask >> i) & 1U)) return 0U;
    return 1U;
}
uint8_t slot_inputs_all_ready(const SlotInputsSnapshot *snapshot)
{
    unsigned i;
    if (!snapshot) return 0U;
    for (i = 0U; i < PARKING_SLOT_COUNT; i++)
        if (!slot_inputs_ready(snapshot, (uint8_t)i)) return 0U;
    return 1U;
}
uint8_t slot_inputs_ready(const SlotInputsSnapshot *snapshot, uint8_t slot)
{
    const SlotInput *input;
    if (!snapshot || slot >= PARKING_SLOT_COUNT) return 0U;
    input = &snapshot->slots[slot];
    return no_feedback(input) || (input->source != SLOT_SOURCE_NONE && input->quality == SLOT_INPUT_VALID);
}
uint8_t slot_inputs_after(const SlotInputsSnapshot *snapshot, uint8_t slot,
                          uint32_t sequence, uint32_t tick)
{
    const SlotInput *input;
    if (!snapshot || slot >= PARKING_SLOT_COUNT) return 0U;
    input = &snapshot->slots[slot];
    return no_feedback(input) || (slot_inputs_ready(snapshot, slot) && (int32_t)(input->sequence - sequence) > 0 &&
                                 (int32_t)(input->updated_tick - tick) >= 0);
}
const char *slot_input_quality_name(SlotInputQuality quality)
{
    switch (quality) {
    case SLOT_INPUT_NO_FEEDBACK: return "NO_FEEDBACK";
    case SLOT_INPUT_VALID: return "VALID";
    case SLOT_INPUT_UNKNOWN: return "UNKNOWN";
    case SLOT_INPUT_OFFLINE: return "OFFLINE";
    case SLOT_INPUT_STALE: return "STALE";
    default: return "INVALID";
    }
}
