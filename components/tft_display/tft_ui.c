// SPDX-FileCopyrightText: 2026 AuraLink contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tft_ui.h"

#include "soil_util.h"
#include "tft_icons.h"

#include <stdio.h>
#include <string.h>

// ---------------------------------------------------------------------------
// Layout (landscape 320 x 240). Everything sits directly on the background.
//
//   artwork | track text  | snake plant in its gauge
//   ------ progress ----- | percentage
//         (mute)          | status
// ---------------------------------------------------------------------------

#define ART_X 10
#define ART_Y 16
#define ART_R 10

#define TEXT_X 130
#define TEXT_W 99

#define BAR_X  14
#define BAR_Y  150
#define BAR_W  208
#define BAR_H  6
#define KNOB_R 7

#define TIME_BASE 176

#define BTN_CX 118
#define BTN_CY 208
#define BTN_R  21

// Touch target: deliberately larger than the drawn button, resistive panels
// are imprecise and nothing else on screen is touchable.
#define HIT_X0 (BTN_CX - 44)
#define HIT_X1 (BTN_CX + 44)
#define HIT_Y0 (BTN_CY - 28)
#define HIT_Y1 TFT_UI_HEIGHT

#define DIVIDER_X 232

#define PLANT_CX     276
#define GAUGE_CY     78
#define GAUGE_R      37.0f
#define GAUGE_W      7.0f
#define GAUGE_START  135.0f // bottom left, sweeping clockwise over the top
#define GAUGE_SWEEP  270.0f
#define PERCENT_BASE 152
#define STATUS_Y     166
#define STATUS_H     24
#define STATUS_MAX_W 86

// Palette. The flat colours have their low bits clear (r and b multiples of 8,
// g of 4) so they reach the RGB565 panel exactly, without dither speckle.
#define IVORY      0xf8f8e8u
#define WHITE      0xf8fcf8u
#define FOREST     0x203420u
#define OLIVE      0x609830u
#define SAGE       0x586c50u
#define SAGE_LIGHT 0xd8e0c8u
#define GREY_WARM  0x78705cu
#define TRACK      0xd8d4c0u
#define SHADOW     0x786848u

#define GOOD_BG    0xd8ecb8u
#define GOOD_FG    0x306010u
#define LOW_BG     0xf8e0a0u
#define LOW_FG     0x704800u
#define DRY_BG     0xf8d0c0u
#define DRY_FG     0x902810u
#define AMBER      0xd09018u
#define TERRACOTTA 0xc05830u
#define OFF_BG     0xe8e4d8u

bool tft_ui_hit_mute(int x, int y) {
  return x >= HIT_X0 && x <= HIT_X1 && y >= HIT_Y0 && y <= HIT_Y1;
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

// Neumorphic relief: a light edge up and left, a warm shadow down and right.
static void raised(tft_canvas_t *c, int x, int y, int w, int h, int r,
                   uint8_t strength) {
  for (int i = 4; i >= 1; i--) {
    tft_gfx_fill_rrect(c, x - i - 1, y - i - 1, w + 2 * i, h + 2 * i, r + i,
                       WHITE, (uint8_t)(strength * 3), (uint8_t)(strength * 3));
    tft_gfx_fill_rrect(c, x - i + 2, y - i + 3, w + 2 * i, h + 2 * i, r + i,
                       SHADOW, strength, strength);
  }
}

static void circle(tft_canvas_t *c, int cx, int cy, int r, uint32_t color,
                   uint8_t alpha) {
  tft_gfx_fill_rrect(c, cx - r, cy - r, 2 * r, 2 * r, r, color, alpha, alpha);
}

static void text_centered(tft_canvas_t *c, const tft_font_t *f, int cx,
                          int baseline, const char *text, uint32_t color) {
  tft_gfx_text(c, f, cx - tft_gfx_text_width(f, text) / 2, baseline, text,
               color, 255, 0);
}

static void draw_artwork(tft_canvas_t *c, const tft_ui_state_t *s) {
  raised(c, ART_X, ART_Y, TFT_UI_ART_SIZE, TFT_UI_ART_SIZE, ART_R, 12);
  if (s->art) {
    tft_gfx_blit565_rrect(c, ART_X, ART_Y, TFT_UI_ART_SIZE, TFT_UI_ART_SIZE,
                          ART_R, s->art);
    return;
  }
  // Placeholder: a sage sleeve with a note over a little level meter.
  tft_gfx_fill_rrect(c, ART_X, ART_Y, TFT_UI_ART_SIZE, TFT_UI_ART_SIZE, ART_R,
                     SAGE_LIGHT, 255, 255);
  const int cx = ART_X + TFT_UI_ART_SIZE / 2;
  circle(c, cx, ART_Y + 46, 33, IVORY, 255);
  tft_gfx_mask(c, cx - tft_icon_note.w / 2, ART_Y + 46 - tft_icon_note.h / 2,
               &tft_icon_note, OLIVE, 255);
  static const uint8_t level[] = {6, 11, 16, 9, 13, 20, 12, 7, 10};
  for (int i = 0; i < (int)sizeof(level); i++) {
    tft_gfx_fill_rrect(c, cx - 34 + i * 8, ART_Y + 104 - level[i], 4, level[i],
                       2, OLIVE, 150, 150);
  }
}

// Split a title too wide for one line at a word boundary. Returns the second
// line, or NULL to leave the title on one (ellipsised) line.
static const char *wrap_title(const char *title, char *first, size_t size) {
  if (tft_gfx_text_width(&tft_font_title, title) <= TEXT_W) {
    return NULL;
  }
  size_t len = 0;
  while (len < size - 1 && title[len] != '\0') {
    len++;
  }
  size_t best = 0;
  for (size_t i = 1; i <= len; i++) {
    if (i < len && title[i] != ' ') {
      continue;
    }
    memcpy(first, title, i);
    first[i] = '\0';
    if (tft_gfx_text_width(&tft_font_title, first) > TEXT_W) {
      break;
    }
    best = i;
  }
  if (best == 0 || best >= len) {
    return NULL;
  }
  memcpy(first, title, best);
  first[best] = '\0';
  const char *rest = title + best;
  while (*rest == ' ') {
    rest++;
  }
  return *rest ? rest : NULL;
}

static void draw_track(tft_canvas_t *c, const tft_ui_state_t *s) {
  const char *title = s->title;
  const char *artist = s->artist;
  if (s->source == TFT_UI_SOURCE_NONE) {
    title = "No Music";
    artist = "Ready to play";
  } else if (title[0] == '\0') {
    title = s->source == TFT_UI_SOURCE_RADIO ? "Internet Radio" : "Not Playing";
  }

  char first[TFT_UI_TEXT_MAX];
  const char *rest = wrap_title(title, first, sizeof(first));
  // The block stays centred on the artwork with a one or two line title.
  int y = rest ? 40 : 52;
  tft_gfx_text(c, &tft_font_title, TEXT_X, y, rest ? first : title, FOREST, 255,
               TEXT_W);
  if (rest) {
    y += 21;
    tft_gfx_text(c, &tft_font_title, TEXT_X, y, rest, FOREST, 255, TEXT_W);
  }
  if (s->source == TFT_UI_SOURCE_NONE) {
    tft_gfx_text(c, &tft_font_small, TEXT_X, y + 26, artist, GREY_WARM, 255,
                 TEXT_W);
    return;
  }
  // A long artist name drops to the small font before it is cut short.
  const tft_font_t *artist_font =
      tft_gfx_text_width(&tft_font_body, artist) <= TEXT_W ? &tft_font_body
                                                           : &tft_font_small;
  tft_gfx_text(c, artist_font, TEXT_X, y + 27, artist, SAGE, 255, TEXT_W);
  tft_gfx_text(c, &tft_font_small, TEXT_X, y + 49, s->album, GREY_WARM, 255,
               TEXT_W);
}

static void draw_plant(tft_canvas_t *c, const tft_ui_state_t *s) {
  const char *label;
  uint32_t fg, bg, gauge;
  bool reading = true;
  switch (s->soil) {
  case TFT_UI_SOIL_GOOD:
    label = "Good";
    bg = GOOD_BG;
    fg = GOOD_FG;
    gauge = OLIVE;
    break;
  case TFT_UI_SOIL_LOW:
    label = "Low";
    bg = LOW_BG;
    fg = LOW_FG;
    gauge = AMBER;
    break;
  case TFT_UI_SOIL_NEEDS_WATER:
    label = "Needs Water";
    bg = DRY_BG;
    fg = DRY_FG;
    gauge = TERRACOTTA;
    break;
  case TFT_UI_SOIL_OFFLINE:
    label = "Sensor Offline";
    bg = OFF_BG;
    fg = GREY_WARM;
    gauge = TRACK;
    reading = false;
    break;
  default:
    label = "Not Available";
    bg = OFF_BG;
    fg = GREY_WARM;
    gauge = TRACK;
    reading = false;
    break;
  }

  tft_gfx_arc(c, PLANT_CX, GAUGE_CY, GAUGE_R, GAUGE_W, GAUGE_START, GAUGE_SWEEP,
              TRACK);
  int percent = s->soil_percent;
  percent = percent < 0 ? 0 : (percent > 100 ? 100 : percent);
  if (reading && percent > 0) {
    tft_gfx_arc(c, PLANT_CX, GAUGE_CY, GAUGE_R, GAUGE_W, GAUGE_START,
                GAUGE_SWEEP * (float)percent / 100.0f, gauge);
  }
  tft_gfx_image(c, PLANT_CX - tft_image_plant.w / 2,
                GAUGE_CY - tft_image_plant.h / 2 + 1, &tft_image_plant);

  char value[16] = "--";
  if (reading) {
    snprintf(value, sizeof(value), "%d%%", percent);
  }
  text_centered(c, &tft_font_large, PLANT_CX, PERCENT_BASE, value,
                reading ? FOREST : GREY_WARM);

  int w = tft_gfx_text_width(&tft_font_small, label) + 16;
  w = w > STATUS_MAX_W ? STATUS_MAX_W : (w < 52 ? 52 : w);
  tft_gfx_fill_rrect(c, PLANT_CX - w / 2, STATUS_Y, w, STATUS_H, STATUS_H / 2,
                     bg, 255, 255);
  text_centered(c, &tft_font_small, PLANT_CX, STATUS_Y + 16, label, fg);

  text_centered(c, &tft_font_small, PLANT_CX, 214, "Soil Moisture", GREY_WARM);
}

void tft_ui_render_static(tft_canvas_t *c, const tft_ui_state_t *s) {
  tft_gfx_fill(c, IVORY);
  draw_artwork(c, s);
  draw_track(c, s);
  // A hairline, not a panel edge, separates the plant from the music.
  tft_gfx_fill_rect(c, DIVIDER_X, 20, 1, 200, TRACK, 255);
  draw_plant(c, s);
}

static void draw_progress(tft_canvas_t *c, const tft_ui_state_t *s) {
  tft_gfx_fill_rrect(c, BAR_X, BAR_Y, BAR_W, BAR_H, BAR_H / 2, TRACK, 255, 255);

  char left[12] = "--:--", right[12] = "--:--";
  if (s->duration_secs > 0) {
    uint32_t pos = s->position_secs;
    if (pos > s->duration_secs) {
      pos = s->duration_secs;
    }
    const int fill = (int)((uint64_t)pos * BAR_W / s->duration_secs);
    if (fill > 0) {
      tft_gfx_fill_rrect(c, BAR_X, BAR_Y, fill < BAR_H ? BAR_H : fill, BAR_H,
                         BAR_H / 2, OLIVE, 255, 255);
    }
    // The knob stays inside the track at both ends.
    int kx = BAR_X + fill;
    kx = kx < BAR_X + KNOB_R - 2 ? BAR_X + KNOB_R - 2 : kx;
    kx = kx > BAR_X + BAR_W - KNOB_R + 2 ? BAR_X + BAR_W - KNOB_R + 2 : kx;
    const int ky = BAR_Y + BAR_H / 2;
    circle(c, kx + 1, ky + 1, KNOB_R, SHADOW, 90);
    circle(c, kx, ky, KNOB_R, OLIVE, 255);
    circle(c, kx, ky, KNOB_R - 2, WHITE, 255);
    snprintf(left, sizeof(left), "%u:%02u", (unsigned)(pos / 60),
             (unsigned)(pos % 60));
    snprintf(right, sizeof(right), "%u:%02u", (unsigned)(s->duration_secs / 60),
             (unsigned)(s->duration_secs % 60));
  } else if (s->source == TFT_UI_SOURCE_RADIO) {
    left[0] = '\0';
    snprintf(right, sizeof(right), "LIVE");
  }

  tft_gfx_text(c, &tft_font_small, BAR_X, TIME_BASE, left, SAGE, 255, 0);
  const int rw = tft_gfx_text_width(&tft_font_small, right);
  tft_gfx_text(c, &tft_font_small, BAR_X + BAR_W - rw, TIME_BASE, right, SAGE,
               255, 0);
}

static void draw_mute_button(tft_canvas_t *c, const tft_ui_state_t *s) {
  const int x = BTN_CX - BTN_R, y = BTN_CY - BTN_R, d = 2 * BTN_R;
  const tft_mask_t *icon =
      s->muted ? &tft_icon_speaker_muted : &tft_icon_speaker;

  raised(c, x, y, d, d, BTN_R, s->mute_available ? 14 : 7);
  // Muted is a filled button, unmistakable at a glance.
  circle(c, BTN_CX, BTN_CY, BTN_R, s->muted ? FOREST : IVORY, 255);
  tft_gfx_mask(c, BTN_CX - icon->w / 2, BTN_CY - icon->h / 2, icon,
               s->muted ? WHITE : FOREST, s->mute_available ? 255 : 90);
}

void tft_ui_render_dynamic(tft_canvas_t *c, const tft_ui_state_t *s) {
  draw_progress(c, s);
  draw_mute_button(c, s);
}
