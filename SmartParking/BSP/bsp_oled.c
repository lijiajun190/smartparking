/**
 * @file    bsp_oled.c
 * @brief   OLED SSD1306 驱动 - 完全按照标准库移植到HAL库
 * @note    引脚: PA8(SCL), PC9(SDA), 软件I2C
 */

#include "bsp_oled.h"
#include "oled_font.h"
#include "main.h"
#include <string.h>

/* 引脚宏定义 - 对应标准库 */
#define OLED_W_SCL(x)   HAL_GPIO_WritePin(GPIOA, GPIO_PIN_8, (x) ? GPIO_PIN_SET : GPIO_PIN_RESET)
#define OLED_W_SDA(x)   HAL_GPIO_WritePin(GPIOC, GPIO_PIN_9, (x) ? GPIO_PIN_SET : GPIO_PIN_RESET)
#define OLED_R_SCL()   HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_8)
#define OLED_R_SDA()   HAL_GPIO_ReadPin(GPIOC, GPIO_PIN_9)

static HAL_StatusTypeDef bus_status = HAL_ERROR;
static uint32_t retry_tick;
static char text_shadow[4][16];
static uint8_t text_valid[4][16];
static void OLED_I2C_Delay(void)
{
    volatile unsigned i;
    for (i = 0; i < 32U; i++) __NOP();
}
static uint8_t OLED_I2C_ClockHigh(void)
{
    unsigned budget = 128U;
    OLED_W_SCL(1);
    while (OLED_R_SCL() == GPIO_PIN_RESET && budget) { budget--; OLED_I2C_Delay(); }
    if (!budget) { bus_status = HAL_TIMEOUT; return 0U; }
    OLED_I2C_Delay();
    return 1U;
}

HAL_StatusTypeDef OLED_Status(void) { return bus_status; }

/* 引脚初始化 */
static void OLED_I2C_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStruct = {0};
    
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();
    
    GPIO_InitStruct.Pin = GPIO_PIN_8;
    GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_OD;
    GPIO_InitStruct.Pull = GPIO_NOPULL;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);
    
    GPIO_InitStruct.Pin = GPIO_PIN_9;
    HAL_GPIO_Init(GPIOC, &GPIO_InitStruct);
    
    OLED_W_SCL(1);
    OLED_W_SDA(1);
}

/* I2C开始 */
static void OLED_I2C_Start(void)
{
    if (bus_status != HAL_OK) return;
    OLED_W_SDA(1);
    if (!OLED_I2C_ClockHigh()) return;
    if (OLED_R_SDA() == GPIO_PIN_RESET) { bus_status = HAL_BUSY; return; }
    OLED_W_SDA(0);
    OLED_I2C_Delay();
    OLED_W_SCL(0);
}

/* I2C停止 */
static void OLED_I2C_Stop(void)
{
    OLED_W_SDA(0);
    (void)OLED_I2C_ClockHigh();
    OLED_W_SDA(1);
    OLED_I2C_Delay();
}

static HAL_StatusTypeDef OLED_I2C_Recover(void)
{
    unsigned pulses;
    OLED_W_SDA(1);
    for (pulses = 0; pulses < 9U && OLED_R_SDA() == GPIO_PIN_RESET; pulses++) {
        OLED_W_SCL(0); OLED_I2C_Delay();
        if (!OLED_I2C_ClockHigh()) return bus_status;
    }
    OLED_I2C_Stop();
    if (OLED_R_SCL() == GPIO_PIN_RESET || OLED_R_SDA() == GPIO_PIN_RESET) bus_status = HAL_BUSY;
    return bus_status;
}

/* I2C发送一个字节 */
static void OLED_I2C_SendByte(uint8_t Byte)
{
    uint8_t i;
    if (bus_status != HAL_OK) return;
    for (i = 0; i < 8; i++)
    {
        OLED_W_SDA(!!(Byte & (0x80 >> i)));
        OLED_I2C_Delay();
        if (!OLED_I2C_ClockHigh()) { OLED_W_SCL(0); return; }
        OLED_W_SCL(0);
    }
    OLED_W_SDA(1); /* Open-drain release for the slave's ninth-clock ACK. */
    OLED_I2C_Delay();
    if (OLED_I2C_ClockHigh() && OLED_R_SDA() != GPIO_PIN_RESET) bus_status = HAL_ERROR;
    OLED_W_SCL(0);
}

/* OLED写命令 */
static void OLED_WriteCommand(uint8_t Command)
{
    if (bus_status != HAL_OK) return;
    OLED_I2C_Start();
    OLED_I2C_SendByte(0x78);
    OLED_I2C_SendByte(0x00);
    OLED_I2C_SendByte(Command);
    OLED_I2C_Stop();
}

/* OLED写数据 */
static void OLED_WriteData(uint8_t Data)
{
    if (bus_status != HAL_OK) return;
    OLED_I2C_Start();
    OLED_I2C_SendByte(0x78);
    OLED_I2C_SendByte(0x40);
    OLED_I2C_SendByte(Data);
    OLED_I2C_Stop();
}

/* OLED设置光标位置 */
static void OLED_SetCursor(uint8_t Y, uint8_t X)
{
    OLED_WriteCommand(0xB0 | Y);
    X += OLED_COLUMN_OFFSET;
    OLED_WriteCommand(0x10 | ((X & 0xF0) >> 4));
    OLED_WriteCommand(0x00 | (X & 0x0F));
}

/* OLED清屏 */
HAL_StatusTypeDef OLED_Clear(void)
{
    uint8_t i, j;
    memset(text_valid, 0, sizeof(text_valid));
    for (j = 0; j < 8 && bus_status == HAL_OK; j++)
    {
        OLED_SetCursor(j, 0);
        for(i = 0; i < 128 && bus_status == HAL_OK; i++)
        {
            OLED_WriteData(0x00);
        }
    }
    if (bus_status == HAL_OK) { memset(text_shadow, ' ', sizeof(text_shadow)); memset(text_valid, 1, sizeof(text_valid)); }
    return bus_status;
}

/* OLED显示一个字符 */
HAL_StatusTypeDef OLED_ShowChar(uint8_t Line, uint8_t Column, char Char)
{
    uint8_t i;
    if (Line < 1U || Line > 4U || Column < 1U || Column > 16U || Char < ' ' || Char > '~') return HAL_ERROR;
    if (bus_status != HAL_OK) return bus_status;
    OLED_SetCursor((Line - 1) * 2, (Column - 1) * 8);
    for (i = 0; i < 8; i++)
    {
        OLED_WriteData(OLED_F8x16[Char - ' '][i]);
    }
    OLED_SetCursor((Line - 1) * 2 + 1, (Column - 1) * 8);
    for (i = 0; i < 8; i++)
    {
        OLED_WriteData(OLED_F8x16[Char - ' '][i + 8]);
    }
    if (bus_status == HAL_OK) { text_shadow[Line - 1U][Column - 1U] = Char; text_valid[Line - 1U][Column - 1U] = 1U; }
    else memset(text_valid, 0, sizeof(text_valid));
    return bus_status;
}

HAL_StatusTypeDef OLED_ShowFrame(const OledTextFrame *frame)
{
    unsigned row, column;
    if (!frame) return HAL_ERROR;
    for (row = 0; row < 4U; row++) {
        if (frame->lines[row][16] != '\0') return HAL_ERROR;
        for (column = 0; column < 16U; column++)
            if (frame->lines[row][column] < ' ' || frame->lines[row][column] > '~') return HAL_ERROR;
    }
    if (bus_status != HAL_OK) return bus_status;
    for (row = 0; row < 4U; row++) for (column = 0; column < 16U; column++) {
        if (!text_valid[row][column] || text_shadow[row][column] != frame->lines[row][column]) {
            HAL_StatusTypeDef result = OLED_ShowChar((uint8_t)(row + 1U), (uint8_t)(column + 1U), frame->lines[row][column]);
            if (result != HAL_OK) return result;
        }
    }
    return HAL_OK;
}

/* OLED显示字符串 */
HAL_StatusTypeDef OLED_ShowString(uint8_t Line, uint8_t Column, const char *String)
{
    uint8_t i;
    if (!String || Line < 1U || Line > 4U || Column < 1U || Column > 16U) return HAL_ERROR;
    for (i = 0; String[i] != '\0'; i++)
    {
        HAL_StatusTypeDef result;
        if (i >= 17U - Column) return HAL_ERROR;
        result = OLED_ShowChar(Line, Column + i, String[i]);
        if (result != HAL_OK) return result;
    }
    return bus_status;
}

/* 次方函数 */
static uint32_t OLED_Pow(uint32_t X, uint32_t Y)
{
    uint32_t Result = 1;
    while (Y--)
    {
        Result *= X;
    }
    return Result;
}

/* OLED显示数字 */
HAL_StatusTypeDef OLED_ShowNum(uint8_t Line, uint8_t Column, uint32_t Number, uint8_t Length)
{
    uint8_t i;
    if (!Length || Length > 10U || Column < 1U || Column > 16U || Length > 17U - Column) return HAL_ERROR;
    for (i = 0; i < Length; i++)
    {
        HAL_StatusTypeDef result = OLED_ShowChar(Line, Column + i, Number / OLED_Pow(10, Length - i - 1) % 10 + '0');
        if (result != HAL_OK) return result;
    }
    return bus_status;
}

/* OLED显示有符号数 */
HAL_StatusTypeDef OLED_ShowSignedNum(uint8_t Line, uint8_t Column, int32_t Number, uint8_t Length)
{
    uint8_t i;
    uint32_t Number1;
    HAL_StatusTypeDef result;
    if (!Length || Length > 10U || Column < 1U || Column > 15U || Length > 16U - Column) return HAL_ERROR;
    if (Number >= 0)
    {
        result = OLED_ShowChar(Line, Column, '+');
        Number1 = Number;
    }
    else
    {
        result = OLED_ShowChar(Line, Column, '-');
        Number1 = 0U - (uint32_t)Number;
    }
    if (result != HAL_OK) return result;
    for (i = 0; i < Length; i++)
    {
        result = OLED_ShowChar(Line, Column + i + 1, Number1 / OLED_Pow(10, Length - i - 1) % 10 + '0');
        if (result != HAL_OK) return result;
    }
    return bus_status;
}

/* OLED显示十六进制 */
HAL_StatusTypeDef OLED_ShowHexNum(uint8_t Line, uint8_t Column, uint32_t Number, uint8_t Length)
{
    uint8_t i, SingleNumber;
    if (Line < 1U || Line > 4U || !Length || Length > 8U || Column < 1U || Column > 16U || Length > 17U - Column) return HAL_ERROR;
    for (i = 0; i < Length; i++)
    {
        SingleNumber = Number / OLED_Pow(16, Length - i - 1) % 16;
        if (SingleNumber < 10)
        {
            if (OLED_ShowChar(Line, Column + i, SingleNumber + '0') != HAL_OK) return bus_status;
        }
        else
        {
            if (OLED_ShowChar(Line, Column + i, SingleNumber - 10 + 'A') != HAL_OK) return bus_status;
        }
    }
    return bus_status;
}

/* OLED显示二进制 */
HAL_StatusTypeDef OLED_ShowBinNum(uint8_t Line, uint8_t Column, uint32_t Number, uint8_t Length)
{
    uint8_t i;
    if (!Length || Length > 16U || Column < 1U || Column > 16U || Length > 17U - Column) return HAL_ERROR;
    for (i = 0; i < Length; i++)
    {
        HAL_StatusTypeDef result = OLED_ShowChar(Line, Column + i, Number / OLED_Pow(2, Length - i - 1) % 2 + '0');
        if (result != HAL_OK) return result;
    }
    return bus_status;
}

/* OLED初始化 */
HAL_StatusTypeDef OLED_Init(void)
{
    uint32_t i, j;
    retry_tick = HAL_GetTick();
    bus_status = HAL_OK;
    memset(text_valid, 0, sizeof(text_valid));
    
    /* 上电延时 */
    for (i = 0; i < 1000; i++)
    {
        for (j = 0; j < 1000; j++);
    }
    
    OLED_I2C_Init();
    if (OLED_I2C_Recover() != HAL_OK) return bus_status;
    
    OLED_WriteCommand(0xAE);
    OLED_WriteCommand(0xD5);
    OLED_WriteCommand(0x80);
    OLED_WriteCommand(0xA8);
    OLED_WriteCommand(0x3F);
    OLED_WriteCommand(0xD3);
    OLED_WriteCommand(0x00);
    OLED_WriteCommand(0x40);
    OLED_WriteCommand(0xA1);
    OLED_WriteCommand(0xC8);
    OLED_WriteCommand(0xDA);
    OLED_WriteCommand(0x12);
    OLED_WriteCommand(0x81);
    OLED_WriteCommand(0xCF);
    OLED_WriteCommand(0xD9);
    OLED_WriteCommand(0xF1);
    OLED_WriteCommand(0xDB);
    OLED_WriteCommand(0x30);
    OLED_WriteCommand(0xA4);
    OLED_WriteCommand(0xA6);
    OLED_WriteCommand(0x8D);
    OLED_WriteCommand(0x14);
    OLED_WriteCommand(0xAF);
    
    OLED_Clear();
    
    return bus_status;
}

HAL_StatusTypeDef OLED_Service(uint32_t now)
{
    if (bus_status != HAL_OK && (uint32_t)(now - retry_tick) >= 1000U) return OLED_Init();
    return bus_status;
}

/* 其他函数 */
HAL_StatusTypeDef OLED_Fill(uint8_t fill_data)
{
    uint8_t i, j;
    memset(text_valid, 0, sizeof(text_valid));
    for (j = 0; j < 8 && bus_status == HAL_OK; j++)
    {
        OLED_SetCursor(j, 0);
        for(i = 0; i < 128 && bus_status == HAL_OK; i++)
        {
            OLED_WriteData(fill_data);
        }
    }
    return bus_status;
}

HAL_StatusTypeDef OLED_ON(void)
{
    OLED_WriteCommand(0x8D);
    OLED_WriteCommand(0x14);
    OLED_WriteCommand(0xAF);
    return bus_status;
}

HAL_StatusTypeDef OLED_OFF(void)
{
    OLED_WriteCommand(0x8D);
    OLED_WriteCommand(0x10);
    OLED_WriteCommand(0xAE);
    return bus_status;
}

HAL_StatusTypeDef OLED_ShowStr(uint8_t x, uint8_t page, const char *text, uint8_t text_size)
{
    if ((text_size != 2) || ((x % 8) != 0) || ((page % 2) != 0))
    {
        return HAL_ERROR;
    }
    return OLED_ShowString(page / 2 + 1, x / 8 + 1, text);
}
