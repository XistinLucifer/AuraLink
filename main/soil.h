// SPDX-FileCopyrightText: 2026 airplay-esp32 contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "esp_err.h"
#include <stdbool.h>

typedef struct {
  bool calibrated;
  bool valid; // calibrated and the last reading is plausible
  bool needs_water;
  int raw;     // ADC counts, -1 before the first good read
  int percent; // 0..100, meaningful when valid
  int alert_percent;
  int dry_raw; // built-in default until calibrated from the web page
  int wet_raw; // built-in default until calibrated from the web page
} soil_status_t;

typedef enum {
  SOIL_POINT_DRY,
  SOIL_POINT_WET,
} soil_point_t;

/** Start periodic readings of the soil moisture probe. */
esp_err_t soil_init(void);

/**
 * The latest reading, from a cached copy. Never touches the hardware and never
 * waits for a reading in progress.
 */
void soil_get_status(soil_status_t *status);

/** Read the probe now. Blocks for about half a second. */
esp_err_t soil_read_now(void);

/** Read the probe now and store the result as the dry or wet point. */
esp_err_t soil_calibrate(soil_point_t point);

/** Moisture percentage at or below which the plant needs water. */
esp_err_t soil_set_alert_percent(int percent);
