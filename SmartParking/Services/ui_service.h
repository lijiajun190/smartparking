#ifndef UI_SERVICE_H
#define UI_SERVICE_H
/* argument is the existing UiTask event queue; UiTask remains the sole OLED owner. */
void ui_service_task(void *argument);
#endif
