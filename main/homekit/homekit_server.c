// SPDX-FileCopyrightText: 2026 airplay-esp32 contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// Lifecycle of the native HomeKit accessory server: identity, setup
// credentials and start-up. Unrelated to main/hap/, which serves AirPlay.
//
// Pairing records and the accessory's long-term key are the SDK's, in the NVS
// namespaces "hap_main" and "hap_ctrl". Ours is "aura_hk". AirPlay keeps to
// "airplay".

#include "homekit_internal.h"

#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mdns.h"
#include "nvs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NVS_NAMESPACE "aura_hk"
#define NVS_KEY_CODE  "setup_code"
#define NVS_KEY_ID    "setup_id"
#define NVS_KEY_DB    "db_hash"

// ed25519 key generation and SDK start-up run on this stack.
#define TASK_STACK_SIZE 8192
#define TASK_PRIORITY   3
#define NETWORK_POLL_MS 1000
// HAP category 31, Television; newer than the SDK's hap_cid_t.
#define CATEGORY_TELEVISION ((hap_cid_t)31)

static const char *TAG = "homekit";

static homekit_ops_t s_ops;
static char s_name[65];
static char s_setup_code[11];
static char s_setup_id[5];

static void new_setup_code(char out[11]) {
  uint32_t number;
  do {
    // Rejection sampling keeps the eight digits uniform.
    do {
      number = esp_random();
    } while (number >= 4200000000U);
    number %= 100000000U;
  } while (!hk_format_setup_code(number, out));
}

// Generated once per device; nothing is built into the firmware.
static esp_err_t load_credentials(void) {
  nvs_handle_t nvs;
  esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &nvs);
  if (err != ESP_OK) {
    return err;
  }
  size_t code_size = sizeof(s_setup_code);
  size_t id_size = sizeof(s_setup_id);
  if (nvs_get_str(nvs, NVS_KEY_CODE, s_setup_code, &code_size) != ESP_OK ||
      nvs_get_str(nvs, NVS_KEY_ID, s_setup_id, &id_size) != ESP_OK) {
    static const char ALPHABET[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    new_setup_code(s_setup_code);
    for (size_t i = 0; i < 4; i++) {
      s_setup_id[i] = ALPHABET[esp_random() % 36];
    }
    s_setup_id[4] = '\0';
    err = nvs_set_str(nvs, NVS_KEY_CODE, s_setup_code);
    if (err == ESP_OK) {
      err = nvs_set_str(nvs, NVS_KEY_ID, s_setup_id);
    }
    if (err == ESP_OK) {
      err = nvs_commit(nvs);
    }
  }
  nvs_close(nvs);
  return err;
}

// Written to the serial console only. printf bypasses esp_log, so the code
// never reaches the web UI's log stream.
static void show_setup_code(void) {
  if (hap_get_paired_controller_count() > 0) {
    return;
  }
  char *payload = esp_hap_get_setup_payload(s_setup_code, s_setup_id, false,
                                            CATEGORY_TELEVISION);
  printf("\n=== HomeKit setup code: %s ===\n", s_setup_code);
  if (payload) {
    printf("=== Setup payload (for a QR code): %s ===\n\n", payload);
    free(payload);
  }
}

// Tell the firmware a first-time pairing is under way, so it can show the code
// on the OLED. Never for an accessory that already has a controller: the code
// is only for first pairing.
static void report_pairing_started(void) {
  if (s_ops.pairing && hap_get_paired_controller_count() == 0) {
    s_ops.pairing(HOMEKIT_PAIRING_STARTED, s_setup_code);
  }
}

static void on_hap_event(hap_event_t event, void *data) {
  (void)data;
  switch (event) {
  case HAP_EVENT_PAIRING_STARTED:
    report_pairing_started();
    break;
  case HAP_EVENT_PAIRING_ABORTED:
    if (s_ops.pairing) {
      s_ops.pairing(HOMEKIT_PAIRING_ENDED, NULL);
    }
    break;
  case HAP_EVENT_CTRL_PAIRED:
    ESP_LOGI(TAG, "Controller paired (%d total)",
             hap_get_paired_controller_count());
    if (s_ops.pairing) {
      s_ops.pairing(HOMEKIT_PAIRED, NULL);
    }
    break;
  case HAP_EVENT_CTRL_UNPAIRED:
    ESP_LOGI(TAG, "Controller removed (%d left)",
             hap_get_paired_controller_count());
    show_setup_code();
    break;
  case HAP_EVENT_PAIRING_MODE_TIMED_OUT:
    ESP_LOGW(TAG, "Pairing window closed; restart to pair");
    if (s_ops.pairing) {
      s_ops.pairing(HOMEKIT_PAIRING_ENDED, NULL);
    }
    break;
  default:
    break;
  }
}

static int identify(hap_acc_t *accessory) {
  (void)accessory;
  ESP_LOGI(TAG, "Identify requested");
  // The Home app identifies an unpaired accessory when the user picks it in
  // "Add Accessory", just before asking for the code.
  report_pairing_started();
  return HAP_SUCCESS;
}

static esp_err_t create_accessory(const hk_state_t *state,
                                  const hk_stations_t *stations) {
  static char serial[13];
  static char revision[32];
  uint8_t mac[6];
  esp_err_t err = esp_read_mac(mac, ESP_MAC_WIFI_STA);
  if (err != ESP_OK) {
    return err;
  }
  snprintf(serial, sizeof(serial), "%02X%02X%02X%02X%02X%02X", mac[0], mac[1],
           mac[2], mac[3], mac[4], mac[5]);
  hk_numeric_version(esp_app_get_description()->version, revision,
                     sizeof(revision));

  hap_acc_cfg_t config = {
      .name = s_name,
      .manufacturer = "AuraLink",
      .model = "AuraLink-S3",
      .serial_num = serial,
      .fw_rev = revision,
      .hw_rev = NULL,
      .pv = "1.1.0",
      .identify_routine = identify,
      .cid = CATEGORY_TELEVISION,
  };
  hap_acc_t *accessory = hap_acc_create(&config);
  if (!accessory) {
    return ESP_ERR_NO_MEM;
  }
  err = hk_radio_add(accessory, s_name, state, stations);
  if (err == ESP_OK) {
    err = hk_led_add(accessory, state);
  }
  if (err == ESP_OK && s_ops.get_soil) {
    err = hk_soil_add(accessory, state);
  }
  if (err == ESP_OK) {
    hap_add_accessory(accessory);
  }
  return err;
}

// Tell controllers to re-read the database if the stations or the firmware
// changed since the last boot.
static void check_config_number(const hk_stations_t *stations) {
  uint32_t hash = hk_hash(stations->hash, esp_app_get_description()->version);
  if (s_ops.get_soil) {
    hash = hk_hash(hash, "soil");
  }
  nvs_handle_t nvs;
  if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &nvs) != ESP_OK) {
    return;
  }
  uint32_t stored = 0;
  if (nvs_get_u32(nvs, NVS_KEY_DB, &stored) != ESP_OK || stored != hash) {
    if (hap_update_config_number() == HAP_SUCCESS &&
        nvs_set_u32(nvs, NVS_KEY_DB, hash) == ESP_OK) {
      nvs_commit(nvs);
    }
  }
  nvs_close(nvs);
}

static void log_heap(const char *stage) {
  ESP_LOGI(
      TAG, "%s: internal %u free (%u largest), PSRAM %u free", stage,
      (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
      (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL |
                                                 MALLOC_CAP_8BIT),
      (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
}

static esp_err_t server_start(hk_stations_t *stations) {
  esp_err_t err = load_credentials();
  if (err != ESP_OK) {
    return err;
  }

  hap_cfg_t config;
  hap_get_config(&config);
  config.unique_param = UNIQUE_NONE;
  config.max_event_notif_chars = 16;
  hap_set_config(&config);

  if (hap_init(HAP_TRANSPORT_WIFI) != HAP_SUCCESS) {
    return ESP_FAIL;
  }
  hk_state_t state;
  hk_state_read(&state, stations);
  err = create_accessory(&state, stations);
  if (err != ESP_OK) {
    return err;
  }
  hap_set_setup_code(s_setup_code);
  if (hap_set_setup_id(s_setup_id) != HAP_SUCCESS) {
    return ESP_FAIL;
  }
  hap_register_event_handler(on_hap_event);
  return hap_start() == HAP_SUCCESS ? ESP_OK : ESP_FAIL;
}

static void homekit_task(void *arg) {
  (void)arg;
  while (!s_ops.network_ready()) {
    vTaskDelay(pdMS_TO_TICKS(NETWORK_POLL_MS));
  }

  hk_stations_t *stations = heap_caps_calloc(
      1, sizeof(*stations), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  log_heap("Before start");
  const esp_err_t err = stations ? server_start(stations) : ESP_ERR_NO_MEM;
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "HomeKit did not start: %s", esp_err_to_name(err));
    heap_caps_free(stations);
    vTaskDelete(NULL);
    return;
  }
  log_heap("Started");
  show_setup_code();

  // The SDK's event loop creates its queue on its own task.
  vTaskDelay(pdMS_TO_TICKS(500));
  check_config_number(stations);
  // hk_state_run() compares against its own copy of this first read.
  hk_state_t state;
  hk_state_read(&state, stations);
  heap_caps_free(stations);
  hk_state_run();
}

esp_err_t homekit_start(const homekit_config_t *config) {
  if (!config || !config->ops || !config->name || !config->hostname) {
    return ESP_ERR_INVALID_ARG;
  }
  s_ops = *config->ops;
  snprintf(s_name, sizeof(s_name), "%s", config->name);

  // Idempotent, and the same name the AirPlay advertisement sets.
  esp_err_t err = mdns_init();
  if (err == ESP_OK) {
    err = mdns_hostname_set(config->hostname);
  }
  if (err == ESP_OK) {
    err = hk_state_init(config->ops);
  }
  if (err != ESP_OK) {
    return err;
  }
  return xTaskCreate(homekit_task, "homekit", TASK_STACK_SIZE, NULL,
                     TASK_PRIORITY, NULL) == pdPASS
             ? ESP_OK
             : ESP_ERR_NO_MEM;
}
