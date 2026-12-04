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
  int pos = snprintf(buf, size, "Wi-Fi %s: ", g_config.wifi_ssid);
  if (s_wifi_up) {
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

static void
wifi_event_handler(void *arg, esp_event_base_t base, int32_t event_id, void *event_data)
{
  static bool started;

  if (base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
    esp_wifi_connect();
  }
  else if (base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
    s_wifi_up = false;
    ESP_LOGW(TAG, "Wi-Fi disconnected, reconnecting");
    esp_wifi_connect();
  }
  else if (base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
    ip_event_got_ip_t *event = event_data;
    s_ip                     = event->ip_info.ip;
    s_wifi_up                = true;
    ESP_LOGI(TAG, "Got IP address " IPSTR, IP2STR(&s_ip));
    if (!started) {
      started = true;
      sntp_start();
      mqtt_start();
    }
  }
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

  wifi_config_t wifi = { 0 };
  strlcpy((char *) wifi.sta.ssid, g_config.wifi_ssid, sizeof(wifi.sta.ssid));
  strlcpy((char *) wifi.sta.password, g_config.wifi_password, sizeof(wifi.sta.password));
  wifi.sta.threshold.authmode = g_config.wifi_password[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;

  ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
  ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi));
  ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));
  ESP_ERROR_CHECK(esp_wifi_start());
  ESP_LOGI(TAG, "Connecting to Wi-Fi '%s'", g_config.wifi_ssid);
}
