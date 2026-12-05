// SPDX-FileCopyrightText: 2026 airplay-esp32 contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// Status LED brightness and master power control.

#include "homekit_internal.h"

#include "sdkconfig.h"

#if CONFIG_AURALINK_HOMEKIT_LED

#define SERV_LIGHTBULB  "43"
#define CHAR_NAME       "23"
#define CHAR_BRIGHTNESS "8"
#define CHAR_ON         "25"

static hap_char_t *s_brightness;
static hap_char_t *s_on;

static int led_write(hap_write_data_t write_data[], int count, void *serv_priv,
                     void *write_priv) {
  (void)serv_priv;
  (void)write_priv;
  int result = HAP_SUCCESS;
  for (int i = 0; i < count; i++) {
    hap_write_data_t *write = &write_data[i];
    bool queued;
    if (strcmp(hap_char_get_type_uuid(write->hc), CHAR_ON) == 0) {
      queued = hk_post(HK_CMD_LED_ON, write->val.b ? 1 : 0);
    } else {
      queued = hk_post(HK_CMD_BRIGHTNESS, hk_clamp_percent(write->val.i));
    }
    if (!queued) {
      *write->status = HAP_STATUS_RES_BUSY;
      result = HAP_FAIL;
      continue;
    }
    hap_char_update_val(write->hc, &write->val);
    *write->status = HAP_STATUS_SUCCESS;
  }
  return result;
}

esp_err_t hk_led_add(hap_acc_t *accessory, const hk_state_t *state) {
  hap_serv_t *serv = hap_serv_create(SERV_LIGHTBULB);
  if (!serv) {
    return ESP_ERR_NO_MEM;
  }
  s_on = hap_char_bool_create(CHAR_ON, HAP_CHAR_PERM_PR | HAP_CHAR_PERM_PW | HAP_CHAR_PERM_EV, state->led_on);
  s_brightness = hap_char_int_create(
      CHAR_BRIGHTNESS, HAP_CHAR_PERM_PR | HAP_CHAR_PERM_PW | HAP_CHAR_PERM_EV,
      state->brightness);
  if (!s_on || !s_brightness) {
    return ESP_ERR_NO_MEM;
  }
  hap_char_int_set_constraints(s_brightness, 0, 100, 1);
  hap_char_add_unit(s_brightness, HAP_CHAR_UNIT_PERCENTAGE);

  int err = hap_serv_add_char(
      serv, hap_char_string_create(CHAR_NAME, HAP_CHAR_PERM_PR, "Status LED"));
  err |= hap_serv_add_char(serv, s_on);
  err |= hap_serv_add_char(serv, s_brightness);
  if (err) {
    return ESP_ERR_NO_MEM;
  }
  hap_serv_set_write_cb(serv, led_write);
  return hap_acc_add_serv(accessory, serv) == 0 ? ESP_OK : ESP_FAIL;
}

void hk_led_update(const hk_state_t *state) {
  hap_val_t val = {.i = state->brightness};
  hap_char_update_val(s_brightness, &val);
  hap_val_t on = {.b = state->led_on};
  hap_char_update_val(s_on, &on);
}

#else

esp_err_t hk_led_add(hap_acc_t *accessory, const hk_state_t *state) {
  (void)accessory;
  (void)state;
  return ESP_OK;
}

void hk_led_update(const hk_state_t *state) {
  (void)state;
}

#endif
