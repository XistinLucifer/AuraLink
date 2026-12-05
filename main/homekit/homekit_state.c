// SPDX-FileCopyrightText: 2026 airplay-esp32 contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// The one place HomeKit and the firmware meet.
//
// HAP write handlers only queue commands. The control task runs them, then
// reads the firmware state back. Characteristic values are updated on the HAP
// server task (httpd_queue_work), the same task that reads and writes them, so
// strings are never replaced under a request. Firmware changes made elsewhere
// (web UI, buttons, AirPlay) are found by polling; nothing calls back into the
// firmware from an update, so there is no notification loop.

#include "homekit_internal.h"

#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "hap_platform_httpd.h"

#include <stdlib.h>
#include <string.h>

#define QUEUE_LENGTH     16
#define POLL_MS          500
#define PERSIST_DELAY_MS 3000
#define MEMORY_LOG_MS    60000

static const char *TAG = "homekit";

typedef struct {
  hk_cmd_type_t type;
  int value;
} hk_cmd_t;

typedef struct {
  uint32_t generation;
  hk_state_t state;
  hk_stations_t *stations; // only when the list changed
} publish_t;

static homekit_ops_t s_ops;
static QueueHandle_t s_queue;
static uint32_t s_generation; // bumped for every queued command
static uint32_t s_station_count;
static uint32_t s_selected = 1;
static hk_stations_t *s_stations; // latest read, control task only

bool hk_post(hk_cmd_type_t type, int value) {
  const hk_cmd_t cmd = {.type = type, .value = value};
  __atomic_add_fetch(&s_generation, 1, __ATOMIC_SEQ_CST);
  return xQueueSend(s_queue, &cmd, 0) == pdTRUE;
}

size_t hk_cached_station_count(void) {
  return __atomic_load_n(&s_station_count, __ATOMIC_ACQUIRE);
}

uint32_t hk_selected_identifier(void) {
  return __atomic_load_n(&s_selected, __ATOMIC_ACQUIRE);
}

void hk_select_identifier(uint32_t identifier) {
  __atomic_store_n(&s_selected, identifier, __ATOMIC_RELEASE);
}

static void read_stations(hk_stations_t *stations) {
  memset(stations, 0, sizeof(*stations));
  size_t count = s_ops.station_count();
  if (count > HOMEKIT_MAX_STATIONS) {
    count = HOMEKIT_MAX_STATIONS;
  }
  uint32_t hash = HK_HASH_SEED;
  size_t i = 0;
  for (; i < count; i++) {
    // The list can shrink between the two calls.
    if (s_ops.station_name(i, stations->names[i], sizeof(stations->names[i])) !=
        ESP_OK) {
      break;
    }
    hash = hk_hash(hash, stations->names[i]);
  }
  stations->count = i;
  stations->hash = hash;
  __atomic_store_n(&s_station_count, (uint32_t)i, __ATOMIC_RELEASE);
}

static void read_state(hk_state_t *state) {
  memset(state, 0, sizeof(*state));
  const size_t count = hk_cached_station_count();
  state->active = s_ops.is_active();
  uint32_t selected = hk_selected_identifier();
  if (state->active) {
    selected = (uint32_t)s_ops.current_station() + 1;
  }
  if (!hk_identifier_valid(selected, count)) {
    selected = 1;
  }
  hk_select_identifier(selected);
  state->identifier = selected;
  state->volume = hk_clamp_percent(s_ops.get_volume());
  state->muted = s_ops.is_muted();
  state->brightness = hk_brightness_to_percent(s_ops.get_brightness());
}

void hk_state_read(hk_state_t *state, hk_stations_t *stations) {
  read_stations(stations);
  *s_stations = *stations; // the baseline for noticing later changes
  read_state(state);
}

esp_err_t hk_state_init(const homekit_ops_t *ops) {
  s_ops = *ops;
  s_queue = xQueueCreate(QUEUE_LENGTH, sizeof(hk_cmd_t));
  s_stations = heap_caps_calloc(1, sizeof(*s_stations),
                                MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  return s_queue && s_stations ? ESP_OK : ESP_ERR_NO_MEM;
}

static void execute(const hk_cmd_t *cmd) {
  esp_err_t err = ESP_OK;
  switch (cmd->type) {
  case HK_CMD_TOGGLE:
    if (s_ops.is_active()) {
      s_ops.stop();
      break;
    }
    __attribute__((fallthrough));
  case HK_CMD_PLAY:
    // Playing the station that is already on would only interrupt it.
    if (!s_ops.is_active() || s_ops.current_station() != (size_t)cmd->value) {
      err = s_ops.play((size_t)cmd->value);
    }
    break;
  case HK_CMD_STOP:
    s_ops.stop();
    break;
  case HK_CMD_VOLUME:
    s_ops.set_volume(cmd->value);
    break;
  case HK_CMD_VOLUME_STEP:
    s_ops.set_volume(hk_clamp_percent(s_ops.get_volume() + cmd->value));
    break;
  case HK_CMD_MUTE:
    // Muting is shared with the other sources; only touch it for the radio.
    if (s_ops.is_active()) {
      s_ops.set_muted(cmd->value != 0);
    }
    break;
  case HK_CMD_BRIGHTNESS:
    // Do not rewrite NVS for a value that already shows as this percentage.
    if (hk_brightness_to_percent(s_ops.get_brightness()) != cmd->value) {
      err = s_ops.set_brightness(hk_brightness_to_raw(cmd->value));
    }
    break;
  case HK_CMD_SYNC:
    break;
  }
  if (err != ESP_OK) {
    // The read-back corrects what the controller was optimistically told,
    // for instance when AirPlay owns the output.
    ESP_LOGW(TAG, "Command %d failed: %s", cmd->type, esp_err_to_name(err));
  }
}

// Runs on the HAP server task.
static void publish_work(void *arg) {
  publish_t *publish = arg;
  if (publish->stations) {
    hk_radio_update_stations(publish->stations);
  }
  // A write that arrived since the snapshot wins; its own read-back follows.
  if (publish->generation == __atomic_load_n(&s_generation, __ATOMIC_SEQ_CST)) {
    hk_radio_update(&publish->state);
    hk_led_update(&publish->state);
  }
  if (publish->stations) {
    // Controllers re-read the database, including all the names.
    hap_update_config_number();
    heap_caps_free(publish->stations);
  }
  free(publish);
}

static bool publish(const hk_state_t *state, bool stations_changed,
                    uint32_t generation) {
  httpd_handle_t *server = (httpd_handle_t *)hap_platform_httpd_get_handle();
  publish_t *work = calloc(1, sizeof(*work));
  if (!server || !work) {
    free(work);
    return false;
  }
  work->generation = generation;
  work->state = *state;
  if (stations_changed) {
    work->stations = heap_caps_malloc(sizeof(*work->stations),
                                      MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!work->stations) {
      free(work);
      return false;
    }
    *work->stations = *s_stations;
  }
  if (httpd_queue_work(*server, publish_work, work) != ESP_OK) {
    heap_caps_free(work->stations);
    free(work);
    return false;
  }
  return true;
}

static void log_memory(void) {
  ESP_LOGI(
      TAG,
      "Heap: internal %u free (%u largest, %u minimum), PSRAM %u free; "
      "control stack never used: %u",
      (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
      (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL |
                                                 MALLOC_CAP_8BIT),
      (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL |
                                                MALLOC_CAP_8BIT),
      (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
      (unsigned)uxTaskGetStackHighWaterMark(NULL));
}

void hk_state_run(void) {
  hk_state_t published = {0};
  uint32_t published_hash = s_stations->hash;
  bool force = true;
  bool volume_dirty = false;
  TickType_t volume_tick = 0;
  TickType_t memory_tick = xTaskGetTickCount();

  for (;;) {
    hk_cmd_t cmd;
    if (xQueueReceive(s_queue, &cmd, pdMS_TO_TICKS(POLL_MS)) == pdTRUE) {
      do {
        // A dragged slider queues many values; only the newest matters.
        hk_cmd_t next;
        if ((cmd.type == HK_CMD_VOLUME || cmd.type == HK_CMD_BRIGHTNESS) &&
            xQueuePeek(s_queue, &next, 0) == pdTRUE && next.type == cmd.type) {
          force = true;
          continue;
        }
        execute(&cmd);
        force = true;
        if (cmd.type == HK_CMD_VOLUME || cmd.type == HK_CMD_VOLUME_STEP) {
          volume_dirty = true;
          volume_tick = xTaskGetTickCount();
        }
      } while (xQueueReceive(s_queue, &cmd, 0) == pdTRUE);
    }

    // NVS writes wait until the slider has settled.
    if (volume_dirty &&
        xTaskGetTickCount() - volume_tick >= pdMS_TO_TICKS(PERSIST_DELAY_MS)) {
      s_ops.persist_volume();
      volume_dirty = false;
    }

    const uint32_t generation =
        __atomic_load_n(&s_generation, __ATOMIC_SEQ_CST);
    hk_state_t state;
    read_stations(s_stations);
    read_state(&state);
    const bool stations_changed = s_stations->hash != published_hash;
    if (force || stations_changed ||
        memcmp(&state, &published, sizeof(state)) != 0) {
      if (publish(&state, stations_changed, generation)) {
        published = state;
        published_hash = s_stations->hash;
        force = false;
      }
    }

    if (xTaskGetTickCount() - memory_tick >= pdMS_TO_TICKS(MEMORY_LOG_MS)) {
      memory_tick = xTaskGetTickCount();
      log_memory();
    }
  }
}
