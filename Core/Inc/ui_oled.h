/**
 * @file    ui_oled.h
 * @brief   OLED SSD1306 (128x64) user interface for Hall sensor project.
 */

#ifndef __UI_OLED_H__
#define __UI_OLED_H__

#include "hall_sensor.h"

void UI_OLED_Init(void);
void UI_OLED_ShowZeroing(void);
void UI_OLED_Update(const HallData_t *data);

#endif /* __UI_OLED_H__ */
