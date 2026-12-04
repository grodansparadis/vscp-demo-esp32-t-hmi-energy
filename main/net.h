/*
  net.h - Wi-Fi, SNTP and the MQTT subscription

  This file is part of the VSCP (https://www.vscp.org)

  The MIT License (MIT)
  Copyright (C) 2026 Ake Hedman, the VSCP project <info@vscp.org>
*/

#pragma once

#include <stdbool.h>
#include <stddef.h>

/**
 * @brief Connect to Wi-Fi, then start SNTP and MQTT (settings in g_config)
 */
void net_start(void);

/**
 * @brief Network status for the info page
 */
void net_status(char *buf, size_t size);

bool net_wifi_connected(void);
bool net_mqtt_connected(void);
