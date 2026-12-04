/*
  energy.h - Readings from the electricity meter

  The readings are the events from the energy-p1 driver on the VSCP demo
  server (Raspberry Pi 6), see
  https://github.com/grodansparadis/vscp/wiki/VSCP-Demo-GUID%27s#raspberry-pi-6
  The last byte of the GUID of an event is the reading (sensor index).

  This file is part of the VSCP (https://www.vscp.org)

  The MIT License (MIT)
  Copyright (C) 2026 Ake Hedman, the VSCP project <info@vscp.org>
*/

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ENERGY_CHANNELS 26

// Readings used on the overview pages
#define CH_ENERGY_OUT   0 // Active energy out (total), kWh
#define CH_ENERGY_IN    1 // Active energy in (total), kWh
#define CH_POWER_OUT    4 // Active power out, W
#define CH_POWER_IN     5 // Active power in, W
#define CH_POWER_OUT_L1 8
#define CH_VOLTAGE_L1   20
#define CH_CURRENT_L1   23

// Values older than this are not shown
#define ENERGY_STALE_S 60

// In-memory history: one point every ENERGY_RING_PERIOD_S seconds
#define ENERGY_RING_PERIOD_S 5
#define ENERGY_RING_LEN      720 // One hour

// VSCP classes the readings can come in
#define VSCP_CLASS2_MEASUREMENT_STR   1040
#define VSCP_CLASS2_MEASUREMENT_FLOAT 1060

typedef enum {
  KIND_ENERGY = 0, // Meter reading that only grows
  KIND_POWER,
  KIND_REACTIVE,
  KIND_VOLTAGE,
  KIND_CURRENT,
} energy_kind_t;

typedef struct {
  float from;
  float to;
  uint32_t color; // 0xRRGGBB
} energy_zone_t;

typedef struct {
  const char *name;       // "Active power out L1"
  const char *short_name; // "Power out L1"
  const char *obis;       // "1-0:21.7.0"
  energy_kind_t kind;
  const char *raw_unit; // Unit of the event value
  const char *unit;     // Unit shown
  float scale;          // shown = event value * scale
  uint8_t decimals;
  // Gauge, in shown units. gauge_ticks == 0: no gauge
  float gauge_min;
  float gauge_max;
  uint8_t gauge_ticks;       // Total number of ticks
  uint8_t gauge_major_every; // Every n:th tick is a major tick with a label
  const energy_zone_t *zones;
  uint8_t zone_count;
} energy_channel_t;

extern const energy_channel_t energy_channels[ENERGY_CHANNELS];

/**
 * @brief Init the store. Call once before anything else here.
 */
void energy_init(void);

/**
 * @brief Handle a VSCP event from any source. Events from the meter (the
 *        GUID in g_config, CLASS2.MEASUREMENT_STR or _FLOAT) set a reading.
 * @param vscp_class VSCP class
 * @param guid 16 bytes
 * @param data Event data
 * @param len Number of data bytes
 * @return The reading that was set, or -1
 */
int energy_handle_event(int vscp_class, const uint8_t *guid, const uint8_t *data, size_t len);

/**
 * @brief Handle a VSCP event as a parsed JSON object (see energy_handle_json)
 */
struct cJSON;
int energy_handle_json_event(const struct cJSON *event);

/**
 * @brief Handle a VSCP JSON event (as published on MQTT)
 * @param json Event, not null terminated
 * @param len Length of json
 * @return Reading (0..ENERGY_CHANNELS-1) that was updated, or -1 if the
 *         event is not a reading from the meter
 */
int energy_handle_json(const char *json, size_t len);

/**
 * @brief Set a reading
 * @param ch Reading
 * @param value Value in the unit of the event (raw_unit)
 */
void energy_set(int ch, float value);

/**
 * @brief Get a reading in the unit of the event
 * @return False if there is no value or it is older than ENERGY_STALE_S
 */
bool energy_get_raw(int ch, float *value);

/**
 * @brief Get a reading in the unit shown (unit)
 * @return False if there is no value or it is older than ENERGY_STALE_S
 */
bool energy_get(int ch, float *value);

/**
 * @brief Format a reading in the unit shown, "--" if there is none
 */
void energy_format(int ch, char *buf, size_t size, bool with_unit);

/**
 * @brief Number of meter events received since start
 */
uint32_t energy_event_count(void);

/**
 * @brief Set the alarm level of a reading
 * @param ch The reading
 * @param level In the unit of the events (W, A); 0 = no alarm
 */
void energy_set_alarm(int ch, float level);

/**
 * @brief The alarm level of a reading, in the unit of the events, 0 if none
 */
float energy_alarm_level(int ch);

/**
 * @brief Use the alarm levels and hysteresis in g_config (total power, phase power, phase current)
 */
void energy_use_alarm_settings(void);

/**
 * @brief Hysteresis of the alarms: an alarm starts when the value goes over the level, and ends
 *        when it falls below level * (1 - fraction)
 * @param fraction 0 to < 1, for example 0.05 for 5 %
 */
void energy_set_alarm_hysteresis(float fraction);

/**
 * @brief True if the reading is in alarm: its fresh value went over the alarm level and has not
 *        yet fallen below the level minus the hysteresis. Call from the LVGL task only.
 */
bool energy_alarm(int ch);

/**
 * @brief Describe the readings in alarm, "Power out L2 7.2 kW (over 6.0)\n..."
 * @return Number of readings in alarm
 */
int energy_alarm_text(char *buf, size_t size);

/**
 * @brief When a reading last arrived
 * @param ch The reading, or -1 for any reading from the meter
 * @return esp_timer_get_time() of the event, 0 if none yet
 */
int64_t energy_last_us(int ch);

/**
 * @brief "13:45:12 (5 s ago)", or "5 s ago" before the clock is set, or "never"
 * @param time_us esp_timer_get_time() of the event, 0 if none
 */
void energy_format_when(int64_t time_us, char *buf, size_t size);

/**
 * @brief Store the current readings in the in-memory history.
 *        Called every ENERGY_RING_PERIOD_S seconds.
 */
void energy_ring_sample(void);

/**
 * @brief Read the last points of the in-memory history, oldest first
 * @param ch Reading
 * @param out Values in the unit shown, NAN where there was no value
 * @param n Number of points (at most ENERGY_RING_LEN)
 */
void energy_ring_read(int ch, float *out, int n);
