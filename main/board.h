/*
  board.h - LilyGO T-HMI (ESP32-S3R8, 2.8" ST7789 240x320, XPT2046 touch)

  Pins from https://github.com/Xinyuan-LilyGO/T-HMI (examples/.../pins.h)

  This file is part of the VSCP (https://www.vscp.org)

  The MIT License (MIT)
  Copyright (C) 2026 Ake Hedman, the VSCP project <info@vscp.org>
*/

#pragma once

// Power
#define BOARD_PWR_EN_PIN  10 // Peripheral power (LCD, backlight, SD). High = on
#define BOARD_PWR_ON_PIN  14 // Keeps the board on when it runs on battery. High = on
#define BOARD_BAT_ADC_PIN 5

// Inputs, low when active
#define BOARD_BOOT_PIN 0  // BOOT button (held at reset: download mode)
#define BOARD_REED_PIN 21 // Reed switch, closed by a magnet

// LCD, ST7789 on an 8-bit Intel 8080 bus
#define BOARD_LCD_D0_PIN  48
#define BOARD_LCD_D1_PIN  47
#define BOARD_LCD_D2_PIN  39
#define BOARD_LCD_D3_PIN  40
#define BOARD_LCD_D4_PIN  41
#define BOARD_LCD_D5_PIN  42
#define BOARD_LCD_D6_PIN  45
#define BOARD_LCD_D7_PIN  46
#define BOARD_LCD_WR_PIN  8
#define BOARD_LCD_CS_PIN  6
#define BOARD_LCD_DC_PIN  7
#define BOARD_LCD_RST_PIN -1
#define BOARD_LCD_BL_PIN  38

#define BOARD_LCD_PCLK_HZ (10 * 1000 * 1000)

// The panel is 240x320 portrait. It is used in landscape.
#define BOARD_LCD_H_RES 320
#define BOARD_LCD_V_RES 240

// Resistive touch, XPT2046 on SPI
#define BOARD_TOUCH_SCLK_PIN 1
#define BOARD_TOUCH_MISO_PIN 4
#define BOARD_TOUCH_MOSI_PIN 3
#define BOARD_TOUCH_CS_PIN   2
#define BOARD_TOUCH_IRQ_PIN  9

// SD card, SDMMC 1-bit
#define BOARD_SD_CLK_PIN 12
#define BOARD_SD_CMD_PIN 11
#define BOARD_SD_D0_PIN  13
