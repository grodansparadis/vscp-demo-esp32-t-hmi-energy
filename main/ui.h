/*
  ui.h - Screens of the energy display (LVGL)

  All functions must be called with the LVGL lock (lvgl_port_lock).

  This file is part of the VSCP (https://www.vscp.org)

  The MIT License (MIT)
  Copyright (C) 2026 Ake Hedman, the VSCP project <info@vscp.org>
*/

#pragma once

#include <lvgl.h>

/**
 * @brief Set the theme and show the VSCP logo
 */
void ui_show_splash(lv_display_t *disp);

/**
 * @brief Show the main screen (tabs with the readings)
 */
void ui_show_main(void);

/**
 * @brief Show the touch calibration. The main screen is shown when done.
 */
void ui_show_calibration(void);

/**
 * @brief Show the Wi-Fi setup (scan, choose a network, password)
 */
void ui_show_wifi(void);

/**
 * @brief Show the settings screen (alarms, event source, time...). Back goes to the main screen.
 */
void ui_show_settings(void);

/**
 * @brief Backlight in percent, saved in NVS
 */
int ui_saved_brightness(void);
