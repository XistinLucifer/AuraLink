// SPDX-FileCopyrightText: 2026 airplay-esp32 contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// Pure helpers, kept free of ESP-IDF so tests/soil can run them on a host.

#pragma once

#include <stdbool.h>

// Calibration used until the probe is calibrated from the web page: dry in
// open air reads about the top of the 12-bit ADC range, standing in water about
// 600. A calibration saved in NVS replaces these.
#define SOIL_DEFAULT_DRY_RAW 4095
#define SOIL_DEFAULT_WET_RAW 600
// Smallest dry-to-wet difference, in ADC counts, that is a usable calibration.
#define SOIL_MIN_SPAN       200
// The alert clears only this far above the point where it was raised.
#define SOIL_HYSTERESIS     10
#define SOIL_ALERT_MIN      5
#define SOIL_ALERT_MAX      80

static inline bool soil_calibration_valid(int dry, int wet) {
  const int span = wet > dry ? wet - dry : dry - wet;
  return dry >= 0 && wet >= 0 && span >= SOIL_MIN_SPAN;
}

// A reading far outside the calibrated range is a loose wire, not soil.
static inline bool soil_reading_plausible(int raw, int dry, int wet) {
  const int low = dry < wet ? dry : wet;
  const int high = dry < wet ? wet : dry;
  const int margin = (high - low) / 2;
  return raw >= low - margin && raw <= high + margin;
}

// 0 = the dry point, 100 = the wet point. Works whichever of the two is the
// larger number, so both resistive and capacitive probes fit.
static inline int soil_percent(int raw, int dry, int wet) {
  const int percent = (raw - dry) * 100 / (wet - dry);
  return percent < 0 ? 0 : percent > 100 ? 100 : percent;
}

static inline bool soil_needs_water(bool was_needed, int percent, int alert) {
  if (percent <= alert) {
    return true;
  }
  return percent >= alert + SOIL_HYSTERESIS ? false : was_needed;
}
