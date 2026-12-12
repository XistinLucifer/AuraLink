// SPDX-FileCopyrightText: 2026 AuraLink contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

/**
 * Small software renderer for the TFT Now Playing screen.
 *
 * Everything is drawn into a 32-bit 0x00RRGGBB canvas (kept in PSRAM on the
 * device) so that translucent shadows blend without RGB565 banding;
 * tft_gfx_to_rgb565() converts with ordered dithering only when a frame is
 * sent. No ESP-IDF dependencies: the host tests build this file as-is.
 */

#include "tft_fonts.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
  uint32_t *px; // w * h pixels, 0x00RRGGBB
  int w;
  int h;
} tft_canvas_t;

/** A 4-bit alpha mask, two pixels per byte, high nibble first. */
typedef struct {
  uint8_t w;
  uint8_t h;
  const uint8_t *data;
} tft_mask_t;

/** A colour image: native RGB565 pixels and a 4-bit alpha mask. */
typedef struct {
  uint8_t w;
  uint8_t h;
  const uint16_t *rgb565;
  const uint8_t *alpha;
} tft_image_t;

static inline uint32_t tft_rgb(uint8_t r, uint8_t g, uint8_t b) {
  return ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
}

void tft_gfx_fill(tft_canvas_t *c, uint32_t color);
void tft_gfx_fill_rect(tft_canvas_t *c, int x, int y, int w, int h,
                       uint32_t color, uint8_t alpha);
/** Anti-aliased rounded rectangle, alpha interpolated from top to bottom. */
void tft_gfx_fill_rrect(tft_canvas_t *c, int x, int y, int w, int h, int r,
                        uint32_t color, uint8_t alpha_top,
                        uint8_t alpha_bottom);
/** Anti-aliased disc with a sub-pixel centre and radius. */
void tft_gfx_disc(tft_canvas_t *c, float cx, float cy, float r, uint32_t color);
/**
 * Anti-aliased closed outline around (cx, cy) whose radius varies with angle:
 * radius[i] and color[i] apply at i * 360 / n degrees, clockwise from 3
 * o'clock, and are interpolated in between.
 */
void tft_gfx_ring(tft_canvas_t *c, int cx, int cy, const float *radius,
                  const uint32_t *color, int n, float thickness);
/** Draw a colour image through its own alpha channel. */
void tft_gfx_image(tft_canvas_t *c, int x, int y, const tft_image_t *img);
/** Blit an RGB565 image with anti-aliased rounded corners. */
void tft_gfx_blit565_rrect(tft_canvas_t *c, int x, int y, int w, int h, int r,
                           const uint16_t *src);
void tft_gfx_mask(tft_canvas_t *c, int x, int y, const tft_mask_t *m,
                  uint32_t color, uint8_t alpha);

/** Width in pixels of a UTF-8 string. */
int tft_gfx_text_width(const tft_font_t *f, const char *utf8);
/**
 * Draw UTF-8 text with its baseline at y. Text wider than max_w (if > 0) is
 * cut and ends in an ellipsis. Returns the drawn width.
 */
int tft_gfx_text(tft_canvas_t *c, const tft_font_t *f, int x, int y,
                 const char *utf8, uint32_t color, uint8_t alpha, int max_w);

/**
 * Convert rows [y0, y1) to big-endian RGB565 (the ILI9341 byte order) with
 * 4x4 ordered dithering, writing into dst (same w * h layout). Returns true
 * if any pixel changed, and the changed column range in *x0 / *x1
 * (inclusive). Dithering is position-based, so an unchanged canvas converts
 * to identical output and is never resent.
 */
bool tft_gfx_to_rgb565(const tft_canvas_t *c, uint16_t *dst, int y0, int y1,
                       int *x0, int *x1);

/** The same, looking only at columns [xa, xb). */
bool tft_gfx_to_rgb565_area(const tft_canvas_t *c, uint16_t *dst, int xa,
                            int xb, int y0, int y1, int *x0, int *x1);
