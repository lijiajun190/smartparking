#ifndef IO_TEST_MAIN_H
#define IO_TEST_MAIN_H
#include <stdint.h>
#include <stddef.h>
typedef struct { unsigned id; uint32_t BSRR; } GPIO_TypeDef;
typedef struct { uint32_t CSR; } RCC_TypeDef;
extern RCC_TypeDef test_rcc;
#define RCC (&test_rcc)
typedef struct { void *Instance; struct { uint32_t Prescaler, Reload; } Init; } IWDG_HandleTypeDef;
#define IWDG ((void *)4)
#define IWDG_PRESCALER_64 64U
extern GPIO_TypeDef test_motor_pins[8];
#define MOTOR_A_IN1_GPIO_Port (&test_motor_pins[0])
#define MOTOR_A_IN2_GPIO_Port (&test_motor_pins[1])
#define MOTOR_A_IN3_GPIO_Port (&test_motor_pins[2])
#define MOTOR_A_IN4_GPIO_Port (&test_motor_pins[3])
#define MOTOR_B_IN1_GPIO_Port (&test_motor_pins[4])
#define MOTOR_B_IN2_GPIO_Port (&test_motor_pins[5])
#define MOTOR_B_IN3_GPIO_Port (&test_motor_pins[6])
#define MOTOR_B_IN4_GPIO_Port (&test_motor_pins[7])
#define MOTOR_A_IN1_Pin 1U
#define MOTOR_A_IN2_Pin 2U
#define MOTOR_A_IN3_Pin 4U
#define MOTOR_A_IN4_Pin 8U
#define MOTOR_B_IN1_Pin 16U
#define MOTOR_B_IN2_Pin 32U
#define MOTOR_B_IN3_Pin 64U
#define MOTOR_B_IN4_Pin 128U
typedef enum {HAL_OK, HAL_ERROR, HAL_BUSY} HAL_StatusTypeDef;
HAL_StatusTypeDef HAL_IWDG_Init(IWDG_HandleTypeDef *);
HAL_StatusTypeDef HAL_IWDG_Refresh(IWDG_HandleTypeDef *);
void __NOP(void);
typedef struct { uint32_t remaining; } DMA_HandleTypeDef;
typedef struct { void *Instance; } UART_HandleTypeDef;
#define USART1 ((void *)1)
#define USART2 ((void *)2)
#define DMA_IT_HT 1U
#define HAL_UART_RXEVENT_IDLE 0U
#define HAL_UART_RXEVENT_TC 1U
#define __HAL_DMA_GET_COUNTER(dma) ((dma)->remaining)
#define __HAL_DMA_DISABLE_IT(dma, flag) ((void)0)
#define __HAL_UART_CLEAR_OREFLAG(uart) ((void)0)
HAL_StatusTypeDef HAL_UARTEx_ReceiveToIdle_DMA(UART_HandleTypeDef *, uint8_t *, uint16_t);
HAL_StatusTypeDef HAL_UART_DMAStop(UART_HandleTypeDef *);
HAL_StatusTypeDef HAL_UART_Transmit(UART_HandleTypeDef *, uint8_t *, uint16_t, uint32_t);
HAL_StatusTypeDef HAL_UART_Receive_IT(UART_HandleTypeDef *, uint8_t *, uint16_t);
HAL_StatusTypeDef HAL_UART_AbortReceive(UART_HandleTypeDef *);
unsigned HAL_UARTEx_GetRxEventType(UART_HandleTypeDef *);
uint32_t HAL_GetTick(void);
void HAL_Delay(uint32_t);
void Error_Handler(void);
uint32_t __get_PRIMASK(void);
uint32_t __get_IPSR(void);
void __disable_irq(void);
void __set_PRIMASK(uint32_t);
#endif
