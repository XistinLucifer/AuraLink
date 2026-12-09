// SPDX-FileCopyrightText: 2026 airplay-esp32 contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "esp_err.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define HOMEKIT_MAX_STATIONS     32
#define HOMEKIT_STATION_NAME_MAX 64

typedef enum {
  HOMEKIT_PAIRING_STARTED, // a controller is pairing; setup_code is valid
  HOMEKIT_PAIRING_ENDED,   // aborted, or the pairing window closed
  HOMEKIT_PAIRED,          // a controller paired successfully
} homekit_pairing_event_t;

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

  uint8_t (*get_brightness)(void); // 0..255
  esp_err_t (*set_brightness)(uint8_t brightness);
  bool (*get_led_enabled)(void);
  esp_err_t (*set_led_enabled)(bool enabled);

  // Optional (may be NULL, which leaves the soil sensors out). Returns false
  // while there is no usable reading. Must not block for long.
  bool (*get_soil)(int *percent, bool *needs_water);

  // Optional (may be NULL). Reports first-time pairing so the firmware can show
  // the setup code, "XXX-XX-XXX", only while a controller is pairing. Called
  // from the HAP event thread and the HAP identify handler: must not block.
  // The code is only supplied while the accessory has no paired controller.
  void (*pairing)(homekit_pairing_event_t event, const char *setup_code);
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
