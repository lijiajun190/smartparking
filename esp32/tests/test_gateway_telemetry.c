#include "gateway_telemetry.h"
#include "gateway_link.h"
#include "gateway_commands.h"
#include "gateway_runtime.h"
#include "gateway_diagnostics.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) { printf("FAIL telemetry line %d: %s\n",__LINE__,#x); exit(1); } } while (0)
static uint32_t now=100;
static unsigned count, diagnostics_count, samples, groups;
static char last_topic[100], diagnostic_json[1536];
uint32_t gateway_millis(void) { return now++; }
void gateway_runtime_sample_resources(void) { samples++; gateway_diagnostics_resources(10000,8000); }
void gateway_link_snapshot(GwMonitor *copy, uint32_t *revision, uint32_t *dropped)
{
    memset(copy,0,sizeof(*copy)); copy->session=42; copy->have_status=1; copy->received_tick=100;
    copy->status.flags=GW_FLAG_READY;
    if(revision)*revision=1; if(dropped)*dropped=0;
}
bool gateway_link_event(GwEvent *event) { (void)event; return false; }
void ota_gateway_view(OtaGatewayView *view,uint32_t tick) { (void)tick; memset(view,0,sizeof(*view)); }
uint32_t gateway_commands_session(void) { return 99; }
bool gateway_commands_window(const GwMonitor *m,const OtaGatewayView *o,bool c,uint32_t t,GwCommandWindow *w)
{ (void)m; (void)o; (void)c; (void)t; memset(w,0,sizeof(*w)); return false; }
bool gateway_commands_ack(GwCommandAck *ack) { (void)ack; return false; }
int mqtt_transport_publish(const char *topic,const char *data,size_t size,int retain)
{
    CHECK(size && size<sizeof(diagnostic_json)); count++;
    snprintf(last_topic,sizeof(last_topic),"%s",topic);
    if(strstr(topic,"/diagnostics")) {
        CHECK(!retain); diagnostics_count++; memcpy(diagnostic_json,data,size); diagnostic_json[size]=0;
    } else if(strstr(topic,"/status") && !strstr(topic,"/ota/")) now+=3000;
    return 1;
}
static void pass(const char *s) { groups++; printf("PASS %s\n",s); }
int main(void)
{
    unsigned before, prior_samples; const char *tick;
    CHECK(gateway_telemetry_init()); gateway_telemetry_poll(true);
    CHECK(count>=5 && diagnostics_count==1 && strstr(last_topic,"/diagnostics"));
    CHECK(strstr(diagnostic_json,"\"gateway_session\":99"));
    tick=strstr(diagnostic_json,"\"gateway_uptime_ms\":"); CHECK(tick && strtoul(strchr(tick,':')+1,NULL,10)>=3100);
    pass("diagnostics publish after existing telemetry and use a fresh time and current session after a slow send");
    gateway_telemetry_poll(true); CHECK(diagnostics_count==1);
    pass("diagnostic snapshots follow their own five-second rate limit");
    before=count; prior_samples=samples; now+=5000; gateway_telemetry_poll(false);
    CHECK(count==before && samples==prior_samples+1);
    pass("offline diagnostics still sample resources without publishing messages or replaying telemetry");
    printf("%u telemetry integration groups passed\n",groups); return 0;
}
