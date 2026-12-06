// SPDX-FileCopyrightText: 2026 airplay-esp32 contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "esp_err.h"
#include <stdbool.h>
#include <stddef.h>

#define RADIO_STATION_NAME_MAX 64
#define RADIO_STATION_URL_MAX  256
#define RADIO_STATION_MAX      32

typedef struct {
  char name[RADIO_STATION_NAME_MAX];
  char url[RADIO_STATION_URL_MAX];
} radio_station_t;

typedef esp_err_t (*radio_output_transition_fn)(bool active);

esp_err_t radio_init(radio_output_transition_fn output_transition);
size_t radio_station_count(void);
esp_err_t radio_get_station(size_t index, radio_station_t *station);
esp_err_t radio_set_stations(const radio_station_t *stations, size_t count);
esp_err_t radio_play(size_t index);
void radio_stop(void);
bool radio_is_active(void);

/** True while radio is active but still connecting or (re)filling its buffer. */
bool radio_is_buffering(void);
size_t radio_current_station(void);
void radio_get_title(char *title, size_t title_size);
