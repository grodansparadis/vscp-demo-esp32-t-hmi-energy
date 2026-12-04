/*
  display.c - ST7789 LCD of the T-HMI with LVGL

  The panel is on an 8-bit Intel 8080 bus. It is turned to landscape
  (320x240) in the panel (swap x/y and mirror y), as in the LilyGO
  examples.

  This file is part of the VSCP (https://www.vscp.org)

  The MIT License (MIT)
  Copyright (C) 2026 Ake Hedman, the VSCP project <info@vscp.org>
*/

#include <driver/gpio.h>
#include <driver/ledc.h>
#include <esp_err.h>
#include <esp_lcd_io_i80.h>
#include <esp_lcd_panel_io.h>
#include <esp_lcd_panel_ops.h>
#include <esp_lcd_panel_st7789.h>
#include <esp_log.h>
#include <esp_lvgl_port.h>

#include "board.h"
#include "display.h"

static const char *TAG = "display";

#define BL_LEDC_TIMER   LEDC_TIMER_0
#define BL_LEDC_CHANNEL LEDC_CHANNEL_0

static void
power_on(void)
{
  gpio_config_t io = {
    .pin_bit_mask = (1ULL << BOARD_PWR_EN_PIN) | (1ULL << BOARD_PWR_ON_PIN),
    .mode         = GPIO_MODE_OUTPUT,
  };
  gpio_config(&io);
  gpio_set_level(BOARD_PWR_ON_PIN, 1);
  gpio_set_level(BOARD_PWR_EN_PIN, 1);
}

static void
backlight_init(void)
{
  ledc_timer_config_t timer = {
    .speed_mode      = LEDC_LOW_SPEED_MODE,
    .duty_resolution = LEDC_TIMER_10_BIT,
    .timer_num       = BL_LEDC_TIMER,
    .freq_hz         = 5000,
    .clk_cfg         = LEDC_AUTO_CLK,
  };
  ESP_ERROR_CHECK(ledc_timer_config(&timer));
  ledc_channel_config_t channel = {
    .gpio_num   = BOARD_LCD_BL_PIN,
    .speed_mode = LEDC_LOW_SPEED_MODE,
    .channel    = BL_LEDC_CHANNEL,
    .timer_sel  = BL_LEDC_TIMER,
    .duty       = 0,
  };
  ESP_ERROR_CHECK(ledc_channel_config(&channel));
}

void
display_backlight(int percent)
{
  if (percent < 0) {
    percent = 0;
  }
  if (percent > 100) {
    percent = 100;
  }
  ledc_set_duty(LEDC_LOW_SPEED_MODE, BL_LEDC_CHANNEL, (1023 * percent) / 100);
  ledc_update_duty(LEDC_LOW_SPEED_MODE, BL_LEDC_CHANNEL);
}

lv_display_t *
display_init(void)
{
  power_on();
  backlight_init();

  esp_lcd_i80_bus_handle_t bus = NULL;
  esp_lcd_i80_bus_config_t bus_config = {
    .dc_gpio_num        = BOARD_LCD_DC_PIN,
    .wr_gpio_num        = BOARD_LCD_WR_PIN,
    .clk_src            = LCD_CLK_SRC_DEFAULT,
    .data_gpio_nums     = { BOARD_LCD_D0_PIN, BOARD_LCD_D1_PIN, BOARD_LCD_D2_PIN, BOARD_LCD_D3_PIN,
                            BOARD_LCD_D4_PIN, BOARD_LCD_D5_PIN, BOARD_LCD_D6_PIN, BOARD_LCD_D7_PIN },
    .bus_width          = 8,
    .max_transfer_bytes = BOARD_LCD_H_RES * 40 * sizeof(uint16_t),
  };
  ESP_ERROR_CHECK(esp_lcd_new_i80_bus(&bus_config, &bus));

  esp_lcd_panel_io_handle_t io = NULL;
  esp_lcd_panel_io_i80_config_t io_config = {
    .cs_gpio_num       = BOARD_LCD_CS_PIN,
    .pclk_hz           = BOARD_LCD_PCLK_HZ,
    .trans_queue_depth = 10,
    .lcd_cmd_bits      = 8,
    .lcd_param_bits    = 8,
    .dc_levels         = { .dc_idle_level = 0, .dc_cmd_level = 0, .dc_dummy_level = 0, .dc_data_level = 1 },
  };
  ESP_ERROR_CHECK(esp_lcd_new_panel_io_i80(bus, &io_config, &io));

  esp_lcd_panel_handle_t panel = NULL;
  esp_lcd_panel_dev_config_t panel_config = {
    .reset_gpio_num = BOARD_LCD_RST_PIN,
    .rgb_ele_order  = LCD_RGB_ELEMENT_ORDER_RGB,
    .bits_per_pixel = 16,
  };
  ESP_ERROR_CHECK(esp_lcd_new_panel_st7789(io, &panel_config, &panel));
  esp_lcd_panel_reset(panel);
  esp_lcd_panel_init(panel);
  esp_lcd_panel_swap_xy(panel, true);
  esp_lcd_panel_mirror(panel, false, true);
  esp_lcd_panel_disp_on_off(panel, true);

  const lvgl_port_cfg_t lvgl_cfg = ESP_LVGL_PORT_INIT_CONFIG();
  ESP_ERROR_CHECK(lvgl_port_init(&lvgl_cfg));

  const lvgl_port_display_cfg_t disp_cfg = {
    .io_handle     = io,
    .panel_handle  = panel,
    .buffer_size   = BOARD_LCD_H_RES * 40,
    .double_buffer = true,
    .hres          = BOARD_LCD_H_RES,
    .vres          = BOARD_LCD_V_RES,
    .color_format  = LV_COLOR_FORMAT_RGB565,
    .rotation      = { .swap_xy = true, .mirror_x = false, .mirror_y = true },
    .flags         = { .buff_dma = true, .swap_bytes = true },
  };
  lv_display_t *disp = lvgl_port_add_disp(&disp_cfg);
  ESP_LOGI(TAG, "LCD %dx%d", BOARD_LCD_H_RES, BOARD_LCD_V_RES);
  return disp;
}
