// SPDX-FileCopyrightText: 2026 AuraLink contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

/**
 * The TFT screen: a retro hi-fi dashboard drawn straight onto an ivory
 * background that fills the panel. Album art sits on the left, track text in
 * the middle and a snake plant with its soil moisture gauge on the right; the
 * progress bar and a single local-mute button run underneath the music.
 *
 * Rendering is split in two so a progress tick does not redraw everything
 * else: render_static() paints the background, artwork, text and plant;
 * render_dynamic() paints the progress, times and the button on top of a copy
 * of that. Pure drawing code, no ESP-IDF dependencies.
 */

#include "tft_gfx.h"

#include <stdbool.h>
#include <stdint.h>

#define TFT_UI_WIDTH    320
#define TFT_UI_HEIGHT   240
#define TFT_UI_ART_SIZE 112
#define TFT_UI_TEXT_MAX 64

typedef enum {
  TFT_UI_SOURCE_NONE = 0,
  TFT_UI_SOURCE_AIRPLAY,
  TFT_UI_SOURCE_RADIO,
  TFT_UI_SOURCE_OTHER,
} tft_ui_source_t;

typedef enum {
  TFT_UI_IDLE = 0,
  TFT_UI_CONNECTED,
  TFT_UI_PLAYING,
  TFT_UI_PAUSED,
} tft_ui_play_t;

typedef enum {
  TFT_UI_SOIL_UNAVAILABLE = 0, // no sensor support, or not calibrated yet
  TFT_UI_SOIL_OFFLINE,         // calibrated, but no plausible reading
  TFT_UI_SOIL_GOOD,
  TFT_UI_SOIL_LOW, // not yet at the watering level, but close
  TFT_UI_SOIL_NEEDS_WATER,
} tft_ui_soil_t;

typedef struct {
  // Static layer
  tft_ui_source_t source;
  char title[TFT_UI_TEXT_MAX];
  char artist[TFT_UI_TEXT_MAX];
  char album[TFT_UI_TEXT_MAX];
  const uint16_t *art;  // TFT_UI_ART_SIZE^2 native RGB565, or NULL
  uint32_t art_version; // changes when the pixels behind `art` do
  tft_ui_soil_t soil;
  int soil_percent; // shown only for GOOD, LOW and NEEDS_WATER

  // Dynamic layer
  tft_ui_play_t play;
  uint32_t position_secs;
  uint32_t duration_secs;
  bool muted;
  bool mute_available; // the button is live (an AirPlay session is up)
} tft_ui_state_t;

/** What the plant monitor shows for a soil sensor status. */
tft_ui_soil_t tft_ui_soil_state(bool calibrated, bool valid, bool needs_water,
                                int percent, int alert_percent);

void tft_ui_render_static(tft_canvas_t *c, const tft_ui_state_t *s);
void tft_ui_render_dynamic(tft_canvas_t *c, const tft_ui_state_t *s);

/** True if a touch at screen coordinates (x, y) lands on the mute button. */
bool tft_ui_hit_mute(int x, int y);
