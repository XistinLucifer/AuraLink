// SPDX-FileCopyrightText: 2026 AuraLink contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Host-side check of the TFT Now Playing renderer: draws each screen state
// through the firmware's own code, verifies the frames convert and diff the
// way the panel flush relies on, and writes them out as PPM images.
//
// Run through tests/tft_display/run.py.

#include "tft_gfx.h"
#include "tft_ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define W TFT_UI_WIDTH
#define H TFT_UI_HEIGHT

static int failures;

#define CHECK(cond, ...)                                                       \
  do {                                                                         \
    if (!(cond)) {                                                             \
      fprintf(stderr, "FAIL: " __VA_ARGS__);                                   \
      fprintf(stderr, "\n");                                                   \
      failures++;                                                              \
    }                                                                          \
  } while (0)

static void write_ppm(const char *dir, const char *name, const uint16_t *be) {
  char path[512];
  snprintf(path, sizeof(path), "%s/%s.ppm", dir, name);
  FILE *f = fopen(path, "wb");
  if (!f) {
    perror(path);
    exit(1);
  }
  fprintf(f, "P6\n%d %d\n255\n", W, H);
  for (int i = 0; i < W * H; i++) {
    const uint16_t v = (uint16_t)((be[i] >> 8) | (be[i] << 8));
    const unsigned char rgb[3] = {(unsigned char)(((v >> 11) & 0x1f) * 255 / 31),
                                  (unsigned char)(((v >> 5) & 0x3f) * 255 / 63),
                                  (unsigned char)((v & 0x1f) * 255 / 31)};
    fwrite(rgb, 1, 3, f);
  }
  fclose(f);
}

// A synthetic "cover": a warm diagonal gradient with a dark disc.
static void make_art(uint16_t *art) {
  const int n = TFT_UI_ART_SIZE;
  for (int y = 0; y < n; y++) {
    for (int x = 0; x < n; x++) {
      int r = 230 - y, g = 120 + x / 2, b = 60 + (x + y) / 3;
      const int dx = x - 60, dy = y - 55;
      if (dx * dx + dy * dy < 22 * 22) {
        r = 30;
        g = 25;
        b = 40;
      }
      art[y * n + x] = (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
    }
  }
}

static void render(const tft_ui_state_t *s, tft_canvas_t *base,
                   tft_canvas_t *frame, uint16_t *out) {
  tft_ui_render_static(base, s);
  memcpy(frame->px, base->px, sizeof(uint32_t) * W * H);
  tft_ui_render_dynamic(frame, s);
  int x0, x1;
  tft_gfx_to_rgb565(frame, out, 0, H, &x0, &x1);
}

int main(int argc, char **argv) {
  const char *dir = argc > 1 ? argv[1] : ".";
  tft_canvas_t base = {calloc(W * H, 4), W, H};
  tft_canvas_t frame = {calloc(W * H, 4), W, H};
  uint16_t *out = calloc(W * H, 2);
  uint16_t *art = calloc(TFT_UI_ART_SIZE * TFT_UI_ART_SIZE, 2);
  make_art(art);

  tft_ui_state_t s = {0};
  s.soil = TFT_UI_SOIL_GOOD;
  s.soil_percent = 42;
  render(&s, &base, &frame, out);
  write_ppm(dir, "idle", out);

  memset(&s, 0, sizeof(s));
  s.source = TFT_UI_SOURCE_AIRPLAY;
  s.play = TFT_UI_PLAYING;
  strcpy(s.title, "Midnight");
  strcpy(s.artist, "Artist Name");
  strcpy(s.album, "Album Name");
  s.art = art;
  s.art_version = 1;
  s.soil = TFT_UI_SOIL_GOOD;
  s.soil_percent = 42;
  s.position_secs = 102;
  s.duration_secs = 248;
  s.mute_available = true;
  render(&s, &base, &frame, out);
  write_ppm(dir, "airplay", out);

  // A one-second tick must only touch the time/progress band.
  s.position_secs = 103;
  memcpy(frame.px, base.px, sizeof(uint32_t) * W * H);
  tft_ui_render_dynamic(&frame, &s);
  int changed_rows = 0;
  for (int y = 0; y < H; y++) {
    int a, b;
    if (tft_gfx_to_rgb565(&frame, out, y, y + 1, &a, &b)) {
      changed_rows++;
      CHECK(y >= 144 && y < 180, "tick changed row %d outside progress band", y);
    }
  }
  CHECK(changed_rows > 0, "tick changed nothing");
  // Converting an unchanged frame again must report no change.
  int a, b;
  CHECK(!tft_gfx_to_rgb565(&frame, out, 0, H, &a, &b),
        "unchanged frame reported dirty");

  s.muted = true;
  s.soil = TFT_UI_SOIL_LOW;
  s.soil_percent = 27;
  render(&s, &base, &frame, out);
  write_ppm(dir, "airplay_muted_low", out);

  // Missing metadata and artwork, very long title, dry plant.
  memset(&s, 0, sizeof(s));
  s.source = TFT_UI_SOURCE_AIRPLAY;
  s.play = TFT_UI_PAUSED;
  strcpy(s.title, "An Extremely Long Track Title That Cannot Possibly Fit Here");
  strcpy(s.artist, "A Rather Long Artist Name");
  strcpy(s.album, "Deluxe Anniversary Edition");
  s.soil = TFT_UI_SOIL_NEEDS_WATER;
  s.soil_percent = 12;
  s.mute_available = true;
  s.duration_secs = 3723;
  render(&s, &base, &frame, out);
  write_ppm(dir, "airplay_no_art_dry", out);

  memset(&s, 0, sizeof(s));
  s.source = TFT_UI_SOURCE_RADIO;
  s.play = TFT_UI_PLAYING;
  strcpy(s.title, "Caf\xc3\xa9 del Mar \xe2\x80\x93 Live");
  strcpy(s.artist, "Ch\xc3\xb6r & Fr\xc3\xa8res");
  s.soil = TFT_UI_SOIL_OFFLINE;
  render(&s, &base, &frame, out);
  write_ppm(dir, "radio_sensor_offline", out);

  memset(&s, 0, sizeof(s));
  s.soil = TFT_UI_SOIL_UNAVAILABLE;
  render(&s, &base, &frame, out);
  write_ppm(dir, "idle_sensor_unavailable", out);

  // Without a valid reading the percentage must not reach the screen.
  uint16_t *other = calloc(W * H, 2);
  s.soil_percent = 73;
  render(&s, &base, &frame, other);
  CHECK(!memcmp(out, other, W * H * 2), "invalid sensor showed a percentage");
  free(other);

  // The longest possible reading and label stay right of the divider.
  s.soil = TFT_UI_SOIL_GOOD;
  s.soil_percent = 100;
  render(&s, &base, &frame, out);
  write_ppm(dir, "idle_full", out);

  // Sensor status mapping: calibration and validity come before the number.
  CHECK(tft_ui_soil_state(false, false, false, 0, 20) ==
            TFT_UI_SOIL_UNAVAILABLE, "uncalibrated");
  CHECK(tft_ui_soil_state(true, false, false, 0, 20) == TFT_UI_SOIL_OFFLINE,
        "implausible reading");
  CHECK(tft_ui_soil_state(true, true, true, 15, 20) ==
            TFT_UI_SOIL_NEEDS_WATER, "dry");
  CHECK(tft_ui_soil_state(true, true, true, 25, 20) ==
            TFT_UI_SOIL_NEEDS_WATER, "alert held by hysteresis");
  CHECK(tft_ui_soil_state(true, true, false, 29, 20) == TFT_UI_SOIL_LOW, "low");
  CHECK(tft_ui_soil_state(true, true, false, 30, 20) == TFT_UI_SOIL_GOOD,
        "good");

  // Touch target.
  CHECK(tft_ui_hit_mute(118, 208), "button centre not hit");
  CHECK(tft_ui_hit_mute(80, 232), "button edge not hit");
  CHECK(!tft_ui_hit_mute(118, 153), "progress bar hit");
  CHECK(!tft_ui_hit_mute(276, 208), "plant column hit");
  CHECK(!tft_ui_hit_mute(20, 208), "left margin hit");

  // Malformed UTF-8 must not hang or overrun.
  memset(&s, 0, sizeof(s));
  s.source = TFT_UI_SOURCE_AIRPLAY;
  strcpy(s.title, "\xff\xfe\xc3\xe2\x80");
  render(&s, &base, &frame, out);

  free(base.px);
  free(frame.px);
  free(out);
  free(art);
  printf("%s\n", failures ? "FAILED" : "ok");
  return failures ? 1 : 0;
}
