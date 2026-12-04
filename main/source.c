/*
  source.c - Where the VSCP events come from

  mqtt        VSCP JSON events from an MQTT broker (the VSCP demo server)
  multicast   VSCP binary frames on a multicast group (224.0.23.158:9598)
  udp         VSCP binary frames sent to the display's UDP port (33333)
  ws1, ws2    A VSCP websocket server: text (ws1) or JSON (ws2) protocol

  Started when Wi-Fi has an IP address. Every event goes to the reading
  store in energy.c; events from other nodes are counted, not used.

  This file is part of the VSCP (https://www.vscp.org)

  The MIT License (MIT)
  Copyright (C) 2026 Ake Hedman, the VSCP project <info@vscp.org>
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <cJSON.h>
#include <esp_crt_bundle.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <esp_mac.h>
#include <esp_websocket_client.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <lwip/sockets.h>
#include <mqtt_client.h>

#include "config.h"
#include "energy.h"
#include "source.h"
#include "vscp_frame.h"

static const char *TAG = "source";

typedef enum { SRC_MQTT, SRC_MULTICAST, SRC_UDP, SRC_WS1, SRC_WS2, SRC_UNKNOWN } src_kind_t;

static src_kind_t s_kind = SRC_UNKNOWN;
static volatile bool s_connected; // MQTT connected, websocket logged in and open, socket ready
static volatile uint32_t s_events; // All VSCP events received
static volatile int64_t s_last_us; // When the last one came (esp_timer)
static volatile uint32_t s_rejected; // UDP frames that could not be used
static char s_error[64];           // Last problem, for the info page

static void
set_error(const char *fmt, const char *arg)
{
  snprintf(s_error, sizeof(s_error), fmt, arg);
}

static src_kind_t
kind_from_name(const char *name)
{
  static const char *names[] = { "mqtt", "multicast", "udp", "ws1", "ws2" };
  for (int i = 0; i < 5; i++) {
    if (!strcasecmp(name, names[i])) {
      return (src_kind_t) i;
    }
  }
  return SRC_UNKNOWN;
}

static void
client_id(char *buf, size_t size)
{
  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  snprintf(buf, size, "vscp-t-hmi-%02x%02x%02x", mac[3], mac[4], mac[5]);
}

///////////////////////////////////////////////////////////////////////////////
// MQTT

static esp_mqtt_client_handle_t s_mqtt;

static void
mqtt_event_handler(void *arg, esp_event_base_t base, int32_t event_id, void *event_data)
{
  esp_mqtt_event_handle_t event = event_data;
  switch ((esp_mqtt_event_id_t) event_id) {
    case MQTT_EVENT_CONNECTED:
      s_connected = true;
      s_error[0]  = '\0';
      ESP_LOGI(TAG, "MQTT connected, subscribing to %s", g_config.mqtt_topic);
      esp_mqtt_client_subscribe(s_mqtt, g_config.mqtt_topic, 0);
      break;

    case MQTT_EVENT_DISCONNECTED:
      s_connected = false;
      ESP_LOGW(TAG, "MQTT disconnected");
      break;

    case MQTT_EVENT_DATA:
      // Events are small. A message split in parts is not a meter event.
      if (event->current_data_offset == 0 && event->data_len == event->total_data_len) {
        s_events++;
        s_last_us = esp_timer_get_time();
        energy_handle_json(event->data, event->data_len);
      }
      break;

    case MQTT_EVENT_ERROR:
      ESP_LOGW(TAG, "MQTT error");
      set_error("%s", "connection error");
      break;

    default:
      break;
  }
}

static void
mqtt_start(void)
{
  char id[32];
  client_id(id, sizeof(id));
  esp_mqtt_client_config_t cfg = {
    .broker.address.uri                    = g_config.mqtt_uri,
    .broker.verification.crt_bundle_attach = esp_crt_bundle_attach, // For mqtts://
    .credentials.client_id                 = id,
    .credentials.username                  = g_config.mqtt_user[0] ? g_config.mqtt_user : NULL,
    .credentials.authentication.password   = g_config.mqtt_password[0] ? g_config.mqtt_password : NULL,
    .session.keepalive                     = 30,
    .buffer.size                           = 2048,
    .network.reconnect_timeout_ms          = 5000,
  };
  s_mqtt = esp_mqtt_client_init(&cfg);
  if (!s_mqtt) {
    ESP_LOGE(TAG, "MQTT client could not be created (URI %s)", g_config.mqtt_uri);
    set_error("%s", "bad broker URI");
    return;
  }
  esp_mqtt_client_register_event(s_mqtt, ESP_EVENT_ANY_ID, mqtt_event_handler, NULL);
  esp_mqtt_client_start(s_mqtt);
}

///////////////////////////////////////////////////////////////////////////////
// Multicast and UDP

static volatile bool s_rejoin; // Wi-Fi got a new address: join the multicast group again

static int
udp_open(void)
{
  int port = s_kind == SRC_MULTICAST ? g_config.multicast_port : g_config.udp_port;
  int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  if (sock < 0) {
    return -1;
  }
  int on = 1;
  setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
  struct sockaddr_in addr = {
    .sin_family      = AF_INET,
    .sin_port        = htons(port),
    .sin_addr.s_addr = htonl(INADDR_ANY),
  };
  if (bind(sock, (struct sockaddr *) &addr, sizeof(addr)) < 0) {
    ESP_LOGE(TAG, "UDP port %d could not be opened", port);
    close(sock);
    return -1;
  }
  struct timeval tv = { .tv_sec = 1 };
  setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
  return sock;
}

static bool
multicast_join(int sock, bool join)
{
  struct ip_mreq mreq = { .imr_interface.s_addr = htonl(INADDR_ANY) };
  if (!inet_aton(g_config.multicast_group, &mreq.imr_multiaddr) || !IN_MULTICAST(ntohl(mreq.imr_multiaddr.s_addr))) {
    set_error("not a multicast group: %s", g_config.multicast_group);
    return false;
  }
  int r = setsockopt(sock, IPPROTO_IP, join ? IP_ADD_MEMBERSHIP : IP_DROP_MEMBERSHIP, &mreq, sizeof(mreq));
  if (join && r < 0) {
    set_error("%s", "could not join the multicast group");
    return false;
  }
  return true;
}

static void
udp_task(void *arg)
{
  static uint8_t buf[1500];
  int sock = -1;
  bool joined = false;
  uint32_t last_reason_log = 0;

  for (;;) {
    if (sock < 0) {
      sock = udp_open();
      if (sock < 0) {
        set_error("%s", "UDP port could not be opened");
        vTaskDelay(pdMS_TO_TICKS(5000));
        continue;
      }
      joined = false;
    }
    if (s_kind == SRC_MULTICAST && (!joined || s_rejoin)) {
      if (joined) {
        multicast_join(sock, false);
      }
      s_rejoin = false;
      joined   = multicast_join(sock, true);
      if (joined) {
        ESP_LOGI(TAG, "Joined multicast group %s port %d", g_config.multicast_group, g_config.multicast_port);
      }
    }
    s_connected = s_kind == SRC_UDP || joined;

    int n = recv(sock, buf, sizeof(buf), 0);
    if (n <= 0) {
      continue; // Timeout
    }
    vscp_frame_event_t ev;
    vscp_frame_result_t r = vscp_frame_decode(buf, n, &ev);
    if (r == VSCP_FRAME_OK) {
      s_events++;
      s_last_us = esp_timer_get_time();
      energy_handle_event(ev.vscp_class, ev.guid, ev.data, ev.size);
    }
    else if (r != VSCP_FRAME_NOT_EVENT) {
      s_rejected++;
      set_error("frame not used: %s", vscp_frame_result_text(r));
      uint32_t now = xTaskGetTickCount();
      if (now - last_reason_log > pdMS_TO_TICKS(10000)) { // Not more than every 10 s
        last_reason_log = now;
        ESP_LOGW(TAG, "Frame of %d bytes not used: %s", n, vscp_frame_result_text(r));
      }
    }
  }
}

static void
udp_start(void)
{
  if (g_config.hmac && !g_config.frame_key_len) {
    ESP_LOGE(TAG, "An HMAC key needs an encryption key too");
  }
  if (!vscp_frame_set_keys(g_config.frame_key_len ? g_config.frame_key : NULL, g_config.frame_key_len,
                           g_config.hmac ? g_config.hmac_key : NULL)) {
    set_error("%s", "keys could not be used");
  }
  xTaskCreate(udp_task, "udp", 4096, NULL, 5, NULL);
}

///////////////////////////////////////////////////////////////////////////////
// Websocket ws1 and ws2
//
// Server: "+;AUTH0;<sid>"                   ws2: {"type":"+","args":["AUTH0","<sid>"]}
// Client: "C;AUTH;<sid>;<crypto>"           ws2: {"type":"CMD","command":"AUTH","args":{"iv":..,"crypto":..}}
//         crypto = AES-128-CBC("user:password", zero padded), key = vscpkey, iv = sid
// Server: "+;AUTH1;..."                     ws2: {"type":"+","command":"AUTH",...}
// Client: "C;OPEN"                          ws2: {"type":"CMD","command":"OPEN","args":{}}
// Server: "E;head,class,type,obid,datetime,timestamp,GUID,data,..."
//                                           ws2: {"type":"EVENT","event":{"class":..,"guid":..,"data":[..]}}

static esp_websocket_client_handle_t s_ws;
static char s_ws_uri[160];

static void
ws_send(const char *text)
{
  esp_websocket_client_send_text(s_ws, text, strlen(text), pdMS_TO_TICKS(2000));
}

static void
ws_auth(const char *sid_hex)
{
  uint8_t sid[16];
  if (config_parse_hex(sid_hex, sid, sizeof(sid)) != 16) {
    ESP_LOGE(TAG, "Bad session id from the server");
    return;
  }
  char creds[130];
  int len = snprintf(creds, sizeof(creds), "%s:%s", g_config.ws_user, g_config.ws_password);
  uint8_t crypto[144];
  size_t clen = vscp_aes128_zeropad_encrypt(g_config.ws_key, sid, (const uint8_t *) creds, len, crypto);
  memset(creds, 0, sizeof(creds));
  char hex[2 * sizeof(crypto) + 1];
  for (size_t i = 0; i < clen; i++) {
    sprintf(hex + 2 * i, "%02X", crypto[i]);
  }
  hex[2 * clen] = '\0';

  char msg[400];
  if (s_kind == SRC_WS1) {
    snprintf(msg, sizeof(msg), "C;AUTH;%s;%s", sid_hex, hex);
  }
  else {
    snprintf(msg, sizeof(msg), "{\"type\":\"CMD\",\"command\":\"AUTH\",\"args\":{\"iv\":\"%s\",\"crypto\":\"%s\"}}",
             sid_hex, hex);
  }
  ws_send(msg);
}

static void
ws_open(void)
{
  ESP_LOGI(TAG, "Logged in to the websocket server, opening the event stream");
  ws_send(s_kind == SRC_WS1 ? "C;OPEN" : "{\"type\":\"CMD\",\"command\":\"OPEN\",\"args\":{}}");
}

// E;head,class,type,obid,datetime,timestamp,GUID,data,...
static void
ws1_event(char *line)
{
  char *save = NULL;
  char *field[7];
  // strtok_r would skip the empty datetime, so split by hand
  char *p = line;
  for (int i = 0; i < 7; i++) {
    field[i] = p;
    p        = strchr(p, ',');
    if (!p) {
      if (i < 6) {
        return;
      }
      break;
    }
    *p++ = '\0';
  }
  uint8_t guid[16];
  if (config_parse_guid(field[6], guid) != 16) {
    return;
  }
  uint8_t data[VSCP_FRAME_MAX_DATA];
  size_t n = 0;
  if (p) {
    for (char *tok = strtok_r(p, ",", &save); tok && n < sizeof(data); tok = strtok_r(NULL, ",", &save)) {
      data[n++] = (uint8_t) strtol(tok, NULL, 0);
    }
  }
  s_events++;
  s_last_us = esp_timer_get_time();
  energy_handle_event(atoi(field[1]), guid, data, n);
}

static void
ws1_message(char *msg)
{
  if (!strncmp(msg, "E;", 2)) {
    ws1_event(msg + 2);
  }
  else if (!strncmp(msg, "+;AUTH0;", 8)) {
    ws_auth(msg + 8);
  }
  else if (!strncmp(msg, "+;AUTH1", 7) || !strncmp(msg, "+;AUTH;", 7)) {
    ws_open();
  }
  else if (!strncmp(msg, "+;OPEN", 6)) {
    s_connected = true;
    s_error[0]  = '\0';
  }
  else if (msg[0] == '-') {
    ESP_LOGW(TAG, "Websocket server: %s", msg);
    set_error("server: %s", msg + 2);
  }
}

static void
ws2_message(const char *msg, size_t len)
{
  cJSON *root = cJSON_ParseWithLength(msg, len);
  if (!root) {
    return;
  }
  const cJSON *type    = cJSON_GetObjectItemCaseSensitive(root, "type");
  const cJSON *command = cJSON_GetObjectItemCaseSensitive(root, "command");
  const cJSON *args    = cJSON_GetObjectItemCaseSensitive(root, "args");
  const char *t        = cJSON_IsString(type) ? type->valuestring : "";
  const char *cmd      = cJSON_IsString(command) ? command->valuestring : "";

  if (!strcmp(t, "EVENT") || !strcmp(t, "E")) {
    const cJSON *event = cJSON_GetObjectItemCaseSensitive(root, "event");
    if (cJSON_IsObject(event)) {
      s_events++;
      s_last_us = esp_timer_get_time();
      energy_handle_json_event(event);
    }
  }
  else if (!strcmp(t, "+")) {
    const cJSON *a0 = cJSON_IsArray(args) ? cJSON_GetArrayItem(args, 0) : NULL;
    const cJSON *a1 = cJSON_IsArray(args) ? cJSON_GetArrayItem(args, 1) : NULL;
    if (cJSON_IsString(a0) && !strcmp(a0->valuestring, "AUTH0") && cJSON_IsString(a1)) {
      ws_auth(a1->valuestring);
    }
    else if (!strcasecmp(cmd, "AUTH")) {
      ws_open();
    }
    else if (!strcasecmp(cmd, "OPEN")) {
      s_connected = true;
      s_error[0]  = '\0';
    }
  }
  else if (!strcmp(t, "-")) {
    const cJSON *errstr = cJSON_GetObjectItemCaseSensitive(root, "errstr");
    ESP_LOGW(TAG, "Websocket server: %s %s", cmd, cJSON_IsString(errstr) ? errstr->valuestring : "");
    char buf[48];
    snprintf(buf, sizeof(buf), "%s %s", cmd, cJSON_IsString(errstr) ? errstr->valuestring : "failed");
    set_error("server: %s", buf);
  }
  cJSON_Delete(root);
}

static void
ws_event_handler(void *arg, esp_event_base_t base, int32_t event_id, void *event_data)
{
  esp_websocket_event_data_t *data = event_data;
  switch (event_id) {
    case WEBSOCKET_EVENT_CONNECTED:
      ESP_LOGI(TAG, "Websocket connected to %s", s_ws_uri);
      break; // The server sends AUTH0
    case WEBSOCKET_EVENT_DISCONNECTED:
    case WEBSOCKET_EVENT_CLOSED:
      if (s_connected) {
        ESP_LOGW(TAG, "Websocket disconnected");
      }
      s_connected = false;
      break;
    case WEBSOCKET_EVENT_ERROR:
      set_error("%s", "connection error");
      break;
    case WEBSOCKET_EVENT_DATA:
      // Text frames that are not split
      if (data->op_code == 0x01 && data->payload_offset == 0 && data->data_len == data->payload_len) {
        if (s_kind == SRC_WS1) {
          char *msg = malloc(data->data_len + 1);
          if (msg) {
            memcpy(msg, data->data_ptr, data->data_len);
            msg[data->data_len] = '\0';
            ws1_message(msg);
            free(msg);
          }
        }
        else {
          ws2_message(data->data_ptr, data->data_len);
        }
      }
      break;
    default:
      break;
  }
}

static void
ws_start(void)
{
  if (!g_config.ws_uri[0]) {
    ESP_LOGE(TAG, "No websocket server set (ws_uri)");
    set_error("%s", "no server set (ws_uri)");
    return;
  }
  // Add /ws1 or /ws2 if the URI has no path
  strlcpy(s_ws_uri, g_config.ws_uri, sizeof(s_ws_uri));
  const char *host = strstr(s_ws_uri, "://");
  if (host && !strchr(host + 3, '/')) {
    strlcat(s_ws_uri, s_kind == SRC_WS1 ? "/ws1" : "/ws2", sizeof(s_ws_uri));
  }

  esp_websocket_client_config_t cfg = {
    .uri                  = s_ws_uri,
    .buffer_size          = 2048,
    .reconnect_timeout_ms = 5000,
    .network_timeout_ms   = 10000,
    .crt_bundle_attach    = esp_crt_bundle_attach, // For wss://
  };
  s_ws = esp_websocket_client_init(&cfg);
  if (!s_ws) {
    set_error("%s", "bad server URI");
    return;
  }
  esp_websocket_register_events(s_ws, WEBSOCKET_EVENT_ANY, ws_event_handler, NULL);
  esp_websocket_client_start(s_ws);
}

///////////////////////////////////////////////////////////////////////////////

void
source_start(void)
{
  s_kind = kind_from_name(g_config.source);
  switch (s_kind) {
    case SRC_MQTT:
      mqtt_start();
      break;
    case SRC_MULTICAST:
    case SRC_UDP:
      udp_start();
      break;
    case SRC_WS1:
    case SRC_WS2:
      ws_start();
      break;
    default:
      ESP_LOGE(TAG, "Unknown event source '%s' (mqtt, multicast, udp, ws1 or ws2)", g_config.source);
      set_error("unknown source '%s'", g_config.source);
      return;
  }
  ESP_LOGI(TAG, "Events from %s", source_name());
}

void
source_new_address(void)
{
  s_rejoin = true;
}

bool
source_connected(void)
{
  return s_connected;
}

uint32_t
source_event_count(void)
{
  return s_events;
}

// The source in use, or the one set if it has not been started yet (no IP address yet)
static src_kind_t
current_kind(void)
{
  return s_kind != SRC_UNKNOWN ? s_kind : kind_from_name(g_config.source);
}

const char *
source_name(void)
{
  static const char *names[] = { "MQTT", "multicast", "UDP", "websocket ws1", "websocket ws2", "?" };
  return names[current_kind()];
}

void
source_status(char *buf, size_t size)
{
  int pos = 0;
  switch (current_kind()) {
    case SRC_MQTT:
      pos = snprintf(buf, size, "MQTT %s\n%s, %s", g_config.mqtt_uri, g_config.mqtt_topic,
                     s_connected ? "connected" : "not connected");
      break;
    case SRC_MULTICAST:
      pos = snprintf(buf, size, "Multicast %s port %d%s", g_config.multicast_group, g_config.multicast_port,
                     g_config.frame_key_len ? (g_config.hmac ? ", AES+HMAC" : ", AES") : "");
      break;
    case SRC_UDP:
      pos = snprintf(buf, size, "UDP port %d%s", g_config.udp_port,
                     g_config.frame_key_len ? (g_config.hmac ? ", AES+HMAC" : ", AES") : "");
      break;
    case SRC_WS1:
    case SRC_WS2:
      pos = snprintf(buf, size, "%s\n%s", s_ws_uri[0] ? s_ws_uri : "(no server set)",
                     s_connected ? "logged in, receiving" : "not connected");
      break;
    default:
      pos = snprintf(buf, size, "Unknown source '%s'", g_config.source);
      break;
  }
  char any[40], meter[40];
  energy_format_when(s_last_us, any, sizeof(any));
  energy_format_when(energy_last_us(-1), meter, sizeof(meter));
  pos += snprintf(buf + pos, size - pos, "\n%lu events, last %s\n%lu from the meter, last %s",
                  (unsigned long) s_events, any, (unsigned long) energy_event_count(), meter);
  if (s_rejected) {
    pos += snprintf(buf + pos, size - pos, ", %lu frames not used", (unsigned long) s_rejected);
  }
  if (s_error[0] && (!s_connected || s_rejected)) {
    snprintf(buf + pos, size - pos, "\n%s", s_error);
  }
}
