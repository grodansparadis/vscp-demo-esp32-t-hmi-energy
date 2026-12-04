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

  const cJSON *interval = cJSON_GetObjectItemCaseSensitive(root, "log_interval");
  if (cJSON_IsNumber(interval) && interval->valueint >= 10 && interval->valueint <= 3600) {
    g_config.log_interval = interval->valueint;
  }

  cJSON_Delete(root);
  return true;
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
  strlcpy(g_config.tz, CONFIG_ENERGY_TZ, sizeof(g_config.tz));
  strlcpy(g_config.sntp_server, CONFIG_ENERGY_SNTP_SERVER, sizeof(g_config.sntp_server));
  config_parse_guid(CONFIG_ENERGY_GUID, g_config.guid);
  g_config.log_interval = CONFIG_ENERGY_LOG_INTERVAL;

  if (sd_mounted && read_file()) {
    g_config.from_sd = true;
    ESP_LOGI(TAG, "Settings from %s", CONFIG_FILE);
  }

  strlcpy(s_base_ssid, g_config.wifi_ssid, sizeof(s_base_ssid));
  strlcpy(s_base_password, g_config.wifi_password, sizeof(s_base_password));
  if (read_saved_wifi()) {
    g_config.wifi_saved = true;
    ESP_LOGI(TAG, "Wi-Fi network chosen on the screen is used");
  }

  ESP_LOGI(TAG, "Wi-Fi '%s', MQTT %s topic %s, log every %d s",
           g_config.wifi_ssid, g_config.mqtt_uri, g_config.mqtt_topic, g_config.log_interval);
}
