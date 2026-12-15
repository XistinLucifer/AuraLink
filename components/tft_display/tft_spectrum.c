// SPDX-FileCopyrightText: 2026 AuraLink contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tft_spectrum.h"

#include <math.h>
#include <string.h>

#define N     TFT_SPECTRUM_SAMPLES
#define BANDS TFT_SPECTRUM_BANDS

#define RANGE_DB   32.0f    // span between an empty and a full band
#define FLOOR_DB   (-30.0f) // quietest level the auto-range will treat as full
#define GATE_DB    (-66.0f) // below this a band is silent
#define RELEASE_DB 0.3f     // how fast the reference falls, per frame
#define ATTACK     0.8f
#define DECAY      0.22f

// First FFT bin of each band; at 44.1 kHz a bin is 86 Hz, so 86 Hz..12 kHz.
static const uint16_t k_edge[BANDS + 1] = {1,  2,  3,  4,  6,  9,  13,
                                           19, 28, 42, 62, 94, 140};

void tft_spectrum_init(tft_spectrum_t *s) {
  memset(s, 0, sizeof(*s));
  s->reference_db = FLOOR_DB;
  const float step = 6.28318531f / N;
  for (int i = 0; i < N; i++) {
    s->window[i] = 0.5f - 0.5f * cosf(step * i); // Hann
  }
  for (int i = 0; i < N / 2; i++) {
    s->cosine[i] = cosf(step * i);
    s->sine[i] = -sinf(step * i);
  }
}

// In-place radix-2 decimation in time.
static void fft(tft_spectrum_t *s) {
  float *re = s->re, *im = s->im;
  for (int i = 1, j = 0; i < N; i++) {
    int bit = N >> 1;
    for (; j & bit; bit >>= 1) {
      j ^= bit;
    }
    j ^= bit;
    if (i < j) {
      const float tr = re[i], ti = im[i];
      re[i] = re[j];
      im[i] = im[j];
      re[j] = tr;
      im[j] = ti;
    }
  }
  for (int len = 2; len <= N; len <<= 1) {
    const int half = len >> 1, stride = N / len;
    for (int i = 0; i < N; i += len) {
      for (int k = 0; k < half; k++) {
        const float wr = s->cosine[k * stride], wi = s->sine[k * stride];
        const int a = i + k, b = a + half;
        const float tr = re[b] * wr - im[b] * wi;
        const float ti = re[b] * wi + im[b] * wr;
        re[b] = re[a] - tr;
        im[b] = im[a] - ti;
        re[a] += tr;
        im[a] += ti;
      }
    }
  }
}

void tft_spectrum_update(tft_spectrum_t *s, const int16_t *samples) {
  float db[BANDS];
  float loudest = -200.0f;
  if (samples) {
    // Scaled so that a full-scale sine reads 0 dB in its band.
    const float scale = 1.0f / (32768.0f * N / 4.0f);
    for (int i = 0; i < N; i++) {
      s->re[i] = samples[i] * s->window[i] * scale;
      s->im[i] = 0.0f;
    }
    fft(s);
    for (int b = 0; b < BANDS; b++) {
      // Summing (not averaging) lifts the wider high bands, which offsets the
      // way music's energy falls with frequency.
      float power = 1e-12f;
      for (int k = k_edge[b]; k < k_edge[b + 1]; k++) {
        power += s->re[k] * s->re[k] + s->im[k] * s->im[k];
      }
      db[b] = 10.0f * log10f(power);
      loudest = fmaxf(loudest, db[b]);
    }
    s->reference_db =
        fmaxf(FLOOR_DB, fmaxf(loudest, s->reference_db - RELEASE_DB));
  }

  float sum = 0.0f;
  for (int b = 0; b < BANDS; b++) {
    float target = 0.0f;
    if (samples && db[b] > GATE_DB) {
      target = (db[b] - (s->reference_db - RANGE_DB)) / RANGE_DB;
      target = fminf(fmaxf(target, 0.0f), 1.0f);
    }
    const float rate = target > s->level[b] ? ATTACK : DECAY;
    s->level[b] += (target - s->level[b]) * rate;
    if (s->level[b] < 0.01f && target == 0.0f) {
      s->level[b] = 0.0f;
    }
    sum += s->level[b];
  }
  s->overall = sum / BANDS;
}
