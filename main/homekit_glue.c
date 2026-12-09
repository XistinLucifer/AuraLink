// SPDX-FileCopyrightText: 2026 airplay-esp32 contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "homekit_glue.h"

#include "sdkconfig.h"

#if CONFIG_AURALINK_HOMEKIT

#include "display.h"
#include "esp_log.h"
#include "homekit.h"
#include "led.h"
#include "radio.h"
#include "settings.h"
#if CONFIG_SOIL_SENSOR
#include "soil.h"
#endif
#include "wifi.h"

#include <stdio.h>

_Static_assert(HOMEKIT_MAX_STATIONS == RADIO_STATION_MAX,
               "HomeKit needs an input per station");

static const char *TAG = "homekit_glue";

static esp_err_t station_name(size_t index, char *name, size_t size) {
  radio_station_t station;
  const esp_err_t err = radio_get_station(index, &station);
  if (err == ESP_OK) {
    snprintf(name, size, "%s", station.name);
  }
  return err;
}

static void on_pairing(homekit_pairing_event_t event, const char *setup_code) {
  switch (event) {
  case HOMEKIT_PAIRING_STARTED:
    display_notify_homekit(DISPLAY_HOMEKIT_PAIRING_STARTED, setup_code);
    break;
  case HOMEKIT_PAIRING_ENDED:
    display_notify_homekit(DISPLAY_HOMEKIT_PAIRING_ENDED, NULL);
    break;
  case HOMEKIT_PAIRED:
    display_notify_homekit(DISPLAY_HOMEKIT_PAIRED, NULL);
    break;
  }
}

#if CONFIG_SOIL_SENSOR
static bool get_soil(int *percent, bool *needs_water) {
  soil_status_t soil;
  soil_get_status(&soil);
  *percent = soil.percent;
  *needs_water = soil.needs_water;
  return soil.valid;
}
#endif

static const homekit_ops_t OPS = {
    .network_ready = wifi_is_connected,
    .station_count = radio_station_count,
    .station_name = station_name,
    .play = radio_play,
    .stop = radio_stop,
    .is_active = radio_is_active,
    .current_station = radio_current_station,
    .get_brightness = led_get_brightness,
    .set_brightness = led_set_brightness,
    .get_led_enabled = led_get_enabled,
    .set_led_enabled = led_set_enabled,
    .pairing = on_pairing,
#if CONFIG_SOIL_SENSOR
    .get_soil = get_soil,
#endif
};

void homekit_glue_start(void) {
  char name[65];
  char hostname[64];
  settings_get_device_name(name, sizeof(name));
  settings_device_name_to_hostname(name, hostname, sizeof(hostname));
  const homekit_config_t config = {
      .name = name,
      .hostname = hostname,
      .ops = &OPS,
  };
  // HomeKit is optional: a failure must not stop AirPlay or the radio.
  const esp_err_t err = homekit_start(&config);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "HomeKit init failed: %s", esp_err_to_name(err));
  }
}

#else

void homekit_glue_start(void) {
}

#endif
