/*
  config.h - Settings of the energy display

  The defaults come from menuconfig (VSCP Energy Display). A config.json
  file in the root of the SD card overrides them. Settings changed on the
  screen are written to config.json. A Wi-Fi network chosen on the screen
  is too; without an SD card it is saved in NVS and overrides both.

  This file is part of the VSCP (https://www.vscp.org)

  The MIT License (MIT)
  Copyright (C) 2026 Ake Hedman, the VSCP project <info@vscp.org>
*/

#pragma once

#include <stdbool.h>
#include <stdint.h>

#define CONFIG_FILE "/sdcard/config.json"

// The GUID bytes that must match. The last two are the reading.
#define ENERGY_GUID_MATCH_LEN 14

typedef struct {
  char wifi_ssid[33];
  char wifi_password[65];
  char mqtt_uri[128];
  char mqtt_user[64];
  char mqtt_password[64];
  char mqtt_topic[128];
  char source[12]; // mqtt, multicast, udp, ws1 or ws2
  char multicast_group[40];
  int multicast_port;
  int udp_port;
  uint8_t frame_key[32];
  int frame_key_len; // 0, 16, 24 or 32
  uint8_t hmac_key[32];
  bool hmac;
  char ws_uri[128];
  char ws_user[64];
  char ws_password[64];
  uint8_t ws_key[16];
  uint8_t guid[16];
  char tz[64];
  char sntp_server[64];
  int log_interval; // Seconds
  float alarm_power;         // Active power out (total), W. 0 = no alarm
  float alarm_phase_power;   // Active power out of each phase L1-L3, W. 0 = no alarm
  float alarm_phase_current; // Current of each phase L1-L3, A. 0 = no alarm
  float alarm_hysteresis;    // Percent of the level a value must fall below it to end the alarm
  int splash_time;           // Seconds the logo is shown at startup
  int brightness;            // Backlight 10-100 %, 0 = not in config.json (NVS or default is used)
  float touch_cal[6];        // Touch calibration from config.json
  bool has_touch_cal;        // touch_cal is set
  bool from_sd;     // Settings were read from CONFIG_FILE
  bool wifi_saved;  // Wi-Fi network chosen on the screen (saved in NVS)
} app_config_t;

extern app_config_t g_config;

/**
 * @brief Load the settings. Read CONFIG_FILE if the SD card is mounted.
 * @param sd_mounted True if the SD card is mounted on /sdcard
 */
void config_load(bool sd_mounted);

/**
 * @brief Save the Wi-Fi network chosen on the screen: in config.json on the
 *        SD card, or in NVS if there is no SD card
 */
void config_save_wifi(const char *ssid, const char *password);

/**
 * @brief Forget the Wi-Fi network saved in NVS. g_config gets the network
 *        from config.json or menuconfig again.
 */
void config_forget_wifi(void);

/**
 * @brief Parse a hex string ("2DBB07..."), spaces and colons are skipped
 * @return Number of bytes, or -1 if not valid or too long
 */
int config_parse_hex(const char *str, uint8_t *out, int max);

/**
 * @brief Parse a GUID "25:00:...:0D" (at least ENERGY_GUID_MATCH_LEN bytes)
 * @param str GUID string
 * @param guid 16 bytes, missing bytes are set to zero
 * @return Number of bytes read
 */
int config_parse_guid(const char *str, uint8_t *guid);

// A setting that can be changed on the screen
typedef enum { CFG_STRING, CFG_PASSWORD, CFG_INT, CFG_FLOAT, CFG_CHOICE, CFG_GUID } config_type_t;

typedef struct {
  const char *group; // Heading before this setting, or NULL
  const char *key;   // As in config.json
  const char *name;
  const char *unit;
  config_type_t type;
  float min; // Numbers: range. Text: min and max length
  float max;
  bool live; // Used at once; the others need a restart
} config_item_t;

extern const config_item_t config_items[];
extern const int config_item_count;
extern const char *const config_sources[]; // Values of "source", NULL ended

/**
 * @brief The value of a setting now, as text
 */
void config_item_text(const config_item_t *item, char *buf, size_t size);

/**
 * @brief Check a value for a setting
 * @return NULL if it is valid, else why not
 */
const char *config_item_check(const config_item_t *item, const char *text);

/**
 * @brief True if settings can be saved (the SD card is there)
 */
bool config_can_save(void);

/**
 * @brief Use the keys in a JSON object and write them to config.json on the SD card
 * @return false if there is no SD card or the file could not be written
 */
struct cJSON;
bool config_write(struct cJSON *changes);

/**
 * @brief Use a value for a setting and save it in config.json on the SD card
 * @return false if the value is not valid or could not be saved (no SD card?)
 */
bool config_save_item(const config_item_t *item, const char *text);
