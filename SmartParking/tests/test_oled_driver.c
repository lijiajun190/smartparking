#include "bsp_oled.h"
#include <stdio.h>
#include <stdlib.h>
#include <limits.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) { printf("FAIL OLED line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
GPIO_TypeDef gpio_a, gpio_c;
static unsigned groups, pulses, writes, reads, phase, active, ack = 1, scl = 1, sda = 1, stuck_scl, stuck_sda;
static uint32_t tick;
void HAL_GPIO_Init(GPIO_TypeDef *p, GPIO_InitTypeDef *c) { (void)p; CHECK(c->Mode == GPIO_MODE_OUTPUT_OD); }
void HAL_GPIO_WritePin(GPIO_TypeDef *port, uint16_t pin, GPIO_PinState value)
{
    writes++;
    if (port == GPIOC && pin == GPIO_PIN_9) {
        if (scl && sda != (unsigned)value) { if (!value) { active = 1; phase = 0; } else active = 0; }
        sda = value;
    } else { CHECK(port == GPIOA && pin == GPIO_PIN_8); if (!scl && value) { pulses++; if (active) phase = (phase + 1) % 9; } scl = value; }
}
GPIO_PinState HAL_GPIO_ReadPin(GPIO_TypeDef *port, uint16_t pin)
{
    reads++;
    if (port == GPIOA) { CHECK(pin == GPIO_PIN_8); return stuck_scl ? GPIO_PIN_RESET : (GPIO_PinState)scl; }
    CHECK(port == GPIOC && pin == GPIO_PIN_9);
    if (stuck_sda) return GPIO_PIN_RESET;
    return active && phase == 0 && ack ? GPIO_PIN_RESET : (GPIO_PinState)sda;
}
uint32_t HAL_GetTick(void) { return tick; }
static void pass(const char *s) { groups++; printf("PASS %s\n", s); }
int main(void)
{
    unsigned before;
    OledTextFrame screen; char (*frame)[17] = screen.lines; unsigned row;
    CHECK(OLED_Init() == HAL_OK && OLED_Status() == HAL_OK);
    CHECK(OLED_ShowString(1,1,"Smart Parking") == HAL_OK && OLED_ShowNum(2,1,1234,4) == HAL_OK);
    pass("OLED initialization and the existing text/number API complete with slave ACKs");
    before = writes; ack = 0;
    CHECK(OLED_Clear() == HAL_ERROR && writes - before < 100);
    before = writes; CHECK(OLED_ShowString(1,1,"ignored") == HAL_ERROR && writes == before);
    CHECK(OLED_Service(999) == HAL_ERROR && writes == before);
    ack = 1; tick = 1000; CHECK(OLED_Service(tick) == HAL_OK && OLED_ShowChar(4,16,'~') == HAL_OK);
    pass("a NACK stops the frame immediately and recovery is rate-limited before normal redraw");
    before = reads; stuck_scl = 1; tick += 1000;
    CHECK(OLED_Init() != HAL_OK && reads - before < 300);
    stuck_scl = 0; tick += 1000; CHECK(OLED_Service(tick) == HAL_OK);
    pass("clock stretching or a stuck SCL cannot create an unbounded wait");
    before = pulses; stuck_sda = 1; tick += 1000;
    CHECK(OLED_Init() == HAL_BUSY && pulses - before <= 10);
    stuck_sda = 0; tick += 1000; CHECK(OLED_Service(tick) == HAL_OK);
    pass("a stuck SDA gets at most nine recovery clocks and a later reconnect recovers");
    before = writes;
    CHECK(OLED_ShowChar(0,1,'A') == HAL_ERROR && OLED_ShowChar(1,17,'A') == HAL_ERROR);
    CHECK(OLED_ShowChar(1,1,(char)127) == HAL_ERROR && OLED_ShowString(1,1,NULL) == HAL_ERROR);
    CHECK(OLED_ShowNum(1,1,1,11) == HAL_ERROR && OLED_ShowHexNum(1,1,1,9) == HAL_ERROR);
    CHECK(writes == before && OLED_Status() == HAL_OK);
    CHECK(OLED_ShowSignedNum(1,1,INT_MIN,10) == HAL_OK);
    CHECK(OLED_ShowHexNum(2,1,UINT_MAX,8) == HAL_OK && OLED_ShowBinNum(3,1,0xffff,16) == HAL_OK);
    pass("invalid coordinates and glyphs cannot overrun the font and INT_MIN formats without overflow");
    for (row = 0; row < 4; row++) { memset(frame[row], ' ', 16); frame[row][16] = 0; }
    memcpy(frame[0], "Smart Parking", 13);
    CHECK(OLED_ShowFrame(&screen) == HAL_OK);
    before = writes; CHECK(OLED_ShowFrame(&screen) == HAL_OK && writes == before);
    frame[0][0] = 'X'; CHECK(OLED_ShowFrame(&screen) == HAL_OK && writes > before && writes - before < 3000);
    pass("unchanged text frames send no I2C traffic and a single changed cell avoids a full-screen clear");
    before = writes; frame[3][15] = 1;
    CHECK(OLED_ShowFrame(&screen) == HAL_ERROR && writes == before); frame[3][15] = ' ';
    CHECK(OLED_Fill(0xff) == HAL_OK); before = writes;
    CHECK(OLED_ShowFrame(&screen) == HAL_OK && writes > before);
    CHECK(OLED_ShowChar(1,1,'Y') == HAL_OK); before = writes;
    CHECK(OLED_ShowFrame(&screen) == HAL_OK && writes > before);
    pass("invalid frames are rejected before drawing and legacy fills or characters cannot leave a stale shadow");
    frame[0][0] = 'Z'; ack = 0;
    CHECK(OLED_ShowFrame(&screen) == HAL_ERROR);
    ack = 1; tick += 1000; CHECK(OLED_Service(tick) == HAL_OK);
    before = writes; CHECK(OLED_ShowFrame(&screen) == HAL_OK && writes > before);
    pass("a failed partial refresh invalidates cached cells and reconnect redraws the desired frame");
    printf("%u OLED driver groups passed\n", groups); return 0;
}
