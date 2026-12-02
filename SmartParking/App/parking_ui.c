#include "parking_ui.h"
#include "bsp_sensors.h"
#include <stdio.h>
#include <string.h>

static void text(char line[17], unsigned column, const char *value)
{
    while (*value && column < 16U) line[column++] = *value++;
}

uint8_t parking_ui_format(char lines[4][17], uint32_t sensors, AppEventType event, const ParkingStatus *s)
{
    unsigned i;
    char title[17];
    const char *state = "?", *notice = "OK";
    if (!lines || !s) return 0U;
    for (i = 0; i < 4U; i++) { memset(lines[i], ' ', 16U); lines[i][16] = '\0'; }
    if (s->state == PARK_WAIT_PAYMENT) {
        if (s->quote_uncertain) snprintf(title, sizeof(title), "Fee: CHECK TIME");
        else snprintf(title, sizeof(title), "Fee:%lu.%02lu", (unsigned long)(s->quote_cents / 100U), (unsigned long)(s->quote_cents % 100U));
    } else snprintf(title, sizeof(title), "Parking SMS:%u", s->sms_status);
    text(lines[0], 0, title);
    text(lines[1], 0, "L11:"); text(lines[1], 6, "L12:");
    text(lines[2], 0, "L21:"); text(lines[2], 6, "L22:");
    for (i = 0; i < 4U; i++)
        lines[1U + i / 2U][i % 2U ? 10U : 4U] = !slot_inputs_ready(&s->inputs, (uint8_t)i) ? '?' : s->slots[i].occupied ? 'O' : '-';
    if (sensors & SENSOR_FLAG(SENSOR_EMERGENCY)) { text(lines[3], 0, "ESTOP!"); return 1U; }
    switch (s->state) {
        case PARK_IDLE: state = "IDLE"; break;
        case PARK_SELECT_ACTION: state = "WAIT"; break;
        case PARK_MOVING_IN: state = "IN"; lines[3][3] = (char)('0' + s->selected_slot % 10U); break;
        case PARK_MOVING_HOME: state = "HOMING"; break;
        case PARK_WAIT_PAYMENT: state = "PAY"; lines[3][4] = (char)('0' + s->selected_slot % 10U); break;
        case PARK_MOVING_OUT: state = "OUT"; lines[3][4] = (char)('0' + s->selected_slot % 10U); break;
        case PARK_FAULT: state = s->storage_fault ? "DATA!" : s->reconcile_required ? "CHECK!" : "FAULT!"; break;
        case PARK_FULL: state = "FULL"; break;
        case PARK_MAINTENANCE: state = "MAINT"; break;
        default: break;
    }
    text(lines[3], 0, state);
    switch (event) {
        case APP_EVENT_KEY_PRESS: notice = "KEY"; break;
        case APP_EVENT_KEY_LONG_PRESS: notice = "LONG"; break;
        case APP_EVENT_SENSOR_CHANGED: notice = "SENS"; break;
        case APP_EVENT_CARD_DETECTED: notice = "CARD"; break;
        default: break;
    }
    text(lines[3], 9, notice);
    return 1U;
}
