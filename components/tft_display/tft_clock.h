// SPDX-FileCopyrightText: 2026 AuraLink contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

/**
 * Flip clock shown on the TFT while the OLED is resting.
 *
 * Ported from the project's flip_clock.ino sketch: the same 320x240 layout,
 * squared numerals, colours and 16-frame flip, drawn into a tft_canvas_t.
 * No ESP-IDF dependencies: the host tests build this file as-is.
 */

#include "tft_gfx.h"

#include <stdbool.h>
#include <stdint.h>

#define TFT_CLOCK_CARD_W      150
#define TFT_CLOCK_CARD_H      180
#define TFT_CLOCK_CARD_Y      44
#define TFT_CLOCK_LEFT_X      6   // hours
#define TFT_CLOCK_RIGHT_X     164 // minutes
#define TFT_CLOCK_DATE_Y      12
#define TFT_CLOCK_DATE_H      18
#define TFT_CLOCK_FLIP_FRAMES 16

// What tft_clock_tick() redrew.
#define TFT_CLOCK_LEFT  1u
#define TFT_CLOCK_RIGHT 2u
#define TFT_CLOCK_DATE  4u

typedef struct {
  bool valid;   // false until the time has been fetched
  uint8_t hour; // as printed: 1-12, or 0-23
  uint8_t minute;
  int8_t pm;       // 0 = AM, 1 = PM, -1 = 24-hour clock
  uint8_t weekday; // 0 = Sunday
  uint8_t month;   // 1-12
  uint8_t day;     // 1-31
} tft_clock_time_t;

typedef struct {
  tft_clock_time_t shown; // what is on screen, or being flipped to
  int8_t value[2];        // hour and minute cards; -1 = dashes
  int8_t previous[2];
  int8_t previous_pm;
  uint8_t step[2]; // flip frame, 0 = at rest
} tft_clock_t;

/** Local time from Unix time. Invalid if the clock has not been set yet. */
tft_clock_time_t tft_clock_time(int64_t unix_secs, int utc_offset_minutes,
                                bool hour24);

/** Draw the whole clock screen, without flipping. */
void tft_clock_draw(tft_clock_t *clk, tft_canvas_t *c,
                    const tft_clock_time_t *now);

/** Advance one frame. Returns TFT_CLOCK_* for the areas that were redrawn. */
unsigned tft_clock_tick(tft_clock_t *clk, tft_canvas_t *c,
                        const tft_clock_time_t *now);

/**
 * Whether the clock should be up. It latches: the OLED starting its standby
 * animation brings it up, and only AirPlay music takes it down.
 */
bool tft_clock_should_show(bool showing, bool oled_standby, bool airplay_music);
