#include "gateway_commands.h"
#include "gateway_telemetry.h"
#include "gateway_runtime.h"
#include "gateway_diagnostics.h"
#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include <stdlib.h>
#include <string.h>

#ifndef CONFIG_PARKING_ENABLE_COMMANDS
#define CONFIG_PARKING_ENABLE_COMMANDS 0
#endif

static portMUX_TYPE command_lock = portMUX_INITIALIZER_UNLOCKED;
static QueueHandle_t command_queue, ack_queue;
static GwCommandWindow command_window;
static GwCommandLedger command_ledger;
/* Fragment assembly is owned by the MQTT callback task. */
static GwCommandBuffer command_buffer;
static uint32_t requested_session;
/* Execution state is owned by GatewayUart, never reset by the MQTT callback. */
static GwCommand pending;
static uint32_t last_command_tx;
static unsigned attempts;
static bool active;

static void queue_ack(const GwCommandAck *ack)
{
    if (xQueueSend(ack_queue, ack, 0) != pdTRUE) {
        gateway_diagnostics_increment(GD_COMMAND_ACK_DROPS, 1);
        ESP_LOGW("parking_gateway", "Command ACK queue full");
    }
}

void gateway_commands_init(void)
{
    command_queue = xQueueCreate(1, sizeof(GwCommand));
    ack_queue = xQueueCreate(8, sizeof(GwCommandAck));
    if (!command_queue || !ack_queue) abort();
    requested_session = gateway_random();
    if (!requested_session) requested_session = 1;
}

uint32_t gateway_commands_session(void)
{
    uint32_t session;
    portENTER_CRITICAL(&command_lock); session = requested_session; portEXIT_CRITICAL(&command_lock);
    return session;
}

void gateway_commands_connected(void)
{
    uint32_t session = gateway_random();
    portENTER_CRITICAL(&command_lock);
    if (!session || session == requested_session)
        session = requested_session == UINT32_MAX ? 1 : requested_session + 1;
    requested_session = session;
    memset(&command_window, 0, sizeof(command_window));
    memset(&command_ledger, 0, sizeof(command_ledger));
    portEXIT_CRITICAL(&command_lock);
    command_buffer.active = 0;
    xQueueReset(command_queue); xQueueReset(ack_queue);
}

void gateway_commands_invalidate(void)
{
    portENTER_CRITICAL(&command_lock); command_window.valid = 0; portEXIT_CRITICAL(&command_lock);
}

void gateway_commands_disconnected(void)
{
    gateway_commands_invalidate();
    command_buffer.active = 0;
}

void gateway_commands_complete(const GwCommand *command, uint8_t result, uint8_t state)
{
    GwCommandAck ack = {0};
    bool found = false;
    portENTER_CRITICAL(&command_lock);
    if (command_ledger.have && command_ledger.command.session == command->session &&
        command_ledger.command.id == command->id) {
        gw_command_finish(&command_ledger, result, state);
        ack = command_ledger.ack; found = true;
    }
    portEXIT_CRITICAL(&command_lock);
    if (found) queue_ack(&ack);
}

void gateway_commands_receive(const MqttMessage *event)
{
    GwCommand command;
    GwCommandAck ack = {0};
    int assembled;
    bool admitted = false;
    const char *topic = gateway_telemetry_topic(GATEWAY_TOPIC_COMMAND);
    if (!event->current_data_offset) {
        command_buffer.active = 0;
        if (event->topic_len != strlen(topic) || memcmp(event->topic, topic, event->topic_len)) return;
    } else if (!command_buffer.active) return;
    if (event->retain) {
        ack.result = GW_CMD_RETAINED; command_buffer.active = 0; queue_ack(&ack); return;
    }
    assembled = gw_command_fragment(&command_buffer, event->data, event->data_len,
                                   event->total_data_len, event->current_data_offset);
    if (!assembled) return;
    if (assembled < 0 || !gw_command_parse(&command, command_buffer.text, command_buffer.used)) {
        ack.result = GW_CMD_MALFORMED; queue_ack(&ack); return;
    }
    ack.id = command.id; ack.session = command.session; ack.action = command.action;
    portENTER_CRITICAL(&command_lock);
    if (!CONFIG_PARKING_ENABLE_COMMANDS) ack.result = GW_CMD_DISABLED;
    else if (command.session != requested_session) ack.result = GW_CMD_SESSION;
    else if (command_window.recovery && command.action != GW_ACTION_OTA_PREPARE) ack.result = GW_CMD_STATE;
    else if (command_ledger.have && command.id <= command_ledger.command.id)
        (void)gw_command_begin(&command_ledger, &command, &ack);
    else {
        ack.result = gw_command_validate(&command_window, &command, gateway_millis());
        if (ack.result == GW_CMD_OK)
            admitted = gw_command_begin(&command_ledger, &command, &ack);
    }
    portEXIT_CRITICAL(&command_lock);
    queue_ack(&ack);
    if (admitted && xQueueSend(command_queue, &command, 0) != pdTRUE)
        gateway_commands_complete(&command, GW_CMD_BUSY, 0);
}

bool gateway_commands_window(const GwMonitor *monitor, const OtaGatewayView *ota,
                             bool connected, uint32_t now, GwCommandWindow *copy)
{
    bool recovery = ota->boot_active && ota_gateway_enabled();
    uint32_t boot = recovery ? ota->boot_session : monitor->status.boot_id;
    uint32_t challenge = gateway_random();
    bool changed = false;
    portENTER_CRITICAL(&command_lock);
    if (!CONFIG_PARKING_ENABLE_COMMANDS || !connected ||
        (!recovery && (!gw_monitor_fresh(monitor, now) || monitor->session != requested_session))) {
        changed = command_window.valid != 0; command_window.valid = 0;
    } else if (!command_window.valid || command_window.boot_id != boot || command_window.recovery != recovery ||
               (uint32_t)(now - command_window.issued_tick) >= GW_COMMAND_WINDOW_MS) {
        command_window.session = requested_session;
        command_window.challenge = challenge && challenge != command_window.challenge ? challenge :
            (command_window.challenge == UINT32_MAX ? 1 : command_window.challenge + 1);
        command_window.boot_id = boot; command_window.issued_tick = now; command_window.valid = 1;
        command_window.recovery = recovery;
        changed = true;
    }
    *copy = command_window;
    portEXIT_CRITICAL(&command_lock);
    return changed;
}

bool gateway_commands_ack(GwCommandAck *ack)
{
    return xQueueReceive(ack_queue, ack, 0) == pdTRUE;
}

void gateway_commands_reset_pending(void) { active = false; }

void gateway_commands_poll(const GwMonitor *monitor, const OtaGatewayView *ota, uint32_t now)
{
    if (!active && xQueueReceive(command_queue, &pending, 0) == pdTRUE) { active = true; attempts = 0; }
    if (active) {
        GwCommandWindow window;
        portENTER_CRITICAL(&command_lock); window = command_window; portEXIT_CRITICAL(&command_lock);
        uint8_t result = gw_command_validate(&window, &pending, now);
        if (result != GW_CMD_OK) {
            gateway_commands_complete(&pending, attempts ? GW_CMD_TIMEOUT : result, monitor->status.state);
            active = false;
        }
    }
    if (active && !mqtt_transport_online()) {
        gateway_commands_complete(&pending, attempts ? GW_CMD_TIMEOUT : GW_CMD_OFFLINE, monitor->status.state);
        active = false;
    }
    if (active && pending.action == GW_ACTION_OTA_PREPARE) {
        bool app_ready = gw_monitor_fresh(monitor, now) && pending.boot_id == monitor->status.boot_id &&
            (monitor->status.flags & GW_FLAG_MAINTENANCE) && !(monitor->status.flags & GW_FLAG_UPGRADING);
        bool recovery = ota->boot_active && pending.boot_id == ota->boot_session;
        uint8_t result = app_ready || recovery ? ota_gateway_prepare(&pending) : GW_CMD_STATE;
        if (result != GW_CMD_PENDING) gateway_commands_complete(&pending, result, monitor->status.state);
        active = false;
    }
    if (active && pending.action == GW_ACTION_OTA_INSTALL) {
        uint8_t result = ota_gateway_install_ready(monitor->status.firmware);
        if (result != GW_CMD_OK) {
            gateway_commands_complete(&pending, attempts ? GW_CMD_TIMEOUT : result, monitor->status.state);
            active = false;
        }
    }
    if (active && attempts >= 3 && (uint32_t)(now - last_command_tx) > GW_REPLY_TIMEOUT_MS) {
        gateway_commands_complete(&pending, GW_CMD_TIMEOUT, monitor->status.state); active = false;
    }
}

bool gateway_commands_status(const GwMonitor *monitor, uint32_t now, GwFrame *request)
{
    if (!active) return false;
    GwCommandWindow window;
    portENTER_CRITICAL(&command_lock); window = command_window; portEXIT_CRITICAL(&command_lock);
    uint8_t result = gw_command_validate(&window, &pending, now);
    if (!gw_monitor_fresh(monitor, now) || pending.boot_id != monitor->status.boot_id)
        result = GW_CMD_OFFLINE;
    if (!mqtt_transport_online() || pending.session != monitor->session)
        result = GW_CMD_SESSION;
    if (result != GW_CMD_OK) {
        gateway_commands_complete(&pending, attempts ? GW_CMD_TIMEOUT : result, monitor->status.state);
        active = false;
    } else if (attempts < 3) {
        pending.remaining_ms = gw_command_budget(&window, &pending, now);
        request->type = GW_MSG_COMMAND; request->length = GW_COMMAND_BYTES;
        request->session = monitor->session; request->sequence = monitor->request;
        gw_command_encode(&pending, request->payload);
        attempts++; last_command_tx = now;
        return true;
    }
    return false;
}

bool gateway_commands_reply(const GwMonitor *monitor, const GwFrame *frame, uint32_t now)
{
    GwCommandAck ack;
    if (!active || frame->type != GW_MSG_COMMAND_ACK || frame->session != monitor->session ||
        frame->sequence != monitor->request || (uint32_t)(now - monitor->sent_tick) > GW_REPLY_TIMEOUT_MS ||
        !gw_ack_decode(&ack, frame->payload, frame->length) || ack.id != pending.id ||
        ack.session != pending.session || ack.action != pending.action) return false;
    if (ack.result != GW_CMD_PENDING) {
        gateway_commands_complete(&pending, ack.result, ack.state); active = false;
    }
    return true;
}
