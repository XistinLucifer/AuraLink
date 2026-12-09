// SPDX-FileCopyrightText: 2026 airplay-esp32 contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// Soil moisture. HomeKit has no soil service, so the percentage is a Humidity
// Sensor and "needs water" is an Occupancy Sensor, which can notify.

#include "homekit_internal.h"

#define SERV_HUMIDITY      "82"
#define SERV_OCCUPANCY     "86"
#define CHAR_NAME          "23"
#define CHAR_HUMIDITY      "10"
#define CHAR_OCCUPANCY     "71"
#define CHAR_STATUS_ACTIVE "75"

static hap_char_t *s_moisture;
static hap_char_t *s_moisture_active;
static hap_char_t *s_dry;
static hap_char_t *s_dry_active;

static esp_err_t add_sensor(hap_acc_t *accessory, const char *type,
                            const char *name, hap_char_t *value,
                            hap_char_t *active) {
  hap_serv_t *serv = hap_serv_create((char *)type);
  if (!serv || !value || !active) {
    return ESP_ERR_NO_MEM;
  }
  int err = hap_serv_add_char(
      serv,
      hap_char_string_create(CHAR_NAME, HAP_CHAR_PERM_PR, (char *)name));
  err |= hap_serv_add_char(serv, value);
  err |= hap_serv_add_char(serv, active);
  if (err) {
    return ESP_ERR_NO_MEM;
  }
  return hap_acc_add_serv(accessory, serv) == 0 ? ESP_OK : ESP_FAIL;
}

esp_err_t hk_soil_add(hap_acc_t *accessory, const hk_state_t *state) {
  const uint16_t perms = HAP_CHAR_PERM_PR | HAP_CHAR_PERM_EV;
  s_moisture =
      hap_char_float_create(CHAR_HUMIDITY, perms, (float)state->soil_percent);
  s_moisture_active =
      hap_char_bool_create(CHAR_STATUS_ACTIVE, perms, state->soil_valid);
  s_dry = hap_char_uint8_create(CHAR_OCCUPANCY, perms, state->soil_dry);
  s_dry_active =
      hap_char_bool_create(CHAR_STATUS_ACTIVE, perms, state->soil_valid);
  if (!s_moisture || !s_dry) {
    return ESP_ERR_NO_MEM;
  }
  hap_char_float_set_constraints(s_moisture, 0, 100, 1);
  hap_char_add_unit(s_moisture, HAP_CHAR_UNIT_PERCENTAGE);

  esp_err_t err = add_sensor(accessory, SERV_HUMIDITY, "Soil Moisture",
                             s_moisture, s_moisture_active);
  if (err == ESP_OK) {
    err = add_sensor(accessory, SERV_OCCUPANCY, "Plant Needs Water", s_dry,
                     s_dry_active);
  }
  return err;
}

void hk_soil_update(const hk_state_t *state) {
  if (!s_moisture) {
    return;
  }
  hap_val_t moisture = {.f = (float)state->soil_percent};
  hap_char_update_val(s_moisture, &moisture);
  hap_val_t dry = {.u = state->soil_dry};
  hap_char_update_val(s_dry, &dry);
  hap_val_t active = {.b = state->soil_valid};
  hap_char_update_val(s_moisture_active, &active);
  hap_char_update_val(s_dry_active, &active);
}
