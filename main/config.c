/*
  config.c - Settings of the energy display

  This file is part of the VSCP (https://www.vscp.org)

  The MIT License (MIT)
  Copyright (C) 2026 Ake Hedman, the VSCP project <info@vscp.org>
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <cJSON.h>
#include <esp_log.h>
#include <nvs.h>
#include <sdkconfig.h>

#include "config.h"

static const char *TAG = "config";

app_config_t g_config;

// The Wi-Fi network from config.json or menuconfig, used when the saved one is forgotten
static char s_base_ssid[33];

// Keys as hex text, from menuconfig or config.json, parsed in config_load
static char s_frame_key_hex[80];
static char s_hmac_key_hex[80];
static char s_ws_key_hex[40];
static char s_base_password[65];

#define WIFI_NVS "wifi"

static bool
read_saved_wifi(void)
{
  nvs_handle_t nvs;
  if (nvs_open(WIFI_NVS, NVS_READONLY, &nvs) != ESP_OK) {
    return false;
  }
  char ssid[33], password[65];
  size_t ssid_len = sizeof(ssid), pw_len = sizeof(password);
  bool ok = nvs_get_str(nvs, "ssid", ssid, &ssid_len) == ESP_OK && ssid[0] &&
            nvs_get_str(nvs, "password", password, &pw_len) == ESP_OK;
  nvs_close(nvs);
  if (ok) {
    strlcpy(g_config.wifi_ssid, ssid, sizeof(g_config.wifi_ssid));
    strlcpy(g_config.wifi_password, password, sizeof(g_config.wifi_password));
  }
  return ok;
}

void
config_save_wifi(const char *ssid, const char *password)
{
  nvs_handle_t nvs;
  if (nvs_open(WIFI_NVS, NVS_READWRITE, &nvs) != ESP_OK) {
    ESP_LOGE(TAG, "Wi-Fi network could not be saved");
    return;
  }
  nvs_set_str(nvs, "ssid", ssid);
  nvs_set_str(nvs, "password", password);
  nvs_commit(nvs);
  nvs_close(nvs);
  g_config.wifi_saved = true;
  ESP_LOGI(TAG, "Wi-Fi '%s' saved", ssid);
}

void
config_forget_wifi(void)
{
  nvs_handle_t nvs;
  if (nvs_open(WIFI_NVS, NVS_READWRITE, &nvs) == ESP_OK) {
    nvs_erase_all(nvs);
    nvs_commit(nvs);
    nvs_close(nvs);
  }
  strlcpy(g_config.wifi_ssid, s_base_ssid, sizeof(g_config.wifi_ssid));
  strlcpy(g_config.wifi_password, s_base_password, sizeof(g_config.wifi_password));
  g_config.wifi_saved = false;
  ESP_LOGI(TAG, "Saved Wi-Fi forgotten, using '%s'", g_config.wifi_ssid);
}

int
config_parse_hex(const char *str, uint8_t *out, int max)
{
  int n = 0, nibble = -1;
  for (const char *p = str; *p; p++) {
    int v;
    if (*p >= '0' && *p <= '9') {
      v = *p - '0';
    }
    else if (*p >= 'a' && *p <= 'f') {
      v = *p - 'a' + 10;
    }
    else if (*p >= 'A' && *p <= 'F') {
      v = *p - 'A' + 10;
    }
    else if (*p == ' ' || *p == ':' || *p == '\n' || *p == '\r' || *p == '\t') {
      continue;
    }
    else {
      return -1;
    }
    if (nibble < 0) {
      nibble = v;
    }
    else {
      if (n == max) {
        return -1;
      }
      out[n++] = (uint8_t) ((nibble << 4) | v);
      nibble   = -1;
    }
  }
  return nibble < 0 ? n : -1;
}

int
config_parse_guid(const char *str, uint8_t *guid)
{
  int n = 0;
  memset(guid, 0, 16);
  while (str && *str && n < 16) {
    char *end;
    unsigned long v = strtoul(str, &end, 16);
    if (end == str || v > 0xff) {
      break;
    }
    guid[n++] = (uint8_t) v;
    str = end;
    if (*str == ':') {
      str++;
    }
  }
  return n;
}

static void
copy_str(cJSON *root, const char *key, char *dst, size_t size)
{
  const cJSON *item = cJSON_GetObjectItemCaseSensitive(root, key);
  if (cJSON_IsString(item) && item->valuestring) {
    strlcpy(dst, item->valuestring, size);
  }
}

static bool
read_file(void)
{
  FILE *f = fopen(CONFIG_FILE, "r");
  if (!f) {
    return false;
  }
  char *buf = calloc(1, 4096);
  size_t len = buf ? fread(buf, 1, 4095, f) : 0;
  fclose(f);

  cJSON *root = cJSON_ParseWithLength(buf, len);
  free(buf);
  if (!root) {
    ESP_LOGE(TAG, "%s is not valid JSON, it is not used", CONFIG_FILE);
    return false;
  }

  copy_str(root, "wifi_ssid", g_config.wifi_ssid, sizeof(g_config.wifi_ssid));
  copy_str(root, "wifi_password", g_config.wifi_password, sizeof(g_config.wifi_password));
  copy_str(root, "mqtt_uri", g_config.mqtt_uri, sizeof(g_config.mqtt_uri));
  copy_str(root, "mqtt_user", g_config.mqtt_user, sizeof(g_config.mqtt_user));
  copy_str(root, "mqtt_password", g_config.mqtt_password, sizeof(g_config.mqtt_password));
  copy_str(root, "mqtt_topic", g_config.mqtt_topic, sizeof(g_config.mqtt_topic));
  copy_str(root, "source", g_config.source, sizeof(g_config.source));
  copy_str(root, "multicast_group", g_config.multicast_group, sizeof(g_config.multicast_group));
  copy_str(root, "frame_key", s_frame_key_hex, sizeof(s_frame_key_hex));
  copy_str(root, "frame_hmac_key", s_hmac_key_hex, sizeof(s_hmac_key_hex));
  copy_str(root, "ws_uri", g_config.ws_uri, sizeof(g_config.ws_uri));
  copy_str(root, "ws_user", g_config.ws_user, sizeof(g_config.ws_user));
  copy_str(root, "ws_password", g_config.ws_password, sizeof(g_config.ws_password));
  copy_str(root, "ws_key", s_ws_key_hex, sizeof(s_ws_key_hex));
  copy_str(root, "timezone", g_config.tz, sizeof(g_config.tz));
  copy_str(root, "sntp_server", g_config.sntp_server, sizeof(g_config.sntp_server));

  const cJSON *guid = cJSON_GetObjectItemCaseSensitive(root, "guid");
  if (cJSON_IsString(guid)) {
    uint8_t tmp[16];
    if (config_parse_guid(guid->valuestring, tmp) >= ENERGY_GUID_MATCH_LEN) {
      memcpy(g_config.guid, tmp, sizeof(tmp));
    }
    else {
      ESP_LOGE(TAG, "guid in %s needs %d bytes", CONFIG_FILE, ENERGY_GUID_MATCH_LEN);
    }
  }

  static const struct {
    const char *key;
    int *value;
  } ports[] = { { "multicast_port", &g_config.multicast_port }, { "udp_port", &g_config.udp_port } };
  for (int i = 0; i < 2; i++) {
    const cJSON *port = cJSON_GetObjectItemCaseSensitive(root, ports[i].key);
    if (cJSON_IsNumber(port) && port->valueint > 0 && port->valueint < 65536) {
      *ports[i].value = port->valueint;
    }
  }

  static const struct {
    const char *key;
    float *value;
  } alarms[] = { { "alarm_power_w", &g_config.alarm_power },
                 { "alarm_phase_power_w", &g_config.alarm_phase_power },
                 { "alarm_phase_current_a", &g_config.alarm_phase_current },
                 { "alarm_hysteresis_pct", &g_config.alarm_hysteresis } };
  for (int i = 0; i < 4; i++) {
    const cJSON *level = cJSON_GetObjectItemCaseSensitive(root, alarms[i].key);
    if (cJSON_IsNumber(level) && level->valuedouble >= 0) {
      *alarms[i].value = (float) level->valuedouble;
    }
  }

  const cJSON *interval = cJSON_GetObjectItemCaseSensitive(root, "log_interval");
  if (cJSON_IsNumber(interval) && interval->valueint >= 10 && interval->valueint <= 3600) {
    g_config.log_interval = interval->valueint;
  }
  if (g_config.alarm_hysteresis > 50) {
    g_config.alarm_hysteresis = 50;
  }

  cJSON_Delete(root);
  return true;
}

// Keys: a key that is not valid is not used (and said so in the log, never the key itself)
static void
parse_keys(void)
{
  int n = config_parse_hex(s_frame_key_hex, g_config.frame_key, sizeof(g_config.frame_key));
  if (n == 16 || n == 24 || n == 32) {
    g_config.frame_key_len = n;
  }
  else if (n != 0) {
    ESP_LOGE(TAG, "frame_key must be 32, 48 or 64 hex digits, encrypted frames are not accepted");
  }
  n = config_parse_hex(s_hmac_key_hex, g_config.hmac_key, sizeof(g_config.hmac_key));
  if (n == 32) {
    g_config.hmac = true;
  }
  else if (n != 0) {
    ESP_LOGE(TAG, "frame_hmac_key must be 64 hex digits, it is not used");
  }
  if (config_parse_hex(s_ws_key_hex, g_config.ws_key, sizeof(g_config.ws_key)) != 16) {
    ESP_LOGE(TAG, "ws_key must be 32 hex digits");
  }
  memset(s_frame_key_hex, 0, sizeof(s_frame_key_hex));
  memset(s_hmac_key_hex, 0, sizeof(s_hmac_key_hex));
  memset(s_ws_key_hex, 0, sizeof(s_ws_key_hex));
}

void
config_load(bool sd_mounted)
{
  memset(&g_config, 0, sizeof(g_config));
  strlcpy(g_config.wifi_ssid, CONFIG_ENERGY_WIFI_SSID, sizeof(g_config.wifi_ssid));
  strlcpy(g_config.wifi_password, CONFIG_ENERGY_WIFI_PASSWORD, sizeof(g_config.wifi_password));
  strlcpy(g_config.mqtt_uri, CONFIG_ENERGY_MQTT_URI, sizeof(g_config.mqtt_uri));
  strlcpy(g_config.mqtt_user, CONFIG_ENERGY_MQTT_USER, sizeof(g_config.mqtt_user));
  strlcpy(g_config.mqtt_password, CONFIG_ENERGY_MQTT_PASSWORD, sizeof(g_config.mqtt_password));
  strlcpy(g_config.mqtt_topic, CONFIG_ENERGY_MQTT_TOPIC, sizeof(g_config.mqtt_topic));
  strlcpy(g_config.source, CONFIG_ENERGY_SOURCE, sizeof(g_config.source));
  strlcpy(g_config.multicast_group, CONFIG_ENERGY_MULTICAST_GROUP, sizeof(g_config.multicast_group));
  g_config.multicast_port = CONFIG_ENERGY_MULTICAST_PORT;
  g_config.udp_port       = CONFIG_ENERGY_UDP_PORT;
  strlcpy(s_frame_key_hex, CONFIG_ENERGY_FRAME_KEY, sizeof(s_frame_key_hex));
  strlcpy(s_hmac_key_hex, CONFIG_ENERGY_FRAME_HMAC_KEY, sizeof(s_hmac_key_hex));
  strlcpy(g_config.ws_uri, CONFIG_ENERGY_WS_URI, sizeof(g_config.ws_uri));
  strlcpy(g_config.ws_user, CONFIG_ENERGY_WS_USER, sizeof(g_config.ws_user));
  strlcpy(g_config.ws_password, CONFIG_ENERGY_WS_PASSWORD, sizeof(g_config.ws_password));
  strlcpy(s_ws_key_hex, CONFIG_ENERGY_WS_KEY, sizeof(s_ws_key_hex));
  strlcpy(g_config.tz, CONFIG_ENERGY_TZ, sizeof(g_config.tz));
  strlcpy(g_config.sntp_server, CONFIG_ENERGY_SNTP_SERVER, sizeof(g_config.sntp_server));
  config_parse_guid(CONFIG_ENERGY_GUID, g_config.guid);
  g_config.log_interval        = CONFIG_ENERGY_LOG_INTERVAL;
  g_config.alarm_power         = CONFIG_ENERGY_ALARM_POWER;
  g_config.alarm_phase_power   = CONFIG_ENERGY_ALARM_PHASE_POWER;
  g_config.alarm_phase_current = CONFIG_ENERGY_ALARM_PHASE_CURRENT;
  g_config.alarm_hysteresis    = CONFIG_ENERGY_ALARM_HYSTERESIS;

  if (sd_mounted && read_file()) {
    g_config.from_sd = true;
    ESP_LOGI(TAG, "Settings from %s", CONFIG_FILE);
  }

  parse_keys();

  strlcpy(s_base_ssid, g_config.wifi_ssid, sizeof(s_base_ssid));
  strlcpy(s_base_password, g_config.wifi_password, sizeof(s_base_password));
  if (read_saved_wifi()) {
    g_config.wifi_saved = true;
    ESP_LOGI(TAG, "Wi-Fi network chosen on the screen is used");
  }

  ESP_LOGI(TAG, "Wi-Fi '%s', events from %s, log every %d s", g_config.wifi_ssid, g_config.source,
           g_config.log_interval);
  if (g_config.alarm_power > 0 || g_config.alarm_phase_power > 0 || g_config.alarm_phase_current > 0) {
    ESP_LOGI(TAG, "Alarm over: power %.0f W, phase power %.0f W, phase current %.1f A (0 = off), hysteresis %.1f %%",
             (double) g_config.alarm_power, (double) g_config.alarm_phase_power, (double) g_config.alarm_phase_current,
             (double) g_config.alarm_hysteresis);
  }
}
