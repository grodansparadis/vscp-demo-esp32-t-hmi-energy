/*
  datalog.h - Log of the readings on the SD card

  Every g_config.log_interval seconds a row is added to
  /sdcard/energy/YYYYMMDD.csv (local date):

    epoch,time,r0,r1,...,r25

  epoch is the end of the interval (Unix time), time the same in local
  time. r0..r25 are the readings in the unit of the events (kWh, W, var,
  V, A): the mean over the interval, or for the meter readings (kWh,
  kvarh) the last value. A reading without a value is empty.

  This file is part of the VSCP (https://www.vscp.org)

  The MIT License (MIT)
  Copyright (C) 2026 Ake Hedman, the VSCP project <info@vscp.org>
*/

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SD_MOUNT_POINT "/sdcard"
#define LOG_DIR        SD_MOUNT_POINT "/energy"

/**
 * @brief Mount the SD card on SD_MOUNT_POINT
 * @return True if mounted
 */
bool datalog_mount(void);

/**
 * @brief Start the task that samples the readings and writes the log
 */
void datalog_start(void);

/**
 * @brief True if the SD card is mounted
 */
bool datalog_sd_ok(void);

/**
 * @brief SD card status for the info page
 */
void datalog_status(char *buf, size_t size);

/**
 * @brief Energy since midnight (local time)
 * @param ch CH_ENERGY_OUT or CH_ENERGY_IN
 * @param kwh Energy in kWh
 * @return False if not known
 */
bool datalog_today(int ch, float *kwh);

/**
 * @brief Read the history of a reading from the log, in the background
 * @param ch Reading
 * @param range_s Seconds back from now
 * @param npoints Number of points to get (at most 400)
 * @return Request id, or 0 if it could not be started (no SD card, no time)
 */
uint32_t datalog_history_request(int ch, uint32_t range_s, int npoints);

typedef enum {
  HISTORY_BUSY = 0,
  HISTORY_DONE,
  HISTORY_FAILED,
} history_state_t;

/**
 * @brief Get the result of a history request
 * @param id Request id
 * @param out npoints values in the unit shown, oldest first, NAN for no value
 * @return State. out is set when HISTORY_DONE
 */
history_state_t datalog_history_poll(uint32_t id, float *out);
