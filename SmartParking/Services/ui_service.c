#include "ui_service.h"
#include "parking_ui.h"
#include "bsp_oled.h"
#include "bsp_sensors.h"
#include "health_watch.h"
#include "cmsis_os.h"
#define UI_EVENT_HOLD_MS 1000U

void ui_service_task(void *argument)
{
  AppEvent event;
  ParkingStatus snapshot;
  AppEventType last_event = APP_EVENT_NONE;

  uint32_t sensor_state;
  uint32_t last_sensor_state = 0U;
  uint32_t last_event_tick = 0U;
  uint32_t last_render_tick = 0U;
  uint8_t display_dirty = 1U;
  ParkingState last_parking_state = PARK_FAULT;

  osMessageQueueId_t queue = argument;

  last_sensor_state = sensor_read_all();

  for(;;)
  {
    health_beat(HEALTH_UI, HAL_GetTick());
    /* 等待最多 100ms 事件
     * 如果没有事件，也会继续执行下面的周期刷新 */
    if(osMessageQueueGet(queue, &event, NULL, 100U) == osOK)

    {
      last_event = event.type;
      last_event_tick = HAL_GetTick();
      display_dirty = 1U;

    }

    sensor_state = sensor_read_all();
    if (!parking_status_read(&snapshot)) continue;
    if (snapshot.state != last_parking_state)
    {
        last_parking_state = snapshot.state;
        display_dirty = 1U;
    }

    if (sensor_state != last_sensor_state)
    {
      last_sensor_state = sensor_state;
      /*
       * 急停状态优先级高于普通传感器变化。
       */
      if ((sensor_state & SENSOR_FLAG(SENSOR_EMERGENCY)) != 0U)
      {
          last_event = APP_EVENT_EMERGENCY_ON;
      }
      else
      {
          last_event = APP_EVENT_SENSOR_CHANGED;
      }

      last_event_tick = HAL_GetTick();
      display_dirty = 1U;
    }

    /*
     * 急停未激活时，临时事件显示超过 1 秒后恢复为 OK。
     * 急停状态不在这里清除，由当前传感器状态决定。
     */
    if (((sensor_state & SENSOR_FLAG(SENSOR_EMERGENCY)) == 0U) &&
        (last_event != APP_EVENT_NONE) &&
        ((HAL_GetTick() - last_event_tick) >= UI_EVENT_HOLD_MS))
    {
        last_event = APP_EVENT_NONE;
        display_dirty = 1U;
    }

    if (display_dirty != 0U || (uint32_t)(HAL_GetTick() - last_render_tick) >= 1000U)
    {
      OledTextFrame frame;
      if (OLED_Service(HAL_GetTick()) == HAL_OK && parking_ui_format(frame.lines, sensor_state, last_event, &snapshot))
          (void)OLED_ShowFrame(&frame);
      display_dirty = 0U;
      last_render_tick = HAL_GetTick();
    }
  }
}

