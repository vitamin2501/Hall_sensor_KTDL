/**
 * @file    ui_oled.c
 * @brief   OLED SSD1306 (128x64) rendering implementation.
 */

#include "ui_oled.h"
#include "ssd1306.h"
#include "ssd1306_fonts.h"
#include <stdio.h>

void UI_OLED_Init(void)
{
    ssd1306_Init();
    ssd1306_Fill(Black);
    ssd1306_SetCursor(10, 14);
    ssd1306_WriteString("HALL SS495A", Font_7x10, White);
    ssd1306_SetCursor(18, 30);
    ssd1306_WriteString("STM32F411", Font_7x10, White);
    ssd1306_SetCursor(22, 46);
    ssd1306_WriteString("KTDL - HUST", Font_6x8, White);
    ssd1306_UpdateScreen();
}

void UI_OLED_ShowZeroing(void)
{
    ssd1306_Fill(Black);
    ssd1306_SetCursor(10, 16);
    ssd1306_WriteString("AUTO ZERO...", Font_7x10, White);
    ssd1306_SetCursor(8, 34);
    ssd1306_WriteString("Giu B = 0 (khong", Font_6x8, White);
    ssd1306_SetCursor(14, 44);
    ssd1306_WriteString("dua nam cham)", Font_6x8, White);
    ssd1306_UpdateScreen();
}

void UI_OLED_Update(const HallData_t *data)
{
    if (data == NULL) {
        return;
    }

    char line[32];
    char num[16];
    char num2[16];

    ssd1306_Fill(Black);

    /* ---- Row 1: Header + Polarity / SAT / HOLD badge ---- */
    ssd1306_SetCursor(0, 1);
    ssd1306_WriteString("SS495A", Font_7x10, White);

    if (data->paused) {
        ssd1306_FillRectangle(84, 0, 127, 10, White);
        ssd1306_SetCursor(90, 2);
        ssd1306_WriteString("HOLD", Font_6x8, Black);
    } else if (data->saturated) {
        ssd1306_FillRectangle(84, 0, 127, 10, White);
        ssd1306_SetCursor(89, 2);
        ssd1306_WriteString("SAT!", Font_6x8, Black);
    } else if (data->b_gauss > 1.0f) {
        ssd1306_SetCursor(80, 1);
        ssd1306_WriteString("POLE:S", Font_7x10, White);
    } else if (data->b_gauss < -1.0f) {
        ssd1306_SetCursor(80, 1);
        ssd1306_WriteString("POLE:N", Font_7x10, White);
    } else {
        ssd1306_SetCursor(80, 1);
        ssd1306_WriteString("POLE:0", Font_7x10, White);
    }

    ssd1306_Line(0, 11, 127, 11, White);

    /* ---- Row 2: Main value in mT (Font 11x18) ---- */
    HallSensor_FormatFixed(num, sizeof(num), data->b_mt, 2, 1);
    snprintf(line, sizeof(line), "%smT", num);
    ssd1306_SetCursor(4, 15);
    ssd1306_WriteString(line, Font_11x18, White);

    /* ---- Row 3: Value in Gauss + random noise (sigma) ---- */
    HallSensor_FormatFixed(num, sizeof(num), data->b_gauss, 1, 1);
    HallSensor_FormatFixed(num2, sizeof(num2), data->sigma_raw_g, 1, 0);
    snprintf(line, sizeof(line), "%sG s:%s", num, num2);
    ssd1306_SetCursor(2, 35);
    ssd1306_WriteString(line, Font_7x10, White);

    /* ---- Row 4: Centered bargraph (+/-670 G) ---- */
    const int x_left = 2;
    const int x_right = 125;
    const int x_center = 64;
    const int y_top = 46;
    const int y_bot = 52;
    const int half_span = 60;

    ssd1306_DrawRectangle((uint8_t)x_left, (uint8_t)y_top, (uint8_t)x_right, (uint8_t)y_bot, White);
    ssd1306_Line((uint8_t)x_center, (uint8_t)(y_top - 1), (uint8_t)x_center, (uint8_t)(y_bot + 1), White);

    float ratio = data->b_gauss / HALL_RANGE_GAUSS;
    if (ratio > 1.0f)  ratio = 1.0f;
    if (ratio < -1.0f) ratio = -1.0f;

    int bar_len = (int)(ratio * (float)half_span);
    if (bar_len > 0) {
        ssd1306_FillRectangle((uint8_t)x_center, (uint8_t)(y_top + 1),
                              (uint8_t)(x_center + bar_len), (uint8_t)(y_bot - 1), White);
    } else if (bar_len < 0) {
        ssd1306_FillRectangle((uint8_t)(x_center + bar_len), (uint8_t)(y_top + 1),
                              (uint8_t)x_center, (uint8_t)(y_bot - 1), White);
    }

    /* ---- Row 5: Bottom voltage diagnostics ---- */
    HallSensor_FormatFixed(num, sizeof(num), data->vout_v, 2, 0);
    if (data->vs_clipped) {
        snprintf(line, sizeof(line), "Vo:%sV Vs:CLIP", num);
    } else {
        HallSensor_FormatFixed(num2, sizeof(num2), data->vs_v, 2, 0);
        snprintf(line, sizeof(line), "Vo:%sV Vs:%sV", num, num2);
    }
    ssd1306_SetCursor(2, 56);
    ssd1306_WriteString(line, Font_6x8, White);

    ssd1306_UpdateScreen();
}
