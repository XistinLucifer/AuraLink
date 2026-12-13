// SPDX-FileCopyrightText: 2026 AuraLink contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tft_clock.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

// The sketch's color565() values, expanded so that the RGB565 dithering
// leaves them exactly as they are.
#define COLOR(r, g, b)                                              \
  (((uint32_t)((r) & 0xf8) << 16) | ((uint32_t)((g) & 0xfc) << 8) | \
   (uint32_t)((b) & 0xf8))

#define BG        COLOR(214, 217, 224)
#define INK       COLOR(18, 20, 26)
#define DATE_INK  COLOR(55, 60, 72)
#define FLAP_EDGE COLOR(110, 116, 132)

#define HALF          (TFT_CLOCK_CARD_H / 2)
#define CORNER        12
#define DIGIT_W       58
#define DIGIT_H       124
#define STROKE        17
#define CLOCK_PI      3.14159265f
#define EARLIEST_TIME 1700000000LL // November 2023: before this, not synced

static const int k_card_x[2] = {TFT_CLOCK_LEFT_X, TFT_CLOCK_RIGHT_X};

// 5x7 font (one byte per column): A-Z, then 0-9, then comma.
static const uint8_t k_font[37][5] = {
    {0x7e, 0x11, 0x11, 0x11, 0x7e}, {0x7f, 0x49, 0x49, 0x49, 0x36},
    {0x3e, 0x41, 0x41, 0x41, 0x22}, {0x7f, 0x41, 0x41, 0x22, 0x1c},
    {0x7f, 0x49, 0x49, 0x49, 0x41}, {0x7f, 0x09, 0x09, 0x09, 0x01},
    {0x3e, 0x41, 0x49, 0x49, 0x7a}, {0x7f, 0x08, 0x08, 0x08, 0x7f},
    {0x00, 0x41, 0x7f, 0x41, 0x00}, {0x20, 0x40, 0x41, 0x3f, 0x01},
    {0x7f, 0x08, 0x14, 0x22, 0x41}, {0x7f, 0x40, 0x40, 0x40, 0x40},
    {0x7f, 0x02, 0x0c, 0x02, 0x7f}, {0x7f, 0x04, 0x08, 0x10, 0x7f},
    {0x3e, 0x41, 0x41, 0x41, 0x3e}, {0x7f, 0x09, 0x09, 0x09, 0x06},
    {0x3e, 0x41, 0x51, 0x21, 0x5e}, {0x7f, 0x09, 0x19, 0x29, 0x46},
    {0x46, 0x49, 0x49, 0x49, 0x31}, {0x01, 0x01, 0x7f, 0x01, 0x01},
    {0x3f, 0x40, 0x40, 0x40, 0x3f}, {0x1f, 0x20, 0x40, 0x20, 0x1f},
    {0x3f, 0x40, 0x38, 0x40, 0x3f}, {0x63, 0x14, 0x08, 0x14, 0x63},
    {0x07, 0x08, 0x70, 0x08, 0x07}, {0x61, 0x51, 0x49, 0x45, 0x43},
    {0x3e, 0x51, 0x49, 0x45, 0x3e}, {0x00, 0x42, 0x7f, 0x40, 0x00},
    {0x42, 0x61, 0x51, 0x49, 0x46}, {0x21, 0x41, 0x45, 0x4b, 0x31},
    {0x18, 0x14, 0x12, 0x7f, 0x10}, {0x27, 0x45, 0x45, 0x45, 0x39},
    {0x3c, 0x4a, 0x49, 0x49, 0x30}, {0x01, 0x71, 0x09, 0x05, 0x03},
    {0x36, 0x49, 0x49, 0x49, 0x36}, {0x06, 0x49, 0x49, 0x29, 0x1e},
    {0x00, 0x50, 0x30, 0x00, 0x00}};

static void fill(tft_canvas_t *c, int x, int y, int w, int h, uint32_t color) {
  tft_gfx_fill_rect(c, x, y, w, h, color, 255);
}

// ---------------------------------------------------------------------------
// Date line
// ---------------------------------------------------------------------------

// Capitals, digits and commas at twice the font size, centred on cx.
static void draw_text(tft_canvas_t *c, const char *text, int cx, int y) {
  int x = cx - ((int)strlen(text) * 12 - 2) / 2;
  for (const char *p = text; *p; p++, x += 12) {
    int g = -1;
    if (*p >= 'A' && *p <= 'Z') {
      g = *p - 'A';
    } else if (*p >= '0' && *p <= '9') {
      g = 26 + *p - '0';
    } else if (*p == ',') {
      g = 36;
    }
    if (g < 0) {
      continue; // space
    }
    for (int col = 0; col < 5; col++) {
      for (int row = 0; row < 7; row++) {
        if (k_font[g][col] & (1 << row)) {
          fill(c, x + col * 2, y + row * 2, 2, 2, DATE_INK);
        }
      }
    }
  }
}

// E.g. "WEDNESDAY, DEC 16" above the cards.
static void draw_date(tft_canvas_t *c, const tft_clock_time_t *t) {
  static const char *const days[7] = {"SUNDAY",    "MONDAY",   "TUESDAY",
                                      "WEDNESDAY", "THURSDAY", "FRIDAY",
                                      "SATURDAY"};
  static const char *const months[12] = {"JAN", "FEB", "MAR", "APR",
                                         "MAY", "JUN", "JUL", "AUG",
                                         "SEP", "OCT", "NOV", "DEC"};
  fill(c, 0, TFT_CLOCK_DATE_Y, c->w, TFT_CLOCK_DATE_H, BG);
  if (!t->valid) {
    return;
  }
  char text[24];
  snprintf(text, sizeof(text), "%s, %s %u", days[t->weekday % 7],
           months[(t->month + 11) % 12], (unsigned)t->day);
  draw_text(c, text, c->w / 2, TFT_CLOCK_DATE_Y + 2);
}

// ---------------------------------------------------------------------------
// Cards
// ---------------------------------------------------------------------------

// One row of a squared seven-segment numeral, bit 0 = leftmost column.
// A digit of -1 is a dash, shown while the time is unknown.
static uint64_t glyph_row(int digit, int row) {
  static const uint8_t segments[10] = {0x3f, 0,    0x5b, 0x4f, 0x66,
                                       0x6d, 0x7d, 0x07, 0x7f, 0x6f};
  const int mid = DIGIT_H / 2 - STROKE / 2, arm = DIGIT_H / 2 + STROKE / 2;
  const uint64_t stroke = (1ULL << STROKE) - 1;
  const uint64_t full = (1ULL << DIGIT_W) - 1;
  const uint64_t right = stroke << (DIGIT_W - STROKE);
  if (digit == 1) {
    return stroke << ((DIGIT_W - STROKE) / 2); // a single centred bar
  }
  const uint8_t m = digit < 0 ? 0x40 : segments[digit % 10];
  const bool upper = row < arm;
  const bool lower = row >= mid && row < mid + arm;

  uint64_t bits = 0;
  if ((m & 0x01) && row < STROKE) {
    bits |= full;
  }
  if ((m & 0x02) && upper) {
    bits |= right;
  }
  if ((m & 0x04) && lower) {
    bits |= right;
  }
  if ((m & 0x08) && row >= DIGIT_H - STROKE) {
    bits |= full;
  }
  if ((m & 0x10) && lower) {
    bits |= stroke;
  }
  if ((m & 0x20) && upper) {
    bits |= stroke;
  }
  if ((m & 0x40) && row >= mid && row < mid + STROKE) {
    bits |= full;
  }
  return bits;
}

// A shade of grey that stays neutral in RGB565 (no pink or green tint).
static uint32_t grey(float v) {
  const uint8_t b = (uint8_t)v;
  const uint8_t g = (uint8_t)((b & 0xf8) | (b >> 5));
  return COLOR(g, g, g);
}

// One half of a card. k is its visible height (1 = flat, 0 = edge-on) and
// pm >= 0 prints AM or PM in the top left corner of the page.
static void draw_half(tft_canvas_t *c, int left, int value, int pm, bool top,
                      float k, float light, bool flap) {
  const int h = (int)lroundf(HALF * k);
  for (int j = 0; j < h; j++) { // j counts away from the hinge
    const int vy = top ? HALF - 1 - j : HALF + j;
    const int y = TFT_CLOCK_CARD_Y + vy;
    int src = (int)(((float)j + 0.5f) / k);
    src = src > HALF - 1 ? HALF - 1 : src;
    const int edge = HALF - 1 - src; // distance to the outer edge
    int inset = 0;
    if (edge < CORNER) {
      const int in = CORNER - edge;
      inset = CORNER - (int)sqrtf((float)(CORNER * CORNER - in * in));
    }
    const int flare =
        flap ? (int)lroundf(6.0f * (1.0f - k) * (float)j / (float)h) : 0;
    const int x0 = 6 - flare + inset;
    const bool free_edge = flap && j >= h - 2;
    fill(c, left + x0, y, TFT_CLOCK_CARD_W - 2 * x0, 1,
         free_edge ? FLAP_EDGE : grey((top ? 255.0f : 247.0f) * light));
    if (free_edge) {
      continue;
    }

    const int page_y = top ? HALF - 1 - src : HALF + src; // on the flat page
    if (pm >= 0 && page_y >= 9 && page_y < 23) {
      const char *tag = pm ? "PM" : "AM";
      for (int n = 0; n < 2; n++) {
        const int g = tag[n] - 'A';
        for (int col = 0; col < 5; col++) {
          if (k_font[g][col] & (1 << ((page_y - 9) / 2))) {
            fill(c, left + 14 + n * 12 + col * 2, y, 2, 1, INK);
          }
        }
      }
    }
    const int gy = page_y - (HALF - DIGIT_H / 2);
    if (gy < 0 || gy >= DIGIT_H) {
      continue;
    }
    for (int n = 0; n < 2; n++) { // always two digits
      const int digit = value < 0 ? -1 : (n == 0 ? value / 10 : value % 10);
      const uint64_t bits = glyph_row(digit, gy);
      const int at = left + 11 + n * 70;
      for (int x = 0; x < DIGIT_W; x++) {
        if (!((bits >> x) & 1)) {
          continue;
        }
        const int start = x;
        while (x < DIGIT_W && ((bits >> x) & 1)) {
          x++;
        }
        fill(c, at + start, y, x - start, 1, INK);
      }
    }
  }
}

// Flap angle: starts slowly, then speeds up as if it were falling.
static float angle_at(int step) {
  const float t = (float)step / TFT_CLOCK_FLIP_FRAMES;
  return CLOCK_PI * (0.4f * t + 0.6f * t * t);
}

// One card at a flip frame. The falling page shows the old top on its front
// and the new bottom on its back.
static void draw_card(const tft_clock_t *clk, tft_canvas_t *c, int i,
                      int step) {
  const int left = k_card_x[i];
  const int now = clk->value[i], was = clk->previous[i];
  const int pm = i == 0 ? clk->shown.pm : -1;
  const int was_pm = i == 0 ? clk->previous_pm : -1;
  const float a = step >= TFT_CLOCK_FLIP_FRAMES ? CLOCK_PI : angle_at(step);

  fill(c, left, TFT_CLOCK_CARD_Y, TFT_CLOCK_CARD_W, TFT_CLOCK_CARD_H, BG);
  if (a < CLOCK_PI / 2) { // the old top falls forward
    const float k = cosf(a);
    // The next page is revealed behind it, in shadow.
    draw_half(c, left, now, pm, true, 1, 0.72f + 0.2f * (1 - k), false);
    draw_half(c, left, was, was_pm, false, 1, 1, false);
    draw_half(c, left, was, was_pm, true, k, 0.9f + 0.1f * k, true);
  } else { // the back of the page lands
    draw_half(c, left, now, pm, true, 1, 1, false);
    if (step < TFT_CLOCK_FLIP_FRAMES) {
      const float k = -cosf(a);
      draw_half(c, left, was, was_pm, false, 1, 1.0f - 0.3f * k, false);
      draw_half(c, left, now, pm, false, k, 0.9f + 0.1f * k, true);
    } else {
      draw_half(c, left, now, pm, false, 1, 1, false);
    }
  }
  // The split across the middle of the card.
  fill(c, left, TFT_CLOCK_CARD_Y + HALF - 1, TFT_CLOCK_CARD_W, 3, BG);
}

// ---------------------------------------------------------------------------
// Public
// ---------------------------------------------------------------------------

tft_clock_time_t tft_clock_time(int64_t unix_secs, int utc_offset_minutes,
                                bool hour24) {
  tft_clock_time_t out = {.pm = -1};
  if (unix_secs < EARLIEST_TIME) {
    return out;
  }
  const time_t local = (time_t)(unix_secs + utc_offset_minutes * 60LL);
  struct tm tm;
  gmtime_r(&local, &tm);
  out.valid = true;
  out.hour = (uint8_t)(hour24 ? tm.tm_hour : (tm.tm_hour + 11) % 12 + 1);
  out.minute = (uint8_t)tm.tm_min;
  out.pm = hour24 ? -1 : (tm.tm_hour >= 12);
  out.weekday = (uint8_t)tm.tm_wday;
  out.month = (uint8_t)(tm.tm_mon + 1);
  out.day = (uint8_t)tm.tm_mday;
  return out;
}

void tft_clock_draw(tft_clock_t *clk, tft_canvas_t *c,
                    const tft_clock_time_t *now) {
  clk->shown = *now;
  clk->value[0] = now->valid ? (int8_t)now->hour : -1;
  clk->value[1] = now->valid ? (int8_t)now->minute : -1;
  clk->previous_pm = now->pm;
  tft_gfx_fill(c, BG);
  for (int i = 0; i < 2; i++) {
    clk->previous[i] = clk->value[i];
    clk->step[i] = 0;
    draw_card(clk, c, i, TFT_CLOCK_FLIP_FRAMES);
  }
  draw_date(c, now);
}

unsigned tft_clock_tick(tft_clock_t *clk, tft_canvas_t *c,
                        const tft_clock_time_t *now) {
  if (!now->valid) {
    return 0;
  }
  if (!clk->shown.valid) { // the time has just arrived: show it at once
    tft_clock_draw(clk, c, now);
    return TFT_CLOCK_LEFT | TFT_CLOCK_RIGHT | TFT_CLOCK_DATE;
  }

  unsigned dirty = 0;
  const bool new_day =
      now->day != clk->shown.day || now->month != clk->shown.month;
  const bool new_half = now->pm != clk->shown.pm;
  const int8_t values[2] = {(int8_t)now->hour, (int8_t)now->minute};
  if (values[0] != clk->value[0] || new_half) {
    clk->previous[0] = clk->value[0];
    clk->previous_pm = clk->shown.pm;
    clk->value[0] = values[0];
    clk->step[0] = 1;
  }
  if (values[1] != clk->value[1]) {
    clk->previous[1] = clk->value[1];
    clk->value[1] = values[1];
    clk->step[1] = 1;
  }
  clk->shown = *now;

  if (new_day) {
    draw_date(c, now);
    dirty |= TFT_CLOCK_DATE;
  }
  for (int i = 0; i < 2; i++) {
    if (clk->step[i] == 0) {
      continue;
    }
    draw_card(clk, c, i, clk->step[i]); // no frame gets skipped
    dirty |= i == 0 ? TFT_CLOCK_LEFT : TFT_CLOCK_RIGHT;
    clk->step[i] = clk->step[i] >= TFT_CLOCK_FLIP_FRAMES ? 0 : clk->step[i] + 1;
  }
  return dirty;
}

bool tft_clock_should_show(bool showing, bool oled_standby,
                           bool airplay_music) {
  return !airplay_music && (showing || oled_standby);
}
