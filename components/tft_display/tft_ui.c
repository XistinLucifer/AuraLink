// SPDX-FileCopyrightText: 2026 AuraLink contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tft_ui.h"

#include "soil_util.h"
#include "tft_icons.h"

#include <math.h>
#include <stdio.h>

// Layout (landscape 320 x 240), scaled 1:1 from the design mockup.
#define LEFT  12
#define RIGHT 308

#define HEADING_BASE 20
#define ART_X        LEFT
#define ART_Y        26

#define MUTE_CX 294
#define MUTE_CY 29
#define MUTE_R  14

// Touch target: much larger than the drawn button, resistive panels are
// imprecise and nothing else on screen is touchable.
#define HIT_X0 (MUTE_CX - 30)
#define HIT_Y1 (MUTE_CY + 29)

#define VIZ_CX      230
#define VIZ_CY      96
#define INNER_R     53.5f
#define OUTER_REACH 7.0f // furthest the music pushes the outer ring
#define RING_POINTS 96

#define DIVIDER_Y 178

#define PLANT_X 17
#define PLANT_Y 182
#define NAME_X  68
#define METER_X 226
#define METER_W (RIGHT - METER_X)
#define METER_Y 224
#define METER_H 5

// Light palette. Each colour is rounded to the nearest value RGB565 can show,
// so flat areas reach the panel without dither speckle.
#define R5(v) ((((v) * 31 + 127) / 255) << 3)
#define G6(v) ((((v) * 63 + 127) / 255) << 2)
#define COLOR(r, g, b) \
  (((uint32_t)R5(r) << 16) | ((uint32_t)G6(g) << 8) | (uint32_t)R5(b))

#define IVORY     COLOR(0xf5, 0xf3, 0xe9) // main background
#define CREAM     COLOR(0xea, 0xeb, 0xdd) // secondary background
#define DISC      COLOR(0xee, 0xee, 0xe2) // visualizer interior
#define FOREST    COLOR(0x18, 0x3b, 0x32) // primary text
#define MUTED     COLOR(0x71, 0x87, 0x7b) // secondary text
#define GREEN     COLOR(0x70, 0xb9, 0x8b) // primary accent
#define MINT      COLOR(0xb8, 0xe4, 0xc8) // secondary accent
#define OUTER     COLOR(0x47, 0x7d, 0x66) // outer ring
#define INNER     COLOR(0x91, 0xad, 0x9d) // inner ring
#define HIGHLIGHT COLOR(0x79, 0xc9, 0x9a) // outer ring where it moves
#define TRACK     COLOR(0xda, 0xe0, 0xd0)
#define THIRSTY   COLOR(0xa8, 0x50, 0x34) // terracotta, dark enough to read
#define AMBER     COLOR(0x8c, 0x62, 0x10)

// The outer ring's resting shape, traced from the mockup: its radius every
// 22.5 degrees, clockwise from 3 o'clock.
static const float k_shape[16] = {61.5f, 63.7f, 62.3f, 59.5f, 59.8f, 61.2f,
                                  62.9f, 62.8f, 61.7f, 59.1f, 59.1f, 62.6f,
                                  62.8f, 62.3f, 60.0f, 60.4f};

// Which band drives each twelfth of the ring, so neighbours differ and the
// bass does not always bulge the same side.
static const uint8_t k_band_order[TFT_SPECTRUM_BANDS] = {0, 6, 2, 8, 4, 10,
                                                         1, 7, 3, 9, 5, 11};

bool tft_ui_hit_mute(int x, int y) {
  return x >= HIT_X0 && x < TFT_UI_WIDTH && y >= 0 && y <= HIT_Y1;
}

tft_ui_soil_t tft_ui_soil_state(bool calibrated, bool valid, bool needs_water,
                                int percent, int alert_percent) {
  if (!calibrated) {
    return TFT_UI_SOIL_UNAVAILABLE;
  }
  if (!valid) {
    return TFT_UI_SOIL_OFFLINE;
  }
  if (needs_water) {
    return TFT_UI_SOIL_NEEDS_WATER;
  }
  return percent < alert_percent + SOIL_HYSTERESIS ? TFT_UI_SOIL_LOW
                                                   : TFT_UI_SOIL_GOOD;
}

// A capitals label with its baseline at y.
static void label_at(tft_canvas_t *c, int x, int y, const tft_mask_t *m,
                     uint32_t color) {
  tft_gfx_mask(c, x, y - m->h + 1, m, color, 255);
}

static void draw_artwork(tft_canvas_t *c, const tft_ui_state_t *s) {
  if (s->art) {
    tft_gfx_blit565_rrect(c, ART_X, ART_Y, TFT_UI_ART_SIZE, TFT_UI_ART_SIZE, 0,
                          s->art);
    return;
  }
  tft_gfx_fill_rect(c, ART_X, ART_Y, TFT_UI_ART_SIZE, TFT_UI_ART_SIZE, CREAM,
                    255);
  const int mid_x = ART_X + TFT_UI_ART_SIZE / 2;
  const int mid_y = ART_Y + TFT_UI_ART_SIZE / 2;
  tft_gfx_disc(c, (float)mid_x, (float)mid_y, 38.0f, IVORY);
  tft_gfx_mask(c, mid_x - tft_icon_note.w / 2, mid_y - tft_icon_note.h / 2,
               &tft_icon_note, GREEN, 255);
}

static void draw_mute(tft_canvas_t *c, const tft_ui_state_t *s) {
  const tft_mask_t *icon =
      s->muted ? &tft_icon_speaker_muted : &tft_icon_speaker;
  // Muted is a filled button, unmistakable at a glance.
  tft_gfx_disc(c, MUTE_CX, MUTE_CY, MUTE_R,
               s->muted            ? FOREST
               : s->mute_available ? MINT
                                   : CREAM);
  tft_gfx_mask(c, MUTE_CX - icon->w / 2, MUTE_CY - icon->h / 2, icon,
               s->muted ? IVORY : FOREST, s->mute_available ? 255 : 120);
}

static void draw_plant(tft_canvas_t *c, const tft_ui_state_t *s) {
  const char *label;
  uint32_t color = FOREST;
  bool reading = true;
  switch (s->soil) {
  case TFT_UI_SOIL_GOOD:
    label = "Good";
    break;
  case TFT_UI_SOIL_LOW:
    label = "Low";
    color = AMBER;
    break;
  case TFT_UI_SOIL_NEEDS_WATER:
    label = "Needs Water";
    color = THIRSTY;
    break;
  case TFT_UI_SOIL_OFFLINE:
    label = "Sensor Offline";
    color = MUTED;
    reading = false;
    break;
  default:
    label = "Not Available";
    color = MUTED;
    reading = false;
    break;
  }

  tft_gfx_image(c, PLANT_X, PLANT_Y, &tft_image_plant);
  label_at(c, NAME_X, 197, &tft_label_snake_plant, MUTED);
  tft_gfx_text(c, &tft_font_status, NAME_X, 219, label, color, 255, 0);

  const int percent = !reading                ? 0
                      : s->soil_percent < 0   ? 0
                      : s->soil_percent > 100 ? 100
                                              : s->soil_percent;
  char value[16] = "--";
  if (reading) {
    snprintf(value, sizeof(value), "%d%%", percent);
  }
  tft_gfx_text(c, &tft_font_value, METER_X, 203, value,
               reading ? FOREST : MUTED, 255, 0);
  label_at(c, METER_X, 216, &tft_label_soil_moisture, MUTED);
  tft_gfx_fill_rrect(c, METER_X, METER_Y, METER_W, METER_H, 2, TRACK, 255, 255);
  const int fill = METER_W * percent / 100;
  if (fill > 0) {
    tft_gfx_fill_rrect(c, METER_X, METER_Y, fill < METER_H ? METER_H : fill,
                       METER_H, 2, GREEN, 255, 255);
  }
}

void tft_ui_render_static(tft_canvas_t *c, const tft_ui_state_t *s) {
  tft_gfx_fill(c, IVORY);
  label_at(c, LEFT, HEADING_BASE, &tft_label_now_playing, FOREST);
  draw_artwork(c, s);

  const float inner = INNER_R;
  const float radius[4] = {inner, inner, inner, inner};
  const uint32_t color[4] = {INNER, INNER, INNER, INNER};
  tft_gfx_disc(c, VIZ_CX, VIZ_CY, inner, DISC);
  tft_gfx_ring(c, VIZ_CX, VIZ_CY, radius, color, 4, 1.3f);

  draw_mute(c, s);
  tft_gfx_fill_rect(c, LEFT, DIVIDER_Y, RIGHT - LEFT, 1, INNER, 150);
  draw_plant(c, s);
}

// Smooth periodic interpolation (Catmull-Rom) through n points, at t in [0, n).
static float around(const float *p, int n, float t) {
  const int i = (int)t;
  const float f = t - i;
  const float a = p[(i + n - 1) % n], b = p[i % n];
  const float d = p[(i + 1) % n], e = p[(i + 2) % n];
  return b + 0.5f * f *
                 (d - a +
                  f * (2 * a - 5 * b + 4 * d - e + f * (3 * (b - d) + e - a)));
}

static uint32_t mix(uint32_t a, uint32_t b, float t) {
  uint32_t out = 0;
  for (int shift = 0; shift <= 16; shift += 8) {
    const int x = (a >> shift) & 0xff, y = (b >> shift) & 0xff;
    out |= (uint32_t)(x + (int)((y - x) * t)) << shift;
  }
  return out;
}

void tft_ui_render_dynamic(tft_canvas_t *c, const tft_ui_state_t *s) {
  float energy[TFT_SPECTRUM_BANDS];
  for (int i = 0; i < TFT_SPECTRUM_BANDS; i++) {
    energy[i] = s->bands[k_band_order[i]] / 255.0f;
  }

  float radius[RING_POINTS];
  uint32_t color[RING_POINTS];
  for (int i = 0; i < RING_POINTS; i++) {
    const float turn = (float)i / RING_POINTS;
    float e = around(energy, TFT_SPECTRUM_BANDS, turn * TFT_SPECTRUM_BANDS);
    e = fminf(fmaxf(e, 0.0f), 1.0f);
    radius[i] = around(k_shape, 16, turn * 16) + e * OUTER_REACH;
    color[i] = mix(OUTER, HIGHLIGHT, e);
  }
  tft_gfx_ring(c, VIZ_CX, VIZ_CY, radius, color, RING_POINTS, 1.7f);

  // Centre dot, with a soft mint halo that swells with the music.
  const float pulse = s->pulse / 255.0f;
  tft_gfx_disc(c, VIZ_CX, VIZ_CY, 6.5f + 7.0f * pulse, MINT);
  tft_gfx_disc(c, VIZ_CX, VIZ_CY, 3.5f + 4.0f * pulse, GREEN);

  // Track progress travels round the inner ring from 12 o'clock. With no known
  // length (idle, radio) a quiet marker rests at the top.
  const float angle =
      (s->progress_known ? s->progress / 1000.0f : 0.0f) * 6.2831853f -
      1.5707963f;
  const float x = VIZ_CX + INNER_R * cosf(angle);
  const float y = VIZ_CY + INNER_R * sinf(angle);
  tft_gfx_disc(c, x, y, 4.8f, IVORY);
  tft_gfx_disc(c, x, y, 3.5f, s->progress_known ? GREEN : INNER);
}
