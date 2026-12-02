#include "gateway_health_state.h"

void gateway_health_state_init(GatewayHealthState *state, uint32_t now)
{
    unsigned i;
    /* Startup includes signature scanning and SDK initialization. */
    for (i = 0; i < GATEWAY_HEALTH_COUNT; i++) { state->tick[i] = now; state->budget[i] = 30000U; }
}

void gateway_health_state_beat(GatewayHealthState *state, GatewayHealthTask task, uint32_t now)
{
    if ((unsigned)task >= GATEWAY_HEALTH_COUNT) return;
    state->tick[task] = now;
    /* SDK socket calls time out after 3/5 s. Verification and flash operations
     * get a wider budget; total download duration remains independently bounded. */
    state->budget[task] = task == GATEWAY_HEALTH_UART ? 5000U : 20000U;
}

int gateway_health_state_overdue(const GatewayHealthState *state, uint32_t now)
{
    unsigned i;
    for (i = 0; i < GATEWAY_HEALTH_COUNT; i++) {
        int32_t elapsed = (int32_t)(now - state->tick[i]);
        /* A later heartbeat can be copied after the caller sampled its clock. */
        if (elapsed >= 0 && (uint32_t)elapsed >= state->budget[i]) return (int)i;
    }
    return -1;
}
