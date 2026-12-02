/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * File Name          : freertos.c
  * Description        : Code for freertos applications
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */

/* Includes ------------------------------------------------------------------*/
#include "FreeRTOS.h"
#include "task.h"
#include "main.h"
#include "cmsis_os.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include <stdio.h>
#include "app_events.h"
#include "bsp_oled.h"
#include "bsp_buzzer.h"
#include "bsp_keys.h"
#include "bsp_sensors.h"
#include "ui_service.h"
#include "rfid_service.h"
#include <stdint.h>
#include <string.h>
#include "bsp_stepper.h"
#include "parking_fsm.h"
#include "parking_store.h"
#include "motion_config.h"
#include "health_watch.h"
#include "bsp_watchdog.h"
#include "bsp_clock.h"
#include "bsp_console.h"
#include "parking_service.h"
#include "parking_status.h"
#include "slot_inputs.h"
#include "app_config.h"
#if APP_ENABLE_OTA
#include "ota_app.h"
#endif
#if APP_ENABLE_GATEWAY
#include "gateway_link.h"
#endif
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */


/* 运动命令类型枚举 */
typedef enum
{
    MOTION_CMD_MOVE = 0,  // 移动指定步数
    MOTION_CMD_HOME,      // 回零
    MOTION_CMD_RECOVER_HOME, // 清除锁存后受控回零
    MOTION_CMD_STOP       // 立即停止
} MotionCommandType;

/* 运动命令结构体 */
typedef struct
{
    MotionCommandType type;  // 命令类型
    MotorID motor;           // 目标电机
    uint32_t steps;          // 步数（MOVE命令使用）
    MotorDirection direction; // 方向（MOVE命令使用）
    uint32_t command_id;
} MotionCommand;

static volatile uint8_t motion_active = 0U;
/* 可在调试器观察；UI丢帧由周期快照刷新兜底，业务丢事件则锁止。 */
volatile uint32_t app_parking_event_drops;
volatile uint32_t app_ui_event_drops;

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
/* USER CODE BEGIN Variables */

/* 仅 ParkingTask 修改；其他任务读取 parking_status_read() 的副本。 */
static ParkingContext g_parking_context;

/*应用事件队列*/
osMessageQueueId_t parkingEventQueueHandle;  // ParkingTask 业务队列
osMessageQueueId_t uiEventQueueHandle;       // UiTask 显示队列


osMessageQueueId_t motionQueueHandle;
osThreadId_t motionTaskHandle;

/*三个基础任务句柄*/
osThreadId_t uiTaskHandle;
osThreadId_t inputTaskHandle;
osThreadId_t safetyTaskHandle;
osThreadId_t rfidTaskHandle;
osThreadId_t parkingTaskHandle;

/* USER CODE END Variables */
/* Definitions for defaultTask */
osThreadId_t defaultTaskHandle;
const osThreadAttr_t defaultTask_attributes = {
  .name = "defaultTask",
  .stack_size = 128 * 4,
  .priority = (osPriority_t) osPriorityNormal,
};

/* Private function prototypes -----------------------------------------------*/
/* USER CODE BEGIN FunctionPrototypes */

/* 任务属性定义 */
const osThreadAttr_t uiTask_attributes = {
  .name = "UiTask",
  .stack_size = 512 * 4,
  .priority = (osPriority_t) osPriorityLow,
};

const osThreadAttr_t inputTask_attributes = {
  .name = "InputTask",
  .stack_size = 256 * 4,
  .priority = (osPriority_t) osPriorityNormal,
};

const osThreadAttr_t safetyTask_attributes = {
  .name = "SafetyTask",
  .stack_size = 256 * 4,
  .priority = (osPriority_t) osPriorityHigh,
};

const osThreadAttr_t rfidTask_attributes = {
  .name = "RfidTask",
  .stack_size = 512 * 4,
  .priority = (osPriority_t) osPriorityNormal,
};

const osThreadAttr_t motionTask_attributes = {
  .name = "MotionTask",
  .stack_size = 512 * 4,
  .priority = (osPriority_t) osPriorityNormal1,  // 介于 Normal 和 High 之间
};

const osThreadAttr_t parkingTask_attributes = {
  .name = "ParkingTask",
  .stack_size = 1024 * 4,
  .priority = (osPriority_t) osPriorityNormal,
};

/* 函数原型声明 */

static void StartInputTask(void *argument);
static void StartSafetyTask(void *argument);
static void StartMotionTask(void *argument);
static void StartParkingTask(void *argument);

static void app_post_event(AppEventType type, uint32_t value);
static void app_post_card_event(const uint8_t *uid);
static void app_deliver_event(const AppEvent *event);
static void app_post_motion_event(AppEventType type, const MotionCommand *command);
static uint8_t parking_save_context(const ParkingContext *context);
static uint8_t parking_motion_idle(void);
static void parking_print_diagnostics(void);

static uint8_t parking_request_motion(ParkingMotionType type, MotorID motor,
                                   uint32_t steps,
                                   MotorDirection direction, uint32_t command_id);
/* USER CODE END FunctionPrototypes */

void StartDefaultTask(void *argument);

void MX_FREERTOS_Init(void); /* (MISRA C 2004 rule 8.1) */

/* Hook prototypes */
void vApplicationStackOverflowHook(xTaskHandle xTask, signed char *pcTaskName);

/* USER CODE BEGIN 4 */
void vApplicationStackOverflowHook(xTaskHandle xTask, signed char *pcTaskName)
{
   (void)xTask; (void)pcTaskName;
   bsp_runtime_panic();
   /* Run time stack overflow checking is performed if
   configCHECK_FOR_STACK_OVERFLOW is defined to 1 or 2. This hook function is
   called if a stack overflow is detected. */
}
/* USER CODE END 4 */

/**
  * @brief  FreeRTOS initialization
  * @param  None
  * @retval None
  */
void MX_FREERTOS_Init(void) {
  /* USER CODE BEGIN Init */
  health_init(HAL_GetTick());
  bsp_console_init();

  /* 系统启动横幅 */
  printf("\r\n");
  printf("========================================\r\n");
  printf("  STM32F4 Smart Parking System v1.0\r\n");
  printf("========================================\r\n");
  printf("[INIT] System clock: %lu MHz\r\n", SystemCoreClock / 1000000);
  printf("[INIT] FreeRTOS initialization...\r\n");

  /* USER CODE END Init */

  /* USER CODE BEGIN RTOS_MUTEX */
  /* 蜂鸣器采用非阻塞请求，由 defaultTask 统一执行，无需互斥锁。 */
  /* add mutexes, ... */
  /* USER CODE END RTOS_MUTEX */

  /* USER CODE BEGIN RTOS_SEMAPHORES */
  /* add semaphores, ... */
  /* USER CODE END RTOS_SEMAPHORES */

  /* USER CODE BEGIN RTOS_TIMERS */
  /* start timers, add new ones, ... */
  /* USER CODE END RTOS_TIMERS */

  /* USER CODE BEGIN RTOS_QUEUES */
  
  /*
   * 创建停车业务事件队列。
   * 
   * 该队列专属于 ParkingTask，保存所有业务相关事件：
   * - 刷卡事件（含完整 UID）
   * - 按键事件（存车/取车/缴费确认）
   * - 运动完成/故障事件
   * - 急停事件
   * 
   * 队列长度 16：足够缓存短时间内的多个事件。
   */
  parkingEventQueueHandle = osMessageQueueNew(16, sizeof(AppEvent), NULL);

  if (parkingEventQueueHandle == NULL)
  {
    Error_Handler();
  }

  /*
   * 创建 UI 显示事件队列。
   * 
   * 该队列专属于 UiTask，只用于驱动 OLED 显示更新。
   * UiTask 不参与业务决策，只负责显示当前状态快照。
   * 
   * 队列长度 8：UI 刷新不需要保留完整历史，只显示最新状态。
   */
  uiEventQueueHandle = osMessageQueueNew(8, sizeof(AppEvent), NULL);

  if (uiEventQueueHandle == NULL)
  {
    Error_Handler();
  }
  /*
 * 所有电机控制请求统一进入该队列。
 * 只有 MotionTask 可以直接调用步进电机驱动。
 */
motionQueueHandle = osMessageQueueNew(8U, sizeof(MotionCommand), NULL);

if (motionQueueHandle == NULL)
{
    Error_Handler();
}
  /* add queues, ... */
  /* USER CODE END RTOS_QUEUES */

  /* Create the thread(s) */
  /* creation of defaultTask */
  defaultTaskHandle = osThreadNew(StartDefaultTask, NULL, &defaultTask_attributes);

  /* USER CODE BEGIN RTOS_THREADS */
  //OLED显示任务
  uiTaskHandle = osThreadNew(ui_service_task, uiEventQueueHandle, &uiTask_attributes);

  //按键扫描任务
  inputTaskHandle = osThreadNew(StartInputTask, NULL, &inputTask_attributes);

  //安全监控任务
  safetyTaskHandle = osThreadNew(StartSafetyTask, NULL, &safetyTask_attributes);

  static const RfidServiceConfig rfid_config = { .post_card = app_post_card_event };
  rfidTaskHandle = osThreadNew(rfid_service_task, (void *)&rfid_config, &rfidTask_attributes);

  // 步进电机控制任务
  motionTaskHandle = osThreadNew(StartMotionTask, NULL, &motionTask_attributes);

  // 停车业务任务
  parkingTaskHandle = osThreadNew(StartParkingTask, NULL, &parkingTask_attributes);

  if ((defaultTaskHandle == NULL) || (uiTaskHandle == NULL) || (inputTaskHandle == NULL) ||
      (safetyTaskHandle == NULL) || (motionTaskHandle == NULL) ||
      (parkingTaskHandle == NULL) || (rfidTaskHandle == NULL) ||
      !parking_service_init(parking_motion_idle, parking_print_diagnostics))
  {
    Error_Handler();
  }

  printf("[INIT] All tasks created successfully\r\n");
#if APP_ENABLE_GATEWAY
  if (!gateway_link_init()) Error_Handler();
#endif
  printf("[INIT] System ready, scheduler starting...\r\n");
  printf("========================================\r\n\r\n");

  /* add threads, ... */
  /* USER CODE END RTOS_THREADS */

  /* USER CODE BEGIN RTOS_EVENTS */
  /* add events, ... */
  /* USER CODE END RTOS_EVENTS */

}

/* USER CODE BEGIN Header_StartDefaultTask */
/**
  * @brief  Function implementing the defaultTask thread.
  * @param  argument: Not used
  * @retval None
  */
/* USER CODE END Header_StartDefaultTask */
void StartDefaultTask(void *argument)
{
  /* USER CODE BEGIN StartDefaultTask */
  uint32_t last_health_tick = HAL_GetTick();
  (void)argument;
  /* Infinite loop */
  for(;;)
  {
    uint32_t now = HAL_GetTick();
    if (buzzer_process(now) != HAL_OK) bsp_runtime_panic();
    if ((uint32_t)(now - last_health_tick) >= 100U) {
        last_health_tick = now;
        if (!health_check(now)) bsp_runtime_panic();
        bsp_watchdog_refresh();
    }
    osDelay(5U);
  }
  /* USER CODE END StartDefaultTask */
}

/* Private application code --------------------------------------------------*/
/* USER CODE BEGIN Application */

/**
 * @brief  向业务队列和 UI 队列同时投递事件
 * @param  type 事件类型
 * @param  value 事件附加值
 * @note   所有生产者统一调用此函数
 */
/* 所有队列发送统一检查。业务队列满时不能假装动作已受理。 */
static void app_deliver_event(const AppEvent *event)
{
    if (parkingEventQueueHandle == NULL ||
        osMessageQueuePut(parkingEventQueueHandle, event, 0U, 0U) != osOK) {
        taskENTER_CRITICAL();
        app_parking_event_drops++;
        taskEXIT_CRITICAL();
        stepper_request_stop(MOTOR_FAULT_COMMAND);
    }
    if (uiEventQueueHandle == NULL ||
        osMessageQueuePut(uiEventQueueHandle, event, 0U, 0U) != osOK) {
        taskENTER_CRITICAL();
        app_ui_event_drops++;
        taskEXIT_CRITICAL();
    }
}

static void app_post_event(AppEventType type, uint32_t value)
{
    AppEvent event = {0};
    event.tick = HAL_GetTick();
    event.type = type;
    event.value = value;
    app_deliver_event(&event);
}

static void app_post_motion_event(AppEventType type, const MotionCommand *command)
{
    AppEvent event = {0};
    event.tick = HAL_GetTick();
    event.type = type;
    event.value = (uint32_t)command->motor;
    event.command_id = command->command_id;
    /* 显式转换，避免两套枚举日后调整顺序导致完成事件无法匹配。 */
    switch (command->type) {
        case MOTION_CMD_MOVE: event.command_type = PARK_MOTION_MOVE; break;
        case MOTION_CMD_HOME: event.command_type = PARK_MOTION_HOME; break;
        case MOTION_CMD_RECOVER_HOME: event.command_type = PARK_MOTION_RECOVER_HOME; break;
        default: event.command_type = UINT32_MAX; break;
    }
    app_deliver_event(&event);
}

static void app_post_card_event(const uint8_t *uid)
{
    AppEvent event = {0};
    if (!uid) return;
    event.tick = HAL_GetTick();
    event.type = APP_EVENT_CARD_DETECTED;
    memcpy(event.uid, uid, 4U);
    app_deliver_event(&event);
}

//按键扫描任务，每10ms扫描一次PA0，并消抖
static void StartInputTask(void *argument)
{
  KeyId key_id;
  KeyEvent key_event;
  AppEventType app_event_type;

  (void)argument;

  for(;;)
  {
    key_event = key_scan_all(&key_id);
    health_beat(HEALTH_INPUT, HAL_GetTick());
    app_event_type = APP_EVENT_NONE;

    switch (key_event)
    {
      case KEY_EVENT_PRESS:
      app_event_type = APP_EVENT_KEY_PRESS;
      (void)buzzer_beep_short();
      break;

      case KEY_EVENT_RELEASE:
      app_event_type = APP_EVENT_KEY_RELEASE;
      break;

      case KEY_EVENT_LONG_PRESS:
      app_event_type = APP_EVENT_KEY_LONG_PRESS;
      (void)buzzer_beep_done();
      break;

      default:
      break;
    }

    if (app_event_type != APP_EVENT_NONE)
    {
      app_post_event(app_event_type, (uint32_t)key_id);
    }

    osDelay(KEY_SCAN_PERIOD_MS);
  }
}


/**
 * @brief  步进电机控制任务
 * @param  argument 未使用
 * @note   任务职责:
 *         1. 这是唯一负责提交/等待运动段的任务，TIM3 ISR 负责换相
 *         2. 从运动命令队列接收命令（MOVE/HOME/STOP）
 *         3. 等待定时器驱动的运动段，检查换相进展与命令超时
 *         4. 检查运动结果并发布事件
 *         5. 确保其他任务不直接调用 stepper_xxx 函数
 */
static void StartMotionTask(void *argument)
{
    MotionCommand command;
    (void)argument;
    for (;;)
    {
        health_beat(HEALTH_MOTION, HAL_GetTick());
        stepper_service_stop();
        if (osMessageQueueGet(motionQueueHandle, &command, NULL, 10U) != osOK)
            continue;
        motion_active = 1U;
        /* 恢复入队后若再次发生急停，也必须拒绝，不能在这里再次清锁。 */
        if (stepper_get_fault() == MOTOR_FAULT_NONE)
        {
            switch (command.type)
            {
                case MOTION_CMD_MOVE:
                    stepper_move_steps(command.motor, command.steps, command.direction);
                    break;
                case MOTION_CMD_HOME:
                case MOTION_CMD_RECOVER_HOME:
                    stepper_home(command.motor);
                    break;
                case MOTION_CMD_STOP:
                    stepper_stop(command.motor);
                    break;
                default:
                    stepper_request_stop(MOTOR_FAULT_COMMAND);
                    break;
            }
        }
        stepper_service_stop();
        MotorFault fault = stepper_get_fault();
        if (fault == MOTOR_FAULT_NONE &&
            stepper_get_status(command.motor) == MOTOR_IDLE &&
            (command.type == MOTION_CMD_MOVE ||
             ((command.type == MOTION_CMD_HOME || command.type == MOTION_CMD_RECOVER_HOME) &&
              stepper_is_homed(command.motor))))
        {
            app_post_motion_event(APP_EVENT_MOTION_DONE, &command);
        }
        else
        {
            printf("[MOTION] Fault motor=%d, reason=%d\r\n", command.motor, fault);
            app_post_motion_event(fault == MOTOR_FAULT_TIMEOUT ?
                           APP_EVENT_MOTION_TIMEOUT : APP_EVENT_MOTION_FAULT,
                           &command);
        }
        /* 完成事件发布后再允许恢复，避免旧完成事件跨越恢复边界。 */
        motion_active = 0U;
    }
}

//安全监控；轮询急停，避免依赖EXTI2；读取传感器变化位图；急停时打开蜂鸣器；急停结束后关闭蜂鸣器
static void StartSafetyTask(void *argument)
{
    uint8_t emergency_active;
    uint8_t emergency_previous = 0U;
    uint32_t changed_flags;

    (void)argument;

    //保存当前任务的原生Free RTOS句柄
    sensor_set_notify_task((void *)xTaskGetCurrentTaskHandle());

    for (; ;) 
    {
      //即使EXTI2没有触发，也通过轮询保证急停可用
      health_beat(HEALTH_SAFETY, HAL_GetTick());
      emergency_active = sensor_emergency_active();
      if (emergency_active != 0U)
          stepper_request_stop(MOTOR_FAULT_EMERGENCY);

      if((emergency_active != 0U) && (emergency_previous == 0U))
      {
        emergency_previous = 1U;
        (void)buzzer_on();
        app_post_event(APP_EVENT_EMERGENCY_ON, 1U);
      }
      else if((emergency_active == 0U) && (emergency_previous != 0U))
      {
        emergency_previous = 0U;
        (void)buzzer_off();
        app_post_event(APP_EVENT_EMERGENCY_OFF, 0U);
      }
      //读取并清除EXTI变化位图
      changed_flags = sensor_take_changed_flags();

      /*
       * 急停由上面的 emergency_active 逻辑单独处理，
       * 不再把急停变化作为普通传感器事件发送，
       * 避免 SENSOR_CHANGED 覆盖急停事件。
       */
      changed_flags &= ~SENSOR_FLAG(SENSOR_EMERGENCY);

      if(changed_flags != 0U)
      {
        app_post_event(APP_EVENT_SENSOR_CHANGED, changed_flags);
      }

      //使用任务通知实现20ms周期等待；如果EXTI中断发生，任务会被提前唤醒
      (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(20U));
    }
}    

/**
 * @brief  停车业务任务
 * @param  argument 未使用
 * @note   维护停车状态机，处理刷卡、按键和运动事件
 */
static void StartParkingTask(void *argument)
{
    AppEvent event;
    ParkingSnapshot snapshot;
    ParkingStoreResult loaded;
    uint8_t i;
    (void)argument;
    if (!slot_inputs_init(NULL)) bsp_runtime_panic();
    parking_init(&g_parking_context);
    g_parking_context.persist = parking_save_context;
    g_parking_context.clock = bsp_clock_now;
    g_parking_context.notice = parking_service_notice;
    bsp_console_init();
    printf("[CONSOLE] 115200 8N1; HELP for commands; local PAY confirms payment\r\n");
    loaded = parking_store_load(&snapshot);
    health_beat(HEALTH_PARKING, HAL_GetTick());
    if (loaded == PARK_STORE_OK) {
        for (i = 0U; i < PARKING_SLOT_COUNT; i++) {
            g_parking_context.slots[i].occupied = (uint8_t)snapshot.slots[i].occupied;
            memcpy(g_parking_context.slots[i].uid, snapshot.slots[i].uid, 4U);
            g_parking_context.slots[i].start_tick = HAL_GetTick();
            g_parking_context.slots[i].start_epoch = snapshot.slots[i].start_epoch;
            g_parking_context.slots[i].time_uncertain = snapshot.slots[i].occupied &&
                (!bsp_clock_now() || !snapshot.slots[i].start_epoch ||
                 bsp_clock_now() < snapshot.slots[i].start_epoch);
        }
        g_parking_context.pending = (uint8_t)snapshot.pending;
        g_parking_context.selected_slot = (uint8_t)snapshot.selected_slot;
        memcpy(g_parking_context.current_uid, snapshot.uid, 4U);
        if (snapshot.pending) g_parking_context.reconcile_required = 1U;
    } else if (loaded == PARK_STORE_ERROR) {
        g_parking_context.storage_fault = 1U;
        g_parking_context.reconcile_required = 1U;
    }
    slot_inputs_sample_local(HAL_GetTick());
    if (!parking_inputs_match_records(&g_parking_context))
        g_parking_context.reconcile_required = 1U;
    /* No initial empty record is written until required inputs confirm it. */
    if (loaded == PARK_STORE_EMPTY && !g_parking_context.reconcile_required &&
        !parking_save_context(&g_parking_context)) {
        g_parking_context.storage_fault = g_parking_context.reconcile_required = 1U;
    }
#if APP_ENABLE_OTA
    ota_app_start(&g_parking_context);
#endif
    if (g_parking_context.maintenance) {
        /* Persistent OTA hold always precedes automatic startup homing. */
    } else if (g_parking_context.reconcile_required || !motion_config_valid()) {
        AppEvent fault_event = { .type = APP_EVENT_MOTION_FAULT };
        parking_handle_event(&g_parking_context, &fault_event, parking_request_motion);
    } else {
        parking_begin_home(&g_parking_context, parking_request_motion, 0U);
    }
    printf("[PARKING] startup state=%u check=%u data=%u; STATUS for details\r\n",
        g_parking_context.state, g_parking_context.reconcile_required, g_parking_context.storage_fault);
    parking_status_publish(&g_parking_context, HAL_GetTick());

    for (;;)
    {
        osStatus_t status = osMessageQueueGet(parkingEventQueueHandle, &event, NULL, 20U);
        health_beat(HEALTH_PARKING, HAL_GetTick());
        slot_inputs_sample_local(HAL_GetTick());
        parking_poll(&g_parking_context, HAL_GetTick());
        /* 锁存独立于事件队列：队列满、短急停、急停已释放都不能漏过故障。 */
        if (stepper_get_fault() != MOTOR_FAULT_NONE)
        {
            AppEvent fault_event = { .type = APP_EVENT_MOTION_FAULT };
            parking_handle_event(&g_parking_context, &fault_event, parking_request_motion);
        }
        if (status == osOK)
            parking_handle_event(&g_parking_context, &event, parking_request_motion);
        parking_service_poll(&g_parking_context, parking_request_motion);
#if APP_ENABLE_GATEWAY
        gateway_parking_poll(&g_parking_context, parking_motion_idle());
#endif
#if APP_ENABLE_OTA
        ota_app_poll(&g_parking_context, parking_motion_idle());
#endif
        parking_status_publish(&g_parking_context, HAL_GetTick());
    }
}

static uint8_t parking_motion_idle(void)
{
    return !motion_active && motionQueueHandle != NULL &&
        osMessageQueueGetCount(motionQueueHandle) == 0U &&
        stepper_get_status(MOTOR_A) != MOTOR_RUNNING &&
        stepper_get_status(MOTOR_B) != MOTOR_RUNNING;
}

/* STATUS从ParkingTask调用；栈余量单位为32位word，取历史最小值。 */
static void parking_print_diagnostics(void)
{
    RfidDiagnostics rfid;
    rfid_service_diagnostics(&rfid);
    printf("[PERIPHERAL] oled_status=%u rfid_ready=%u rfid_status=%u init=%lu init_fail=%lu read_error=%lu collision=%lu cards=%lu\r\n",
        (unsigned)OLED_Status(), rfid.ready, rfid.last_status, (unsigned long)rfid.initializations,
        (unsigned long)rfid.init_failures, (unsigned long)rfid.read_errors,
        (unsigned long)rfid.collisions, (unsigned long)rfid.cards);
#if APP_ENABLE_GATEWAY
    printf("[GATEWAY] stack_words=%lu mode=maintenance_commands USART2=115200\r\n",
        (unsigned long)gateway_stack_words());
#endif
    printf("[STACK] default=%lu safety=%lu motion=%lu parking=%lu input=%lu ui=%lu rfid=%lu words\r\n",
        (unsigned long)uxTaskGetStackHighWaterMark(defaultTaskHandle),
        (unsigned long)uxTaskGetStackHighWaterMark(safetyTaskHandle),
        (unsigned long)uxTaskGetStackHighWaterMark(motionTaskHandle),
        (unsigned long)uxTaskGetStackHighWaterMark(parkingTaskHandle),
        (unsigned long)uxTaskGetStackHighWaterMark(inputTaskHandle),
        (unsigned long)uxTaskGetStackHighWaterMark(uiTaskHandle),
        (unsigned long)uxTaskGetStackHighWaterMark(rfidTaskHandle));
    printf("[QUEUE] motion=%lu parking=%lu ui=%lu parking_drop=%lu ui_drop=%lu health_failed=0x%lx\r\n",
        (unsigned long)osMessageQueueGetCount(motionQueueHandle),
        (unsigned long)osMessageQueueGetCount(parkingEventQueueHandle),
        (unsigned long)osMessageQueueGetCount(uiEventQueueHandle),
        (unsigned long)app_parking_event_drops, (unsigned long)app_ui_event_drops,
        (unsigned long)health_failed_mask());
    printf("[RUNTIME] reset=0x%08lx health_required=0x%lx log_drop_bytes=%lu log_errors=%lu log_stack_words=%lu\r\n",
        (unsigned long)bsp_reset_flags(), (unsigned long)health_required_mask(),
        (unsigned long)bsp_console_tx_dropped(), (unsigned long)bsp_console_tx_errors(),
        (unsigned long)bsp_console_log_stack_words());
}

/* 仅ParkingTask调用；无活动/排队运动时才允许Flash擦写。
 * 同bank Flash擦除会暂停取指，因此不能与运动并发。 */
static uint8_t parking_save_context(const ParkingContext *context)
{
    ParkingSnapshot snapshot = {0};
    uint8_t i;
    if (motion_active || osMessageQueueGetCount(motionQueueHandle) != 0U ||
        stepper_get_status(MOTOR_A) == MOTOR_RUNNING ||
        stepper_get_status(MOTOR_B) == MOTOR_RUNNING) return 0U;
    if (context->storage_fault) {
        /* 写失败后的维护重试必须重新扫描，不能覆盖不确定的日志页。 */
        ParkingSnapshot previous;
        if (parking_store_load(&previous) == PARK_STORE_ERROR) return 0U;
    }
    for (i = 0U; i < PARKING_SLOT_COUNT; i++) {
        snapshot.slots[i].occupied = context->slots[i].occupied;
        memcpy(snapshot.slots[i].uid, context->slots[i].uid, 4U);
        snapshot.slots[i].start_epoch = context->slots[i].start_epoch;
    }
    snapshot.pending = context->pending;
    snapshot.selected_slot = context->selected_slot;
    memcpy(snapshot.uid, context->current_uid, 4U);
    return parking_store_save(&snapshot);
}

/**
 * @brief  运动请求回调函数（由状态机调用）
 * @param  motor 电机 ID
 * @param  steps 步数
 * @param  direction 方向
 * @note   组装运动命令并投递到运动队列
 */
static uint8_t parking_request_motion(ParkingMotionType type, MotorID motor,
                                      uint32_t steps, MotorDirection direction, uint32_t command_id)
{
    MotionCommand cmd;
    if (motionQueueHandle == NULL || (unsigned)motor >= MOTOR_COUNT || command_id == 0U ||
        (type != PARK_MOTION_MOVE && type != PARK_MOTION_HOME && type != PARK_MOTION_RECOVER_HOME) ||
        (direction != DIR_CW && direction != DIR_CCW))
    {
        stepper_request_stop(MOTOR_FAULT_COMMAND);
        return 0U;
    }
    cmd.type = type == PARK_MOTION_MOVE ? MOTION_CMD_MOVE :
               type == PARK_MOTION_RECOVER_HOME ? MOTION_CMD_RECOVER_HOME : MOTION_CMD_HOME;
    cmd.motor = motor;
    cmd.steps = steps;
    cmd.direction = direction;
    cmd.command_id = command_id;

    if (type == PARK_MOTION_RECOVER_HOME)
    {
        uint8_t accepted = 0U;
        taskENTER_CRITICAL();
        if (!motion_active && !sensor_emergency_active())
        {
            /* 清旧队列、清锁与入队作为一次恢复操作。
             * 入队后任何新急停都保持锁存，MotionTask不得再次清锁。 */
            if (osMessageQueueReset(motionQueueHandle) == osOK &&
                osMessageQueueReset(parkingEventQueueHandle) == osOK && stepper_clear_fault())
            {
                accepted = osMessageQueuePut(motionQueueHandle, &cmd, 0U, 0U) == osOK;
                if (!accepted)
                    stepper_request_stop(MOTOR_FAULT_COMMAND);
            }
        }
        taskEXIT_CRITICAL();
        return accepted;
    }
    if (stepper_get_fault() != MOTOR_FAULT_NONE || sensor_emergency_active())
        return 0U;
    if (osMessageQueuePut(motionQueueHandle, &cmd, 0U, 0U) != osOK)
    {
        stepper_request_stop(MOTOR_FAULT_COMMAND);
        return 0U;
    }
    return 1U;
}

/* USER CODE END Application */

