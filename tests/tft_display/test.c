// SPDX-FileCopyrightText: 2026 AuraLink contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Host-side check of the TFT Now Playing renderer: draws each screen state
// through the firmware's own code, verifies the frames convert and diff the
// way the panel flush relies on, and writes them out as PPM images.
//
// Run through tests/tft_display/run.py.

#include "audio_tap.h"
#include "tft_clock.h"
#include "tft_gfx.h"
#include "tft_spectrum.h"
#include "tft_ui.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define W TFT_UI_WIDTH
#define H TFT_UI_HEIGHT

static int failures;
int64_t stub_time_us = 1000000;

#define CHECK(cond, ...)                     \
  do {                                       \
    if (!(cond)) {                           \
      fprintf(stderr, "FAIL: " __VA_ARGS__); \
      fprintf(stderr, "\n");                 \
      failures++;                            \
    }                                        \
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
    const unsigned char rgb[3] = {
        (unsigned char)(((v >> 11) & 0x1f) * 255 / 31),
        (unsigned char)(((v >> 5) & 0x3f) * 255 / 63),
        (unsigned char)((v & 0x1f) * 255 / 31)};
    fwrite(rgb, 1, 3, f);
  }
  fclose(f);
}

// A synthetic landscape "cover": sky, sun and hills.
static void make_art(uint16_t *art) {
  const int n = TFT_UI_ART_SIZE;
  for (int y = 0; y < n; y++) {
    for (int x = 0; x < n; x++) {
      int r = 240, g = 228, b = 204;
      const int dx = x - 87, dy = y - 33;
      if (dx * dx + dy * dy < 19 * 19) {
        r = 228, g = 154, b = 104;
      }
      if (y > 62 + abs((x % 60) - 30)) {
        r = 112, g = 140, b = 116;
      }
      if (y > 100 + abs((x % 90) - 45) / 3) {
        r = 184, g = 116, b = 88;
      }
      art[y * n + x] =
          (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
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

// The display task redraws only the visualizer's rectangle while it moves, so
// nothing render_dynamic() draws may fall outside it.
static void check_dynamic_stays_inside(const tft_ui_state_t *s,
                                       const tft_canvas_t *base,
                                       const tft_canvas_t *frame,
                                       const char *what) {
  int outside = 0, inside = 0;
  for (int y = 0; y < H; y++) {
    for (int x = 0; x < W; x++) {
      if (base->px[y * W + x] == frame->px[y * W + x]) {
        continue;
      }
      if (x >= TFT_UI_VIZ_X && x < TFT_UI_VIZ_X + TFT_UI_VIZ_W &&
          y >= TFT_UI_VIZ_Y && y < TFT_UI_VIZ_Y + TFT_UI_VIZ_H) {
        inside++;
        // And the ring never runs into the mute button.
        const int dx = x - 294, dy = y - 29;
        CHECK(dx * dx + dy * dy > 15 * 15, "%s: drew over the mute button",
              what);
      } else {
        outside++;
      }
    }
  }
  (void)s;
  CHECK(inside > 0, "%s: visualizer not drawn", what);
  CHECK(outside == 0, "%s: %d pixels outside the visualizer", what, outside);
}

static void sine(int16_t *out, int count, double hz, double amplitude) {
  for (int i = 0; i < count; i++) {
    out[i] = (int16_t)(amplitude * sin(6.283185307 * hz * i / 44100.0));
  }
}

static int loudest_band(const tft_spectrum_t *s) {
  int best = 0;
  for (int i = 1; i < TFT_SPECTRUM_BANDS; i++) {
    if (s->level[i] > s->level[best]) {
      best = i;
    }
  }
  return best;
}

static void test_spectrum(void) {
  tft_spectrum_t *s = malloc(sizeof(*s));
  int16_t pcm[TFT_SPECTRUM_SAMPLES];
  tft_spectrum_init(s);

  // 100 Hz, 1 kHz and 8 kHz land in a low, a middle and a high band.
  const struct {
    double hz;
    int lo, hi;
  } tone[] = {{100, 0, 1}, {1000, 5, 5}, {8000, 10, 10}};
  for (int t = 0; t < 3; t++) {
    tft_spectrum_init(s);
    sine(pcm, TFT_SPECTRUM_SAMPLES, tone[t].hz, 16000);
    for (int i = 0; i < 20; i++) {
      tft_spectrum_update(s, pcm);
    }
    const int band = loudest_band(s);
    CHECK(band >= tone[t].lo && band <= tone[t].hi, "%g Hz in band %d",
          tone[t].hz, band);
    CHECK(s->level[band] > 0.9f, "%g Hz only %.2f", tone[t].hz, s->level[band]);
  }

  // Silence decays all the way to zero, so an idle screen stops redrawing.
  for (int i = 0; i < 80; i++) {
    tft_spectrum_update(s, NULL);
  }
  for (int i = 0; i < TFT_SPECTRUM_BANDS; i++) {
    CHECK(s->level[i] == 0.0f, "band %d stuck at %f", i, s->level[i]);
  }
  CHECK(s->overall == 0.0f, "overall stuck");

  // Digital silence and near-silent noise are not amplified into movement.
  memset(pcm, 0, sizeof(pcm));
  pcm[7] = 3;
  tft_spectrum_init(s);
  tft_spectrum_update(s, pcm);
  CHECK(s->overall == 0.0f, "noise moved the bands");
  free(s);
}

static void test_tap(void) {
  int16_t mono[512];
  CHECK(!audio_tap_latest(mono, 512), "data before any audio");

  int16_t stereo[2 * 352];
  int n = 0;
  for (int block = 0; block < 9; block++) { // wraps the ring several times
    for (int i = 0; i < 352; i++, n++) {
      stereo[2 * i] = (int16_t)(n + 10);
      stereo[2 * i + 1] = (int16_t)(n - 10);
    }
    stub_time_us += 8000;
    audio_tap_feed(stereo, 352);
  }
  CHECK(audio_tap_latest(mono, 512), "no data");
  CHECK(mono[511] == n - 1 && mono[0] == n - 512, "wrong window %d %d", mono[0],
        mono[511]);
  CHECK(!audio_tap_latest(mono, 513), "oversized read accepted");
  stub_time_us += 500000;
  CHECK(!audio_tap_latest(mono, 512), "stale audio reported as playing");
}

static void snapshot(const tft_canvas_t *frame, uint16_t *out, const char *dir,
                     const char *name) {
  int a, b;
  tft_gfx_to_rgb565(frame, out, 0, H, &a, &b);
  write_ppm(dir, name, out);
}

// Pixels may only change inside the areas tft_clock_tick() reports, which is
// all the display task sends to the panel.
static void check_clock_dirty(const uint32_t *before, const uint32_t *after,
                              unsigned dirty) {
  for (int y = 0; y < H; y++) {
    for (int x = 0; x < W; x++) {
      if (before[y * W + x] == after[y * W + x]) {
        continue;
      }
      const bool card_row =
          y >= TFT_CLOCK_CARD_Y && y < TFT_CLOCK_CARD_Y + TFT_CLOCK_CARD_H;
      const bool ok =
          ((dirty & TFT_CLOCK_LEFT) && card_row && x >= TFT_CLOCK_LEFT_X &&
           x < TFT_CLOCK_LEFT_X + TFT_CLOCK_CARD_W) ||
          ((dirty & TFT_CLOCK_RIGHT) && card_row && x >= TFT_CLOCK_RIGHT_X &&
           x < TFT_CLOCK_RIGHT_X + TFT_CLOCK_CARD_W) ||
          ((dirty & TFT_CLOCK_DATE) && y >= TFT_CLOCK_DATE_Y &&
           y < TFT_CLOCK_DATE_Y + TFT_CLOCK_DATE_H);
      if (!ok) {
        CHECK(false, "clock changed %d,%d outside dirty %u", x, y, dirty);
        return;
      }
    }
  }
}

static void test_clock(tft_canvas_t *frame, uint16_t *out, const char *dir) {
  // 2026-12-16 05:59:00 UTC is Wednesday 11:59 AM at UTC+6.
  const int64_t t0 = 1797400740;
  tft_clock_time_t t = tft_clock_time(t0, 360, false);
  CHECK(t.valid && t.hour == 11 && t.minute == 59 && t.pm == 0 &&
            t.weekday == 3 && t.month == 12 && t.day == 16,
        "local time %u:%u pm %d wd %u %u/%u", t.hour, t.minute, t.pm, t.weekday,
        t.month, t.day);
  const tft_clock_time_t noon = tft_clock_time(t0 + 60, 360, false);
  CHECK(noon.hour == 12 && noon.minute == 0 && noon.pm == 1, "noon");
  const tft_clock_time_t night =
      tft_clock_time(t0 + 12 * 3600 + 60, 360, false);
  CHECK(night.hour == 12 && night.pm == 0 && night.day == 17, "midnight");
  const tft_clock_time_t h24 = tft_clock_time(t0 + 3600 * 2, 360, true);
  CHECK(h24.hour == 13 && h24.pm == -1, "24-hour");
  const tft_clock_time_t unset = tft_clock_time(1234, 360, false);
  CHECK(!unset.valid, "unsynced time accepted");

  tft_clock_t clock;
  uint32_t *before = malloc((size_t)W * H * 4);

  tft_clock_draw(&clock, frame, &unset);
  snapshot(frame, out, dir, "clock_waiting");
  CHECK(tft_clock_tick(&clock, frame, &unset) == 0, "redrew without a time");
  CHECK(tft_clock_tick(&clock, frame, &t) ==
            (TFT_CLOCK_LEFT | TFT_CLOCK_RIGHT | TFT_CLOCK_DATE),
        "time arriving did not redraw");
  snapshot(frame, out, dir, "clock");
  CHECK(tft_clock_tick(&clock, frame, &t) == 0, "redrew with nothing new");

  // 11:59 AM to noon: both cards flip for 16 frames, then rest.
  int frames = 0;
  for (int i = 0; i < 40; i++) {
    memcpy(before, frame->px, (size_t)W * H * 4);
    const unsigned dirty = tft_clock_tick(&clock, frame, &noon);
    if (!dirty) {
      break;
    }
    CHECK(dirty == (TFT_CLOCK_LEFT | TFT_CLOCK_RIGHT), "flip areas %u", dirty);
    check_clock_dirty(before, frame->px, dirty);
    frames++;
    if (frames == 7) {
      snapshot(frame, out, dir, "clock_flip_falling");
    }
    if (frames == 13) {
      snapshot(frame, out, dir, "clock_flip_landing");
    }
  }
  CHECK(frames == TFT_CLOCK_FLIP_FRAMES, "flip took %d frames", frames);

  // A finished flip looks the same as a fresh draw.
  memcpy(before, frame->px, (size_t)W * H * 4);
  tft_clock_draw(&clock, frame, &noon);
  CHECK(!memcmp(before, frame->px, (size_t)W * H * 4),
        "flip did not end on the new time");
  snapshot(frame, out, dir, "clock_noon");

  // A minute later only the minute card moves; midnight also redraws the date.
  const tft_clock_time_t minute = tft_clock_time(t0 + 120, 360, false);
  CHECK(tft_clock_tick(&clock, frame, &minute) == TFT_CLOCK_RIGHT, "minute");
  memcpy(before, frame->px, (size_t)W * H * 4);
  const unsigned d = tft_clock_tick(&clock, frame, &night);
  CHECK(d == (TFT_CLOCK_LEFT | TFT_CLOCK_RIGHT | TFT_CLOCK_DATE), "day %u", d);
  check_clock_dirty(before, frame->px, d);

  // The longest date fits the screen: "WEDNESDAY, DEC 30".
  const tft_clock_time_t wide = tft_clock_time(t0 + 14 * 86400, 360, false);
  tft_clock_draw(&clock, frame, &wide);
  snapshot(frame, out, dir, "clock_wide_date");
  free(before);

  // Latch: standby raises it, only AirPlay music takes it down.
  CHECK(!tft_clock_should_show(false, false, false), "up without standby");
  CHECK(tft_clock_should_show(false, true, false), "standby did not raise it");
  CHECK(tft_clock_should_show(true, false, false), "OLED waking took it down");
  CHECK(!tft_clock_should_show(true, false, true), "music did not dismiss it");
  CHECK(!tft_clock_should_show(true, true, true), "music did not win");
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
  // No inner circle: where its ring and disc used to be is plain background.
  CHECK(base.px[96 * W + 230 + 53] == base.px[50 * W + 230] &&
            base.px[96 * W + 230 - 53] == base.px[50 * W + 230] &&
            base.px[(96 - 53) * W + 230] == base.px[50 * W + 230],
        "an inner circle is still drawn");
  check_dynamic_stays_inside(&s, &base, &frame, "idle");

  s.art = art;
  s.art_version = 1;
  s.mute_available = true;
  static const uint8_t music[TFT_SPECTRUM_BANDS] = {
      240, 200, 120, 90, 160, 70, 130, 50, 100, 180, 60, 40};
  memcpy(s.bands, music, sizeof(music));
  s.pulse = 120;
  render(&s, &base, &frame, out);
  write_ppm(dir, "playing", out);
  check_dynamic_stays_inside(&s, &base, &frame, "playing");
  // Converting an unchanged frame again must report no change.
  int a, b;
  CHECK(!tft_gfx_to_rgb565(&frame, out, 0, H, &a, &b),
        "unchanged frame reported dirty");

  // Loudest possible frame: the ring swings well past its resting shape (rest
  // radius is at most ~64 px) and still stays inside the redraw rectangle.
  memset(s.bands, 255, sizeof(s.bands));
  s.pulse = 255;
  render(&s, &base, &frame, out);
  check_dynamic_stays_inside(&s, &base, &frame, "loud");
  int far = 0;
  for (int y = 0; y < H; y++) {
    for (int x = 0; x < W; x++) {
      const int dx = x - 230, dy = y - 96;
      if (dx * dx + dy * dy > 70 * 70 &&
          base.px[y * W + x] != frame.px[y * W + x]) {
        far++;
      }
    }
  }
  CHECK(far > 100, "loud ring barely moves: %d pixels past 70 px", far);
  write_ppm(dir, "loud", out);

  memset(s.bands, 0, sizeof(s.bands));
  s.pulse = 0;
  s.muted = true;
  s.soil = TFT_UI_SOIL_LOW;
  s.soil_percent = 27;
  render(&s, &base, &frame, out);
  write_ppm(dir, "muted_low", out);

  s.muted = false;
  s.soil = TFT_UI_SOIL_NEEDS_WATER;
  s.soil_percent = 12;
  render(&s, &base, &frame, out);
  write_ppm(dir, "needs_water", out);

  memset(&s, 0, sizeof(s));
  s.soil = TFT_UI_SOIL_OFFLINE;
  render(&s, &base, &frame, out);
  write_ppm(dir, "sensor_offline", out);

  s.soil = TFT_UI_SOIL_UNAVAILABLE;
  render(&s, &base, &frame, out);
  write_ppm(dir, "sensor_unavailable", out);

  // Without a valid reading the percentage must not reach the screen.
  uint16_t *other = calloc(W * H, 2);
  s.soil_percent = 73;
  render(&s, &base, &frame, other);
  CHECK(!memcmp(out, other, W * H * 2), "invalid sensor showed a percentage");
  free(other);

  // The widest reading fits.
  s.soil = TFT_UI_SOIL_GOOD;
  s.soil_percent = 100;
  render(&s, &base, &frame, out);
  write_ppm(dir, "full", out);

  // Sensor status mapping: calibration and validity come before the number.
  CHECK(tft_ui_soil_state(false, false, false, 0, 20) ==
            TFT_UI_SOIL_UNAVAILABLE,
        "uncalibrated");
  CHECK(tft_ui_soil_state(true, false, false, 0, 20) == TFT_UI_SOIL_OFFLINE,
        "implausible reading");
  CHECK(tft_ui_soil_state(true, true, true, 15, 20) == TFT_UI_SOIL_NEEDS_WATER,
        "dry");
  CHECK(tft_ui_soil_state(true, true, true, 25, 20) == TFT_UI_SOIL_NEEDS_WATER,
        "alert held by hysteresis");
  CHECK(tft_ui_soil_state(true, true, false, 29, 20) == TFT_UI_SOIL_LOW, "low");
  CHECK(tft_ui_soil_state(true, true, false, 30, 20) == TFT_UI_SOIL_GOOD,
        "good");

  // Touch target.
  CHECK(tft_ui_hit_mute(294, 29), "button centre not hit");
  CHECK(tft_ui_hit_mute(319, 0), "top-right screen corner not hit");
  CHECK(!tft_ui_hit_mute(0, H - 1), "bottom-left screen corner hit mute");
  CHECK(tft_ui_hit_mute(270, 52), "button edge not hit");
  CHECK(!tft_ui_hit_mute(230, 96), "visualizer hit");
  CHECK(!tft_ui_hit_mute(81, 95), "cover hit");
  CHECK(!tft_ui_hit_mute(294, 200), "moisture hit");

  test_spectrum();
  test_tap();
  test_clock(&frame, out, dir);

  free(base.px);
  free(frame.px);
  free(out);
  free(art);
  printf("%s\n", failures ? "FAILED" : "ok");
  return failures ? 1 : 0;
}
