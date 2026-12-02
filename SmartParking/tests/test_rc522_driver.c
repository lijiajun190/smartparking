#include "bsp_rc522.h"
#include "cmsis_os.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) { printf("FAIL RC522 line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
GPIO_TypeDef gpio_a, gpio_c;
static uint32_t tick;
static unsigned groups, yielded, kernel, polls, delay_polls;
static unsigned bits, address, shift, read_value, read_bit, fifo_at;
static uint8_t regs[64], fifo[64], tx[64], tx_count;
static uint8_t response_error, response_bits, response_size = 2, response_irq = 0x30;
static int cs = 1, clock_pin, mosi, miso;

void HAL_GPIO_Init(GPIO_TypeDef *p, GPIO_InitTypeDef *c) { (void)p; (void)c; }
uint32_t HAL_GetTick(void) { return tick; }
void HAL_Delay(uint32_t ms) { tick += ms; }
uint32_t __get_IPSR(void) { return 0; }
int osKernelGetState(void) { return kernel ? osKernelRunning : osKernelInactive; }
uint32_t osKernelGetTickFreq(void) { return 1000; }
int osDelay(uint32_t ms) { CHECK(cs); tick += ms; yielded++; return 0; }
static uint8_t read_register(unsigned reg)
{
    if (reg == RC522_REG_COMIRQ && polls++ < delay_polls) return 0;
    if (reg == RC522_REG_FIFODATA) { CHECK(fifo_at < response_size); return fifo[fifo_at++]; }
    return regs[reg];
}
static void write_register(unsigned reg, uint8_t value)
{
    if (reg == RC522_REG_COMIRQ) regs[reg] &= (uint8_t)~(value & 0x7f);
    else if (reg == RC522_REG_FIFOLEVEL && (value & 0x80)) tx_count = 0;
    else if (reg == RC522_REG_FIFODATA) { CHECK(tx_count < sizeof(tx)); tx[tx_count++] = value; }
    else regs[reg] = value;
    if (reg == RC522_REG_COMMAND && value == RC522_CMD_TRANSCEIVE) {
        CHECK(tx_count == 1 || tx_count == 2);
        fifo_at = polls = 0;
        regs[RC522_REG_COMIRQ] = response_irq;
        regs[RC522_REG_ERROR] = response_error;
        regs[RC522_REG_CONTROL] = response_bits;
        regs[RC522_REG_FIFOLEVEL] = response_size;
        if (tx_count == 1) { CHECK(tx[0] == PICC_REQALL); fifo[0] = 4; fifo[1] = 0; }
        else { CHECK(tx[0] == PICC_ANTICOLL && tx[1] == 0x20); fifo[0]=1; fifo[1]=2; fifo[2]=3; fifo[3]=4; fifo[4]=4; }
    }
}
void HAL_GPIO_WritePin(GPIO_TypeDef *port, uint16_t pin, GPIO_PinState state)
{
    if (port != GPIOA) return;
    if (pin == GPIO_PIN_4) {
        if (!state && cs) { bits = address = shift = 0; }
        cs = state;
    } else if (pin == GPIO_PIN_7) mosi = state;
    else if (pin == GPIO_PIN_5) {
        if (!clock_pin && state && !cs) {
            if (bits < 8) {
                address = (address << 1) | mosi;
                if (bits == 7 && (address & 0x80)) { read_value = read_register((address & 0x7e) >> 1); read_bit = 0; }
            } else if (address & 0x80) { miso = !!(read_value & (0x80U >> read_bit++)); }
            else { shift = (shift << 1) | mosi; if (bits == 15) write_register((address & 0x7e) >> 1, (uint8_t)shift); }
            bits++;
        }
        clock_pin = state;
    }
}
GPIO_PinState HAL_GPIO_ReadPin(GPIO_TypeDef *port, uint16_t pin)
{ CHECK(port == GPIOA && pin == GPIO_PIN_6); return miso ? GPIO_PIN_SET : GPIO_PIN_RESET; }
static void pass(const char *s) { groups++; printf("PASS %s\n", s); }
int main(void)
{
    uint8_t atqa[4] = {0xA5,0,0,0xA5}, uid[4]; unsigned i;
    regs[RC522_REG_VERSION] = 0x82;
    CHECK(rc522_init() == HAL_OK && tick == 110 && !yielded);
    kernel = 1; CHECK(rc522_init() == HAL_OK && yielded == 3);
    pass("RC522 keeps the board SPI register sequence and yields only after the scheduler starts");
    delay_polls = 3;
    CHECK(rc522_request(PICC_REQALL, atqa + 1) == RC522_OK);
    CHECK(atqa[0] == 0xA5 && atqa[3] == 0xA5 && atqa[1] == 4 && yielded >= 6);
    pass("ATQA preserves exact bytes and caller canaries while waiting cooperatively");
    delay_polls = 0;
    for (i = 1; i <= 7; i++) { response_bits = i; CHECK(rc522_request(PICC_REQALL, atqa + 1) == RC522_ERR); }
    response_bits = 0; response_size = 3; CHECK(rc522_request(PICC_REQALL, atqa + 1) == RC522_ERR);
    CHECK(atqa[0] == 0xA5 && atqa[3] == 0xA5);
    pass("partial-bit and oversized ATQA responses never become valid cards or overflow the caller");
    response_size = 2;
    for (i = 0; i < 8; i++) {
        if (i == 2 || i == 5) continue;
        response_error = (uint8_t)(1U << i);
        CHECK(rc522_request(PICC_REQALL, atqa + 1) == (i == 3 ? RC522_COLLISION : RC522_ERR));
    }
    response_error = 4; regs[RC522_REG_RXMODE] = 0;
    CHECK(rc522_request(PICC_REQALL, atqa + 1) == RC522_OK);
    regs[RC522_REG_RXMODE] = 0x80; CHECK(rc522_request(PICC_REQALL, atqa + 1) == RC522_ERR);
    response_error = 0; regs[RC522_REG_RXMODE] = 0;
    pass("ErrorReg bit definitions reject faults without inventing a CRC requirement for ATQA");
    response_irq = 1; CHECK(rc522_request(PICC_REQALL, atqa + 1) == RC522_NOTAG);
    response_irq = 0; tick = 0xfffffff0U;
    CHECK(rc522_request(PICC_REQALL, atqa + 1) == RC522_NOTAG);
    CHECK(tick < 100U && regs[RC522_REG_COMMAND] == RC522_CMD_IDLE && !(regs[RC522_REG_BITFRAMING] & 0x80));
    pass("chip and software timeouts remain bounded over tick wrap and leave the command stopped");
    response_irq = 0x30; response_size = 5;
    CHECK(rc522_anticoll(uid) == RC522_OK && uid[0] == 1 && uid[3] == 4);
    response_error = 8; CHECK(rc522_anticoll(uid) == RC522_COLLISION);
    pass("UID/BCC behavior remains compatible and collision errors propagate");
    printf("%u RC522 driver groups passed\n", groups); return 0;
}
