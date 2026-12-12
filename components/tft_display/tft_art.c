// SPDX-FileCopyrightText: 2026 AuraLink contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tft_art.h"

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "rom/tjpgd.h" // TJpgDec in the ESP32-S3 mask ROM (ESP_ROM_HAS_JPEG_DECODE)

#include <string.h>

static const char *TAG = "tft_art";

// The ROM build of TJpgDec (R0.01-era, JD_SZBUF 512) needs about 3.1 KB.
#define WORK_POOL_SIZE 4096
// Upper bound for the intermediate decode, after TJpgDec's 1/2^n scaling.
#define MAX_DECODED_PIXELS (640 * 640)

typedef struct {
  const uint8_t *src;
  size_t len;
  size_t pos;
  uint8_t *rgb; // decoded image, RGB888
  int w;
  int h;
} decode_ctx_t;

static UINT jpeg_in(JDEC *jd, BYTE *buf, UINT n) {
  decode_ctx_t *ctx = (decode_ctx_t *)jd->device;
  const size_t left = ctx->len - ctx->pos;
  if (n > left) {
    n = (UINT)left;
  }
  if (buf) {
    memcpy(buf, ctx->src + ctx->pos, n);
  }
  ctx->pos += n;
  return n;
}

static UINT jpeg_out(JDEC *jd, void *bitmap, JRECT *rect) {
  decode_ctx_t *ctx = (decode_ctx_t *)jd->device;
  const uint8_t *src = (const uint8_t *)bitmap;
  const int bw = rect->right - rect->left + 1;
  for (int y = rect->top; y <= rect->bottom; y++) {
    if (y >= ctx->h) {
      src += bw * 3;
      continue;
    }
    int n = bw;
    if (rect->left + n > ctx->w) {
      n = ctx->w - rect->left;
    }
    if (n > 0) {
      memcpy(ctx->rgb + ((size_t)y * ctx->w + rect->left) * 3, src,
             (size_t)n * 3);
    }
    src += bw * 3;
  }
  return 1;
}

static inline uint16_t to565(int r, int g, int b) {
  return (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}

// Centre-crop the decoded image to a square and resample it to size x size.
static void resample(const decode_ctx_t *ctx, uint16_t *out, int size) {
  const int side = ctx->w < ctx->h ? ctx->w : ctx->h;
  const int ox = (ctx->w - side) / 2;
  const int oy = (ctx->h - side) / 2;

  if (side >= size) {
    // Area average: each output pixel is the mean of its source box.
    for (int y = 0; y < size; y++) {
      const int sy0 = oy + y * side / size;
      int sy1 = oy + (y + 1) * side / size;
      if (sy1 <= sy0) {
        sy1 = sy0 + 1;
      }
      for (int x = 0; x < size; x++) {
        const int sx0 = ox + x * side / size;
        int sx1 = ox + (x + 1) * side / size;
        if (sx1 <= sx0) {
          sx1 = sx0 + 1;
        }
        unsigned r = 0, g = 0, b = 0, n = 0;
        for (int sy = sy0; sy < sy1; sy++) {
          const uint8_t *p = ctx->rgb + ((size_t)sy * ctx->w + sx0) * 3;
          for (int sx = sx0; sx < sx1; sx++, p += 3) {
            r += p[0];
            g += p[1];
            b += p[2];
            n++;
          }
        }
        out[y * size + x] = to565(r / n, g / n, b / n);
      }
    }
    return;
  }

  // Small covers: bilinear upscale, 8-bit fixed point.
  for (int y = 0; y < size; y++) {
    const int fy = (y * (side - 1) * 256) / (size - 1);
    const int y0 = oy + (fy >> 8), y1 = (fy >> 8) + 1 < side ? y0 + 1 : y0;
    const int wy = fy & 0xff;
    for (int x = 0; x < size; x++) {
      const int fx = (x * (side - 1) * 256) / (size - 1);
      const int x0 = ox + (fx >> 8), x1 = (fx >> 8) + 1 < side ? x0 + 1 : x0;
      const int wx = fx & 0xff;
      const uint8_t *p00 = ctx->rgb + ((size_t)y0 * ctx->w + x0) * 3;
      const uint8_t *p01 = ctx->rgb + ((size_t)y0 * ctx->w + x1) * 3;
      const uint8_t *p10 = ctx->rgb + ((size_t)y1 * ctx->w + x0) * 3;
      const uint8_t *p11 = ctx->rgb + ((size_t)y1 * ctx->w + x1) * 3;
      int c[3];
      for (int k = 0; k < 3; k++) {
        const int top = p00[k] * (256 - wx) + p01[k] * wx;
        const int bot = p10[k] * (256 - wx) + p11[k] * wx;
        c[k] = (top * (256 - wy) + bot * wy) >> 16;
      }
      out[y * size + x] = to565(c[0], c[1], c[2]);
    }
  }
}

esp_err_t tft_art_decode(const uint8_t *jpeg, size_t len, const char *mime,
                         uint16_t *out, int size) {
  if (jpeg == NULL || len < 4 || out == NULL || size <= 1) {
    return ESP_ERR_INVALID_ARG;
  }
  if (mime == NULL || strcmp(mime, "image/jpeg") != 0 || jpeg[0] != 0xFF ||
      jpeg[1] != 0xD8) {
    return ESP_ERR_NOT_SUPPORTED;
  }

  void *pool = heap_caps_malloc(WORK_POOL_SIZE, MALLOC_CAP_8BIT);
  if (pool == NULL) {
    return ESP_ERR_NO_MEM;
  }

  decode_ctx_t ctx = {.src = jpeg, .len = len};
  JDEC jd;
  esp_err_t err = ESP_OK;
  JRESULT jr = jd_prepare(&jd, jpeg_in, pool, WORK_POOL_SIZE, &ctx);
  if (jr != JDR_OK) {
    ESP_LOGW(TAG, "Unsupported or damaged JPEG (prepare: %d)", (int)jr);
    err = jr == JDR_FMT3 ? ESP_ERR_NOT_SUPPORTED : ESP_FAIL;
    goto done;
  }

  // Smallest TJpgDec scale (1, 1/2, 1/4, 1/8) that still covers `size`.
  uint8_t scale = 0;
  while (scale < 3) {
    const int w = (int)(jd.width >> (scale + 1));
    const int h = (int)(jd.height >> (scale + 1));
    const int side = w < h ? w : h;
    if (side < size) {
      break;
    }
    scale++;
  }
  ctx.w = (int)((jd.width + (1u << scale) - 1) >> scale);
  ctx.h = (int)((jd.height + (1u << scale) - 1) >> scale);
  if ((size_t)ctx.w * ctx.h > MAX_DECODED_PIXELS || ctx.w <= 0 || ctx.h <= 0) {
    ESP_LOGW(TAG, "Artwork %ux%u too large", (unsigned)jd.width,
             (unsigned)jd.height);
    err = ESP_ERR_INVALID_SIZE;
    goto done;
  }

  ctx.rgb = heap_caps_calloc((size_t)ctx.w * ctx.h, 3,
                             MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (ctx.rgb == NULL) {
    err = ESP_ERR_NO_MEM;
    goto done;
  }

  jr = jd_decomp(&jd, jpeg_out, scale);
  if (jr != JDR_OK) {
    ESP_LOGW(TAG, "JPEG decode failed: %d", (int)jr);
    err = ESP_FAIL;
    goto done;
  }
  resample(&ctx, out, size);
  ESP_LOGI(TAG, "Artwork %ux%u decoded at 1/%d to %dx%d", (unsigned)jd.width,
           (unsigned)jd.height, 1 << scale, size, size);

done:
  heap_caps_free(ctx.rgb);
  heap_caps_free(pool);
  return err;
}
