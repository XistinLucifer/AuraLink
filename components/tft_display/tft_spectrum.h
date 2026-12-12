// SPDX-FileCopyrightText: 2026 AuraLink contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

/**
 * Frequency bands for the visualizer: a 512-point FFT of the latest audio,
 * grouped into log-spaced bands, auto-ranged and smoothed. No ESP-IDF
 * dependencies and no allocation; the caller owns the struct (about 10 KB).
 */

#include <stdbool.h>
#include <stdint.h>

#define TFT_SPECTRUM_SAMPLES 512
#define TFT_SPECTRUM_BANDS   12

typedef struct {
  float level[TFT_SPECTRUM_BANDS]; // 0..1, smoothed
  float overall;                   // 0..1, mean of the levels
  float reference_db;              // the level that currently reads as 1

  // Tables and working memory.
  float window[TFT_SPECTRUM_SAMPLES];
  float cosine[TFT_SPECTRUM_SAMPLES / 2];
  float sine[TFT_SPECTRUM_SAMPLES / 2];
  float re[TFT_SPECTRUM_SAMPLES];
  float im[TFT_SPECTRUM_SAMPLES];
} tft_spectrum_t;

void tft_spectrum_init(tft_spectrum_t *s);

/**
 * Advance by one frame. @p samples holds TFT_SPECTRUM_SAMPLES mono samples, or
 * is NULL for silence, which lets the bands fall back to exactly 0.
 */
void tft_spectrum_update(tft_spectrum_t *s, const int16_t *samples);
