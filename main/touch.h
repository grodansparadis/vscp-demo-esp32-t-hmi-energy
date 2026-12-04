/*
  touch.h - XPT2046 resistive touch of the T-HMI

  The screen position is calculated from the raw touch values with an
  affine transform, set by a three point calibration:

    x = m[0] * raw_x + m[1] * raw_y + m[2]
    y = m[3] * raw_x + m[4] * raw_y + m[5]

  This handles any rotation and mirroring. The calibration is saved in NVS.

  This file is part of the VSCP (https://www.vscp.org)

  The MIT License (MIT)
  Copyright (C) 2026 Ake Hedman, the VSCP project <info@vscp.org>
*/

#pragma once

#include <stdbool.h>

#include <esp_err.h>
#include <lvgl.h>

/**
 * @brief Start the SPI bus of the touch controller and load the calibration
 */
esp_err_t touch_init(void);

/**
 * @brief Add the touch screen as an LVGL pointer. Call with the LVGL lock.
 */
void touch_add_to_lvgl(lv_display_t *disp);

/**
 * @brief Read the raw touch position (0-4095)
 * @return False if the screen is not touched
 */
bool touch_read_raw(int *raw_x, int *raw_y);

/**
 * @brief Calculate and save a calibration from three points
 * @param screen Screen positions {x0, y0, x1, y1, x2, y2}
 * @param raw Raw positions touched at them, same order
 * @return False if the points can't be used (on a line, too close)
 */
bool touch_calibrate(const int screen[6], const int raw[6]);

/**
 * @brief Go back to the default calibration (not saved)
 */
void touch_default_calibration(void);

/**
 * @brief The calibration in use: x = c[0]*rx + c[1]*ry + c[2], y = c[3]*rx + c[4]*ry + c[5]
 */
void touch_get_calibration(float cal[6]);

/**
 * @brief Use a calibration (from config.json). It is not saved.
 */
void touch_set_calibration(const float cal[6]);
