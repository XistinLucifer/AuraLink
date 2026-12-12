// SPDX-FileCopyrightText: 2026 AuraLink contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tft_gfx.h"

#include <math.h>
#include <string.h>

static inline int clampi(int v, int lo, int hi) {
  return v < lo ? lo : (v > hi ? hi : v);
}

static inline uint32_t blend(uint32_t dst, uint32_t src, unsigned a) {
  if (a == 0) {
    return dst;
  }
  if (a >= 255) {
    return src;
  }
  const unsigned ia = 255 - a;
  unsigned r =
      (((src >> 16) & 0xff) * a + ((dst >> 16) & 0xff) * ia + 127) / 255;
  unsigned g = (((src >> 8) & 0xff) * a + ((dst >> 8) & 0xff) * ia + 127) / 255;
  unsigned b = ((src & 0xff) * a + (dst & 0xff) * ia + 127) / 255;
  return (r << 16) | (g << 8) | b;
}

void tft_gfx_fill(tft_canvas_t *c, uint32_t color) {
  const size_t n = (size_t)c->w * c->h;
  for (size_t i = 0; i < n; i++) {
    c->px[i] = color;
  }
}

void tft_gfx_fill_rect(tft_canvas_t *c, int x, int y, int w, int h,
                       uint32_t color, uint8_t alpha) {
  const int x0 = clampi(x, 0, c->w), x1 = clampi(x + w, 0, c->w);
  const int y0 = clampi(y, 0, c->h), y1 = clampi(y + h, 0, c->h);
  for (int yy = y0; yy < y1; yy++) {
    uint32_t *row = c->px + (size_t)yy * c->w;
    for (int xx = x0; xx < x1; xx++) {
      row[xx] = blend(row[xx], color, alpha);
    }
  }
}

// Coverage (0..1) of pixel (px, py) by a rounded rectangle, estimated from the
// signed distance of the pixel centre. Only the corner quadrants are curved.
static float rrect_coverage(int px, int py, float x, float y, float w, float h,
                            float r) {
  const float cx = (float)px + 0.5f;
  const float cy = (float)py + 0.5f;
  float dx = 0.0f, dy = 0.0f;
  if (cx < x + r) {
    dx = x + r - cx;
  } else if (cx > x + w - r) {
    dx = cx - (x + w - r);
  }
  if (cy < y + r) {
    dy = y + r - cy;
  } else if (cy > y + h - r) {
    dy = cy - (y + h - r);
  }
  float d;
  if (dx > 0.0f && dy > 0.0f) {
    d = sqrtf(dx * dx + dy * dy) - r;
  } else {
    // Distance to the nearest straight edge (negative inside).
    const float ex = fmaxf(x - cx, cx - (x + w));
    const float ey = fmaxf(y - cy, cy - (y + h));
    d = fmaxf(ex, ey);
  }
  float cov = 0.5f - d;
  return cov < 0.0f ? 0.0f : (cov > 1.0f ? 1.0f : cov);
}

void tft_gfx_fill_rrect(tft_canvas_t *c, int x, int y, int w, int h, int r,
                        uint32_t color, uint8_t alpha_top,
                        uint8_t alpha_bottom) {
  if (w <= 0 || h <= 0) {
    return;
  }
  r = clampi(r, 0, (w < h ? w : h) / 2);
  const int x0 = clampi(x, 0, c->w), x1 = clampi(x + w, 0, c->w);
  const int y0 = clampi(y, 0, c->h), y1 = clampi(y + h, 0, c->h);
  for (int yy = y0; yy < y1; yy++) {
    const int a =
        alpha_top + (alpha_bottom - alpha_top) * (yy - y) / (h > 1 ? h - 1 : 1);
    const bool corner_row = (yy < y + r) || (yy >= y + h - r);
    uint32_t *row = c->px + (size_t)yy * c->w;
    for (int xx = x0; xx < x1; xx++) {
      if (corner_row && (xx < x + r || xx >= x + w - r)) {
        const float cov = rrect_coverage(xx, yy, (float)x, (float)y, (float)w,
                                         (float)h, (float)r);
        row[xx] = blend(row[xx], color, (unsigned)(cov * a + 0.5f));
      } else {
        row[xx] = blend(row[xx], color, (unsigned)a);
      }
    }
  }
}

static inline uint32_t rgb565_to_888(uint16_t v) {
  unsigned r = (v >> 11) & 0x1f, g = (v >> 5) & 0x3f, b = v & 0x1f;
  return ((r * 527 + 23) >> 6) << 16 | ((g * 259 + 33) >> 6) << 8 |
         ((b * 527 + 23) >> 6);
}

void tft_gfx_blit565_rrect(tft_canvas_t *c, int x, int y, int w, int h, int r,
                           const uint16_t *src) {
  for (int sy = 0; sy < h; sy++) {
    const int yy = y + sy;
    if (yy < 0 || yy >= c->h) {
      continue;
    }
    const bool corner_row = (sy < r) || (sy >= h - r);
    uint32_t *row = c->px + (size_t)yy * c->w;
    for (int sx = 0; sx < w; sx++) {
      const int xx = x + sx;
      if (xx < 0 || xx >= c->w) {
        continue;
      }
      const uint32_t col = rgb565_to_888(src[sy * w + sx]);
      if (corner_row && (sx < r || sx >= w - r)) {
        const float cov = rrect_coverage(xx, yy, (float)x, (float)y, (float)w,
                                         (float)h, (float)r);
        row[xx] = blend(row[xx], col, (unsigned)(cov * 255.0f + 0.5f));
      } else {
        row[xx] = col;
      }
    }
  }
}

static void cover(tft_canvas_t *c, int x, int y, uint32_t color, float cov) {
  if (cov > 0.0f) {
    uint32_t *p = c->px + (size_t)y * c->w + x;
    *p = blend(*p, color, (unsigned)(fminf(cov, 1.0f) * 255.0f + 0.5f));
  }
}

void tft_gfx_disc(tft_canvas_t *c, float cx, float cy, float r,
                  uint32_t color) {
  const int x0 = clampi((int)(cx - r) - 1, 0, c->w);
  const int x1 = clampi((int)(cx + r) + 2, 0, c->w);
  const int y0 = clampi((int)(cy - r) - 1, 0, c->h);
  const int y1 = clampi((int)(cy + r) + 2, 0, c->h);
  for (int y = y0; y < y1; y++) {
    for (int x = x0; x < x1; x++) {
      const float dx = x - cx, dy = y - cy;
      cover(c, x, y, color, r + 0.5f - sqrtf(dx * dx + dy * dy));
    }
  }
}

// atan2 as a fraction of a turn in [0, 1), within 0.1 degrees.
static float turn_of(float y, float x) {
  const float ax = fabsf(x), ay = fabsf(y);
  const float lo = ax < ay ? ax : ay, hi = ax < ay ? ay : ax;
  if (hi == 0.0f) {
    return 0.0f;
  }
  const float z = lo / hi;
  float t = z * (0.125f + (1.0f - z) * (0.0389f + 0.0106f * z));
  if (ay > ax) {
    t = 0.25f - t;
  }
  if (x < 0.0f) {
    t = 0.5f - t;
  }
  return y < 0.0f && t > 0.0f ? 1.0f - t : t;
}

void tft_gfx_ring(tft_canvas_t *c, int cx, int cy, const float *radius,
                  const uint32_t *color, int n, float thickness) {
  float lo = radius[0], hi = radius[0];
  for (int i = 1; i < n; i++) {
    lo = fminf(lo, radius[i]);
    hi = fmaxf(hi, radius[i]);
  }
  const float half = thickness / 2.0f;
  // Only pixels in the annulus the outline can touch are worth an angle.
  const float near = fmaxf(lo - half - 1.0f, 0.0f), far = hi + half + 1.0f;
  const int reach = (int)far + 1;
  for (int y = clampi(cy - reach, 0, c->h); y < clampi(cy + reach + 1, 0, c->h);
       y++) {
    for (int x = clampi(cx - reach, 0, c->w);
         x < clampi(cx + reach + 1, 0, c->w); x++) {
      const float dx = (float)(x - cx), dy = (float)(y - cy);
      const float d2 = dx * dx + dy * dy;
      if (d2 < near * near || d2 > far * far) {
        continue;
      }
      const float at = turn_of(dy, dx) * n;
      int i = (int)at;
      const float f = at - i;
      i %= n;
      const float r = radius[i] + (radius[(i + 1) % n] - radius[i]) * f;
      cover(c, x, y, color[i], half + 0.5f - fabsf(sqrtf(d2) - r));
    }
  }
}

void tft_gfx_image(tft_canvas_t *c, int x, int y, const tft_image_t *img) {
  for (int iy = 0; iy < img->h; iy++) {
    const int yy = y + iy;
    for (int ix = 0; ix < img->w; ix++) {
      const int xx = x + ix;
      const int n = iy * img->w + ix;
      const uint8_t byte = img->alpha[n >> 1];
      const unsigned a = (n & 1) ? (byte & 0x0f) : (byte >> 4);
      if (a == 0 || yy < 0 || yy >= c->h || xx < 0 || xx >= c->w) {
        continue;
      }
      uint32_t *p = c->px + (size_t)yy * c->w + xx;
      *p = blend(*p, rgb565_to_888(img->rgb565[n]), a * 17u);
    }
  }
}

static void draw_mask4(tft_canvas_t *c, int x, int y, int w, int h,
                       const uint8_t *data, uint32_t offset, uint32_t color,
                       uint8_t alpha) {
  // offset counts nibbles from the start of `data`.
  for (int my = 0; my < h; my++) {
    const int yy = y + my;
    for (int mx = 0; mx < w; mx++) {
      const uint32_t n = offset + (uint32_t)(my * w + mx);
      const uint8_t byte = data[n >> 1];
      const unsigned v = (n & 1) ? (byte & 0x0f) : (byte >> 4);
      const int xx = x + mx;
      if (v == 0 || yy < 0 || yy >= c->h || xx < 0 || xx >= c->w) {
        continue;
      }
      uint32_t *p = c->px + (size_t)yy * c->w + xx;
      *p = blend(*p, color, (v * 17u * alpha + 127) / 255);
    }
  }
}

void tft_gfx_mask(tft_canvas_t *c, int x, int y, const tft_mask_t *m,
                  uint32_t color, uint8_t alpha) {
  draw_mask4(c, x, y, m->w, m->h, m->data, 0, color, alpha);
}

// ---------------------------------------------------------------------------
// Text
// ---------------------------------------------------------------------------

// Decodes one UTF-8 sequence; malformed input yields U+FFFD and advances by
// one byte so a bad string can never stall the loop.
static uint32_t utf8_next(const char **s) {
  const unsigned char *p = (const unsigned char *)*s;
  uint32_t cp;
  int len;
  if (p[0] < 0x80) {
    cp = p[0];
    len = 1;
  } else if ((p[0] & 0xe0) == 0xc0 && (p[1] & 0xc0) == 0x80) {
    cp = ((uint32_t)(p[0] & 0x1f) << 6) | (p[1] & 0x3f);
    len = 2;
  } else if ((p[0] & 0xf0) == 0xe0 && (p[1] & 0xc0) == 0x80 &&
             (p[2] & 0xc0) == 0x80) {
    cp = ((uint32_t)(p[0] & 0x0f) << 12) | ((uint32_t)(p[1] & 0x3f) << 6) |
         (p[2] & 0x3f);
    len = 3;
  } else if ((p[0] & 0xf8) == 0xf0 && (p[1] & 0xc0) == 0x80 &&
             (p[2] & 0xc0) == 0x80 && (p[3] & 0xc0) == 0x80) {
    cp = ((uint32_t)(p[0] & 0x07) << 18) | ((uint32_t)(p[1] & 0x3f) << 12) |
         ((uint32_t)(p[2] & 0x3f) << 6) | (p[3] & 0x3f);
    len = 4;
  } else {
    cp = 0xfffd;
    len = 1;
  }
  *s += len;
  return cp;
}

static const tft_glyph_t *find_glyph(const tft_font_t *f, uint32_t cp) {
  int lo = 0, hi = (int)f->glyph_count - 1;
  while (lo <= hi) {
    const int mid = (lo + hi) / 2;
    const uint32_t g = f->glyphs[mid].codepoint;
    if (g == cp) {
      return &f->glyphs[mid];
    }
    if (g < cp) {
      lo = mid + 1;
    } else {
      hi = mid - 1;
    }
  }
  return NULL;
}

static const tft_glyph_t *glyph_or_fallback(const tft_font_t *f, uint32_t cp) {
  if (cp == '\t' || cp == '\n' || cp == '\r') {
    cp = ' ';
  }
  const tft_glyph_t *g = find_glyph(f, cp);
  return g ? g : find_glyph(f, '?');
}

int tft_gfx_text_width(const tft_font_t *f, const char *utf8) {
  int w = 0;
  const char *s = utf8;
  while (s && *s) {
    const tft_glyph_t *g = glyph_or_fallback(f, utf8_next(&s));
    if (g) {
      w += g->advance;
    }
  }
  return w;
}

static void draw_glyph(tft_canvas_t *c, const tft_font_t *f,
                       const tft_glyph_t *g, int x, int y, uint32_t color,
                       uint8_t alpha) {
  if (g->width && g->height) {
    draw_mask4(c, x + g->x_offset, y + g->y_offset, g->width, g->height,
               f->bitmap + g->offset, 0, color, alpha);
  }
}

int tft_gfx_text(tft_canvas_t *c, const tft_font_t *f, int x, int y,
                 const char *utf8, uint32_t color, uint8_t alpha, int max_w) {
  if (utf8 == NULL || utf8[0] == '\0') {
    return 0;
  }
  const bool fits = max_w <= 0 || tft_gfx_text_width(f, utf8) <= max_w;
  const tft_glyph_t *ell = find_glyph(f, 0x2026);
  const int ell_w = ell ? ell->advance : 0;
  const int limit = fits ? 0 : max_w - ell_w;

  int pen = x;
  int last_advance = 0;
  bool last_space = false;
  const char *s = utf8;
  while (*s) {
    const uint32_t cp = utf8_next(&s);
    const tft_glyph_t *g = glyph_or_fallback(f, cp);
    if (g == NULL) {
      continue;
    }
    if (!fits && pen + g->advance - x > limit) {
      break;
    }
    draw_glyph(c, f, g, pen, y, color, alpha);
    pen += g->advance;
    last_advance = g->advance;
    last_space = (cp == ' ');
  }
  if (!fits && ell) {
    // Do not leave a space dangling before the ellipsis.
    if (last_space) {
      pen -= last_advance;
    }
    draw_glyph(c, f, ell, pen, y, color, alpha);
    pen += ell_w;
  }
  return pen - x;
}

// ---------------------------------------------------------------------------
// Output conversion
// ---------------------------------------------------------------------------

static const uint8_t k_bayer4[4][4] = {
    {0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};

bool tft_gfx_to_rgb565(const tft_canvas_t *c, uint16_t *dst, int y0, int y1,
                       int *x0, int *x1) {
  return tft_gfx_to_rgb565_area(c, dst, 0, c->w, y0, y1, x0, x1);
}

bool tft_gfx_to_rgb565_area(const tft_canvas_t *c, uint16_t *dst, int xa,
                            int xb, int y0, int y1, int *x0, int *x1) {
  int lo = c->w, hi = -1;
  for (int y = y0; y < y1; y++) {
    const uint32_t *src = c->px + (size_t)y * c->w;
    uint16_t *out = dst + (size_t)y * c->w;
    for (int x = xa; x < xb; x++) {
      const unsigned t = k_bayer4[y & 3][x & 3];
      const uint32_t p = src[x];
      unsigned r = ((p >> 16) & 0xff) + (t >> 1); // 0..7 for 5-bit
      unsigned g = ((p >> 8) & 0xff) + (t >> 2);  // 0..3 for 6-bit
      unsigned b = (p & 0xff) + (t >> 1);
      r = r > 255 ? 255 : r;
      g = g > 255 ? 255 : g;
      b = b > 255 ? 255 : b;
      const uint16_t v =
          (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
      const uint16_t be = (uint16_t)((v >> 8) | (v << 8));
      if (out[x] != be) {
        out[x] = be;
        if (x < lo) {
          lo = x;
        }
        if (x > hi) {
          hi = x;
        }
      }
    }
  }
  if (hi < 0) {
    return false;
  }
  *x0 = lo;
  *x1 = hi;
  return true;
}
