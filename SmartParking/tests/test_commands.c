#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gateway_command.h"
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
static unsigned groups;
static void pass(const char *s) { groups++; printf("PASS %s\n", s); }
int main(void)
{
    const char *text = "{\"id\":1,\"session\":2,\"challenge\":3,\"main_boot_id\":4,\"ttl_ms\":5000,\"action\":\"maintenance_enter\"}";
    const char *bad[] = {
        "{\"id\":1,\"id\":2}",
        "{\"id\":-1,\"session\":2,\"challenge\":3,\"main_boot_id\":4,\"ttl_ms\":5000,\"action\":\"maintenance_enter\"}",
        "{\"id\":4294967296,\"session\":2,\"challenge\":3,\"main_boot_id\":4,\"ttl_ms\":5000,\"action\":\"maintenance_enter\"}",
        "{\"id\":01,\"session\":2,\"challenge\":3,\"main_boot_id\":4,\"ttl_ms\":5000,\"action\":\"maintenance_enter\"}",
        "{\"id\":1,\"session\":2,\"challenge\":3,\"main_boot_id\":4,\"ttl_ms\":5000,\"action\":\"FORMAT\"}",
        "{\"id\":1,\"session\":2,\"challenge\":3,\"main_boot_id\":4,\"ttl_ms\":5000,\"action\":\"maintenance_enter\",\"extra\":1}",
        "{\"id\":1,\"session\":2,\"challenge\":3,\"main_boot_id\":4,\"ttl_ms\":5000,\"action\":\"maintenance_enter\"}x",
        "{\"id\":1,\"session\":2,\"challenge\":3,\"main_boot_id\":4,\"ttl_ms\":5000,\"action\":\"maintenance_\\u0065nter\"}",
        "{\"id\":1,\"session\":2,\"challenge\":3,\"main_boot_id\":4,\"ttl_ms\":0,\"action\":\"maintenance_enter\"}",
        "{\"id\":1,\"session\":2,\"challenge\":3,\"main_boot_id\":4,\"ttl_ms\":5001,\"action\":\"maintenance_enter\"}"
    };
    GwCommand c, other;
    GwCommandAck ack, decoded;
    GwCommandWindow window = {2, 3, 4, 100, 1};
    GwCommandLedger ledger = {0};
    GwCommandBuffer buffer = {0};
    uint8_t payload[GW_COMMAND_BYTES];
    char json[256];
    unsigned i;
    CHECK(gw_command_parse(&c, text, strlen(text)) && c.id == 1 && c.action == GW_ACTION_ENTER);
    for (i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) CHECK(!gw_command_parse(&other, bad[i], strlen(bad[i])));
    CHECK(!gw_command_parse(&other, text, GW_COMMAND_JSON_MAX + 1));
    CHECK(gw_command_parse(&other, " { \"action\":\"maintenance_exit\",\"ttl_ms\":1,\"main_boot_id\":4,\"challenge\":3,\"session\":2,\"id\":4294967295 } ",
        strlen(" { \"action\":\"maintenance_exit\",\"ttl_ms\":1,\"main_boot_id\":4,\"challenge\":3,\"session\":2,\"id\":4294967295 } ")));
    pass("strict bounded JSON accepts only six unique fields, integer bounds and two whitelisted actions");
    CHECK(!gw_command_fragment(&buffer, text, 5, strlen(text), 0));
    CHECK(gw_command_fragment(&buffer, text + 5, strlen(text) - 5, strlen(text), 5) == 1);
    CHECK(gw_command_parse(&other, buffer.text, buffer.used));
    CHECK(gw_command_fragment(&buffer, text + 5, 1, strlen(text), 5) == -1);
    CHECK(!gw_command_fragment(&buffer, text, 5, strlen(text), 0));
    CHECK(gw_command_fragment(&buffer, text + 6, 1, strlen(text), 6) == -1);
    CHECK(gw_command_fragment(&buffer, text, 1, 257, 0) == -1);
    CHECK(gw_command_fragment(&buffer, text, strlen(text), strlen(text), 0) == 1);
    pass("MQTT fragmented payloads require contiguous offsets and recover after malformed assembly");
    c.remaining_ms = 500;
    gw_command_encode(&c, payload); CHECK(gw_command_decode(&other, payload, GW_COMMAND_BYTES));
    CHECK(other.challenge == 3 && other.session == 2 && other.ttl_ms == 5000);
    payload[23] = 1; CHECK(!gw_command_decode(&other, payload, GW_COMMAND_BYTES));
    CHECK(!gw_command_decode(&other, payload, GW_COMMAND_BYTES - 1));
    pass("UART command codec rejects reserved data and incorrect sizes");
    CHECK(gw_command_validate(&window, &c, 5099) == GW_CMD_OK);
    CHECK(gw_command_validate(&window, &c, 5100) == GW_CMD_EXPIRED);
    CHECK(gw_command_budget(&window, &c, 5099) == 1 && gw_command_budget(&window, &c, 5100) == 0);
    CHECK(gw_command_budget(&window, &c, 101) == 500);
    other = c; other.challenge++; CHECK(gw_command_validate(&window, &other, 101) == GW_CMD_SESSION);
    other = c; other.session++; CHECK(gw_command_validate(&window, &other, 101) == GW_CMD_SESSION);
    other = c; other.boot_id++; CHECK(gw_command_validate(&window, &other, 101) == GW_CMD_SESSION);
    window.valid = 0; CHECK(gw_command_validate(&window, &c, 101) == GW_CMD_OFFLINE);
    window.valid = 1; window.issued_tick = 0xFFFFFFF0;
    CHECK(gw_command_validate(&window, &c, 10) == GW_CMD_OK);
    CHECK(gw_command_validate(&window, &c, 6000) == GW_CMD_EXPIRED);
    pass("TTL starts at challenge issuance, rejects delayed/offline/old-session commands and handles tick wrap");
    CHECK(gw_command_begin(&ledger, &c, &ack) && ack.result == GW_CMD_PENDING);
    CHECK(!gw_command_begin(&ledger, &c, &ack) && ack.result == GW_CMD_PENDING);
    other = c; other.id++; CHECK(!gw_command_begin(&ledger, &other, &ack) && ack.result == GW_CMD_BUSY);
    other = c; other.action = GW_ACTION_EXIT; CHECK(!gw_command_begin(&ledger, &other, &ack) && ack.result == GW_CMD_CONFLICT);
    gw_command_finish(&ledger, GW_CMD_OK, 9);
    CHECK(!gw_command_begin(&ledger, &c, &ack) && ack.result == GW_CMD_OK && ack.state == 9);
    other = c; other.id = 2; CHECK(gw_command_begin(&ledger, &other, &ack));
    gw_command_finish(&ledger, GW_CMD_STATE, 9);
    CHECK(!gw_command_begin(&ledger, &c, &ack) && ack.result == GW_CMD_REPLAY);
    other.session++; CHECK(!gw_command_begin(&ledger, &other, &ack) && ack.result == GW_CMD_SESSION);
    pass("pending/completed duplicates never reexecute, conflicting IDs and evicted old IDs fail closed");
    ack = ledger.ack; gw_ack_encode(&ack, payload);
    CHECK(gw_ack_decode(&decoded, payload, GW_ACK_BYTES) && decoded.result == GW_CMD_STATE);
    payload[9] = 99; CHECK(!gw_ack_decode(&decoded, payload, GW_ACK_BYTES));
    CHECK(gw_json_ack(json, sizeof(json), &ack) && strstr(json, "\"result\":\"state\""));
    CHECK(!gw_json_ack(json, 2, &ack) && !json[0]);
    CHECK(gw_json_window(json, sizeof(json), &window) && strstr(json, "\"window_ms\":5000"));
    CHECK(!gw_json_window(json, 2, &window));
    pass("ACK validation and complete JSON formatting preserve results and reject truncation");
    printf("%u M6 command protocol groups passed\n", groups); return 0;
}
