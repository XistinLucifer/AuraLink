// SPDX-FileCopyrightText: 2026 airplay-esp32 contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Drawing primitives for the OLED status screens.
//
// The status screens were designed and previewed with Adafruit_GFX, so these
// routines are ports of the Adafruit_GFX algorithms (line, circle, round
// rectangle, triangle and the classic 5x7 text font) onto the u8g2 frame
// buffer. Using the same algorithms keeps every screen pixel-identical to the
// preview. See display_gfx.c for the Adafruit_GFX BSD notice.

#pragma once

#include "u8g2.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define GFX_WIDTH  128
#define GFX_HEIGHT 64

// Colours as Adafruit's SSD1306_WHITE / SSD1306_BLACK.
#define GFX_WHITE 1
#define GFX_BLACK 0

/** Bind the primitives to a u8g2 instance. Call once before drawing. */
void gfx_init(u8g2_t *u8g2);

/** The u8g2 instance the primitives draw into. */
u8g2_t *gfx_u8g2(void);

void gfx_clear(void);

void gfx_pixel(int x, int y, int color);
void gfx_hline(int x, int y, int w, int color);
void gfx_vline(int x, int y, int h, int color);
void gfx_line(int x0, int y0, int x1, int y1, int color);
void gfx_rect(int x, int y, int w, int h, int color);
void gfx_fill_rect(int x, int y, int w, int h, int color);
void gfx_circle(int x0, int y0, int r, int color);
void gfx_fill_circle(int x0, int y0, int r, int color);
void gfx_round_rect(int x, int y, int w, int h, int r, int color);
void gfx_fill_triangle(int x0, int y0, int x1, int y1, int x2, int y2,
                       int color);

// Text uses the classic 5x7 font in a 6x8 cell, scaled by `size`.
void gfx_text_style(int size, int color);
void gfx_text(int x, int y, const char *str);
/** Width in pixels Adafruit's getTextBounds() reports for `str` at `size`. */
int gfx_text_width(const char *str, int size);
/** Draw `str` horizontally centred on the 128 px panel at text size 1. */
void gfx_text_centered(int y, const char *str);
