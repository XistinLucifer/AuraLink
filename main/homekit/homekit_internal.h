// SPDX-FileCopyrightText: 2026 airplay-esp32 contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "hap.h"
#include "homekit.h"
#include "homekit_util.h"

typedef enum {
  HK_CMD_PLAY, // value: station index
  HK_CMD_STOP,
  HK_CMD_TOGGLE, // value: station index to play if stopped
  HK_CMD_BRIGHTNESS, // value: 0..100
  HK_CMD_LED_ON,     // value: bool
} hk_cmd_type_t;

typedef struct {
  uint32_t hash; // of the names and count
  size_t count;
  char names[HOMEKIT_MAX_STATIONS][HOMEKIT_STATION_NAME_MAX];
} hk_stations_t;

typedef struct {
  bool active;
  uint32_t identifier; // selected InputSource, 1-based
  int brightness; // percent
  bool led_on;
  bool soil_valid;
  int soil_percent;
  bool soil_dry; // needs water
} hk_state_t;

// homekit_state.c
// Queue work from a HAP write handler. Never blocks.
bool hk_post(hk_cmd_type_t type, int value);
// What the handlers need to validate a write, as last read from the firmware.
size_t hk_cached_station_count(void);
uint32_t hk_selected_identifier(void);
void hk_select_identifier(uint32_t identifier);
// Takes a copy of the ops and creates the command queue.
esp_err_t hk_state_init(const homekit_ops_t *ops);
void hk_state_read(hk_state_t *state, hk_stations_t *stations);
// Process commands and publish state. Does not return.
void hk_state_run(void);

// homekit_radio.c
esp_err_t hk_radio_add(hap_acc_t *accessory, const char *name,
                       const hk_state_t *state, const hk_stations_t *stations);
void hk_radio_update(const hk_state_t *state);
void hk_radio_update_stations(const hk_stations_t *stations);

// homekit_led.c
esp_err_t hk_led_add(hap_acc_t *accessory, const hk_state_t *state);
void hk_led_update(const hk_state_t *state);

// homekit_soil.c
esp_err_t hk_soil_add(hap_acc_t *accessory, const hk_state_t *state);
void hk_soil_update(const hk_state_t *state);
