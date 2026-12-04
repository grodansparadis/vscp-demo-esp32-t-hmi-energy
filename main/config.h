/*
  config.h - Settings of the energy display

  The defaults come from menuconfig (VSCP Energy Display). A config.json
  file in the root of the SD card overrides them. A Wi-Fi network chosen
  on the screen is saved in NVS and overrides both.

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
 * @brief Save the Wi-Fi network chosen on the screen in NVS
 */
void config_save_wifi(const char *ssid, const char *password);

/**
 * @brief Forget the saved Wi-Fi network. g_config gets the network from
 *        config.json or menuconfig again.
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
