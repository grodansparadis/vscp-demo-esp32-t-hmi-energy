/*
  net.h - Wi-Fi and SNTP; starts the event source (source.c)

  This file is part of the VSCP (https://www.vscp.org)

  The MIT License (MIT)
  Copyright (C) 2026 Ake Hedman, the VSCP project <info@vscp.org>
*/

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * @brief Connect to Wi-Fi, then start SNTP and the event source (settings in g_config)
 */
void net_start(void);

/**
 * @brief Network and event source status for the info page
 */
void net_status(char *buf, size_t size);

bool net_wifi_connected(void);

// A network found by a scan
typedef struct {
  char ssid[33];
  int8_t rssi;
  bool secure; // Needs a password
} net_ap_t;

typedef enum {
  NET_SCAN_IDLE,
  NET_SCAN_BUSY,
  NET_SCAN_DONE,
  NET_SCAN_FAILED,
} net_scan_state_t;

/**
 * @brief Start a Wi-Fi scan. Poll for the result with net_scan_poll.
 */
void net_scan_start(void);

/**
 * @brief Poll a scan started with net_scan_start
 * @param aps The networks found, strongest first, each name once
 * @param max Size of aps
 * @param n Number of networks found
 * @return NET_SCAN_DONE once when the result is in aps
 */
net_scan_state_t net_scan_poll(net_ap_t *aps, int max, int *n);

/**
 * @brief Connect to another network (also sets g_config). Not saved.
 */
void net_wifi_set(const char *ssid, const char *password);

/**
 * @brief Why the last connection attempt failed
 * @return A text, or NULL if it has not failed since net_wifi_set
 */
const char *net_wifi_failure(void);

/**
 * @brief IP address as text, empty if not connected
 */
void net_wifi_ip(char *buf, size_t size);
