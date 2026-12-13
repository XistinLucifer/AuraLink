// SPDX-FileCopyrightText: 2026 AuraLink contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "audio_tap.h"

#include "esp_timer.h"

#define RING_SIZE 1024 // power of two, twice the largest read
#define MAX_READ  512
#define STALE_MS  150

static int16_t s_ring[RING_SIZE];
static uint32_t s_written; // samples ever written
static uint32_t s_fed_ms;

static uint32_t now_ms(void) {
  return (uint32_t)(esp_timer_get_time() / 1000);
}

void audio_tap_feed(const int16_t *stereo, size_t frames) {
  uint32_t pos = __atomic_load_n(&s_written, __ATOMIC_RELAXED);
  for (size_t i = 0; i < frames; i++, pos++) {
    s_ring[pos % RING_SIZE] =
        (int16_t)(((int32_t)stereo[2 * i] + stereo[2 * i + 1]) / 2);
  }
  __atomic_store_n(&s_fed_ms, now_ms(), __ATOMIC_RELAXED);
  __atomic_store_n(&s_written, pos, __ATOMIC_RELEASE);
}

bool audio_tap_latest(int16_t *mono, size_t count) {
  const uint32_t end = __atomic_load_n(&s_written, __ATOMIC_ACQUIRE);
  if (count > MAX_READ || end < count ||
      now_ms() - __atomic_load_n(&s_fed_ms, __ATOMIC_RELAXED) > STALE_MS) {
    return false;
  }
  for (size_t i = 0; i < count; i++) {
    mono[i] = s_ring[(end - count + i) % RING_SIZE];
  }
  return true;
}
