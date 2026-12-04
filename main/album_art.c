// SPDX-FileCopyrightText: 2026 airplay-esp32 contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "album_art.h"

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include <string.h>

static const char *TAG = "album_art";

static uint8_t *s_data;
static size_t s_len;
static const char *s_mime_type;
static uint32_t s_version;
static SemaphoreHandle_t s_lock;
static StaticSemaphore_t s_lock_storage;
static portMUX_TYPE s_lock_mux = portMUX_INITIALIZER_UNLOCKED;

static SemaphoreHandle_t album_art_lock(void) {
  portENTER_CRITICAL(&s_lock_mux);
  if (s_lock == NULL) {
    s_lock = xSemaphoreCreateMutexStatic(&s_lock_storage);
  }
  portEXIT_CRITICAL(&s_lock_mux);
  return s_lock;
}

esp_err_t album_art_store(const uint8_t *data, size_t len,
                          const char *mime_type) {
  if (data == NULL || len == 0 || mime_type == NULL) {
    return ESP_ERR_INVALID_ARG;
  }
  if (len > ALBUM_ART_MAX_SIZE) {
    return ESP_ERR_INVALID_SIZE;
  }
  if (strcmp(mime_type, "image/jpeg") != 0 &&
      strcmp(mime_type, "image/png") != 0) {
    return ESP_ERR_NOT_SUPPORTED;
  }

  uint8_t *copy =
      heap_caps_malloc(len, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (copy == NULL) {
    ESP_LOGE(TAG, "Failed to allocate %u bytes for artwork",
             (unsigned)len);
    return ESP_ERR_NO_MEM;
  }
  memcpy(copy, data, len);

  SemaphoreHandle_t lock = album_art_lock();
  if (lock == NULL) {
    heap_caps_free(copy);
    return ESP_ERR_NO_MEM;
  }
  xSemaphoreTake(lock, portMAX_DELAY);
  uint8_t *old_data = s_data;
  s_data = copy;
  s_len = len;
  s_mime_type = mime_type;
  s_version++;
  if (s_version == 0) {
    s_version++;
  }
  xSemaphoreGive(lock);
  heap_caps_free(old_data);
  return ESP_OK;
}

void album_art_clear(void) {
  SemaphoreHandle_t lock = album_art_lock();
  if (lock == NULL) {
    ESP_LOGE(TAG, "Failed to create artwork lock");
    return;
  }
  xSemaphoreTake(lock, portMAX_DELAY);
  uint8_t *old_data = s_data;
  if (old_data != NULL) {
    s_data = NULL;
    s_len = 0;
    s_mime_type = NULL;
    s_version++;
    if (s_version == 0) {
      s_version++;
    }
  }
  xSemaphoreGive(lock);
  heap_caps_free(old_data);
}

void album_art_get_info(bool *available, uint32_t *version) {
  SemaphoreHandle_t lock = album_art_lock();
  if (lock == NULL) {
    ESP_LOGE(TAG, "Failed to create artwork lock");
    if (available != NULL) {
      *available = false;
    }
    if (version != NULL) {
      *version = 0;
    }
    return;
  }
  xSemaphoreTake(lock, portMAX_DELAY);
  if (available != NULL) {
    *available = s_data != NULL;
  }
  if (version != NULL) {
    *version = s_version;
  }
  xSemaphoreGive(lock);
}

esp_err_t album_art_copy(uint8_t **data, size_t *len, const char **mime_type,
                         uint32_t *version) {
  if (data == NULL || len == NULL || mime_type == NULL) {
    return ESP_ERR_INVALID_ARG;
  }
  *data = NULL;
  *len = 0;
  *mime_type = NULL;

  SemaphoreHandle_t lock = album_art_lock();
  if (lock == NULL) {
    return ESP_ERR_NO_MEM;
  }
  xSemaphoreTake(lock, portMAX_DELAY);
  if (s_data == NULL) {
    xSemaphoreGive(lock);
    return ESP_ERR_NOT_FOUND;
  }

  uint8_t *copy =
      heap_caps_malloc(s_len, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (copy == NULL) {
    xSemaphoreGive(lock);
    return ESP_ERR_NO_MEM;
  }
  memcpy(copy, s_data, s_len);
  *data = copy;
  *len = s_len;
  *mime_type = s_mime_type;
  if (version != NULL) {
    *version = s_version;
  }
  xSemaphoreGive(lock);
  return ESP_OK;
}

void album_art_free(uint8_t *data) {
  heap_caps_free(data);
}
