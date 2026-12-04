/*
  energy.c - Readings from the electricity meter

  This file is part of the VSCP (https://www.vscp.org)

  The MIT License (MIT)
  Copyright (C) 2026 Ake Hedman, the VSCP project <info@vscp.org>
*/

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <cJSON.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>

#include "config.h"
#include "energy.h"

#define GREEN  0x30B32D
#define YELLOW 0xFFDD00
#define RED    0xF03E3E
#define BLUE   0x6FADCF

// Zones as on https://demo.vscp.org/power.html
static const energy_zone_t zones_total[] = {
  { 0, 12, GREEN },
  { 12, 15, YELLOW },
  { 15, 18, RED },
};
static const energy_zone_t zones_phase[] = {
  { 0, 6, GREEN },
  { 6, 8, YELLOW },
  { 8, 10, RED },
};
static const energy_zone_t zones_current[] = {
  { 0, 18, GREEN },
  { 18, 21, YELLOW },
  { 21, 25, RED },
};
static const energy_zone_t zones_voltage[] = {
  { 200, 210, RED },
  { 210, 220, YELLOW },
  { 220, 240, GREEN },
  { 240, 250, YELLOW },
  { 250, 260, RED },
};
static const energy_zone_t zones_reactive_total[] = { { 0, 5, BLUE } };
static const energy_zone_t zones_reactive_phase[] = { { 0, 2, BLUE } };

#define ZONES(z) z, sizeof(z) / sizeof(z[0])

// clang-format off
#define ENERGY(name, sname, obis, unit) \
  { name, sname, obis, KIND_ENERGY, unit, unit, 1.0f, 1, 0, 0, 0, 0, NULL, 0 }
#define POWER_TOTAL(name, sname, obis) \
  { name, sname, obis, KIND_POWER, "W", "kW", 0.001f, 2, 0, 18, 19, 6, ZONES(zones_total) }
#define POWER_PHASE(name, sname, obis) \
  { name, sname, obis, KIND_POWER, "W", "kW", 0.001f, 2, 0, 10, 11, 2, ZONES(zones_phase) }
#define REACTIVE_TOTAL(name, sname, obis) \
  { name, sname, obis, KIND_REACTIVE, "kvar", "kvar", 1.0f, 3, 0, 5, 11, 2, ZONES(zones_reactive_total) }
#define REACTIVE_PHASE(name, sname, obis) \
  { name, sname, obis, KIND_REACTIVE, "var", "kvar", 0.001f, 3, 0, 2, 9, 2, ZONES(zones_reactive_phase) }
#define VOLTAGE(name, sname, obis) \
  { name, sname, obis, KIND_VOLTAGE, "V", "V", 1.0f, 1, 200, 260, 13, 4, ZONES(zones_voltage) }
#define CURRENT(name, sname, obis) \
  { name, sname, obis, KIND_CURRENT, "A", "A", 1.0f, 1, 0, 25, 26, 5, ZONES(zones_current) }

// Index is the sensor index = last byte of the GUID
const energy_channel_t energy_channels[ENERGY_CHANNELS] = {
  ENERGY("Active energy out (total)", "Energy out", "1-0:1.8.0", "kWh"),
  ENERGY("Active energy in (total)", "Energy in", "1-0:2.8.0", "kWh"),
  ENERGY("Reactive energy out (total)", "React. energy out", "1-0:3.8.0", "kvarh"),
  ENERGY("Reactive energy in (total)", "React. energy in", "1-0:4.8.0", "kvarh"),
  POWER_TOTAL("Active power out", "Power out", "1-0:1.7.0"),
  POWER_TOTAL("Active power in", "Power in", "1-0:2.7.0"),
  REACTIVE_TOTAL("Reactive power out", "React. out", "1-0:3.7.0"),
  REACTIVE_TOTAL("Reactive power in", "React. in", "1-0:4.7.0"),
  POWER_PHASE("Active power out L1", "Power out L1", "1-0:21.7.0"),
  POWER_PHASE("Active power out L2", "Power out L2", "1-0:41.7.0"),
  POWER_PHASE("Active power out L3", "Power out L3", "1-0:61.7.0"),
  POWER_PHASE("Active power in L1", "Power in L1", "1-0:22.7.0"),
  POWER_PHASE("Active power in L2", "Power in L2", "1-0:42.7.0"),
  POWER_PHASE("Active power in L3", "Power in L3", "1-0:62.7.0"),
  REACTIVE_PHASE("Reactive power out L1", "React. out L1", "1-0:23.7.0"),
  REACTIVE_PHASE("Reactive power out L2", "React. out L2", "1-0:43.7.0"),
  REACTIVE_PHASE("Reactive power out L3", "React. out L3", "1-0:63.7.0"),
  REACTIVE_PHASE("Reactive power in L1", "React. in L1", "1-0:24.7.0"),
  REACTIVE_PHASE("Reactive power in L2", "React. in L2", "1-0:44.7.0"),
  REACTIVE_PHASE("Reactive power in L3", "React. in L3", "1-0:64.7.0"),
  VOLTAGE("Voltage L1", "Voltage L1", "1-0:32.7.0"),
  VOLTAGE("Voltage L2", "Voltage L2", "1-0:52.7.0"),
  VOLTAGE("Voltage L3", "Voltage L3", "1-0:72.7.0"),
  CURRENT("Current L1", "Current L1", "1-0:31.7.0"),
  CURRENT("Current L2", "Current L2", "1-0:51.7.0"),
  CURRENT("Current L3", "Current L3", "1-0:71.7.0"),
};
// clang-format on

typedef struct {
  float value;
  int64_t time_us; // 0 = no value
} reading_t;

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static reading_t s_readings[ENERGY_CHANNELS];
static uint32_t s_event_count;
static int64_t s_last_us; // Last reading from the meter (esp_timer)

// In-memory history, s_ring[point][ch], in the unit of the event
static float (*s_ring)[ENERGY_CHANNELS];
static int s_ring_head; // Next point to write
static int s_ring_count;

void
energy_init(void)
{
  s_ring = heap_caps_malloc(sizeof(float) * ENERGY_CHANNELS * ENERGY_RING_LEN,
                            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!s_ring) {
    s_ring = malloc(sizeof(float) * ENERGY_CHANNELS * ENERGY_RING_LEN);
  }
  for (int i = 0; i < ENERGY_RING_LEN; i++) {
    for (int ch = 0; ch < ENERGY_CHANNELS; ch++) {
      s_ring[i][ch] = NAN;
    }
  }
}

void
energy_set(int ch, float value)
{
  if (ch < 0 || ch >= ENERGY_CHANNELS || !isfinite(value)) {
    return;
  }
  int64_t now = esp_timer_get_time();
  taskENTER_CRITICAL(&s_lock);
  s_readings[ch].value   = value;
  s_readings[ch].time_us = now;
  s_last_us              = now;
  s_event_count++;
  taskEXIT_CRITICAL(&s_lock);
}

bool
energy_get_raw(int ch, float *value)
{
  if (ch < 0 || ch >= ENERGY_CHANNELS) {
    return false;
  }
  taskENTER_CRITICAL(&s_lock);
  reading_t r = s_readings[ch];
  taskEXIT_CRITICAL(&s_lock);
  if (!r.time_us || (esp_timer_get_time() - r.time_us) > ENERGY_STALE_S * 1000000LL) {
    return false;
  }
  *value = r.value;
  return true;
}

bool
energy_get(int ch, float *value)
{
  float raw;
  if (!energy_get_raw(ch, &raw)) {
    return false;
  }
  *value = raw * energy_channels[ch].scale;
  return true;
}

void
energy_format(int ch, char *buf, size_t size, bool with_unit)
{
  float v;
  const energy_channel_t *c = &energy_channels[ch];
  if (!energy_get(ch, &v)) {
    snprintf(buf, size, with_unit ? "-- %s" : "--", c->unit);
    return;
  }
  if (with_unit) {
    snprintf(buf, size, "%.*f %s", c->decimals, v, c->unit);
  }
  else {
    snprintf(buf, size, "%.*f", c->decimals, v);
  }
}

static float s_alarm[ENERGY_CHANNELS];  // Alarm levels, raw unit, 0 = off
static bool s_in_alarm[ENERGY_CHANNELS]; // Alarm state (used from the LVGL task only)
static float s_hysteresis = 0.05f;       // Part of the level the value must fall below it to end an alarm

void
energy_use_alarm_settings(void)
{
  energy_set_alarm_hysteresis(g_config.alarm_hysteresis / 100);
  energy_set_alarm(CH_POWER_OUT, g_config.alarm_power);
  for (int i = 0; i < 3; i++) {
    energy_set_alarm(CH_POWER_OUT_L1 + i, g_config.alarm_phase_power);
    energy_set_alarm(CH_CURRENT_L1 + i, g_config.alarm_phase_current);
  }
}

void
energy_set_alarm_hysteresis(float fraction)
{
  if (isfinite(fraction) && fraction >= 0 && fraction < 1) {
    s_hysteresis = fraction;
  }
}

void
energy_set_alarm(int ch, float level)
{
  if (ch >= 0 && ch < ENERGY_CHANNELS) {
    s_alarm[ch] = (isfinite(level) && level > 0) ? level : 0;
  }
}

float
energy_alarm_level(int ch)
{
  return (ch >= 0 && ch < ENERGY_CHANNELS) ? s_alarm[ch] : 0;
}

bool
energy_alarm(int ch)
{
  float v;
  if (ch < 0 || ch >= ENERGY_CHANNELS) {
    return false;
  }
  if (s_alarm[ch] <= 0 || !energy_get_raw(ch, &v)) {
    s_in_alarm[ch] = false; // Off, or no fresh value
  }
  else if (v > s_alarm[ch]) {
    s_in_alarm[ch] = true;
  }
  else if (v < s_alarm[ch] * (1 - s_hysteresis)) {
    s_in_alarm[ch] = false;
  }
  // Between the two: no change
  return s_in_alarm[ch];
}

int
energy_alarm_text(char *buf, size_t size)
{
  int n = 0, pos = 0;
  if (size) {
    buf[0] = 0;
  }
  for (int ch = 0; ch < ENERGY_CHANNELS; ch++) {
    if (!energy_alarm(ch)) {
      continue;
    }
    const energy_channel_t *c = &energy_channels[ch];
    char v[24];
    energy_format(ch, v, sizeof(v), true);
    if (pos < (int) size) {
      pos += snprintf(buf + pos, size - pos, "%s%s %s (over %.*f)", n ? "\n" : "", c->short_name, v, c->decimals,
                      (double) (s_alarm[ch] * c->scale));
    }
    n++;
  }
  return n;
}

int64_t
energy_last_us(int ch)
{
  taskENTER_CRITICAL(&s_lock);
  int64_t t = (ch >= 0 && ch < ENERGY_CHANNELS) ? s_readings[ch].time_us : s_last_us;
  taskEXIT_CRITICAL(&s_lock);
  return t;
}

void
energy_format_when(int64_t time_us, char *buf, size_t size)
{
  if (!time_us) {
    snprintf(buf, size, "never");
    return;
  }
  int64_t age = (esp_timer_get_time() - time_us) / 1000000;
  char ago[24];
  if (age < 120) {
    snprintf(ago, sizeof(ago), "%d s ago", (int) age);
  }
  else if (age < 2 * 3600) {
    snprintf(ago, sizeof(ago), "%d min ago", (int) (age / 60));
  }
  else {
    snprintf(ago, sizeof(ago), "%d h ago", (int) (age / 3600));
  }
  time_t wall = time(NULL) - (time_t) age;
  if (wall > 1700000000) { // The clock is set
    struct tm tm;
    localtime_r(&wall, &tm);
    char hms[12];
    strftime(hms, sizeof(hms), "%H:%M:%S", &tm);
    snprintf(buf, size, age < 3 ? "%s" : "%s (%s)", hms, ago);
  }
  else {
    snprintf(buf, size, "%s", ago);
  }
}

uint32_t
energy_event_count(void)
{
  taskENTER_CRITICAL(&s_lock);
  uint32_t n = s_event_count;
  taskEXIT_CRITICAL(&s_lock);
  return n;
}

void
energy_ring_sample(void)
{
  float values[ENERGY_CHANNELS];
  for (int ch = 0; ch < ENERGY_CHANNELS; ch++) {
    if (!energy_get_raw(ch, &values[ch])) {
      values[ch] = NAN;
    }
  }
  taskENTER_CRITICAL(&s_lock);
  memcpy(s_ring[s_ring_head], values, sizeof(values));
  s_ring_head = (s_ring_head + 1) % ENERGY_RING_LEN;
  if (s_ring_count < ENERGY_RING_LEN) {
    s_ring_count++;
  }
  taskEXIT_CRITICAL(&s_lock);
}

void
energy_ring_read(int ch, float *out, int n)
{
  if (n > ENERGY_RING_LEN) {
    n = ENERGY_RING_LEN;
  }
  float scale = energy_channels[ch].scale;
  taskENTER_CRITICAL(&s_lock);
  for (int i = 0; i < n; i++) {
    // i = 0 is the oldest of the n points
    int age = n - i; // 1 = newest
    if (age > s_ring_count) {
      out[i] = NAN;
    }
    else {
      int idx = (s_ring_head - age + ENERGY_RING_LEN) % ENERGY_RING_LEN;
      out[i]  = s_ring[idx][ch] * scale;
    }
  }
  taskEXIT_CRITICAL(&s_lock);
}

///////////////////////////////////////////////////////////////////////////////
// VSCP JSON events
//
// The demo server publishes events with the long keys (vscpGuid, vscpClass,
// vscpData, and a "measurement" object) and other publishers use the short
// keys (guid, class, data). cJSON_GetObjectItem() ignores case.
//

static const cJSON *
get_item(const cJSON *root, const char *key, const char *alt)
{
  const cJSON *item = cJSON_GetObjectItem(root, key);
  return item ? item : cJSON_GetObjectItem(root, alt);
}

// Value of a CLASS2.MEASUREMENT_STR (index, zone, subzone, unit, string)
// or CLASS2.MEASUREMENT_FLOAT (index, zone, subzone, unit, 8-byte double MSB first)
static bool
value_from_bytes(int vscp_class, const uint8_t *bytes, size_t n, float *value)
{
  if (n <= 4) {
    return false;
  }
  if (n > 64) {
    n = 64;
  }
  if (vscp_class == VSCP_CLASS2_MEASUREMENT_STR) {
    char str[64];
    size_t len = n - 4;
    memcpy(str, bytes + 4, len);
    str[len] = '\0';
    char *end;
    *value = strtof(str, &end);
    return end != str;
  }
  if (vscp_class == VSCP_CLASS2_MEASUREMENT_FLOAT && n >= 12) {
    uint64_t u = 0;
    for (int i = 4; i < 12; i++) {
      u = (u << 8) | bytes[i];
    }
    double d;
    memcpy(&d, &u, sizeof(d));
    *value = (float) d;
    return true;
  }
  return false;
}

static bool
value_from_data(int vscp_class, const cJSON *data, float *value)
{
  if (!cJSON_IsArray(data)) {
    return false;
  }
  int n = cJSON_GetArraySize(data);
  uint8_t bytes[64];
  if (n > (int) sizeof(bytes)) {
    n = sizeof(bytes);
  }
  for (int i = 0; i < n; i++) {
    bytes[i] = (uint8_t) cJSON_GetArrayItem(data, i)->valueint;
  }
  return value_from_bytes(vscp_class, bytes, n, value);
}

// The reading (0-25) of an event from the meter, or -1
static int
meter_channel(int vscp_class, const uint8_t *guid)
{
  if ((vscp_class == VSCP_CLASS2_MEASUREMENT_STR || vscp_class == VSCP_CLASS2_MEASUREMENT_FLOAT) &&
      0 == memcmp(guid, g_config.guid, ENERGY_GUID_MATCH_LEN) && guid[14] == 0 && guid[15] < ENERGY_CHANNELS) {
    return guid[15];
  }
  return -1;
}

int
energy_handle_event(int vscp_class, const uint8_t *guid, const uint8_t *data, size_t len)
{
  int ch = meter_channel(vscp_class, guid);
  float value;
  if (ch < 0 || !value_from_bytes(vscp_class, data, len, &value)) {
    return -1;
  }
  energy_set(ch, value);
  return ch;
}

int
energy_handle_json_event(const cJSON *root)
{
  int ch              = -1;
  const cJSON *jclass = get_item(root, "vscpClass", "class");
  const cJSON *jguid  = get_item(root, "vscpGuid", "guid");
  int vscp_class      = cJSON_IsNumber(jclass) ? jclass->valueint : -1;
  uint8_t guid[16];

  if (cJSON_IsString(jguid) && config_parse_guid(jguid->valuestring, guid) == 16 &&
      meter_channel(vscp_class, guid) >= 0) {

    float value;
    bool ok                  = false;
    const cJSON *measurement = cJSON_GetObjectItem(root, "measurement");
    const cJSON *jvalue      = measurement ? cJSON_GetObjectItem(measurement, "value") : NULL;
    if (cJSON_IsNumber(jvalue)) {
      value = (float) jvalue->valuedouble;
      ok    = true;
    }
    else {
      ok = value_from_data(vscp_class, get_item(root, "vscpData", "data"), &value);
    }
    if (ok) {
      ch = guid[15];
      energy_set(ch, value);
    }
  }
  return ch;
}

int
energy_handle_json(const char *json, size_t len)
{
  cJSON *root = cJSON_ParseWithLength(json, len);
  if (!root) {
    return -1;
  }
  int ch = energy_handle_json_event(root);
  cJSON_Delete(root);
  return ch;
}
