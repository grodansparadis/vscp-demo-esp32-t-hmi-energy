/*
  touch.c - XPT2046 resistive touch of the T-HMI

  This file is part of the VSCP (https://www.vscp.org)

  The MIT License (MIT)
  Copyright (C) 2026 Ake Hedman, the VSCP project <info@vscp.org>
*/

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <driver/gpio.h>
#include <driver/spi_master.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <nvs.h>

#include "board.h"
#include "touch.h"

static const char *TAG = "touch";

#define TOUCH_SPI_HOST SPI2_HOST

// XPT2046 commands: start bit, channel, 12-bit, differential, power down
// between conversions (PENIRQ enabled)
#define CMD_X  0xD0
#define CMD_Y  0x90
#define CMD_Z1 0xB0

#define Z_THRESHOLD 120 // Minimum pressure
#define SAMPLES     5

static spi_device_handle_t s_spi;
static float s_cal[6];

// Default from the LilyGO factory example (raw x 285-1788, raw y 311-1877
// in 11 bits, rotation 3), in 12 bits
static const float s_default_cal[6] = {
  0.0f, -319.0f / 3132.0f, 3754.0f * 319.0f / 3132.0f,
  239.0f / 3006.0f, 0.0f, -570.0f * 239.0f / 3006.0f,
};

static int
read_channel(uint8_t cmd)
{
  spi_transaction_t t = {
    .flags     = SPI_TRANS_USE_TXDATA | SPI_TRANS_USE_RXDATA,
    .length    = 24,
    .tx_data   = { cmd, 0, 0 },
  };
  if (spi_device_polling_transmit(s_spi, &t) != ESP_OK) {
    return -1;
  }
  return ((t.rx_data[1] << 8) | t.rx_data[2]) >> 3;
}

static int
cmp_int(const void *a, const void *b)
{
  return *(const int *) a - *(const int *) b;
}

bool
touch_read_raw(int *raw_x, int *raw_y)
{
  if (!s_spi || gpio_get_level(BOARD_TOUCH_IRQ_PIN)) {
    return false; // PENIRQ is high when not touched
  }
  if (spi_device_acquire_bus(s_spi, portMAX_DELAY) != ESP_OK) {
    return false;
  }
  int z = read_channel(CMD_Z1);
  int xs[SAMPLES], ys[SAMPLES];
  for (int i = 0; i < SAMPLES; i++) {
    xs[i] = read_channel(CMD_X);
    ys[i] = read_channel(CMD_Y);
  }
  int z2 = read_channel(CMD_Z1);
  spi_device_release_bus(s_spi);

  if (z < Z_THRESHOLD || z2 < Z_THRESHOLD) {
    return false;
  }
  qsort(xs, SAMPLES, sizeof(int), cmp_int);
  qsort(ys, SAMPLES, sizeof(int), cmp_int);
  *raw_x = xs[SAMPLES / 2];
  *raw_y = ys[SAMPLES / 2];
  return *raw_x > 50 && *raw_x < 4050 && *raw_y > 50 && *raw_y < 4050;
}

static void
lvgl_read_cb(lv_indev_t *indev, lv_indev_data_t *data)
{
  static int32_t last_x, last_y;
  int rx, ry;
  if (touch_read_raw(&rx, &ry)) {
    int32_t x = (int32_t) lroundf(s_cal[0] * rx + s_cal[1] * ry + s_cal[2]);
    int32_t y = (int32_t) lroundf(s_cal[3] * rx + s_cal[4] * ry + s_cal[5]);
    last_x    = LV_CLAMP(0, x, BOARD_LCD_H_RES - 1);
    last_y    = LV_CLAMP(0, y, BOARD_LCD_V_RES - 1);
    data->state = LV_INDEV_STATE_PRESSED;
  }
  else {
    data->state = LV_INDEV_STATE_RELEASED;
  }
  data->point.x = last_x;
  data->point.y = last_y;
}

void
touch_add_to_lvgl(lv_display_t *disp)
{
  lv_indev_t *indev = lv_indev_create();
  lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(indev, lvgl_read_cb);
  lv_indev_set_display(indev, disp);
}

void
touch_default_calibration(void)
{
  memcpy(s_cal, s_default_cal, sizeof(s_cal));
}

void
touch_get_calibration(float cal[6])
{
  memcpy(cal, s_cal, sizeof(s_cal));
}

void
touch_set_calibration(const float cal[6])
{
  memcpy(s_cal, cal, sizeof(s_cal));
}

static void
load_calibration(void)
{
  touch_default_calibration();
  nvs_handle_t nvs;
  if (nvs_open("touch", NVS_READONLY, &nvs) != ESP_OK) {
    return;
  }
  float cal[6];
  size_t len = sizeof(cal);
  if (nvs_get_blob(nvs, "cal", cal, &len) == ESP_OK && len == sizeof(cal)) {
    memcpy(s_cal, cal, sizeof(cal));
    ESP_LOGI(TAG, "Calibration from NVS");
  }
  nvs_close(nvs);
}

bool
touch_calibrate(const int screen[6], const int raw[6])
{
  // Solve x = a*rx + b*ry + c for the three points (Cramer's rule), same for y
  double x0 = raw[0], y0 = raw[1], x1 = raw[2], y1 = raw[3], x2 = raw[4], y2 = raw[5];
  double det = x0 * (y1 - y2) - y0 * (x1 - x2) + (x1 * y2 - x2 * y1);
  if (fabs(det) < 1e4) {
    ESP_LOGW(TAG, "Calibration points are too close (det %f)", det);
    return false;
  }
  float cal[6];
  for (int axis = 0; axis < 2; axis++) {
    double s0 = screen[0 + axis], s1 = screen[2 + axis], s2 = screen[4 + axis];
    double a = (s0 * (y1 - y2) - y0 * (s1 - s2) + (s1 * y2 - s2 * y1)) / det;
    double b = (x0 * (s1 - s2) - s0 * (x1 - x2) + (x1 * s2 - x2 * s1)) / det;
    double c = (x0 * (y1 * s2 - y2 * s1) - y0 * (x1 * s2 - x2 * s1) + s0 * (x1 * y2 - x2 * y1)) / det;
    cal[axis * 3 + 0] = (float) a;
    cal[axis * 3 + 1] = (float) b;
    cal[axis * 3 + 2] = (float) c;
  }
  memcpy(s_cal, cal, sizeof(cal));
  ESP_LOGI(TAG, "Calibration x = %.4f*rx %+.4f*ry %+.1f, y = %.4f*rx %+.4f*ry %+.1f", cal[0], cal[1], cal[2],
           cal[3], cal[4], cal[5]);

  nvs_handle_t nvs;
  if (nvs_open("touch", NVS_READWRITE, &nvs) == ESP_OK) {
    nvs_set_blob(nvs, "cal", cal, sizeof(cal));
    nvs_commit(nvs);
    nvs_close(nvs);
  }
  return true;
}

esp_err_t
touch_init(void)
{
  gpio_config_t irq = {
    .pin_bit_mask = 1ULL << BOARD_TOUCH_IRQ_PIN,
    .mode         = GPIO_MODE_INPUT,
    .pull_up_en   = GPIO_PULLUP_ENABLE,
  };
  gpio_config(&irq);

  spi_bus_config_t bus = {
    .sclk_io_num     = BOARD_TOUCH_SCLK_PIN,
    .mosi_io_num     = BOARD_TOUCH_MOSI_PIN,
    .miso_io_num     = BOARD_TOUCH_MISO_PIN,
    .quadwp_io_num   = -1,
    .quadhd_io_num   = -1,
    .max_transfer_sz = 32,
  };
  esp_err_t err = spi_bus_initialize(TOUCH_SPI_HOST, &bus, SPI_DMA_DISABLED);
  if (err != ESP_OK) {
    return err;
  }
  spi_device_interface_config_t dev = {
    .clock_speed_hz = 1 * 1000 * 1000,
    .mode           = 0,
    .spics_io_num   = BOARD_TOUCH_CS_PIN,
    .queue_size     = 1,
  };
  err = spi_bus_add_device(TOUCH_SPI_HOST, &dev, &s_spi);
  if (err != ESP_OK) {
    return err;
  }

  // A first conversion with power down sets the PENIRQ output
  spi_device_acquire_bus(s_spi, portMAX_DELAY);
  read_channel(CMD_Z1);
  spi_device_release_bus(s_spi);

  load_calibration();
  return ESP_OK;
}
