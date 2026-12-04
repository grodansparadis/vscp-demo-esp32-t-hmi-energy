/*
  main.c - VSCP energy display demo for the LilyGO T-HMI

  Shows the VSCP logo, then the readings of the electricity meter on the
  VSCP demo server (VSCP events over MQTT) as gauges and graphs. The
  readings are logged to the SD card.

  Hold the BOOT button (press it after the logo is shown, not while
  resetting) or hold a magnet at the reed switch (IO21) while the logo is
  shown to calibrate the touch screen.

  This file is part of the VSCP (https://www.vscp.org)

  The MIT License (MIT)
  Copyright (C) 2026 Ake Hedman, the VSCP project <info@vscp.org>
*/

#include <math.h>

#include <driver/gpio.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_system.h>
#include <esp_lvgl_port.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <nvs_flash.h>
#include <sdkconfig.h>

#include "board.h"
#include "config.h"
#include "datalog.h"
#include "display.h"
#include "energy.h"
#include "net.h"
#include "source.h"
#include "touch.h"
#include "ui.h"

static const char *TAG = "main";

void
app_main(void)
{
  esp_err_t err = nvs_flash_init();
  if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    ESP_ERROR_CHECK(nvs_flash_erase());
    err = nvs_flash_init();
  }
  ESP_ERROR_CHECK(err);

  energy_init();

  // Logo first
  lv_display_t *disp = display_init();
  if (touch_init() != ESP_OK) {
    ESP_LOGE(TAG, "Touch controller could not be started");
  }
  lvgl_port_lock(0);
  ui_show_splash(disp);
  touch_add_to_lvgl(disp);
  lvgl_port_unlock();
  int64_t splash_start = esp_timer_get_time();
  vTaskDelay(pdMS_TO_TICKS(100)); // Let the logo be drawn before the backlight is turned on
  display_backlight(ui_saved_brightness());

  // Settings (SD card config.json overrides menuconfig), logging, network
  bool sd = datalog_mount();
  config_load(sd);
  energy_set_alarm_hysteresis(g_config.alarm_hysteresis / 100);
  energy_set_alarm(CH_POWER_OUT, g_config.alarm_power);
  for (int i = 0; i < 3; i++) {
    energy_set_alarm(CH_POWER_OUT_L1 + i, g_config.alarm_phase_power);
    energy_set_alarm(CH_CURRENT_L1 + i, g_config.alarm_phase_current);
  }
  datalog_start();
  net_start();

  int64_t splash_us = CONFIG_ENERGY_SPLASH_TIME * 1000000LL;
  while (esp_timer_get_time() - splash_start < splash_us) {
    vTaskDelay(pdMS_TO_TICKS(50));
  }

  gpio_config_t io = {
    .pin_bit_mask = (1ULL << BOARD_BOOT_PIN) | (1ULL << BOARD_REED_PIN),
    .mode         = GPIO_MODE_INPUT,
    .pull_up_en   = GPIO_PULLUP_ENABLE,
  };
  gpio_config(&io);
  bool calibrate = gpio_get_level(BOARD_BOOT_PIN) == 0 || gpio_get_level(BOARD_REED_PIN) == 0;

  lvgl_port_lock(0);
  if (calibrate) {
    ESP_LOGI(TAG, "BOOT or reed switch held: touch calibration");
    ui_show_calibration();
  }
  else if (!g_config.wifi_ssid[0]) {
    ESP_LOGI(TAG, "No Wi-Fi network set: Wi-Fi setup");
    ui_show_wifi();
  }
  else {
    ui_show_main();
  }
  lvgl_port_unlock();

  // Status in the log
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(30000));
    char sd_status[100], power[24];
    datalog_status(sd_status, sizeof(sd_status));
    for (char *p = sd_status; *p; p++) {
      if (*p == '\n') {
        *p = ',';
      }
    }
    float today = NAN;
    datalog_today(CH_ENERGY_OUT, &today);
    energy_format(CH_POWER_OUT, power, sizeof(power), true);
    char last[40];
    energy_format_when(energy_last_us(-1), last, sizeof(last));
    ESP_LOGI(TAG, "%lu meter events (%lu in all, last from the meter %s), power out %s, today %.2f kWh, Wi-Fi %s, %s %s, SD: %s, free heap %lu (internal %lu)",
             (unsigned long) energy_event_count(), (unsigned long) source_event_count(), last, power, (double) today,
             net_wifi_connected() ? "up" : "down", source_name(), source_connected() ? "up" : "down", sd_status, (unsigned long) esp_get_free_heap_size(),
             (unsigned long) heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
  }
}
