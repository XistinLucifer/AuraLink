// SPDX-FileCopyrightText: 2026 AuraLink contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

/**
 * The TFT Now Playing screen: a glass card over a background tinted by the
 * artwork, with the artwork, track text, progress and a single local-mute
 * button where a player would put play/pause.
 *
 * Rendering is split in two so a progress tick does not redraw the artwork
 * and text: render_static() paints background, card, artwork and text;
 * render_dynamic() paints the status pill, progress, times and the button on
 * top of a copy of that. Pure drawing code, no ESP-IDF dependencies.
 */

#include "tft_gfx.h"

#include <stdbool.h>
#include <stdint.h>

#define TFT_UI_WIDTH 320
#define TFT_UI_HEIGHT 240
#define TFT_UI_ART_SIZE 100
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

typedef struct {
  // Static layer
  tft_ui_source_t source;
  char title[TFT_UI_TEXT_MAX];
  char artist[TFT_UI_TEXT_MAX];
  char album[TFT_UI_TEXT_MAX];
  char device_name[TFT_UI_TEXT_MAX]; // shown when idle
  const uint16_t *art; // TFT_UI_ART_SIZE^2 native RGB565, or NULL
  uint32_t accent;     // 0x00RRGGBB background tint, 0 for the default

  // Dynamic layer
  tft_ui_play_t play;
  uint32_t position_secs;
  uint32_t duration_secs;
  bool muted;
  bool mute_available; // the button is live (an AirPlay session is up)
} tft_ui_state_t;

void tft_ui_render_static(tft_canvas_t *c, const tft_ui_state_t *s);
void tft_ui_render_dynamic(tft_canvas_t *c, const tft_ui_state_t *s);

/** True if a touch at screen coordinates (x, y) lands on the mute button. */
bool tft_ui_hit_mute(int x, int y);
