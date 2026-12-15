// SPDX-FileCopyrightText: 2026 AuraLink contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

/**
 * The TFT screen, light mode: "NOW PLAYING" over the album cover on the left,
 * a circular music visualizer on the right (a swinging outer ring and a centre
 * dot, no track progress: the OLED shows that) with the local-mute button
 * above it, and under a divider the snake plant with its status and soil
 * moisture.
 *
 * Rendering is split in two so the animation stays cheap: render_static()
 * paints everything that changes rarely, render_dynamic() paints the moving
 * parts of the visualizer on top of a copy of that. The moving parts stay
 * inside the TFT_UI_VIZ rectangle. Pure drawing code, no ESP-IDF dependencies.
 */

#include "tft_gfx.h"
#include "tft_spectrum.h"

#include <stdbool.h>
#include <stdint.h>

#define TFT_UI_WIDTH    320
#define TFT_UI_HEIGHT   240
#define TFT_UI_ART_SIZE 138

// The only part of the screen render_dynamic() touches.
// Centred on the visualizer (230, 96), 78 px each way: room for the ring's
// resting shape plus its full reach, clear of the cover (ends at x=150) and
// the divider (y=178).
#define TFT_UI_VIZ_X 152
#define TFT_UI_VIZ_Y 18
#define TFT_UI_VIZ_W 156
#define TFT_UI_VIZ_H 156

typedef enum {
  TFT_UI_SOIL_UNAVAILABLE = 0, // no sensor support, or not calibrated yet
  TFT_UI_SOIL_OFFLINE,         // calibrated, but no plausible reading
  TFT_UI_SOIL_GOOD,
  TFT_UI_SOIL_LOW, // not yet at the watering level, but close
  TFT_UI_SOIL_NEEDS_WATER,
} tft_ui_soil_t;

typedef struct {
  // Static layer
  const uint16_t *art;  // TFT_UI_ART_SIZE^2 native RGB565, or NULL
  uint32_t art_version; // changes when the pixels behind `art` do
  tft_ui_soil_t soil;
  int soil_percent; // shown only for GOOD, LOW and NEEDS_WATER
  bool muted;
  bool mute_available; // the button is live (an AirPlay session is up)

  // Dynamic layer: all zero is the idle visualizer
  uint8_t bands[TFT_SPECTRUM_BANDS]; // 0..255
  uint8_t pulse;                     // 0..255, size of the centre dot
} tft_ui_state_t;

/** What the plant section shows for a soil sensor status. */
tft_ui_soil_t tft_ui_soil_state(bool calibrated, bool valid, bool needs_water,
                                int percent, int alert_percent);

void tft_ui_render_static(tft_canvas_t *c, const tft_ui_state_t *s);
void tft_ui_render_dynamic(tft_canvas_t *c, const tft_ui_state_t *s);

/** True if a touch at screen coordinates (x, y) lands on the mute button. */
bool tft_ui_hit_mute(int x, int y);
