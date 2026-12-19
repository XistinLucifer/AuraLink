// SPDX-FileCopyrightText: 2026 airplay-esp32 contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// Soil moisture probe on an ADC1 pin (ADC2 is unusable with Wi-Fi on). The
// probe is powered from a GPIO only while it is read: a resistive probe left
// powered in wet soil corrodes within weeks.

#include "soil.h"

#include "sdkconfig.h"
#include "soil_util.h"

#include "driver/gpio.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs.h"

#define NVS_NAMESPACE "soil"
#define SETTLE_MS     500
#define SAMPLES       16

static const char *TAG = "soil";

static adc_oneshot_unit_handle_t s_adc;
static adc_channel_t s_channel;
static SemaphoreHandle_t s_lock; // guards s_status and the probe
static soil_status_t s_status = {
    .raw = -1,
    .alert_percent = CONFIG_SOIL_ALERT_PERCENT,
    .dry_raw = SOIL_DEFAULT_DRY_RAW,
    .wet_raw = SOIL_DEFAULT_WET_RAW,
};

// Copy of s_status for readers. s_lock is held for the half second a reading
// takes, so soil_get_status() must not wait on it.
static portMUX_TYPE s_snapshot_mux = portMUX_INITIALIZER_UNLOCKED;
static soil_status_t s_snapshot = {
    .raw = -1,
    .alert_percent = CONFIG_SOIL_ALERT_PERCENT,
    .dry_raw = SOIL_DEFAULT_DRY_RAW,
    .wet_raw = SOIL_DEFAULT_WET_RAW,
};

static void publish(void) {
  taskENTER_CRITICAL(&s_snapshot_mux);
  s_snapshot = s_status;
  taskEXIT_CRITICAL(&s_snapshot_mux);
}

// Recompute everything derived from the reading and the calibration.
static void evaluate(void) {
  const bool was_needed = s_status.needs_water;
  s_status.calibrated =
      soil_calibration_valid(s_status.dry_raw, s_status.wet_raw);
  s_status.valid =
      s_status.calibrated && s_status.raw >= 0 &&
      soil_reading_plausible(s_status.raw, s_status.dry_raw, s_status.wet_raw);
  if (!s_status.valid) {
    s_status.percent = 0;
    s_status.needs_water = false;
    publish();
    return;
  }
  s_status.percent =
      soil_percent(s_status.raw, s_status.dry_raw, s_status.wet_raw);
  s_status.needs_water = soil_needs_water(was_needed, s_status.percent,
                                          s_status.alert_percent);
  publish();
}

static esp_err_t measure_locked(void) {
  gpio_set_level(CONFIG_SOIL_POWER_GPIO, 1);
  vTaskDelay(pdMS_TO_TICKS(SETTLE_MS));
  int sum = 0;
  esp_err_t err = ESP_OK;
  for (int i = 0; i < SAMPLES && err == ESP_OK; i++) {
    int raw = 0;
    err = adc_oneshot_read(s_adc, s_channel, &raw);
    sum += raw;
    vTaskDelay(1);
  }
  gpio_set_level(CONFIG_SOIL_POWER_GPIO, 0);

  s_status.raw = err == ESP_OK ? sum / SAMPLES : -1;
  evaluate();
  if (err == ESP_OK) {
    ESP_LOGI(TAG, "raw %d, %s %d%%%s", s_status.raw,
             s_status.valid ? "moisture" : "not calibrated or out of range",
             s_status.percent, s_status.needs_water ? ", needs water" : "");
  } else {
    ESP_LOGW(TAG, "Read failed: %s", esp_err_to_name(err));
  }
  return err;
}

static esp_err_t save(const char *key, int value) {
  nvs_handle_t nvs;
  esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &nvs);
  if (err != ESP_OK) {
    return err;
  }
  err = nvs_set_i32(nvs, key, value);
  if (err == ESP_OK) {
    err = nvs_commit(nvs);
  }
  nvs_close(nvs);
  return err;
}

static void load(void) {
  nvs_handle_t nvs;
  if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &nvs) != ESP_OK) {
    return; // nothing saved yet
  }
  int32_t value;
  if (nvs_get_i32(nvs, "dry", &value) == ESP_OK) {
    s_status.dry_raw = value;
  }
  if (nvs_get_i32(nvs, "wet", &value) == ESP_OK) {
    s_status.wet_raw = value;
  }
  if (nvs_get_i32(nvs, "alert", &value) == ESP_OK) {
    s_status.alert_percent = value;
  }
  nvs_close(nvs);
}

esp_err_t soil_read_now(void) {
  if (!s_lock) {
    return ESP_ERR_INVALID_STATE;
  }
  xSemaphoreTake(s_lock, portMAX_DELAY);
  const esp_err_t err = measure_locked();
  xSemaphoreGive(s_lock);
  return err;
}

esp_err_t soil_calibrate(soil_point_t point) {
  if (!s_lock) {
    return ESP_ERR_INVALID_STATE;
  }
  xSemaphoreTake(s_lock, portMAX_DELAY);
  esp_err_t err = measure_locked();
  if (err == ESP_OK) {
    const bool dry = point == SOIL_POINT_DRY;
    err = save(dry ? "dry" : "wet", s_status.raw);
    if (err == ESP_OK) {
      *(dry ? &s_status.dry_raw : &s_status.wet_raw) = s_status.raw;
      evaluate();
    }
  }
  xSemaphoreGive(s_lock);
  return err;
}

esp_err_t soil_set_alert_percent(int percent) {
  if (!s_lock) {
    return ESP_ERR_INVALID_STATE;
  }
  if (percent < SOIL_ALERT_MIN || percent > SOIL_ALERT_MAX) {
    return ESP_ERR_INVALID_ARG;
  }
  xSemaphoreTake(s_lock, portMAX_DELAY);
  const esp_err_t err = save("alert", percent);
  if (err == ESP_OK) {
    s_status.alert_percent = percent;
    s_status.needs_water = false; // judge afresh against the new level
    evaluate();
  }
  xSemaphoreGive(s_lock);
  return err;
}

void soil_get_status(soil_status_t *status) {
  taskENTER_CRITICAL(&s_snapshot_mux);
  *status = s_snapshot;
  taskEXIT_CRITICAL(&s_snapshot_mux);
}

static void soil_task(void *arg) {
  (void)arg;
  for (;;) {
    soil_read_now();
    vTaskDelay(pdMS_TO_TICKS(CONFIG_SOIL_READ_INTERVAL_S * 1000));
  }
}

esp_err_t soil_init(void) {
  adc_unit_t unit;
  esp_err_t err =
      adc_oneshot_io_to_channel(CONFIG_SOIL_ADC_GPIO, &unit, &s_channel);
  if (err != ESP_OK || unit != ADC_UNIT_1) {
    ESP_LOGE(TAG, "GPIO %d is not an ADC1 pin", CONFIG_SOIL_ADC_GPIO);
    return ESP_ERR_INVALID_ARG;
  }
  const gpio_config_t power = {
      .pin_bit_mask = 1ULL << CONFIG_SOIL_POWER_GPIO,
      .mode = GPIO_MODE_OUTPUT,
  };
  err = gpio_config(&power);
  if (err != ESP_OK) {
    return err;
  }
  gpio_set_level(CONFIG_SOIL_POWER_GPIO, 0);

  const adc_oneshot_unit_init_cfg_t unit_config = {.unit_id = ADC_UNIT_1};
  err = adc_oneshot_new_unit(&unit_config, &s_adc);
  if (err != ESP_OK) {
    return err;
  }
  const adc_oneshot_chan_cfg_t channel_config = {
      .atten = ADC_ATTEN_DB_12, // up to about 3.1 V
      .bitwidth = ADC_BITWIDTH_DEFAULT,
  };
  err = adc_oneshot_config_channel(s_adc, s_channel, &channel_config);
  if (err != ESP_OK) {
    return err;
  }
  load();
  evaluate(); // publish the stored calibration before the first reading
  s_lock = xSemaphoreCreateMutex();
  if (!s_lock) {
    return ESP_ERR_NO_MEM;
  }
  return xTaskCreate(soil_task, "soil", 3072, NULL, 2, NULL) == pdPASS
             ? ESP_OK
             : ESP_ERR_NO_MEM;
}
