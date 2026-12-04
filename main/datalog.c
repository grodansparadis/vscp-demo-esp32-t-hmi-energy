/*
  datalog.c - Log of the readings on the SD card

  This file is part of the VSCP (https://www.vscp.org)

  The MIT License (MIT)
  Copyright (C) 2026 Ake Hedman, the VSCP project <info@vscp.org>
*/

#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include <driver/sdmmc_host.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <esp_vfs_fat.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <sdmmc_cmd.h>

#include "board.h"
#include "config.h"
#include "datalog.h"
#include "energy.h"

static const char *TAG = "datalog";

#define HISTORY_MAX_POINTS 400
#define ROW_MAX            512 // Longest data row (about 300 characters)
#define TIME_VALID         1700000000 // Clock is set (2023-11-14)

static sdmmc_card_t *s_card;
static SemaphoreHandle_t s_sd_mutex; // File access
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;

// Log row being collected
static double s_sum[ENERGY_CHANNELS];
static uint32_t s_n[ENERGY_CHANNELS];
static float s_last[ENERGY_CHANNELS];
static time_t s_slot; // Interval being collected (time / log_interval)

static uint32_t s_rows_written;
static char s_last_file[32];
static bool s_write_error;

// Meter reading at midnight
static int s_today; // YYYYMMDD
static float s_midnight[2] = { NAN, NAN };

// History request
static struct {
  uint32_t id;
  int ch;
  uint32_t range_s;
  int npoints;
  history_state_t state;
  float *result;
} s_hist;
static TaskHandle_t s_hist_task;

///////////////////////////////////////////////////////////////////////////////
// SD card

bool
datalog_mount(void)
{
  if (!s_sd_mutex) {
    s_sd_mutex = xSemaphoreCreateMutex();
  }

  esp_vfs_fat_sdmmc_mount_config_t mount_config = {
    .format_if_mount_failed = false,
    .max_files              = 4,
    .allocation_unit_size   = 16 * 1024,
  };
  sdmmc_host_t host               = SDMMC_HOST_DEFAULT();
  sdmmc_slot_config_t slot_config = SDMMC_SLOT_CONFIG_DEFAULT();
  slot_config.width               = 1;
  slot_config.clk                 = BOARD_SD_CLK_PIN;
  slot_config.cmd                 = BOARD_SD_CMD_PIN;
  slot_config.d0                  = BOARD_SD_D0_PIN;
  slot_config.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;

  esp_err_t err = esp_vfs_fat_sdmmc_mount(SD_MOUNT_POINT, &host, &slot_config, &mount_config, &s_card);
  if (err != ESP_OK) {
    ESP_LOGW(TAG, "No SD card (%s), readings are not logged", esp_err_to_name(err));
    s_card = NULL;
    return false;
  }
  ESP_LOGI(TAG, "SD card %s, %llu MB", s_card->cid.name,
           ((uint64_t) s_card->csd.capacity) * s_card->csd.sector_size / (1024 * 1024));
  mkdir(LOG_DIR, 0775);
  return true;
}

bool
datalog_sd_ok(void)
{
  return s_card != NULL;
}

void
datalog_status(char *buf, size_t size)
{
  if (!s_card) {
    snprintf(buf, size, "No SD card");
    return;
  }
  uint64_t total = 0, free_bytes = 0;
  esp_vfs_fat_info(SD_MOUNT_POINT, &total, &free_bytes);
  bool gb    = total >= 2000000000ULL;
  double div = gb ? 1e9 : 1e6;
  snprintf(buf, size, "%.1f of %.1f %s free\nRows logged since start: %lu%s%s%s", free_bytes / div, total / div,
           gb ? "GB" : "MB", (unsigned long) s_rows_written, s_last_file[0] ? ", last to " : "", s_last_file,
           s_write_error ? "\nWRITE ERROR" : "");
}

static void
day_file(time_t t, char *path, size_t size)
{
  struct tm tm;
  localtime_r(&t, &tm);
  snprintf(path, size, LOG_DIR "/%04d%02d%02d.csv", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
}

// Pointer to field n (0 = epoch) of a CSV row, NULL if there is none
static const char *
csv_field(const char *line, int n)
{
  while (n-- > 0) {
    line = strchr(line, ',');
    if (!line) {
      return NULL;
    }
    line++;
  }
  return line;
}

// Read the next data row (starts with the epoch). The header is longer
// than ROW_MAX and is read in parts: only text at the start of a line counts.
static bool
read_row(FILE *f, char *line, size_t size, bool *at_start)
{
  while (fgets(line, size, f)) {
    bool was_start = *at_start;
    size_t len     = strlen(line);
    *at_start      = len && line[len - 1] == '\n';
    if (was_start && *at_start && line[0] >= '0' && line[0] <= '9') {
      return true;
    }
  }
  return false;
}

static bool
csv_value(const char *line, int ch, float *value)
{
  const char *p = csv_field(line, ch + 2);
  if (!p || *p == ',' || *p == '\n' || *p == '\r' || *p == '\0') {
    return false;
  }
  char *end;
  *value = strtof(p, &end);
  return end != p;
}

///////////////////////////////////////////////////////////////////////////////
// Writing the log

static void
write_row(time_t t)
{
  char line[16 + 24 + ENERGY_CHANNELS * 16];
  struct tm tm;
  localtime_r(&t, &tm);
  int pos = snprintf(line, sizeof(line), "%lld,%04d-%02d-%02d %02d:%02d:%02d", (long long) t,
                     tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
  int values = 0;
  for (int ch = 0; ch < ENERGY_CHANNELS; ch++) {
    line[pos++] = ',';
    line[pos]   = '\0';
    if (!s_n[ch]) {
      continue;
    }
    float v = (energy_channels[ch].kind == KIND_ENERGY) ? s_last[ch] : (float) (s_sum[ch] / s_n[ch]);
    pos += snprintf(line + pos, sizeof(line) - pos, "%.3f", v);
    values++;
  }
  line[pos++] = '\n';
  line[pos]   = '\0';
  if (!values || !s_card) {
    return;
  }

  char path[40];
  day_file(t, path, sizeof(path));
  xSemaphoreTake(s_sd_mutex, portMAX_DELAY);
  struct stat st;
  bool is_new = stat(path, &st) != 0;
  FILE *f     = fopen(path, "a");
  if (f) {
    if (is_new) {
      fprintf(f, "epoch,time");
      for (int ch = 0; ch < ENERGY_CHANNELS; ch++) {
        fprintf(f, ",%s (%s)", energy_channels[ch].name, energy_channels[ch].raw_unit);
      }
      fprintf(f, "\n");
    }
    s_write_error = (fputs(line, f) < 0);
    s_write_error |= (fclose(f) != 0);
  }
  else {
    s_write_error = true;
  }
  xSemaphoreGive(s_sd_mutex);

  if (s_write_error) {
    ESP_LOGE(TAG, "Could not write %s: %s", path, strerror(errno));
  }
  else {
    s_rows_written++;
    strlcpy(s_last_file, path + sizeof(LOG_DIR), sizeof(s_last_file));
  }
}

// The meter reading at midnight is the first row of today's file, or the
// first value seen today
static void
update_midnight(time_t now)
{
  struct tm tm;
  localtime_r(&now, &tm);
  int today = (tm.tm_year + 1900) * 10000 + (tm.tm_mon + 1) * 100 + tm.tm_mday;
  float base[2] = { NAN, NAN };

  if (today != s_today && s_card) {
    char path[40];
    day_file(now, path, sizeof(path));
    xSemaphoreTake(s_sd_mutex, portMAX_DELAY);
    FILE *f = fopen(path, "r");
    if (f) {
      char line[ROW_MAX];
      bool at_start = true;
      if (read_row(f, line, sizeof(line), &at_start)) { // First row
        for (int i = 0; i < 2; i++) {
          if (!csv_value(line, CH_ENERGY_OUT + i, &base[i])) {
            base[i] = NAN;
          }
        }
      }
      fclose(f);
    }
    xSemaphoreGive(s_sd_mutex);
  }

  taskENTER_CRITICAL(&s_lock);
  if (today != s_today) {
    s_today       = today;
    s_midnight[0] = base[0];
    s_midnight[1] = base[1];
  }
  taskEXIT_CRITICAL(&s_lock);

  for (int i = 0; i < 2; i++) {
    float v;
    if (isnan(s_midnight[i]) && energy_get_raw(CH_ENERGY_OUT + i, &v)) {
      taskENTER_CRITICAL(&s_lock);
      s_midnight[i] = v;
      taskEXIT_CRITICAL(&s_lock);
    }
  }
}

bool
datalog_today(int ch, float *kwh)
{
  if (ch != CH_ENERGY_OUT && ch != CH_ENERGY_IN) {
    return false;
  }
  float now;
  if (!energy_get_raw(ch, &now)) {
    return false;
  }
  taskENTER_CRITICAL(&s_lock);
  float base = s_midnight[ch - CH_ENERGY_OUT];
  taskEXIT_CRITICAL(&s_lock);
  if (isnan(base)) {
    return false;
  }
  *kwh = now - base;
  return true;
}

static void
sample_task(void *arg)
{
  TickType_t wake = xTaskGetTickCount();
  for (;;) {
    vTaskDelayUntil(&wake, pdMS_TO_TICKS(ENERGY_RING_PERIOD_S * 1000));
    energy_ring_sample();

    time_t now = time(NULL);
    if (now < TIME_VALID) {
      continue; // No log until the clock is set
    }
    update_midnight(now);

    time_t slot = now / g_config.log_interval;
    if (s_slot && slot != s_slot) {
      write_row(slot * g_config.log_interval);
      memset(s_sum, 0, sizeof(s_sum));
      memset(s_n, 0, sizeof(s_n));
    }
    s_slot = slot;

    for (int ch = 0; ch < ENERGY_CHANNELS; ch++) {
      float v;
      if (energy_get_raw(ch, &v)) {
        s_sum[ch] += v;
        s_n[ch]++;
        s_last[ch] = v;
      }
    }
  }
}

///////////////////////////////////////////////////////////////////////////////
// Reading the log

static bool
history_read(int ch, time_t start, time_t end, int npoints, float *out)
{
  double *sum = calloc(npoints, sizeof(double));
  uint16_t *n = calloc(npoints, sizeof(uint16_t));
  char *line  = malloc(ROW_MAX);
  char *iobuf = heap_caps_malloc(16 * 1024, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!sum || !n || !line || !iobuf) {
    free(sum);
    free(n);
    free(line);
    free(iobuf);
    return false;
  }
  float scale  = energy_channels[ch].scale;
  int64_t span = end - start;
  char prev[40] = "";

  // One file a day. Step half a day so no local date is missed when
  // the clock changes to/from summer time.
  for (time_t t = start; t < end + 43200; t += 43200) {
    char path[40];
    day_file(t < end ? t : end, path, sizeof(path));
    if (0 == strcmp(path, prev)) {
      continue;
    }
    strcpy(prev, path);

    xSemaphoreTake(s_sd_mutex, portMAX_DELAY);
    FILE *f = fopen(path, "r");
    if (f) {
      setvbuf(f, iobuf, _IOFBF, 16 * 1024);
      bool at_start = true;
      while (read_row(f, line, ROW_MAX, &at_start)) {
        char *endp;
        long long epoch = strtoll(line, &endp, 10);
        if (endp == line || epoch < start || epoch > end) {
          continue;
        }
        float v;
        if (!csv_value(line, ch, &v)) {
          continue;
        }
        int idx = (int) ((epoch - start) * npoints / (span + 1));
        sum[idx] += v * scale;
        n[idx]++;
      }
      fclose(f);
    }
    xSemaphoreGive(s_sd_mutex);
    vTaskDelay(1); // Let the logger in
  }

  for (int i = 0; i < npoints; i++) {
    out[i] = n[i] ? (float) (sum[i] / n[i]) : NAN;
  }
  free(sum);
  free(n);
  free(line);
  free(iobuf);
  return true;
}

static void
history_task(void *arg)
{
  float *buf = heap_caps_malloc(HISTORY_MAX_POINTS * sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    taskENTER_CRITICAL(&s_lock);
    uint32_t id      = s_hist.id;
    int ch           = s_hist.ch;
    uint32_t range_s = s_hist.range_s;
    int npoints      = s_hist.npoints;
    taskEXIT_CRITICAL(&s_lock);

    time_t end = time(NULL);
    int64_t t0 = esp_timer_get_time();
    bool ok    = buf && history_read(ch, end - range_s, end, npoints, buf);
    ESP_LOGI(TAG, "History of reading %d, %lu s: %lld ms", ch, (unsigned long) range_s,
             (esp_timer_get_time() - t0) / 1000);

    taskENTER_CRITICAL(&s_lock);
    if (id == s_hist.id) { // Not replaced by a newer request
      if (ok) {
        memcpy(s_hist.result, buf, npoints * sizeof(float));
      }
      s_hist.state = ok ? HISTORY_DONE : HISTORY_FAILED;
    }
    taskEXIT_CRITICAL(&s_lock);
  }
}

uint32_t
datalog_history_request(int ch, uint32_t range_s, int npoints)
{
  if (!s_card || !s_hist_task || time(NULL) < TIME_VALID || npoints < 2 || npoints > HISTORY_MAX_POINTS ||
      ch < 0 || ch >= ENERGY_CHANNELS) {
    return 0;
  }
  taskENTER_CRITICAL(&s_lock);
  uint32_t id    = ++s_hist.id;
  s_hist.ch      = ch;
  s_hist.range_s = range_s;
  s_hist.npoints = npoints;
  s_hist.state   = HISTORY_BUSY;
  taskEXIT_CRITICAL(&s_lock);
  xTaskNotifyGive(s_hist_task);
  return id;
}

history_state_t
datalog_history_poll(uint32_t id, float *out)
{
  history_state_t state = HISTORY_FAILED;
  taskENTER_CRITICAL(&s_lock);
  if (id == s_hist.id) {
    state = s_hist.state;
    if (state == HISTORY_DONE) {
      memcpy(out, s_hist.result, s_hist.npoints * sizeof(float));
    }
  }
  taskEXIT_CRITICAL(&s_lock);
  return state;
}

void
datalog_start(void)
{
  s_hist.result = heap_caps_malloc(HISTORY_MAX_POINTS * sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  xTaskCreate(sample_task, "sample", 6144, NULL, 5, NULL);
  if (s_card && s_hist.result) {
    xTaskCreate(history_task, "history", 6144, NULL, 2, &s_hist_task);
  }
}
