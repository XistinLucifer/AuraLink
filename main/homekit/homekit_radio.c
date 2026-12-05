// SPDX-FileCopyrightText: 2026 airplay-esp32 contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// Internet radio as a HomeKit Television: one InputSource per station slot and
// a linked TelevisionSpeaker for volume.
//
// All HOMEKIT_MAX_STATIONS inputs exist from the start. Unused ones are marked
// not configured and hidden, so editing the station list only changes values
// and never rebuilds the database under a connected controller.

#include "homekit_internal.h"

#include <stdio.h>
#include <string.h>

// HAP type UUIDs, short form. The SDK keeps the pointers.
#define SERV_TELEVISION         "D8"
#define SERV_INPUT_SOURCE       "D9"
#define SERV_TELEVISION_SPEAKER "113"
#define CHAR_NAME               "23"
#define CHAR_ACTIVE             "B0"
#define CHAR_ACTIVE_IDENTIFIER  "E7"
#define CHAR_CONFIGURED_NAME    "E3"
#define CHAR_SLEEP_DISCOVERY    "E8"
#define CHAR_REMOTE_KEY         "E1"
#define CHAR_INPUT_SOURCE_TYPE  "DB"
#define CHAR_IS_CONFIGURED      "D6"
#define CHAR_VISIBILITY         "135"
#define CHAR_IDENTIFIER         "E6"
#define CHAR_MUTE               "11A"
#define CHAR_VOLUME             "119"
#define CHAR_VOLUME_CONTROL     "E9"
#define CHAR_VOLUME_SELECTOR    "EA"

#define REMOTE_KEY_PLAY_PAUSE   11
#define INPUT_SOURCE_TUNER      2
#define VOLUME_CONTROL_ABSOLUTE 3

#define PR (HAP_CHAR_PERM_PR)
#define EV (HAP_CHAR_PERM_PR | HAP_CHAR_PERM_EV)
#define RW (HAP_CHAR_PERM_PR | HAP_CHAR_PERM_PW | HAP_CHAR_PERM_EV)
#define PW (HAP_CHAR_PERM_PW)

typedef struct {
  hap_char_t *name;
  hap_char_t *configured_name;
  hap_char_t *is_configured;
  hap_char_t *visibility;
} input_t;

static hap_char_t *s_active;
static hap_char_t *s_identifier;
static hap_char_t *s_speaker_active;
static hap_char_t *s_mute;
static hap_char_t *s_volume;
static input_t s_inputs[HOMEKIT_MAX_STATIONS];

static bool is_type(hap_char_t *hc, const char *uuid) {
  return strcmp(hap_char_get_type_uuid(hc), uuid) == 0;
}

static void set_uint(hap_char_t *hc, uint32_t value) {
  hap_val_t val = {.u = value};
  hap_char_update_val(hc, &val);
}

static void set_bool(hap_char_t *hc, bool value) {
  hap_val_t val = {0};
  val.b = value;
  hap_char_update_val(hc, &val);
}

static void set_string(hap_char_t *hc, const char *value) {
  hap_val_t val = {.s = (char *)value};
  // Fails, leaving the old string, if the value is not valid UTF-8.
  hap_char_update_val(hc, &val);
}

// Accept a write: record the value (the writer is not notified back) or report
// that the command queue is full.
static int finish_write(hap_write_data_t *write, bool queued) {
  if (!queued) {
    *write->status = HAP_STATUS_RES_BUSY;
    return HAP_FAIL;
  }
  hap_char_update_val(write->hc, &write->val);
  *write->status = HAP_STATUS_SUCCESS;
  return HAP_SUCCESS;
}

static int reject_write(hap_write_data_t *write) {
  *write->status = HAP_STATUS_VAL_INVALID;
  return HAP_FAIL;
}

static int television_write(hap_write_data_t write_data[], int count,
                            void *serv_priv, void *write_priv) {
  (void)serv_priv;
  (void)write_priv;
  const size_t stations = hk_cached_station_count();
  hap_write_data_t *active = NULL;
  hap_write_data_t *identifier = NULL;
  int result = HAP_SUCCESS;

  for (int i = 0; i < count; i++) {
    hap_write_data_t *write = &write_data[i];
    if (is_type(write->hc, CHAR_ACTIVE)) {
      active = write;
    } else if (is_type(write->hc, CHAR_ACTIVE_IDENTIFIER)) {
      identifier = write;
    } else if (is_type(write->hc, CHAR_REMOTE_KEY)) {
      bool queued = true;
      if (write->val.u == REMOTE_KEY_PLAY_PAUSE && stations > 0) {
        queued = hk_post(HK_CMD_TOGGLE, (int)hk_selected_identifier() - 1);
      }
      result |= finish_write(write, queued);
    } else {
      // ConfiguredName: the user's rename, kept until the next reboot or
      // station list change.
      result |= finish_write(write, true);
    }
  }

  // One request may carry both Active and ActiveIdentifier: act on it once.
  if (identifier && !hk_identifier_valid(identifier->val.u, stations)) {
    result |= reject_write(identifier);
    identifier = NULL;
  }
  const bool stop = active && active->val.u == 0;
  const bool start = active && active->val.u != 0;
  if (identifier) {
    hk_select_identifier(identifier->val.u);
  }

  bool queued = true;
  if (stop) {
    queued = hk_post(HK_CMD_STOP, 0);
  } else if (identifier || start) {
    if (stations == 0) {
      return reject_write(active);
    }
    queued = hk_post(HK_CMD_PLAY, (int)hk_selected_identifier() - 1);
  }
  if (identifier) {
    result |= finish_write(identifier, queued);
  }
  if (active) {
    result |= finish_write(active, queued);
  }
  return result == HAP_SUCCESS ? HAP_SUCCESS : HAP_FAIL;
}

static int speaker_write(hap_write_data_t write_data[], int count,
                         void *serv_priv, void *write_priv) {
  (void)serv_priv;
  (void)write_priv;
  int result = HAP_SUCCESS;
  for (int i = 0; i < count; i++) {
    hap_write_data_t *write = &write_data[i];
    bool queued = true;
    if (is_type(write->hc, CHAR_VOLUME)) {
      queued = hk_post(HK_CMD_VOLUME, hk_clamp_percent((int)write->val.u));
    } else if (is_type(write->hc, CHAR_VOLUME_SELECTOR)) {
      // 0 is up, 1 is down.
      queued = hk_post(HK_CMD_VOLUME_STEP,
                       write->val.u == 0 ? HK_VOLUME_STEP : -HK_VOLUME_STEP);
    } else if (is_type(write->hc, CHAR_MUTE)) {
      queued = hk_post(HK_CMD_MUTE, write->val.b);
    } else {
      // Active is not ours to change: it follows the radio.
      queued = hk_post(HK_CMD_SYNC, 0);
    }
    result |= finish_write(write, queued);
  }
  return result == HAP_SUCCESS ? HAP_SUCCESS : HAP_FAIL;
}

// Station names may be renamed by the user in the Home app.
static int input_write(hap_write_data_t write_data[], int count,
                       void *serv_priv, void *write_priv) {
  (void)serv_priv;
  (void)write_priv;
  for (int i = 0; i < count; i++) {
    finish_write(&write_data[i], true);
  }
  return HAP_SUCCESS;
}

static const char *station_label(const hk_stations_t *stations, size_t index,
                                 char *fallback, size_t size) {
  if (index < stations->count && stations->names[index][0] != '\0') {
    return stations->names[index];
  }
  snprintf(fallback, size, "Station %u", (unsigned)(index + 1));
  return fallback;
}

static hap_serv_t *input_create(size_t index, const hk_stations_t *stations) {
  char fallback[24];
  const char *label =
      station_label(stations, index, fallback, sizeof(fallback));
  const bool used = index < stations->count;
  input_t *input = &s_inputs[index];

  hap_serv_t *serv = hap_serv_create(SERV_INPUT_SOURCE);
  if (!serv) {
    return NULL;
  }
  input->name = hap_char_string_create(CHAR_NAME, PR, (char *)label);
  if (!input->name) { // not UTF-8
    snprintf(fallback, sizeof(fallback), "Station %u", (unsigned)(index + 1));
    label = fallback;
    input->name = hap_char_string_create(CHAR_NAME, PR, fallback);
  }
  input->configured_name =
      hap_char_string_create(CHAR_CONFIGURED_NAME, RW, (char *)label);
  input->is_configured = hap_char_uint8_create(CHAR_IS_CONFIGURED, EV, used);
  input->visibility = hap_char_uint8_create(CHAR_VISIBILITY, EV, !used);

  int err = hap_serv_add_char(serv, input->name);
  err |= hap_serv_add_char(serv, input->configured_name);
  err |= hap_serv_add_char(serv, hap_char_uint8_create(CHAR_INPUT_SOURCE_TYPE,
                                                       EV, INPUT_SOURCE_TUNER));
  err |= hap_serv_add_char(serv, input->is_configured);
  err |= hap_serv_add_char(serv, input->visibility);
  err |= hap_serv_add_char(
      serv, hap_char_uint32_create(CHAR_IDENTIFIER, PR, (uint32_t)index + 1));
  if (err) {
    return NULL;
  }
  hap_serv_set_write_cb(serv, input_write);
  return serv;
}

esp_err_t hk_radio_add(hap_acc_t *accessory, const char *name,
                       const hk_state_t *state, const hk_stations_t *stations) {
  hap_serv_t *tv = hap_serv_create(SERV_TELEVISION);
  hap_serv_t *speaker = hap_serv_create(SERV_TELEVISION_SPEAKER);
  if (!tv || !speaker) {
    return ESP_ERR_NO_MEM;
  }

  s_active = hap_char_uint8_create(CHAR_ACTIVE, RW, state->active);
  s_identifier =
      hap_char_uint32_create(CHAR_ACTIVE_IDENTIFIER, RW, state->identifier);
  hap_char_int_set_constraints(s_identifier, 1, HOMEKIT_MAX_STATIONS, 1);

  int err =
      hap_serv_add_char(tv, hap_char_string_create(CHAR_NAME, PR, "Radio"));
  err |= hap_serv_add_char(
      tv, hap_char_string_create(CHAR_CONFIGURED_NAME, RW, (char *)name));
  err |= hap_serv_add_char(tv, s_active);
  err |= hap_serv_add_char(tv, s_identifier);
  // 1: always discoverable.
  err |=
      hap_serv_add_char(tv, hap_char_uint8_create(CHAR_SLEEP_DISCOVERY, EV, 1));
  err |= hap_serv_add_char(tv, hap_char_uint8_create(CHAR_REMOTE_KEY, PW, 0));

  s_speaker_active = hap_char_uint8_create(CHAR_ACTIVE, RW, state->active);
  s_mute = hap_char_bool_create(CHAR_MUTE, RW, state->muted);
  s_volume = hap_char_uint8_create(CHAR_VOLUME, RW, (uint8_t)state->volume);
  hap_char_int_set_constraints(s_volume, 0, 100, 1);
  hap_char_add_unit(s_volume, HAP_CHAR_UNIT_PERCENTAGE);

  err |= hap_serv_add_char(
      speaker, hap_char_string_create(CHAR_NAME, PR, "Radio Volume"));
  err |= hap_serv_add_char(speaker, s_mute);
  err |= hap_serv_add_char(speaker, s_speaker_active);
  err |= hap_serv_add_char(
      speaker,
      hap_char_uint8_create(CHAR_VOLUME_CONTROL, EV, VOLUME_CONTROL_ABSOLUTE));
  err |= hap_serv_add_char(speaker,
                           hap_char_uint8_create(CHAR_VOLUME_SELECTOR, PW, 0));
  err |= hap_serv_add_char(speaker, s_volume);
  if (err) {
    return ESP_ERR_NO_MEM;
  }

  hap_serv_set_write_cb(tv, television_write);
  hap_serv_set_write_cb(speaker, speaker_write);
  hap_serv_mark_primary(tv);
  if (hap_acc_add_serv(accessory, tv) != 0 ||
      hap_acc_add_serv(accessory, speaker) != 0 ||
      hap_serv_link_serv(tv, speaker) != 0) {
    return ESP_FAIL;
  }

  for (size_t i = 0; i < HOMEKIT_MAX_STATIONS; i++) {
    hap_serv_t *input = input_create(i, stations);
    if (!input || hap_acc_add_serv(accessory, input) != 0 ||
        hap_serv_link_serv(tv, input) != 0) {
      return ESP_ERR_NO_MEM;
    }
  }
  return ESP_OK;
}

void hk_radio_update(const hk_state_t *state) {
  set_uint(s_active, state->active);
  set_uint(s_identifier, state->identifier);
  set_uint(s_speaker_active, state->active);
  set_uint(s_volume, (uint32_t)state->volume);
  set_bool(s_mute, state->muted);
}

void hk_radio_update_stations(const hk_stations_t *stations) {
  for (size_t i = 0; i < HOMEKIT_MAX_STATIONS; i++) {
    char fallback[24];
    const char *label = station_label(stations, i, fallback, sizeof(fallback));
    set_string(s_inputs[i].name, label);
    set_string(s_inputs[i].configured_name, label);
    set_uint(s_inputs[i].is_configured, i < stations->count);
    set_uint(s_inputs[i].visibility, i >= stations->count);
  }
}
