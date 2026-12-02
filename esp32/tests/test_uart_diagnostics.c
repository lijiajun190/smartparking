#include "uart_port.h"
#include "gateway_diagnostics.h"
#include "driver/uart.h"
#include <stdio.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) { printf("FAIL UART line %d: %s\n",__LINE__,#x); exit(1); } } while (0)
static int read_count=3, write_count=3;
static unsigned events[64], available, at, groups;
int uart_driver_install(int port, int rx, int tx, int capacity, QueueHandle_t *queue, int flags)
{ CHECK(port==1 && rx==1024 && tx==512 && capacity==16 && !flags); *queue=(void *)1; return ESP_OK; }
int uart_param_config(int port, const uart_config_t *c)
{ CHECK(port==1 && c->baud_rate==115200 && c->data_bits==8 && c->stop_bits==1 && !c->parity && !c->flow_ctrl); return ESP_OK; }
int uart_set_pin(int port, int tx, int rx, int rts, int cts)
{ CHECK(port==1 && tx==17 && rx==18 && rts==-1 && cts==-1); return ESP_OK; }
int uart_read_bytes(int port, void *data, size_t size, uint32_t wait)
{ CHECK(port==1 && size>=3 && wait==10); if(read_count>0) memcpy(data,"abc",3); return read_count; }
int uart_write_bytes(int port, const void *data, size_t size)
{ CHECK(port==1 && size==3 && !memcmp(data,"xyz",3)); return write_count; }
int xQueueReceive(QueueHandle_t queue, void *item, uint32_t wait)
{ CHECK(queue==(void *)1 && !wait); if(at==available)return 0; ((uart_event_t *)item)->type=(int)events[at++]; return 1; }
static void pass(const char *s) { groups++; printf("PASS %s\n",s); }
int main(void)
{
    char data[8]; GatewayDiagnostics d; unsigned i;
    uart_port_init(); events[0]=UART_DATA; available=1;
    CHECK(uart_port_read((uint8_t *)data,sizeof(data),10)==3 && !memcmp(data,"abc",3));
    CHECK(uart_port_write((const uint8_t *)"xyz",3)==3);
    gateway_diagnostics_read(&d); CHECK(d.counters[GD_UART_RX_BYTES]==3 && d.counters[GD_UART_TX_BYTES]==3 && !d.counters[GD_UART_RX_ERRORS]);
    pass("UART diagnostics retain the existing pins, format, byte order and API return values");
    at=0; available=4; events[0]=UART_FIFO_OVF; events[1]=UART_BUFFER_FULL; events[2]=UART_PARITY_ERR; events[3]=UART_FRAME_ERR;
    CHECK(uart_port_read((uint8_t *)data,sizeof(data),10)==3 && !memcmp(data,"abc",3));
    write_count=1; CHECK(uart_port_write((const uint8_t *)"xyz",3)==1);
    read_count=-1; CHECK(uart_port_read((uint8_t *)data,sizeof(data),10)==-1);
    gateway_diagnostics_read(&d); CHECK(d.counters[GD_UART_RX_ERRORS]==5 && d.counters[GD_UART_TX_ERRORS]==1);
    pass("overflow, frame, parity and API failures are counted without flushing or changing caller results");
    read_count=0; at=0; available=64; for(i=0;i<64;i++)events[i]=UART_DATA;
    CHECK(uart_port_read((uint8_t *)data,sizeof(data),10)==0 && at==16);
    pass("diagnostic event draining is bounded even under continuous UART event traffic");
    printf("%u UART diagnostic groups passed\n",groups); return 0;
}
