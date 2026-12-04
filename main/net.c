/*
  net.c - Wi-Fi, SNTP and the MQTT subscription

  This file is part of the VSCP (https://www.vscp.org)

  The MIT License (MIT)
  Copyright (C) 2026 Ake Hedman, the VSCP project <info@vscp.org>
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <esp_crt_bundle.h>
#include <esp_event.h>
#include <esp_log.h>
#include <esp_mac.h>
#include <esp_netif.h>
#include <esp_netif_sntp.h>
#include <esp_wifi.h>
#include <mqtt_client.h>

#include "config.h"
#include "energy.h"
#include "net.h"

static const char *TAG = "net";

static esp_netif_t *s_netif;
static esp_mqtt_client_handle_t s_mqtt;
static volatile bool s_wifi_up;
static volatile bool s_mqtt_up;
static esp_ip4_addr_t s_ip;
static volatile bool s_hold;      // No reconnect: a scan or a change of network
static volatile bool s_assoc;     // Associated with the access point
static volatile bool s_leaving;   // Disconnected by us: the disconnect event does not reconnect
static volatile int s_reason;     // Last reason for a disconnect, 0 when connected
static volatile int s_scan_state; // net_scan_state_t
static volatile bool s_scan_pending;
static int s_scan_tries;

bool
net_wifi_connected(void)
{
  return s_wifi_up;
}

bool
net_mqtt_connected(void)
{
  return s_mqtt_up;
}

void
net_status(char *buf, size_t size)
{
  int pos = snprintf(buf, size, "Wi-Fi %s: ", g_config.wifi_ssid[0] ? g_config.wifi_ssid : "(not set)");
  if (!g_config.wifi_ssid[0]) {
    pos += snprintf(buf + pos, size - pos, "use Wi-Fi setup\n");
  }
  else if (s_wifi_up) {
    wifi_ap_record_t ap;
    int rssi = (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) ? ap.rssi : 0;
    pos += snprintf(buf + pos, size - pos, IPSTR " (%d dBm)\n", IP2STR(&s_ip), rssi);
  }
  else {
    pos += snprintf(buf + pos, size - pos, "connecting...\n");
  }
  snprintf(buf + pos, size - pos, "MQTT %s\n%s, %s\n%lu events", g_config.mqtt_uri, g_config.mqtt_topic,
           s_mqtt_up ? "connected" : "not connected", (unsigned long) energy_event_count());
}

///////////////////////////////////////////////////////////////////////////////
// MQTT

static void
mqtt_event_handler(void *arg, esp_event_base_t base, int32_t event_id, void *event_data)
{
  esp_mqtt_event_handle_t event = event_data;
  switch ((esp_mqtt_event_id_t) event_id) {
    case MQTT_EVENT_CONNECTED:
      s_mqtt_up = true;
      ESP_LOGI(TAG, "MQTT connected, subscribing to %s", g_config.mqtt_topic);
      esp_mqtt_client_subscribe(s_mqtt, g_config.mqtt_topic, 0);
      break;

    case MQTT_EVENT_DISCONNECTED:
      s_mqtt_up = false;
      ESP_LOGW(TAG, "MQTT disconnected");
      break;

    case MQTT_EVENT_DATA:
      // Events are small. A message split in parts is not a meter event.
      if (event->current_data_offset == 0 && event->data_len == event->total_data_len) {
        energy_handle_json(event->data, event->data_len);
      }
      break;

    case MQTT_EVENT_ERROR:
      ESP_LOGW(TAG, "MQTT error");
      break;

    default:
      break;
  }
}

static void
mqtt_start(void)
{
  uint8_t mac[6];
  char client_id[32];
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  snprintf(client_id, sizeof(client_id), "vscp-t-hmi-%02x%02x%02x", mac[3], mac[4], mac[5]);

  esp_mqtt_client_config_t cfg = {
    .broker.address.uri                  = g_config.mqtt_uri,
    .broker.verification.crt_bundle_attach = esp_crt_bundle_attach, // For mqtts://
    .credentials.client_id               = client_id,
    .credentials.username                = g_config.mqtt_user[0] ? g_config.mqtt_user : NULL,
    .credentials.authentication.password = g_config.mqtt_password[0] ? g_config.mqtt_password : NULL,
    .session.keepalive                   = 30,
    .buffer.size                         = 2048,
    .network.reconnect_timeout_ms        = 5000,
  };
  s_mqtt = esp_mqtt_client_init(&cfg);
  if (!s_mqtt) {
    ESP_LOGE(TAG, "MQTT client could not be created (URI %s)", g_config.mqtt_uri);
    return;
  }
  esp_mqtt_client_register_event(s_mqtt, ESP_EVENT_ANY_ID, mqtt_event_handler, NULL);
  esp_mqtt_client_start(s_mqtt);
}

///////////////////////////////////////////////////////////////////////////////
// Wi-Fi

static void
sntp_start(void)
{
  esp_sntp_config_t cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG(g_config.sntp_server);
  esp_netif_sntp_init(&cfg);
}

// Disconnect, and keep the disconnect event from reconnecting
static void
wifi_disconnect(void)
{
  s_leaving = s_assoc;
  esp_wifi_disconnect();
}

static void
wifi_connect(void)
{
  if (g_config.wifi_ssid[0] && !s_hold) {
    esp_wifi_connect();
  }
}

static void
wifi_event_handler(void *arg, esp_event_base_t base, int32_t event_id, void *event_data)
{
  static bool started;

  if (base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
    wifi_connect();
  }
  else if (base == WIFI_EVENT && event_id == WIFI_EVENT_STA_CONNECTED) {
    s_assoc   = true;
    s_leaving = false;
  }
  else if (base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
    wifi_event_sta_disconnected_t *event = event_data;
    s_wifi_up                            = false;
    s_assoc                              = false;
    bool own = event->reason == WIFI_REASON_ASSOC_LEAVE || event->reason == WIFI_REASON_STA_LEAVING;
    if (s_leaving && own) {
      s_leaving = false; // Our own disconnect, whoever disconnected connects again
      return;
    }
    if (!own) {
      s_reason = event->reason; // Not just a stopped attempt
    }
    ESP_LOGW(TAG, "Wi-Fi disconnected (reason %d), reconnecting", event->reason);
    wifi_connect();
  }
  else if (base == WIFI_EVENT && event_id == WIFI_EVENT_SCAN_DONE) {
    wifi_event_sta_scan_done_t *event = event_data;
    s_scan_state                      = event->status == 0 ? NET_SCAN_DONE : NET_SCAN_FAILED;
    if (s_hold) {
      s_hold = false;
      if (!s_wifi_up) {
        wifi_connect();
      }
    }
  }
  else if (base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
    ip_event_got_ip_t *event = event_data;
    s_ip                     = event->ip_info.ip;
    s_reason                 = 0;
    s_wifi_up                = true;
    ESP_LOGI(TAG, "Got IP address " IPSTR, IP2STR(&s_ip));
    if (!started) {
      started = true;
      sntp_start();
      mqtt_start();
    }
  }
}

static void
wifi_apply_config(void)
{
  wifi_config_t wifi = { 0 };
  strlcpy((char *) wifi.sta.ssid, g_config.wifi_ssid, sizeof(wifi.sta.ssid));
  strlcpy((char *) wifi.sta.password, g_config.wifi_password, sizeof(wifi.sta.password));
  wifi.sta.threshold.authmode = g_config.wifi_password[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
  esp_wifi_set_config(WIFI_IF_STA, &wifi);
}

void
net_wifi_set(const char *ssid, const char *password)
{
  if (ssid != g_config.wifi_ssid) {
    strlcpy(g_config.wifi_ssid, ssid, sizeof(g_config.wifi_ssid));
    strlcpy(g_config.wifi_password, password, sizeof(g_config.wifi_password));
  }
  ESP_LOGI(TAG, "Connecting to Wi-Fi '%s'", g_config.wifi_ssid);
  wifi_disconnect();
  s_wifi_up = false;
  s_reason  = 0;
  wifi_apply_config();
  wifi_connect();
}

const char *
net_wifi_failure(void)
{
  switch (s_reason) {
    case 0:
      return NULL;
    case WIFI_REASON_AUTH_FAIL:
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_MIC_FAILURE:
      return "wrong password?";
    case WIFI_REASON_NO_AP_FOUND:
      return "network not found";
    case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
    case WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD:
      return "security not supported";
    case WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD:
      return "signal too weak";
    default: {
      static char buf[24];
      snprintf(buf, sizeof(buf), "reason %d", s_reason);
      return buf;
    }
  }
}

void
net_wifi_ip(char *buf, size_t size)
{
  if (s_wifi_up) {
    snprintf(buf, size, IPSTR, IP2STR(&s_ip));
  }
  else if (size) {
    buf[0] = '\0';
  }
}

static void
scan_try(void)
{
  wifi_scan_config_t cfg = { 0 };
  esp_err_t err          = esp_wifi_scan_start(&cfg, false);
  if (err == ESP_OK) {
    s_scan_pending = false;
  }
  else {
    ESP_LOGD(TAG, "Scan not started yet: %s", esp_err_to_name(err));
  }
}

void
net_scan_start(void)
{
  if (s_scan_state == NET_SCAN_BUSY) {
    return;
  }
  s_scan_state   = NET_SCAN_BUSY;
  s_scan_pending = true;
  s_scan_tries   = 0;
  if (!s_wifi_up) {
    // A scan cannot run while the station is trying to connect
    s_hold = true;
    wifi_disconnect();
  }
  scan_try();
}

static int
ap_compare(const void *a, const void *b)
{
  return ((const net_ap_t *) b)->rssi - ((const net_ap_t *) a)->rssi;
}

net_scan_state_t
net_scan_poll(net_ap_t *aps, int max, int *n)
{
  *n = 0;
  if (s_scan_state == NET_SCAN_BUSY && s_scan_pending) {
    if (++s_scan_tries > 25) {
      ESP_LOGW(TAG, "Wi-Fi scan could not be started");
      s_scan_state = NET_SCAN_FAILED;
      s_hold       = false;
      wifi_connect();
    }
    else {
      scan_try();
    }
  }
  if (s_scan_state == NET_SCAN_FAILED) {
    s_scan_state = NET_SCAN_IDLE;
    esp_wifi_clear_ap_list();
    return NET_SCAN_FAILED;
  }
  if (s_scan_state != NET_SCAN_DONE) {
    return (net_scan_state_t) s_scan_state;
  }
  s_scan_state = NET_SCAN_IDLE;

  uint16_t count = 0;
  esp_wifi_scan_get_ap_num(&count);
  if (count > 40) {
    count = 40;
  }
  wifi_ap_record_t *rec = calloc(count ? count : 1, sizeof(wifi_ap_record_t));
  if (!rec) {
    esp_wifi_clear_ap_list();
    return NET_SCAN_FAILED;
  }
  esp_wifi_scan_get_ap_records(&count, rec);
  for (int i = 0; i < count; i++) {
    const char *ssid = (const char *) rec[i].ssid;
    if (!ssid[0]) {
      continue; // Hidden network
    }
    int j;
    for (j = 0; j < *n; j++) {
      if (!strcmp(aps[j].ssid, ssid)) {
        break;
      }
    }
    if (j < *n) { // Same network, another access point
      if (rec[i].rssi > aps[j].rssi) {
        aps[j].rssi = rec[i].rssi;
      }
      continue;
    }
    if (*n == max) {
      continue;
    }
    strlcpy(aps[*n].ssid, ssid, sizeof(aps[*n].ssid));
    aps[*n].rssi   = rec[i].rssi;
    aps[*n].secure = rec[i].authmode != WIFI_AUTH_OPEN && rec[i].authmode != WIFI_AUTH_OWE;
    (*n)++;
  }
  free(rec);
  qsort(aps, *n, sizeof(net_ap_t), ap_compare);
  return NET_SCAN_DONE;
}

void
net_start(void)
{
  setenv("TZ", g_config.tz, 1);
  tzset();

  ESP_ERROR_CHECK(esp_netif_init());
  ESP_ERROR_CHECK(esp_event_loop_create_default());
  s_netif = esp_netif_create_default_wifi_sta();
  esp_netif_set_hostname(s_netif, "vscp-t-hmi-energy");

  wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
  ESP_ERROR_CHECK(esp_wifi_init(&init));
  ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event_handler, NULL));
  ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_event_handler, NULL));

  ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
  wifi_apply_config();
  ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));
  ESP_ERROR_CHECK(esp_wifi_start());
  if (g_config.wifi_ssid[0]) {
    ESP_LOGI(TAG, "Connecting to Wi-Fi '%s'", g_config.wifi_ssid);
  }
  else {
    ESP_LOGW(TAG, "No Wi-Fi network set");
  }
}
