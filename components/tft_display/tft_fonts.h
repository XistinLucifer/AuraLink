// SPDX-FileCopyrightText: 2026 AuraLink contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <stdint.h>

/** One glyph of a 4-bit anti-aliased bitmap font. */
typedef struct {
  uint16_t codepoint;
  uint8_t width;
  uint8_t height;
  int8_t x_offset; // left edge relative to the pen position
  int8_t y_offset; // top edge relative to the baseline (negative = above)
  uint8_t advance;
  uint32_t offset; // into the font's bitmap, in bytes
} tft_glyph_t;

typedef struct {
  const tft_glyph_t *glyphs; // sorted by codepoint
  uint16_t glyph_count;
  const uint8_t *bitmap;
  uint8_t ascent;
  uint8_t descent;
} tft_font_t;

extern const tft_font_t tft_font_title; // Inter SemiBold 18 px
extern const tft_font_t tft_font_body;  // Inter Regular 15 px
extern const tft_font_t tft_font_small; // Inter Medium 12 px
extern const tft_font_t tft_font_large; // Inter SemiBold 28 px, "0-9 % -"
