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

static bool write_file(cJSON *changes);

static void
erase_saved_wifi(void)
{
  nvs_handle_t nvs;
  if (nvs_open(WIFI_NVS, NVS_READWRITE, &nvs) == ESP_OK) {
    nvs_erase_all(nvs);
    nvs_commit(nvs);
    nvs_close(nvs);
  }
}

void
config_save_wifi(const char *ssid, const char *password)
{
  // With an SD card the network goes in config.json, with the other settings
  cJSON *wifi = cJSON_CreateObject();
  cJSON_AddStringToObject(wifi, "wifi_ssid", ssid);
  cJSON_AddStringToObject(wifi, "wifi_password", password);
  bool on_sd = write_file(wifi);
  cJSON_Delete(wifi);
  if (on_sd) {
    erase_saved_wifi(); // An older network saved in NVS would override it
    g_config.wifi_saved = false;
    strlcpy(g_config.wifi_ssid, ssid, sizeof(g_config.wifi_ssid));
    strlcpy(g_config.wifi_password, password, sizeof(g_config.wifi_password));
    strlcpy(s_base_ssid, ssid, sizeof(s_base_ssid));
    strlcpy(s_base_password, password, sizeof(s_base_password));
    ESP_LOGI(TAG, "Wi-Fi '%s' saved in %s", ssid, CONFIG_FILE);
    return;
  }

  // No SD card: in NVS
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
  erase_saved_wifi();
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
copy_str(const cJSON *root, const char *key, char *dst, size_t size)
{
  const cJSON *item = cJSON_GetObjectItemCaseSensitive(root, key);
  if (cJSON_IsString(item) && item->valuestring) {
    strlcpy(dst, item->valuestring, size);
  }
}

// Use the settings in a JSON object (config.json, or the settings saved on the screen)
static void
apply_json(const cJSON *root)
{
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
      ESP_LOGE(TAG, "guid needs %d bytes, it is not used", ENERGY_GUID_MATCH_LEN);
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

  const cJSON *splash = cJSON_GetObjectItemCaseSensitive(root, "splash_time");
  if (cJSON_IsNumber(splash) && splash->valueint >= 0 && splash->valueint <= 60) {
    g_config.splash_time = splash->valueint;
  }
  const cJSON *bright = cJSON_GetObjectItemCaseSensitive(root, "brightness");
  if (cJSON_IsNumber(bright) && bright->valueint >= 10 && bright->valueint <= 100) {
    g_config.brightness = bright->valueint;
  }
  const cJSON *cal = cJSON_GetObjectItemCaseSensitive(root, "touch_calibration");
  if (cJSON_IsArray(cal) && cJSON_GetArraySize(cal) == 6) {
    float tmp[6];
    int n = 0;
    const cJSON *v;
    cJSON_ArrayForEach(v, cal)
    {
      if (cJSON_IsNumber(v)) {
        tmp[n++] = (float) v->valuedouble;
      }
    }
    if (n == 6) {
      memcpy(g_config.touch_cal, tmp, sizeof(tmp));
      g_config.has_touch_cal = true;
    }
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
  apply_json(root);
  cJSON_Delete(root);
  return true;
}

///////////////////////////////////////////////////////////////////////////////
// Settings changed on the screen are written to config.json on the SD card,
// so all settings are in one file that can also be edited on a computer.

static bool s_sd_mounted;

// clang-format off
const config_item_t config_items[] = {
  { "Alarms",       "alarm_power_w",         "Total power",          "W", CFG_FLOAT,    0, 100000, true  },
  { NULL,           "alarm_phase_power_w",   "Phase power L1-L3",   "W", CFG_FLOAT,    0, 100000, true  },
  { NULL,           "alarm_phase_current_a", "Phase current L1-L3", "A", CFG_FLOAT,   0, 1000,   true  },
  { NULL,           "alarm_hysteresis_pct",  "Hysteresis",           "%", CFG_FLOAT,    0, 50,     true  },
  { "Event source", "source",                "Source",               "",  CFG_CHOICE,   0, 0,      false },
  { NULL,           "mqtt_uri",              "MQTT broker",          "",  CFG_STRING,   0, 127,    false },
  { NULL,           "mqtt_user",             "MQTT user",            "",  CFG_STRING,   0, 63,     false },
  { NULL,           "mqtt_password",         "MQTT password",        "",  CFG_PASSWORD, 0, 63,     false },
  { NULL,           "mqtt_topic",            "MQTT topic",           "",  CFG_STRING,   1, 127,    false },
  { NULL,           "multicast_group",       "Multicast group",      "",  CFG_STRING,   7, 39,     false },
  { NULL,           "multicast_port",        "Multicast port",       "",  CFG_INT,      1, 65535,  false },
  { NULL,           "udp_port",              "UDP port",             "",  CFG_INT,      1, 65535,  false },
  { NULL,           "ws_uri",                "Websocket server",     "",  CFG_STRING,   0, 127,    false },
  { NULL,           "ws_user",               "Websocket user",       "",  CFG_STRING,   0, 63,     false },
  { NULL,           "ws_password",           "Websocket password",   "",  CFG_PASSWORD, 0, 63,     false },
  { "Meter",        "guid",                  "Meter GUID",           "",  CFG_GUID,     0, 0,      false },
  { "Time and log", "timezone",              "Time zone",            "",  CFG_STRING,   1, 63,     false },
  { NULL,           "sntp_server",           "SNTP server",          "",  CFG_STRING,   1, 63,     false },
  { NULL,           "log_interval",          "Log interval",         "s", CFG_INT,      10, 3600,  false },
  { "Display",      "brightness",            "Brightness",           "%", CFG_INT,      10, 100,   true  },
  { NULL,           "splash_time",           "Logo at startup",      "s", CFG_INT,      0, 60,     false },
};
// clang-format on
const int config_item_count = sizeof(config_items) / sizeof(config_items[0]);

const char *const config_sources[] = { "mqtt", "multicast", "udp", "ws1", "ws2", NULL };

void
config_item_text(const config_item_t *item, char *buf, size_t size)
{
  buf[0] = 0;
  if (!strcmp(item->key, "guid")) {
    int pos = 0;
    for (int i = 0; i < ENERGY_GUID_MATCH_LEN && pos < (int) size; i++) {
      pos += snprintf(buf + pos, size - pos, i ? ":%02X" : "%02X", g_config.guid[i]);
    }
  }
  else {
    static const struct {
      const char *key;
      const char *str;
      const float *f;
      const int *i;
    } map[] = {
      { "alarm_power_w", NULL, &g_config.alarm_power, NULL },
      { "alarm_phase_power_w", NULL, &g_config.alarm_phase_power, NULL },
      { "alarm_phase_current_a", NULL, &g_config.alarm_phase_current, NULL },
      { "alarm_hysteresis_pct", NULL, &g_config.alarm_hysteresis, NULL },
      { "source", g_config.source, NULL, NULL },
      { "mqtt_uri", g_config.mqtt_uri, NULL, NULL },
      { "mqtt_user", g_config.mqtt_user, NULL, NULL },
      { "mqtt_password", g_config.mqtt_password, NULL, NULL },
      { "mqtt_topic", g_config.mqtt_topic, NULL, NULL },
      { "multicast_group", g_config.multicast_group, NULL, NULL },
      { "multicast_port", NULL, NULL, &g_config.multicast_port },
      { "udp_port", NULL, NULL, &g_config.udp_port },
      { "ws_uri", g_config.ws_uri, NULL, NULL },
      { "ws_user", g_config.ws_user, NULL, NULL },
      { "ws_password", g_config.ws_password, NULL, NULL },
      { "timezone", g_config.tz, NULL, NULL },
      { "sntp_server", g_config.sntp_server, NULL, NULL },
      { "log_interval", NULL, NULL, &g_config.log_interval },
      { "brightness", NULL, NULL, &g_config.brightness },
      { "splash_time", NULL, NULL, &g_config.splash_time },
    };
    for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); i++) {
      if (strcmp(map[i].key, item->key)) {
        continue;
      }
      if (map[i].str) {
        strlcpy(buf, map[i].str, size);
      }
      else if (map[i].f) {
        snprintf(buf, size, "%g", (double) *map[i].f);
      }
      else {
        snprintf(buf, size, "%d", *map[i].i);
      }
    }
  }
}

const char *
config_item_check(const config_item_t *item, const char *text)
{
  static char why[64];
  switch (item->type) {
    case CFG_INT:
    case CFG_FLOAT: {
      char *end;
      double v = strtod(text, &end);
      while (*end == ' ') {
        end++;
      }
      if (end == text || *end || (item->type == CFG_INT && v != (int) v)) {
        return item->type == CFG_INT ? "Must be a whole number" : "Must be a number";
      }
      if (v < item->min || v > item->max) {
        snprintf(why, sizeof(why), "Must be %g to %g", item->min, item->max);
        return why;
      }
      return NULL;
    }
    case CFG_GUID: {
      uint8_t tmp[16];
      return config_parse_guid(text, tmp) >= ENERGY_GUID_MATCH_LEN ? NULL : "Needs 14 bytes, 25:00:...:0D";
    }
    case CFG_CHOICE:
      for (int i = 0; config_sources[i]; i++) {
        if (!strcmp(text, config_sources[i])) {
          return NULL;
        }
      }
      return "Not a source";
    default:
      if ((int) strlen(text) < item->min) {
        return "Must not be empty";
      }
      if ((int) strlen(text) > item->max) {
        snprintf(why, sizeof(why), "At most %d characters", (int) item->max);
        return why;
      }
      return NULL;
  }
}

// Set keys in config.json and write it. The other keys in it are kept.
static bool
write_file(cJSON *changes)
{
  if (!s_sd_mounted) {
    return false;
  }
  cJSON *root = NULL;
  FILE *f     = fopen(CONFIG_FILE, "r");
  if (f) {
    char *buf  = calloc(1, 4096);
    size_t len = buf ? fread(buf, 1, 4095, f) : 0;
    fclose(f);
    root = cJSON_ParseWithLength(buf, len);
    free(buf);
    if (!root) {
      ESP_LOGE(TAG, "%s is not valid JSON, it is not changed", CONFIG_FILE);
      return false;
    }
  }
  else {
    root = cJSON_CreateObject();
  }
  cJSON *item;
  cJSON_ArrayForEach(item, changes)
  {
    cJSON_DeleteItemFromObjectCaseSensitive(root, item->string);
    cJSON_AddItemToObject(root, item->string, cJSON_Duplicate(item, true));
  }
  char *json = cJSON_Print(root);
  cJSON_Delete(root);
  bool ok = false;
  if (json) {
    // Write a new file and then replace the old one, so a reset while writing
    // does not leave half a file
    static const char *tmp = "/sdcard/config.new";
    f                       = fopen(tmp, "w");
    if (f) {
      ok = fputs(json, f) >= 0 && fputs("\n", f) >= 0;
      ok = (fclose(f) == 0) && ok;
    }
    if (ok) {
      remove(CONFIG_FILE);
      ok = rename(tmp, CONFIG_FILE) == 0;
    }
    cJSON_free(json);
  }
  if (ok) {
    g_config.from_sd = true;
  }
  else {
    ESP_LOGE(TAG, "%s could not be written", CONFIG_FILE);
  }
  return ok;
}

bool
config_write(cJSON *changes)
{
  bool ok = write_file(changes);
  if (ok) {
    apply_json(changes);
  }
  return ok;
}

bool
config_can_save(void)
{
  return s_sd_mounted;
}

bool
config_save_item(const config_item_t *item, const char *text)
{
  if (config_item_check(item, text)) {
    return false;
  }
  cJSON *one = cJSON_CreateObject();
  if (item->type == CFG_INT || item->type == CFG_FLOAT) {
    cJSON_AddNumberToObject(one, item->key, strtod(text, NULL));
  }
  else {
    cJSON_AddStringToObject(one, item->key, text);
  }
  bool ok = write_file(one);
  if (ok) {
    apply_json(one);
  }
  cJSON_Delete(one);
  // Never log the value: it may be a password
  ESP_LOGI(TAG, "%s %s", item->key, ok ? "set on the screen, saved in " CONFIG_FILE : "could not be saved");
  return ok;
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
  s_sd_mounted = sd_mounted;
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
  g_config.splash_time         = CONFIG_ENERGY_SPLASH_TIME;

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
