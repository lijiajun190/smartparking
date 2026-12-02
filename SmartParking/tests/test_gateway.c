#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gateway_monitor.h"
#include "gateway_json.h"
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
static unsigned groups;
static void pass(const char *s) { printf("PASS %s\n", s); groups++; }
static unsigned feed(GwParser *p, const uint8_t *bytes, size_t length, uint32_t now, GwFrame *f)
{
    unsigned frames = 0;
    size_t i;
    for (i = 0; i < length; i++) frames += gw_parser_push(p, bytes[i], now, f);
    return frames;
}
int main(void)
{
    GwParser parser = {0};
    GwFrame f = {0}, decoded, poll, reply;
    GwStatus status = {0}, output;
    GwMonitor monitor;
    GwEvent event = {0}, result;
    uint8_t bytes[GW_MAX_FRAME], corrupt[GW_MAX_FRAME];
    char json[1536], tiny[8];
    size_t size;
    unsigned i;
    CHECK(gw_crc16((const uint8_t *)"123456789", 9) == 0x29B1);
    f.type = GW_MSG_POLL; f.session = 0x12345678; f.sequence = 0x11223344;
    size = gw_frame_encode(&f, bytes, sizeof(bytes));
    CHECK(size == 16 && bytes[6] == 0x44 && bytes[10] == 0x78);
    CHECK(!gw_frame_encode(&f, bytes, 15));
    CHECK(feed(&parser, bytes, 3, 1, &decoded) == 0);
    CHECK(feed(&parser, bytes + 3, size - 3, 2, &decoded) == 1);
    CHECK(decoded.session == f.session && decoded.sequence == f.sequence && !decoded.length);
    pass("CRC16 standard vector, little endian and split frame");
    CHECK(feed(&parser, bytes, size, 3, &decoded) == 1);
    CHECK(feed(&parser, bytes, size, 3, &decoded) == 1);
    for (i = 0; i < 600; i++) CHECK(!gw_parser_push(&parser, 0xA5, 3, &decoded));
    CHECK(feed(&parser, bytes, size, 3, &decoded) == 1);
    pass("concatenated frames and overlapping sync recover within bounded memory");
    memcpy(corrupt, bytes, size); corrupt[8] ^= 4;
    CHECK(!feed(&parser, corrupt, size, 4, &decoded));
    CHECK(feed(&parser, bytes, size, 4, &decoded) == 1);
    memcpy(corrupt, bytes, size); corrupt[4] = 0xFF; corrupt[5] = 0xFF;
    CHECK(!feed(&parser, corrupt, size, 4, &decoded));
    CHECK(feed(&parser, bytes, size, 4, &decoded) == 1);
    memcpy(corrupt, bytes, size); corrupt[2] = GW_VERSION + 1;
    CHECK(!feed(&parser, corrupt, size, 4, &decoded));
    CHECK(feed(&parser, bytes, size, 4, &decoded) == 1);
    pass("CRC, oversized length and unsupported version never yield valid frames");
    CHECK(!feed(&parser, bytes, 7, 0xFFFFFFF0, &decoded));
    CHECK(feed(&parser, bytes, size, 200, &decoded) == 1);
    CHECK(parser.errors >= 4);
    f.length = GW_MAX_PAYLOAD;
    memset(f.payload, 0xA5, f.length);
    size = gw_frame_encode(&f, bytes, sizeof(bytes));
    CHECK(size == GW_MAX_FRAME && feed(&parser, bytes, size, 200, &decoded) == 1);
    f.length++; CHECK(!gw_frame_encode(&f, bytes, sizeof(bytes)));
    pass("truncated frame timeout over tick wrap and maximum payload boundary");

    status.boot_id = 123; status.firmware = GW_FIRMWARE_VERSION; status.sequence = 42;
    status.tick = 9; status.age_ms = 10; status.selected_slot = 0xFF;
    status.flags = GW_FLAG_READY; status.position[0] = -123; status.homed_mask = 3;
    status.slots[0].quality = GW_QUALITY_VALID;
    status.slots[1].quality = GW_QUALITY_UNKNOWN;
    status.slots[2].quality = GW_QUALITY_NO_FEEDBACK;
    status.slots[3].quality = GW_QUALITY_OFFLINE;
    gw_status_encode(&status, f.payload);
    CHECK(gw_status_decode(&output, f.payload, GW_STATUS_BYTES));
    CHECK(output.position[0] == -123 && output.sequence == 42);
    CHECK(!gw_status_decode(&output, f.payload, GW_STATUS_BYTES - 1));
    f.payload[58] = 99; CHECK(!gw_status_decode(&output, f.payload, GW_STATUS_BYTES));
    pass("status codec validates exact length, enums and signed positions");

    gw_monitor_init(&monitor, 456); gw_monitor_poll(&monitor, 100, &poll);
    reply = poll; reply.type = GW_MSG_STATUS; reply.length = GW_STATUS_BYTES;
    gw_status_encode(&status, reply.payload);
    reply.session--; CHECK(!gw_monitor_status(&monitor, &reply, 101)); reply.session++;
    reply.sequence++; CHECK(!gw_monitor_status(&monitor, &reply, 101)); reply.sequence--;
    CHECK(!gw_monitor_status(&monitor, &reply, 601));
    CHECK(gw_monitor_status(&monitor, &reply, 120));
    CHECK(gw_monitor_age(&monitor, 130) == 40);
    CHECK(!gw_monitor_status(&monitor, &reply, 140));
    CHECK(gw_monitor_age(&monitor, 150) == 60);
    pass("old session, wrong request, late and duplicate replies cannot refresh the snapshot");
    CHECK(gw_monitor_fresh(&monitor, 130));
    CHECK(!gw_monitor_fresh(&monitor, 1700) && gw_monitor_online(&monitor, 1700));
    CHECK(!gw_monitor_online(&monitor, 3121));
    gw_monitor_poll(&monitor, 3200, &poll);
    CHECK(!gw_monitor_status(&monitor, &reply, 3201));
    reply.sequence = poll.sequence; CHECK(gw_monitor_status(&monitor, &reply, 3210));
    CHECK(gw_monitor_fresh(&monitor, 3210));
    pass("state expiry differs from UART timeout; recovery requires a current full response");

    CHECK(gw_json_status(json, sizeof(json), &monitor, 3210));
    CHECK(strstr(json, "\"state_valid\":true") && strstr(json, "\"gateway_session\":456"));
    CHECK(!gw_json_status(tiny, sizeof(tiny), &monitor, 3210) && !tiny[0]);
    CHECK(gw_json_slots(json, sizeof(json), &monitor, 3210));
    CHECK(strstr(json, "\"quality\":\"UNKNOWN\",\"observed_occupied\":null"));
    CHECK(strstr(json, "\"quality\":\"NO_FEEDBACK\",\"observed_occupied\":null"));
    CHECK(gw_json_slots(json, sizeof(json), &monitor, 3400));
    CHECK(gw_json_slots(json, sizeof(json), &monitor, 5000));
    CHECK(!strstr(json, "\"available\":true"));
    CHECK(!gw_json_slots(tiny, sizeof(tiny), &monitor, 3210));
    pass("JSON preserves unknown/no-feedback meaning, age, session and truncation failure");
    gw_monitor_init(&monitor, 789);
    CHECK(gw_json_slots(json, sizeof(json), &monitor, 1));
    CHECK(!strstr(json, "\"record_occupied\":false") && !strstr(json, "\"available\":true"));
    CHECK(!gw_monitor_online(&monitor, 0) && !gw_monitor_fresh(&monitor, 0));
    CHECK(gw_monitor_age(&monitor, 0) == UINT32_MAX);
    pass("gateway startup has no implicit empty or valid main-controller state");

    gw_monitor_poll(&monitor, 0xFFFFFFF0, &poll); reply = poll;
    reply.type = GW_MSG_STATUS; reply.length = GW_STATUS_BYTES;
    gw_status_encode(&status, reply.payload);
    CHECK(gw_monitor_status(&monitor, &reply, 4));
    CHECK(gw_monitor_age(&monitor, 14) == 40);
    CHECK(!gw_monitor_fresh(&monitor, 2000));
    pass("monitor request and age timers survive uint32 tick wrap");
    event.boot_id = status.boot_id; event.id = 1; event.kind = 1; event.slot = 2;
    reply.type = GW_MSG_EVENT; reply.length = GW_EVENT_BYTES;
    gw_event_encode(&event, reply.payload);
    CHECK(gw_monitor_event(&monitor, &reply, 5, &result));
    CHECK(!gw_monitor_event(&monitor, &reply, 6, &result));
    event.id = 2; event.boot_id++; gw_event_encode(&event, reply.payload);
    CHECK(!gw_monitor_event(&monitor, &reply, 6, &result));
    CHECK(gw_json_event(json, sizeof(json), monitor.session, &result));
    pass("events require matching boot/request and are deduplicated by event ID");
    gw_monitor_poll(&monitor, 100, &poll); reply = poll;
    reply.type = GW_MSG_STATUS; reply.length = GW_STATUS_BYTES;
    status.boot_id++; status.age_ms = UINT32_MAX - 2;
    gw_status_encode(&status, reply.payload);
    CHECK(gw_monitor_status(&monitor, &reply, 110));
    CHECK(monitor.last_event == 0 && gw_monitor_age(&monitor, 120) == UINT32_MAX);
    CHECK(!gw_monitor_fresh(&monitor, 120));
    pass("main restart resets event deduplication and age addition saturates safely");
    printf("%u M5 protocol/monitor groups passed\n", groups);
    return 0;
}
