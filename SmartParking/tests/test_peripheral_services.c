#include "parking_ui.h"
#include "rfid_service.h"
#include "bsp_sensors.h"
#include "bsp_rc522.h"
#include "bsp_buzzer.h"
#include "health_watch.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) { printf("FAIL service line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
static unsigned groups, cards, beeps, reads, inits;
static uint32_t tick;
static HAL_StatusTypeDef init_result = HAL_OK;
static RC522_Status read_result = RC522_NOTAG;
static uint8_t version = 0x82;
uint32_t HAL_GetTick(void) { return tick; }
int osDelay(uint32_t wait) { tick += wait; return 0; }
void health_beat(HealthTask task, uint32_t now) { (void)task; (void)now; }
HAL_StatusTypeDef buzzer_beep_short(void) { beeps++; return HAL_OK; }
HAL_StatusTypeDef rc522_init(void) { inits++; return init_result; }
uint8_t rc522_read_version(void) { return version; }
RC522_Status rc522_read_with_debounce(uint8_t *uid, uint32_t debounce)
{ CHECK(debounce == 500); reads++; memcpy(uid,"1234",4); return read_result; }
uint8_t slot_inputs_ready(const SlotInputsSnapshot *snapshot, uint8_t slot)
{ return snapshot->slots[slot].quality == SLOT_INPUT_VALID || snapshot->slots[slot].quality == SLOT_INPUT_NO_FEEDBACK; }
static void card(const uint8_t *uid) { CHECK(!memcmp(uid,"1234",4)); cards++; }
static void pass(const char *s) { groups++; printf("PASS %s\n", s); }
int main(void)
{
    char frame[4][17]; ParkingStatus snapshot = {0}; RfidDiagnostics diag; unsigned i;
    snapshot.state = PARK_IDLE;
    for (i=0;i<4;i++) snapshot.inputs.slots[i].quality = SLOT_INPUT_VALID;
    snapshot.slots[0].occupied = 1; snapshot.inputs.slots[1].quality = SLOT_INPUT_STALE;
    snapshot.inputs.slots[2].quality = SLOT_INPUT_NO_FEEDBACK;
    CHECK(parking_ui_format(frame, 0, APP_EVENT_CARD_DETECTED, &snapshot));
    CHECK(frame[1][4]=='O' && frame[1][10]=='?' && frame[2][4]=='-' && !memcmp(frame[3]+9,"CARD",4));
    for (i=0;i<4;i++) CHECK(strlen(frame[i]) == 16);
    pass("UI formatting preserves recorded occupancy and shows stale observations as unknown");
    snapshot.state = PARK_WAIT_PAYMENT; snapshot.quote_cents=12345; snapshot.selected_slot=2;
    CHECK(parking_ui_format(frame,0,APP_EVENT_NONE,&snapshot) && !memcmp(frame[0],"Fee:123.45",10) && frame[3][4]=='2');
    snapshot.quote_uncertain=1;
    CHECK(parking_ui_format(frame,0,APP_EVENT_NONE,&snapshot) && !memcmp(frame[0],"Fee: CHECK TIME",15));
    CHECK(parking_ui_format(frame,SENSOR_FLAG(SENSOR_EMERGENCY),APP_EVENT_KEY_LONG_PRESS,&snapshot));
    CHECK(!memcmp(frame[3],"ESTOP!          ",16));
    snapshot.state=PARK_FAULT; snapshot.storage_fault=1;
    CHECK(parking_ui_format(frame,0,APP_EVENT_NONE,&snapshot) && !memcmp(frame[3],"DATA!",5) && frame[3][5]==' ');
    CHECK(!parking_ui_format(frame,0,APP_EVENT_NONE,NULL));
    pass("fees, uncertain time, fault priority and emergency override retain the original UI meaning");
    rfid_service_init(); init_result=HAL_ERROR;
    CHECK(rfid_service_poll(0,card)==1000 && reads==0 && cards==0);
    rfid_service_diagnostics(&diag); CHECK(!diag.ready && diag.init_failures==1);
    init_result=HAL_OK; read_result=RC522_OK;
    CHECK(rfid_service_poll(1000,card)==150 && cards==1 && beeps==1);
    rfid_service_diagnostics(&diag); CHECK(diag.ready && diag.cards==1 && diag.initializations==2);
    pass("RFID initialization failure leaves business untouched and a later retry reports the card through the existing callback");
    read_result=RC522_NOTAG; CHECK(rfid_service_poll(1100,card)==150 && cards==1 && beeps==1);
    read_result=RC522_COLLISION; rfid_service_poll(1200,card);
    read_result=RC522_ERR; for(i=0;i<5;i++) rfid_service_poll(1300+i*150,card);
    rfid_service_diagnostics(&diag); CHECK(!diag.ready && diag.read_errors==5 && diag.collisions==1 && cards==1);
    pass("no-card, collisions and five repeated errors preserve debounce behavior and trigger bounded reinitialization");
    read_result=RC522_NOTAG; rfid_service_poll(3000,card); version=0;
    rfid_service_poll(4000,card); rfid_service_diagnostics(&diag);
    CHECK(diag.initializations>=4 && cards==1 && inits==diag.initializations);
    diag.cards=999; rfid_service_diagnostics(&diag); CHECK(diag.cards==1);
    pass("module version loss causes reinitialization and diagnostic reads cannot modify service state");
    printf("%u peripheral service groups passed\n",groups); return 0;
}
