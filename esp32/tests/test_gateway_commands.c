#include "gateway_commands.h"
#include "gateway_telemetry.h"
#include "gateway_runtime.h"
#include "sdkconfig.h"
#include "freertos/queue.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
typedef struct { unsigned size, capacity, head, count; uint8_t data[8][sizeof(GwCommand)]; } TestQueue;
static TestQueue queues[2];
static unsigned queue_count, groups, prepares;
static uint32_t now = 100, random_value;
static bool online = true;
static const char topic[] = "garage/test/command";

uint32_t gateway_millis(void) { return now; }
uint32_t gateway_random(void) { return random_value; }
bool mqtt_transport_online(void) { return online; }
const char *gateway_telemetry_topic(GatewayTopic value) { CHECK(value == GATEWAY_TOPIC_COMMAND); return topic; }
int ota_gateway_enabled(void) { return 1; }
uint8_t ota_gateway_prepare(const GwCommand *command) { CHECK(command->action == GW_ACTION_OTA_PREPARE); prepares++; return GW_CMD_PENDING; }
uint8_t ota_gateway_install_ready(uint32_t version) { (void)version; return GW_CMD_OK; }

QueueHandle_t xQueueCreate(unsigned capacity, unsigned size)
{
    CHECK(queue_count < 2 && capacity <= 8 && size <= sizeof(GwCommand));
    TestQueue *queue = &queues[queue_count++]; queue->capacity = capacity; queue->size = size; return queue;
}
int xQueueSend(QueueHandle_t handle, const void *data, uint32_t wait)
{
    TestQueue *queue = handle; (void)wait;
    if (queue->count == queue->capacity) return 0;
    memcpy(queue->data[(queue->head + queue->count) % queue->capacity], data, queue->size);
    queue->count++; return 1;
}
int xQueueReceive(QueueHandle_t handle, void *data, uint32_t wait)
{
    TestQueue *queue = handle; (void)wait;
    if (!queue->count) return 0;
    memcpy(data, queue->data[queue->head], queue->size);
    queue->head = (queue->head + 1) % queue->capacity; queue->count--; return 1;
}
int xQueueReset(QueueHandle_t handle) { TestQueue *q = handle; q->head = q->count = 0; return 1; }
static void pass(const char *name) { groups++; printf("PASS %s\n", name); }
static void expect_ack(uint8_t result)
{
    GwCommandAck ack; CHECK(gateway_commands_ack(&ack) && ack.result == result); CHECK(!gateway_commands_ack(&ack));
}
static void session(GwMonitor *monitor, OtaGatewayView *ota, GwCommandWindow *window)
{
    random_value++; now += 10; online = true;
    gateway_commands_connected(); gateway_commands_reset_pending();
    gw_monitor_init(monitor, gateway_commands_session());
    monitor->have_status = monitor->replied = 1; monitor->received_tick = monitor->sent_tick = now;
    monitor->request = 1; monitor->status.boot_id = 42; monitor->status.flags = GW_FLAG_READY | GW_FLAG_MAINTENANCE;
    memset(ota, 0, sizeof(*ota)); (void)gateway_commands_window(monitor, ota, true, now, window);
}
static void send_command(uint32_t id, const GwCommandWindow *window, const char *action, int retain, int split)
{
    char json[256];
    int n = snprintf(json, sizeof(json),
        "{\"id\":%lu,\"session\":%lu,\"challenge\":%lu,\"main_boot_id\":%lu,\"ttl_ms\":5000,\"action\":\"%s\"}",
        (unsigned long)id, (unsigned long)window->session, (unsigned long)window->challenge,
        (unsigned long)window->boot_id, action);
    CHECK(n > 0 && (size_t)n < sizeof(json));
    MqttMessage message = {topic, sizeof(topic) - 1, json, (size_t)n, (size_t)n, 0, retain != 0};
    if (split) {
        message.data_len = 13; gateway_commands_receive(&message);
        GwCommandAck ack; CHECK(!gateway_commands_ack(&ack));
        message.topic = NULL; message.topic_len = 0; message.data = json + 13;
        message.data_len = (size_t)n - 13; message.current_data_offset = 13;
    }
    gateway_commands_receive(&message);
}

int main(void)
{
    unsigned i;
    GwMonitor monitor; OtaGatewayView ota; GwCommandWindow window;
    GwFrame frame = {0}, reply = {0}; GwCommand decoded; GwCommandAck ack = {0};
    gateway_commands_init(); CHECK(gateway_commands_session() == 1); session(&monitor, &ota, &window);
#if !CONFIG_PARKING_ENABLE_COMMANDS
    CHECK(!window.valid);
    window.session = monitor.session; window.challenge = 123; window.boot_id = monitor.status.boot_id;
    send_command(1, &window, "maintenance_enter", 0, 0); expect_ack(GW_CMD_DISABLED);
    gateway_commands_poll(&monitor, &ota, now); CHECK(!gateway_commands_status(&monitor, now, &frame));
    pass("disabled maintenance never queues a UART command");
#else
    CHECK(window.valid && window.session == monitor.session);
    random_value = gateway_commands_session(); gateway_commands_connected();
    CHECK(gateway_commands_session() && gateway_commands_session() != random_value);
    random_value = 0; gateway_commands_connected(); CHECK(gateway_commands_session());
    pass("zero and repeated random values still create a new nonzero session");

    session(&monitor, &ota, &window);
    send_command(1, &window, "maintenance_enter", 1, 0); expect_ack(GW_CMD_RETAINED);
    send_command(1, &window, "maintenance_enter", 0, 1); expect_ack(GW_CMD_PENDING);
    gateway_commands_poll(&monitor, &ota, now); CHECK(gateway_commands_status(&monitor, now, &frame));
    CHECK(gw_command_decode(&decoded, frame.payload, frame.length) && decoded.id == 1);
    pass("retained messages are rejected and split MQTT data admits exactly one command");

    ack.id = decoded.id; ack.session = decoded.session; ack.action = decoded.action; ack.result = GW_CMD_OK; ack.state = 9;
    reply.type = GW_MSG_COMMAND_ACK; reply.session = monitor.session; reply.sequence = monitor.request + 1;
    reply.length = GW_ACK_BYTES; gw_ack_encode(&ack, reply.payload); CHECK(!gateway_commands_reply(&monitor, &reply, now));
    reply.sequence = monitor.request; ack.id++; gw_ack_encode(&ack, reply.payload); CHECK(!gateway_commands_reply(&monitor, &reply, now));
    ack.id--; gw_ack_encode(&ack, reply.payload); CHECK(gateway_commands_reply(&monitor, &reply, now)); expect_ack(GW_CMD_OK);
    send_command(1, &window, "maintenance_enter", 0, 0); expect_ack(GW_CMD_OK);
    gateway_commands_poll(&monitor, &ota, now); CHECK(!gateway_commands_status(&monitor, now, &frame));
    pass("only a correlated ACK completes a command and completed duplicates never execute again");

    session(&monitor, &ota, &window);
    send_command(1, &window, "maintenance_enter", 0, 0); expect_ack(GW_CMD_PENDING); gateway_commands_poll(&monitor, &ota, now);
    for (i = 0; i < 3; i++) {
        now += 100; monitor.received_tick = monitor.sent_tick = now; monitor.request++;
        CHECK(gateway_commands_status(&monitor, now, &frame));
        CHECK(gw_command_decode(&decoded, frame.payload, frame.length) && decoded.remaining_ms < 5000);
    }
    CHECK(!gateway_commands_status(&monitor, now, &frame));
    now += GW_REPLY_TIMEOUT_MS + 1; gateway_commands_poll(&monitor, &ota, now); expect_ack(GW_CMD_TIMEOUT);
    pass("UART retries stop at three attempts while the remaining challenge budget decreases");

    session(&monitor, &ota, &window);
    send_command(1, &window, "maintenance_enter", 0, 0); expect_ack(GW_CMD_PENDING);
    gateway_commands_invalidate(); gateway_commands_poll(&monitor, &ota, now); expect_ack(GW_CMD_OFFLINE);
    CHECK(!gateway_commands_status(&monitor, now, &frame));
    session(&monitor, &ota, &window);
    send_command(1, &window, "maintenance_enter", 0, 0); expect_ack(GW_CMD_PENDING);
    gateway_commands_poll(&monitor, &ota, now); CHECK(gateway_commands_status(&monitor, now, &frame));
    gateway_commands_disconnected(); online = false; gateway_commands_poll(&monitor, &ota, now); expect_ack(GW_CMD_TIMEOUT);
    pass("disconnect cancels unsent work and preserves an uncertain result after transmission");

    session(&monitor, &ota, &window);
    send_command(1, &window, "maintenance_enter", 0, 0); expect_ack(GW_CMD_PENDING);
    gateway_commands_poll(&monitor, &ota, now); CHECK(gateway_commands_status(&monitor, now, &frame));
    CHECK(gw_command_decode(&decoded, frame.payload, frame.length));
    gateway_commands_connected(); gateway_commands_reset_pending();
    gateway_commands_complete(&decoded, GW_CMD_OK, 9); CHECK(!gateway_commands_ack(&ack));
    send_command(1, &window, "maintenance_enter", 0, 0); expect_ack(GW_CMD_SESSION);
    gateway_commands_poll(&monitor, &ota, now); CHECK(!gateway_commands_status(&monitor, now, &frame));
    pass("reconnect clears old queued work, rejects the old session and ignores late completion");

    session(&monitor, &ota, &window); now += GW_STATUS_MAX_AGE_MS + 1;
    CHECK(gateway_commands_window(&monitor, &ota, true, now, &window) && !window.valid);
    send_command(1, &window, "maintenance_enter", 0, 0); expect_ack(GW_CMD_OFFLINE);
    pass("expired controller snapshots close the command window before admission");

    session(&monitor, &ota, &window); monitor.have_status = 0; ota.boot_active = 1; ota.boot_session = 99;
    CHECK(gateway_commands_window(&monitor, &ota, true, now, &window) && window.valid && window.recovery);
    send_command(1, &window, "maintenance_enter", 0, 0); expect_ack(GW_CMD_STATE);
    send_command(1, &window, "ota_prepare", 0, 0); expect_ack(GW_CMD_PENDING); gateway_commands_poll(&monitor, &ota, now);
    CHECK(prepares == 1 && !gateway_commands_status(&monitor, now, &frame));
    pass("boot recovery accepts prepare only and routes it to the asynchronous OTA service");
#endif
    printf("%u ESP32 command service groups passed\n", groups); return 0;
}
