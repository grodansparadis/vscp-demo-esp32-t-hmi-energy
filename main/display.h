/*
  display.h - ST7789 LCD of the T-HMI with LVGL

  This file is part of the VSCP (https://www.vscp.org)

  The MIT License (MIT)
  Copyright (C) 2026 Ake Hedman, the VSCP project <info@vscp.org>
*/

#pragma once

#include <lvgl.h>

/**
 * @brief Power the board, start the LCD and LVGL. The backlight is off.
 * @return LVGL display
 */
lv_display_t *display_init(void);

/**
 * @brief Set the backlight
 * @param percent 0-100
 */
void display_backlight(int percent);
