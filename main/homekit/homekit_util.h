// SPDX-FileCopyrightText: 2026 airplay-esp32 contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// Pure helpers, kept free of ESP-IDF so tests/homekit can run them on a host.

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define HK_VOLUME_STEP 5

static inline int hk_clamp_percent(int value) {
  return value < 0 ? 0 : value > 100 ? 100 : value;
}

// HomeKit 0..100 to AuraLink 0..255 and back, rounding to nearest.
static inline uint8_t hk_brightness_to_raw(int percent) {
  return (uint8_t)((hk_clamp_percent(percent) * 255 + 50) / 100);
}

static inline int hk_brightness_to_percent(uint8_t raw) {
  return (raw * 100 + 127) / 255;
}

// InputSource identifiers are 1-based station indexes.
static inline bool hk_identifier_valid(uint32_t identifier, size_t count) {
  return identifier >= 1 && identifier <= count;
}

// Eight digits as XXX-XX-XXX. Rejects the codes HAP forbids.
static inline bool hk_format_setup_code(uint32_t number, char out[11]) {
  if (number > 99999999U || number == 12345678U || number == 87654321U ||
      number % 11111111U == 0) {
    return false;
  }
  snprintf(out, 11, "%03u-%02u-%03u", (unsigned)(number / 100000),
           (unsigned)(number / 1000 % 100), (unsigned)(number % 1000));
  return true;
}

// HAP firmware revisions are numeric "x[.y[.z]]"; drop any build suffix.
static inline void hk_numeric_version(const char *version, char *out,
                                      size_t size) {
  size_t used = 0;
  int dots = 0;
  while (version && *version && used + 1 < size) {
    const char c = *version++;
    if (c >= '0' && c <= '9') {
      out[used++] = c;
    } else if (c == '.' && used > 0 && out[used - 1] != '.' && dots < 2) {
      out[used++] = c;
      dots++;
    } else {
      break;
    }
  }
  while (used > 0 && out[used - 1] == '.') {
    used--;
  }
  out[used] = '\0';
  if (used == 0) {
    snprintf(out, size, "1.0.0");
  }
}

// FNV-1a, used to notice station list and firmware changes.
static inline uint32_t hk_hash(uint32_t hash, const char *text) {
  do {
    hash = (hash ^ (uint8_t)*text) * 16777619U;
  } while (*text++);
  return hash;
}

#define HK_HASH_SEED 2166136261U
