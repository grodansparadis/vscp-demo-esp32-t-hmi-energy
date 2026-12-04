/*
  source.h - Where the VSCP events come from: MQTT, VSCP multicast, VSCP UDP
             or a VSCP websocket server (ws1, ws2). Set by g_config.source.

  This file is part of the VSCP (https://www.vscp.org)

  The MIT License (MIT)
  Copyright (C) 2026 Ake Hedman, the VSCP project <info@vscp.org>
*/

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * @brief Start receiving events. Call when Wi-Fi has an IP address.
 */
void source_start(void);

/**
 * @brief Wi-Fi got a (new) IP address
 */
void source_new_address(void);

/**
 * @brief Connected (MQTT), logged in (websocket), or listening (multicast, UDP)
 */
bool source_connected(void);

/**
 * @brief Number of VSCP events received, from all nodes
 */
uint32_t source_event_count(void);

/**
 * @brief "MQTT", "multicast", "UDP", "websocket ws1" or "websocket ws2"
 */
const char *source_name(void);

/**
 * @brief Status for the info page
 */
void source_status(char *buf, size_t size);
