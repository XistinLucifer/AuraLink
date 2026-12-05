// SPDX-FileCopyrightText: 2026 airplay-esp32 contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "esp_err.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define HOMEKIT_MAX_STATIONS     32
#define HOMEKIT_STATION_NAME_MAX 64

/**
 * What the accessory controls. The firmware supplies these so that this
 * component depends on nothing in main/, whose AirPlay "hap.h" would
 * otherwise collide with the SDK's.
 *
 * Apart from network_ready(), the functions are only called from the HomeKit
 * control task, never from a HAP request handler, so they may block.
 */
typedef struct {
  bool (*network_ready)(void);

  size_t (*station_count)(void);
  esp_err_t (*station_name)(size_t index, char *name, size_t size);
  esp_err_t (*play)(size_t index);
  void (*stop)(void);
  bool (*is_active)(void);
  size_t (*current_station)(void);

  int (*get_volume)(void); // 0..100, mute ignored
  void (*set_volume)(int percent);
  void (*persist_volume)(void);
  bool (*is_muted)(void);
  void (*set_muted)(bool muted);

  uint8_t (*get_brightness)(void); // 0..255
  esp_err_t (*set_brightness)(uint8_t brightness);
} homekit_ops_t;

typedef struct {
  const char *name;     // user-facing device name
  const char *hostname; // mDNS hostname, shared with the other services
  const homekit_ops_t *ops;
} homekit_config_t;

/**
 * Initialise mDNS and start the task that brings the accessory server up once
 * the network is ready. Call after the Wi-Fi stack is initialised and before
 * anything else uses mDNS from another task.
 */
esp_err_t homekit_start(const homekit_config_t *config);
