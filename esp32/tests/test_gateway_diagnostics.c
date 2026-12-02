#include "gateway_diagnostics.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) { printf("FAIL diagnostics line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
static unsigned groups;
static void pass(const char *s) { groups++; printf("PASS %s\n",s); }
int main(void)
{
    GatewayDiagnostics d; char json[1536], tiny[4]; uint32_t ticks[3]={0xfffffff0U,10,30};
    gateway_diagnostics_increment(GD_UART_RX_BYTES,100);
    gateway_diagnostics_increment(GD_UART_RX_BYTES,UINT32_MAX);
    gateway_diagnostics_increment(GD_UART_RX_BYTES,1);
    gateway_diagnostics_increment((GatewayDiagnosticCounter)999,100);
    gateway_diagnostics_read(&d); CHECK(d.counters[GD_UART_RX_BYTES]==UINT32_MAX && d.counters[GD_UART_TX_BYTES]==0);
    d.counters[GD_UART_RX_BYTES]=0; gateway_diagnostics_read(&d); CHECK(d.counters[GD_UART_RX_BYTES]==UINT32_MAX);
    pass("diagnostic counters saturate safely and snapshots cannot modify the live state");
    gateway_diagnostics_resources(100000,50000); gateway_diagnostics_stack(GD_TASK_UART,2000);
    gateway_diagnostics_stack(999,1); gateway_diagnostics_boot(3,UINT32_MAX);
    gateway_diagnostics_health(ticks,20,0); gateway_diagnostics_read(&d);
    CHECK(d.free_heap==100000 && d.minimum_heap==50000 && d.stack_bytes[GD_TASK_UART]==2000);
    CHECK(d.reset_reason==3 && d.previous_stalled_task==UINT32_MAX && d.heartbeat_age_ms[0]==36 && d.heartbeat_age_ms[1]==10 && d.heartbeat_age_ms[2]==0);
    pass("heap, task stacks and heartbeat ages retain units and survive tick wrap or a newer heartbeat");
    gateway_diagnostics_download(14); gateway_diagnostics_download(0); gateway_diagnostics_read(&d);
    CHECK(d.counters[GD_DOWNLOAD_FAILURES]==1 && d.counters[GD_DOWNLOAD_SUCCESSES]==1 && !d.last_download_error);
    pass("download outcomes distinguish successful completion and the latest failure reason");
    CHECK(gateway_diagnostics_json(json,sizeof(json),&d,42,12345)>0);
    CHECK(strstr(json,"\"gateway_session\":42") && strstr(json,"\"gateway_uptime_ms\":12345") && strstr(json,"\"stack_min_bytes\":[0,2000,0,0]"));
    CHECK(!gateway_diagnostics_json(tiny,sizeof(tiny),&d,42,12345) && !tiny[0]);
    CHECK(!gateway_diagnostics_json(json,sizeof(json),NULL,42,12345) && !json[0]);
    pass("diagnostic JSON carries identity and complete fields while rejecting truncated or missing snapshots");
    printf("%u diagnostics groups passed\n",groups); return 0;
}
