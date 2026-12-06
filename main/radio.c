// SPDX-FileCopyrightText: 2026 airplay-esp32 contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "radio.h"

#include "audio_output.h"
#include "esp_audio_dec_default.h"
#include "esp_audio_simple_dec.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "esp_audio_types.h"
#include "nvs.h"
#include "playback_events.h"
#include "spiram_task.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#define RADIO_TAG                  "radio"
#define RADIO_NVS_NAMESPACE        "airplay"
#define RADIO_NVS_KEY_STATIONS     "radio_stations"
#define RADIO_STORE_VERSION        1
// A power of two, so the free-running 32-bit ring counters stay aligned when
// they wrap. About 10.9 s at 48 kHz, 2 MB of PSRAM.
#define RADIO_PCM_RING_FRAMES      (1U << 19)
// Audio to collect before playing: about 5.5 s at 48 kHz. This is the cushion
// against slow spells, as a live stream rarely gets far ahead afterwards.
#define RADIO_PREBUFFER_FRAMES     (RADIO_PCM_RING_FRAMES / 2)
#define RADIO_HTTP_BUFFER_SIZE     4096
#define RADIO_HTTP_TIMEOUT_MS      5000
#define RADIO_RECONNECT_DELAY_MS   2000
#define RADIO_DECODER_OUTPUT_SIZE  8192
#define RADIO_DECODER_HOLD_SIZE    8192
#define RADIO_ICY_METADATA_MAX     4080
// TLS handshake and MP3 decoding both run on this stack.
#define RADIO_TASK_STACK_SIZE      12288
#define RADIO_MAX_REDIRECTS        5
#define RADIO_MAX_READ_TIMEOUTS    2
// Longer than a connect, TLS handshake or stalled read can block the task.
#define RADIO_STOP_WAIT_MS         15000
#define RADIO_STATION_STORAGE_MAX  3500
#define RADIO_STATS_INTERVAL_US    5000000

static const char *TAG = RADIO_TAG;

static const radio_station_t DEFAULT_STATIONS[] = {
    {"Los Santos Rock Radio",
     "https://audio.gtaradio.net/5/los-santos-rock-radio"},
    {"Non-Stop Pop FM", "https://audio.gtaradio.net/5/non-stop-pop-fm"},
    {"Radio Los Santos", "https://audio.gtaradio.net/5/radio-los-santos"},
    {"Channel X", "https://audio.gtaradio.net/5/channel-x"},
    {"West Coast Talk Radio",
     "https://audio.gtaradio.net/5/west-coast-talk-radio"},
    {"Rebel Radio", "https://audio.gtaradio.net/5/rebel-radio"},
    {"Soulwax FM", "https://audio.gtaradio.net/5/soulwax-fm"},
    {"East Los FM", "https://audio.gtaradio.net/5/east-los-fm"},
    {"West Coast Classics", "https://audio.gtaradio.net/5/west-coast-classics"},
    {"Blaine County Radio", "https://audio.gtaradio.net/5/blaine-county-radio"},
    {"The Blue Ark", "https://audio.gtaradio.net/5/the-blue-ark"},
    {"Worldwide FM", "https://audio.gtaradio.net/5/worldwide-fm"},
    {"FlyLo FM", "https://audio.gtaradio.net/5/flylo-fm"},
    {"The Lowdown 91.1", "https://audio.gtaradio.net/5/the-lowdown-91-1"},
    {"Radio Mirror Park", "https://audio.gtaradio.net/5/radio-mirror-park"},
    {"Space 103.2", "https://audio.gtaradio.net/5/space-103-2"},
    {"Vinewood Boulevard Radio",
     "https://audio.gtaradio.net/5/vinewood-boulevard-radio"},
    {"The Lab", "https://audio.gtaradio.net/5/the-lab"},
    {"Blonded Los Santos 97.8 FM",
     "https://audio.gtaradio.net/5/blonded-los-santos-97-8-fm"},
    {"Los Santos Underground Radio",
     "https://audio.gtaradio.net/5/los-santos-underground-radio"},
    {"iFruit Radio", "https://audio.gtaradio.net/5/ifruit-radio"},
    {"Still Slipping Los Santos",
     "https://audio.gtaradio.net/5/still-slipping-los-santos"},
    {"Kult FM", "https://audio.gtaradio.net/5/kult-fm"},
    {"Music Locker Radio", "https://audio.gtaradio.net/5/music-locker-radio"},
    {"Motomami Los Santos", "https://audio.gtaradio.net/5/motomami-los-santos"},
};

typedef struct {
  uint32_t version;
  uint32_t count;
} station_store_header_t;

typedef struct {
  esp_audio_simple_dec_handle_t decoder;
  uint8_t *frame_output;
  uint8_t *input_scratch;
  uint8_t *input_hold;
  int16_t *mono_stereo;
  uint8_t *metadata;
  size_t input_hold_len;
  size_t metadata_used;
  uint32_t metadata_interval;
  uint32_t audio_until_metadata;
  size_t metadata_bytes_left;
  bool metadata_length_pending;
  bool connected_reported;
  bool playing_reported;
  radio_station_t station;
} radio_stream_t;

static radio_station_t *s_stations;
static size_t s_station_count;
static SemaphoreHandle_t s_station_mutex;
static SemaphoreHandle_t s_control_mutex;
static TaskHandle_t s_stream_task;
static radio_output_transition_fn s_output_transition;
static int16_t *s_pcm_ring;
static uint32_t s_ring_write_frames;
static uint32_t s_ring_read_frames;
static volatile bool s_buffering = true;
static volatile bool s_stop_requested;
static volatile bool s_active;
static bool s_decoder_ready;
static size_t s_current_station;
static portMUX_TYPE s_title_mux = portMUX_INITIALIZER_UNLOCKED;
static char s_title[RADIO_STATION_NAME_MAX];

static esp_err_t radio_stop_locked(void);
static bool station_valid(const radio_station_t *station);

static esp_err_t save_stations(const radio_station_t *stations, size_t count) {
  size_t size = sizeof(station_store_header_t);
  for (size_t i = 0; i < count; i++) {
    size += 2 + strlen(stations[i].name) + strlen(stations[i].url);
  }
  if (size > RADIO_STATION_STORAGE_MAX) {
    return ESP_ERR_INVALID_SIZE;
  }
  uint8_t *store = heap_caps_calloc(1, size, MALLOC_CAP_SPIRAM |
                                                MALLOC_CAP_8BIT);
  if (!store) {
    return ESP_ERR_NO_MEM;
  }
  const station_store_header_t header = {
      .version = RADIO_STORE_VERSION,
      .count = (uint32_t)count,
  };
  memcpy(store, &header, sizeof(header));
  size_t offset = sizeof(header);
  for (size_t i = 0; i < count; i++) {
    const size_t name_len = strlen(stations[i].name);
    const size_t url_len = strlen(stations[i].url);
    store[offset++] = (uint8_t)name_len;
    store[offset++] = (uint8_t)url_len;
    memcpy(store + offset, stations[i].name, name_len);
    offset += name_len;
    memcpy(store + offset, stations[i].url, url_len);
    offset += url_len;
  }

  nvs_handle_t nvs;
  esp_err_t err = nvs_open(RADIO_NVS_NAMESPACE, NVS_READWRITE, &nvs);
  if (err == ESP_OK) {
    err = nvs_set_blob(nvs, RADIO_NVS_KEY_STATIONS, store, size);
    if (err == ESP_OK) {
      err = nvs_commit(nvs);
    }
    nvs_close(nvs);
  }
  heap_caps_free(store);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "Failed to save station list: %s", esp_err_to_name(err));
  }
  return err;
}

static esp_err_t load_stations(void) {
  const size_t defaults_count =
      sizeof(DEFAULT_STATIONS) / sizeof(DEFAULT_STATIONS[0]);
  nvs_handle_t nvs;
  esp_err_t err = nvs_open(RADIO_NVS_NAMESPACE, NVS_READONLY, &nvs);
  if (err == ESP_OK) {
    size_t size = 0;
    err = nvs_get_blob(nvs, RADIO_NVS_KEY_STATIONS, NULL, &size);
    uint8_t *store = NULL;
    if (err == ESP_OK && size >= sizeof(station_store_header_t) &&
        size <= RADIO_STATION_STORAGE_MAX) {
      store = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
      if (!store) {
        nvs_close(nvs);
        return ESP_ERR_NO_MEM;
      }
      err = nvs_get_blob(nvs, RADIO_NVS_KEY_STATIONS, store, &size);
    }
    nvs_close(nvs);
    if (err == ESP_OK && store) {
      station_store_header_t header;
      memcpy(&header, store, sizeof(header));
      size_t offset = sizeof(header);
      bool valid = header.version == RADIO_STORE_VERSION &&
                   header.count > 0 && header.count <= RADIO_STATION_MAX;
      for (size_t i = 0; valid && i < header.count; i++) {
        if (offset + 2 > size) {
          valid = false;
          break;
        }
        const size_t name_len = store[offset++];
        const size_t url_len = store[offset++];
        if (name_len == 0 || name_len >= sizeof(s_stations[i].name) ||
            url_len == 0 || url_len >= sizeof(s_stations[i].url) ||
            offset + name_len + url_len > size) {
          valid = false;
          break;
        }
        memcpy(s_stations[i].name, store + offset, name_len);
        offset += name_len;
        memcpy(s_stations[i].url, store + offset, url_len);
        offset += url_len;
        valid = station_valid(&s_stations[i]);
      }
      if (valid && offset == size) {
        s_station_count = header.count;
        heap_caps_free(store);
        return ESP_OK;
      }
      heap_caps_free(store);
    }
    if (err != ESP_ERR_NVS_NOT_FOUND) {
      ESP_LOGW(TAG, "Stored station list is invalid; restoring defaults");
    }
  } else if (err != ESP_ERR_NVS_NOT_FOUND) {
    ESP_LOGE(TAG, "Failed to open station settings: %s", esp_err_to_name(err));
    return err;
  }

  s_station_count = defaults_count;
  memcpy(s_stations, DEFAULT_STATIONS,
         s_station_count * sizeof(*s_stations));
  return save_stations(s_stations, s_station_count);
}

static bool station_valid(const radio_station_t *station) {
  return station && station->name[0] != '\0' &&
         strnlen(station->name, sizeof(station->name)) <
             sizeof(station->name) &&
         strnlen(station->url, sizeof(station->url)) < sizeof(station->url) &&
         strncmp(station->url, "https://", 8) == 0 && station->url[8] != '\0';
}

size_t radio_station_count(void) {
  if (!s_station_mutex) {
    return 0;
  }
  xSemaphoreTake(s_station_mutex, portMAX_DELAY);
  const size_t count = s_station_count;
  xSemaphoreGive(s_station_mutex);
  return count;
}

esp_err_t radio_get_station(size_t index, radio_station_t *station) {
  if (!station || !s_station_mutex) {
    return ESP_ERR_INVALID_ARG;
  }
  xSemaphoreTake(s_station_mutex, portMAX_DELAY);
  if (index >= s_station_count) {
    xSemaphoreGive(s_station_mutex);
    return ESP_ERR_INVALID_ARG;
  }
  *station = s_stations[index];
  xSemaphoreGive(s_station_mutex);
  return ESP_OK;
}

static void ring_reset(void) {
  const uint32_t write = __atomic_load_n(&s_ring_write_frames, __ATOMIC_ACQUIRE);
  __atomic_store_n(&s_ring_read_frames, write, __ATOMIC_RELEASE);
  s_buffering = true;
}

static size_t ring_write(const int16_t *pcm, size_t frames) {
  size_t written = 0;
  while (written < frames && !s_stop_requested) {
    const uint32_t write =
        __atomic_load_n(&s_ring_write_frames, __ATOMIC_RELAXED);
    const uint32_t read =
        __atomic_load_n(&s_ring_read_frames, __ATOMIC_ACQUIRE);
    const uint32_t queued = write - read;
    if (queued >= RADIO_PCM_RING_FRAMES) {
      vTaskDelay(pdMS_TO_TICKS(5));
      continue;
    }
    size_t amount = RADIO_PCM_RING_FRAMES - queued;
    if (amount > frames - written) {
      amount = frames - written;
    }
    size_t offset = write % RADIO_PCM_RING_FRAMES;
    size_t first = RADIO_PCM_RING_FRAMES - offset;
    if (first > amount) {
      first = amount;
    }
    memcpy(s_pcm_ring + offset * 2, pcm + written * 2,
           first * 2 * sizeof(*pcm));
    if (amount > first) {
      memcpy(s_pcm_ring, pcm + (written + first) * 2,
             (amount - first) * 2 * sizeof(*pcm));
    }
    written += amount;
    __atomic_store_n(&s_ring_write_frames, write + (uint32_t)amount,
                     __ATOMIC_RELEASE);
  }
  return written;
}

static size_t radio_read_pcm(int16_t *buffer, size_t frames) {
  if (!__atomic_load_n(&s_active, __ATOMIC_ACQUIRE) || !s_pcm_ring ||
      !buffer) {
    return 0;
  }
  const uint32_t read =
      __atomic_load_n(&s_ring_read_frames, __ATOMIC_RELAXED);
  const uint32_t write =
      __atomic_load_n(&s_ring_write_frames, __ATOMIC_ACQUIRE);
  size_t available = write - read;
  if (s_buffering) {
    if (available < RADIO_PREBUFFER_FRAMES) {
      return 0; // the output plays silence while the ring fills
    }
    s_buffering = false;
  }
  if (available > frames) {
    available = frames;
  }
  if (available == 0) {
    s_buffering = true;
    ESP_LOGW(TAG, "Buffer underrun; rebuffering");
    return 0;
  }
  const size_t offset = read % RADIO_PCM_RING_FRAMES;
  size_t first = RADIO_PCM_RING_FRAMES - offset;
  if (first > available) {
    first = available;
  }
  memcpy(buffer, s_pcm_ring + offset * 2, first * 2 * sizeof(*buffer));
  if (available > first) {
    memcpy(buffer + first * 2, s_pcm_ring,
           (available - first) * 2 * sizeof(*buffer));
  }
  __atomic_store_n(&s_ring_read_frames, read + (uint32_t)available,
                   __ATOMIC_RELEASE);
  return available;
}

static void set_title(const char *title, const char *station_name) {
  char clipped[RADIO_STATION_NAME_MAX];
  snprintf(clipped, sizeof(clipped), "%s", title);
  taskENTER_CRITICAL(&s_title_mux);
  const bool changed = strcmp(s_title, clipped) != 0;
  if (changed) {
    snprintf(s_title, sizeof(s_title), "%s", clipped);
  }
  taskEXIT_CRITICAL(&s_title_mux);
  if (changed) {
    playback_event_data_t data = {0};
    snprintf(data.metadata.title, sizeof(data.metadata.title), "%s", clipped);
    snprintf(data.metadata.album, sizeof(data.metadata.album), "%s",
             station_name ? station_name : "");
    playback_events_emit(PLAYBACK_SOURCE_RADIO, PLAYBACK_EVENT_METADATA,
                         &data);
  }
}

void radio_get_title(char *title, size_t title_size) {
  if (!title || title_size == 0) {
    return;
  }
  taskENTER_CRITICAL(&s_title_mux);
  snprintf(title, title_size, "%s", s_title);
  taskEXIT_CRITICAL(&s_title_mux);
}

static void report_playing(radio_stream_t *stream) {
  if (!stream->connected_reported) {
    playback_events_emit(PLAYBACK_SOURCE_RADIO, PLAYBACK_EVENT_CONNECTED, NULL);
    stream->connected_reported = true;
  }
  if (!stream->playing_reported) {
    playback_events_emit(PLAYBACK_SOURCE_RADIO, PLAYBACK_EVENT_PLAYING, NULL);
    stream->playing_reported = true;
  }
}

static void parse_metadata_title(uint8_t *metadata, size_t length,
                                 const char *fallback) {
  metadata[length] = '\0';
  const char *text = (const char *)metadata;

  const char *value = strstr(text, "StreamTitle=");
  char title[RADIO_STATION_NAME_MAX] = {0};
  if (value) {
    value += sizeof("StreamTitle=") - 1;
    char quote = (*value == '\'' || *value == '"') ? *value++ : '\0';
    size_t out = 0;
    while (*value && out + 1 < sizeof(title)) {
      if (quote && *value == quote && (value[1] == ';' || value[1] == '\0')) {
        break;
      }
      if (!quote && *value == ';') {
        break;
      }
      if (*value == '\\' && value[1]) {
        value++;
      }
      title[out++] = *value++;
    }
    while (out > 0 && isspace((unsigned char)title[out - 1])) {
      title[--out] = '\0';
    }
    size_t start = 0;
    while (title[start] && isspace((unsigned char)title[start])) {
      start++;
    }
    if (start > 0) {
      memmove(title, title + start, strlen(title + start) + 1);
    }
  }
  set_title(title[0] ? title : fallback, fallback);
}

static esp_err_t decode_audio(radio_stream_t *stream, const uint8_t *bytes,
                              size_t length) {
  if (length == 0 || !stream->decoder) {
    return ESP_OK;
  }
  if (stream->input_hold_len + length >
      RADIO_DECODER_HOLD_SIZE + RADIO_HTTP_BUFFER_SIZE) {
    return ESP_ERR_INVALID_SIZE;
  }
  if (stream->input_hold_len) {
    memcpy(stream->input_scratch, stream->input_hold,
           stream->input_hold_len);
  }
  memcpy(stream->input_scratch + stream->input_hold_len, bytes, length);

  esp_audio_simple_dec_raw_t raw = {
      .buffer = stream->input_scratch,
      .len = (uint32_t)(stream->input_hold_len + length),
  };
  while (raw.len > 0 && !s_stop_requested) {
    esp_audio_simple_dec_out_t output = {
        .buffer = stream->frame_output,
        .len = RADIO_DECODER_OUTPUT_SIZE,
    };
    const esp_audio_err_t err =
        esp_audio_simple_dec_process(stream->decoder, &raw, &output);
    if (err != ESP_AUDIO_ERR_OK && err != ESP_AUDIO_ERR_DATA_LACK) {
      ESP_LOGW(TAG, "MP3 decode error: %d", (int)err);
      return ESP_FAIL;
    }
    if (output.decoded_size > 0 && !s_stop_requested) {
      esp_audio_simple_dec_info_t info = {0};
      if (esp_audio_simple_dec_get_info(stream->decoder, &info) ==
              ESP_AUDIO_ERR_OK &&
          info.sample_rate > 0 && info.bits_per_sample == 16 &&
          (info.channel == 1 || info.channel == 2)) {
        audio_output_set_source_rate((int)info.sample_rate);
        const int16_t *decoded = (const int16_t *)output.buffer;
        size_t samples = output.decoded_size / sizeof(*decoded);
        size_t frames = samples / info.channel;
        if (info.channel == 2) {
          ring_write(decoded, frames);
        } else {
          for (size_t i = 0; i < frames; i++) {
            stream->mono_stereo[i * 2] = decoded[i];
            stream->mono_stereo[i * 2 + 1] = decoded[i];
          }
          ring_write(stream->mono_stereo, frames);
        }
        report_playing(stream);
      }
    }

    const uint32_t consumed = raw.consumed;
    raw.buffer += consumed;
    raw.len -= consumed;
    if (err == ESP_AUDIO_ERR_DATA_LACK ||
        (consumed == 0 && output.decoded_size == 0)) {
      break;
    }
  }

  stream->input_hold_len = raw.len;
  if (stream->input_hold_len > RADIO_DECODER_HOLD_SIZE) {
    return ESP_ERR_INVALID_SIZE;
  }
  if (stream->input_hold_len) {
    memcpy(stream->input_hold, raw.buffer, stream->input_hold_len);
  }
  return ESP_OK;
}

static esp_err_t radio_http_event(esp_http_client_event_t *event) {
  radio_stream_t *stream = event->user_data;
  if (stream && event->event_id == HTTP_EVENT_ON_HEADER && event->header_key &&
      event->header_value && strcasecmp(event->header_key, "icy-br") == 0) {
    ESP_LOGI(TAG, "Stream bitrate: %s kbit/s", event->header_value);
  }
  if (stream && event->event_id == HTTP_EVENT_ON_HEADER && event->header_key &&
      event->header_value &&
      strcasecmp(event->header_key, "icy-metaint") == 0) {
    char *end = NULL;
    unsigned long value = strtoul(event->header_value, &end, 10);
    if (end != event->header_value && *end == '\0' && value > 0 &&
        value <= 1024 * 1024) {
      stream->metadata_interval = (uint32_t)value;
      stream->audio_until_metadata = (uint32_t)value;
      stream->metadata_length_pending = true;
      ESP_LOGI(TAG, "ICY metadata interval: %lu bytes", value);
    } else {
      ESP_LOGW(TAG, "Ignoring invalid icy-metaint header");
    }
  }
  return ESP_OK;
}

// Separate the ICY metadata blocks from the audio and decode the rest.
static esp_err_t feed_stream(radio_stream_t *stream, const uint8_t *data,
                             size_t length) {
  size_t remaining = length;
  while (remaining > 0 && !s_stop_requested) {
    if (stream->metadata_interval == 0) {
      if (decode_audio(stream, data, remaining) != ESP_OK) {
        return ESP_FAIL;
      }
      break;
    }
    if (stream->audio_until_metadata > 0) {
      size_t amount = remaining;
      if (amount > stream->audio_until_metadata) {
        amount = stream->audio_until_metadata;
      }
      if (decode_audio(stream, data, amount) != ESP_OK) {
        return ESP_FAIL;
      }
      data += amount;
      remaining -= amount;
      stream->audio_until_metadata -= (uint32_t)amount;
      continue;
    }
    if (stream->metadata_length_pending) {
      stream->metadata_bytes_left = (size_t)*data++ * 16;
      remaining--;
      stream->metadata_used = 0;
      stream->metadata_length_pending = false;
      if (stream->metadata_bytes_left == 0) {
        stream->audio_until_metadata = stream->metadata_interval;
        stream->metadata_length_pending = true;
      }
      continue;
    }
    size_t amount = remaining;
    if (amount > stream->metadata_bytes_left) {
      amount = stream->metadata_bytes_left;
    }
    if (amount > 0) {
      memcpy(stream->metadata + stream->metadata_used, data, amount);
      stream->metadata_used += amount;
      stream->metadata_bytes_left -= amount;
      data += amount;
      remaining -= amount;
    }
    if (stream->metadata_bytes_left == 0) {
      parse_metadata_title(stream->metadata, stream->metadata_used,
                           stream->station.name);
      stream->audio_until_metadata = stream->metadata_interval;
      stream->metadata_length_pending = true;
    }
  }
  return ESP_OK;
}

// Connects, follows redirects and reads the stream until it ends or a stop is
// requested. The client is only ever touched by this task:
// esp_http_client_perform() ignores the event handler's return value, so it
// cannot be used to stop an endless stream.
static esp_err_t stream_once(radio_stream_t *stream,
                             esp_http_client_handle_t client, uint8_t *buffer,
                             int *status) {
  for (int redirects = 0; !s_stop_requested; redirects++) {
    // Only the final response's headers count.
    stream->metadata_interval = 0;
    stream->audio_until_metadata = 0;
    stream->metadata_length_pending = false;

    esp_err_t err = esp_http_client_open(client, 0);
    if (err != ESP_OK) {
      return err;
    }
    if (esp_http_client_fetch_headers(client) < 0) {
      return ESP_ERR_HTTP_FETCH_HEADER;
    }
    *status = esp_http_client_get_status_code(client);
    if (*status == 200) {
      break;
    }
    const bool redirect = *status == 301 || *status == 302 || *status == 303 ||
                          *status == 307 || *status == 308;
    if (!redirect || redirects >= RADIO_MAX_REDIRECTS) {
      return ESP_FAIL;
    }
    err = esp_http_client_set_redirection(client);
    if (err != ESP_OK) {
      return err;
    }
    esp_http_client_close(client);
  }

  int timeouts = 0;
  int64_t stats_start = esp_timer_get_time();
  int64_t read_us = 0;
  size_t stats_bytes = 0;
  while (!s_stop_requested) {
    const int64_t read_start = esp_timer_get_time();
    const int read = esp_http_client_read(client, (char *)buffer,
                                          RADIO_HTTP_BUFFER_SIZE);
    read_us += esp_timer_get_time() - read_start;
    if (read == -ESP_ERR_HTTP_EAGAIN && ++timeouts < RADIO_MAX_READ_TIMEOUTS) {
      continue;
    }
    if (read <= 0) {
      return ESP_ERR_HTTP_CONNECTION_CLOSED;
    }
    timeouts = 0;
    const esp_err_t err = feed_stream(stream, buffer, (size_t)read);
    if (err != ESP_OK) {
      return err;
    }

    stats_bytes += (size_t)read;
    const int64_t now = esp_timer_get_time();
    const int64_t elapsed = now - stats_start;
    if (elapsed >= RADIO_STATS_INTERVAL_US) {
      int rssi = 0;
      esp_wifi_sta_get_rssi(&rssi);
      const uint32_t queued =
          __atomic_load_n(&s_ring_write_frames, __ATOMIC_RELAXED) -
          __atomic_load_n(&s_ring_read_frames, __ATOMIC_RELAXED);
      ESP_LOGI(TAG,
               "Received %u kbit/s, %u%% of time in network read, "
               "%u frames queued, RSSI %d dBm",
               (unsigned)((uint64_t)stats_bytes * 8000 / elapsed),
               (unsigned)(read_us * 100 / elapsed), (unsigned)queued, rssi);
      stats_start = now;
      read_us = 0;
      stats_bytes = 0;
    }
  }
  return ESP_OK;
}

static void stream_context_free(radio_stream_t *stream) {
  if (stream->decoder) {
    esp_audio_simple_dec_close(stream->decoder);
  }
  heap_caps_free(stream->frame_output);
  heap_caps_free(stream->input_scratch);
  heap_caps_free(stream->input_hold);
  heap_caps_free(stream->mono_stereo);
  heap_caps_free(stream->metadata);
}

static bool stream_context_alloc(radio_stream_t *stream) {
  stream->frame_output = heap_caps_malloc(RADIO_DECODER_OUTPUT_SIZE,
                                          MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  stream->input_scratch =
      heap_caps_malloc(RADIO_DECODER_HOLD_SIZE + RADIO_HTTP_BUFFER_SIZE,
                       MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  stream->input_hold = heap_caps_malloc(RADIO_DECODER_HOLD_SIZE,
                                        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  stream->mono_stereo =
      heap_caps_malloc(RADIO_DECODER_OUTPUT_SIZE, MALLOC_CAP_INTERNAL |
                                                      MALLOC_CAP_8BIT);
  stream->metadata = heap_caps_malloc(RADIO_ICY_METADATA_MAX + 1,
                                      MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  return stream->frame_output && stream->input_scratch && stream->input_hold &&
         stream->mono_stereo && stream->metadata;
}

static void radio_stream_task(void *arg) {
  radio_stream_t stream = {0};
  uint8_t *http_data = NULL;
  stream.station = *(const radio_station_t *)arg;
  free(arg);
  http_data = heap_caps_malloc(RADIO_HTTP_BUFFER_SIZE,
                               MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!http_data || !stream_context_alloc(&stream)) {
    ESP_LOGE(TAG, "Could not allocate stream decoder buffers");
    goto done;
  }

  esp_audio_simple_dec_cfg_t decoder_config = {
      .dec_type = ESP_AUDIO_SIMPLE_DEC_TYPE_MP3,
      .use_frame_dec = false,
  };
  esp_audio_err_t decoder_err =
      esp_audio_simple_dec_open(&decoder_config, &stream.decoder);
  if (decoder_err != ESP_AUDIO_ERR_OK) {
    ESP_LOGE(TAG, "Could not open MP3 decoder: %d", (int)decoder_err);
    goto done;
  }

  bool first_attempt = true;
  while (!s_stop_requested) {
    set_title(stream.station.name, stream.station.name);
    stream.metadata_used = 0;
    stream.input_hold_len = 0;
    stream.connected_reported = first_attempt;
    stream.playing_reported = false;
    first_attempt = false;
    const esp_audio_err_t reset_err =
        esp_audio_simple_dec_reset(stream.decoder);
    if (reset_err != ESP_AUDIO_ERR_OK) {
      ESP_LOGE(TAG, "Could not reset MP3 decoder: %d", (int)reset_err);
      break;
    }

    esp_http_client_config_t config = {
        .url = stream.station.url,
        .event_handler = radio_http_event,
        .user_data = &stream,
        .timeout_ms = RADIO_HTTP_TIMEOUT_MS,
        .buffer_size = RADIO_HTTP_BUFFER_SIZE,
        .keep_alive_enable = true,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (!client) {
      ESP_LOGE(TAG, "Could not create HTTP client");
      vTaskDelay(pdMS_TO_TICKS(RADIO_RECONNECT_DELAY_MS));
      continue;
    }
    esp_http_client_set_header(client, "Icy-MetaData", "1");
    esp_http_client_set_header(client, "Accept", "*/*");
    int status = 0;
    const esp_err_t err = stream_once(&stream, client, http_data, &status);
    esp_http_client_cleanup(client);
    ESP_LOGI(TAG, "Stack never used: %u bytes",
             (unsigned)uxTaskGetStackHighWaterMark(NULL));

    if (stream.connected_reported) {
      playback_events_emit(PLAYBACK_SOURCE_RADIO,
                           PLAYBACK_EVENT_DISCONNECTED, NULL);
    }
    if (!s_stop_requested) {
      ESP_LOGW(TAG, "Stream ended (status=%d, error=%s); reconnecting", status,
               esp_err_to_name(err));
      vTaskDelay(pdMS_TO_TICKS(RADIO_RECONNECT_DELAY_MS));
    }
  }

done:
  stream_context_free(&stream);
  heap_caps_free(http_data);
  if (!s_stop_requested) {
    __atomic_store_n(&s_active, false, __ATOMIC_RELEASE);
    audio_output_set_source(NULL);
    playback_events_clear(PLAYBACK_SOURCE_RADIO);
    if (s_output_transition) {
      const esp_err_t err = s_output_transition(false);
      if (err != ESP_OK) {
        ESP_LOGE(TAG, "Could not release radio output: %s",
                 esp_err_to_name(err));
      }
    }
  }
  s_stream_task = NULL;
  vTaskDelete(NULL);
}

esp_err_t radio_init(radio_output_transition_fn output_transition) {
  if (!output_transition) {
    return ESP_ERR_INVALID_ARG;
  }
  if (s_station_mutex) {
    return ESP_ERR_INVALID_STATE;
  }
  s_stations = heap_caps_calloc(RADIO_STATION_MAX, sizeof(*s_stations),
                                MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  s_station_mutex = xSemaphoreCreateMutex();
  s_control_mutex = xSemaphoreCreateMutex();
  if (!s_stations || !s_station_mutex || !s_control_mutex) {
    ESP_LOGE(TAG, "Could not allocate radio buffers or locks");
    return ESP_ERR_NO_MEM;
  }
  s_output_transition = output_transition;
  esp_err_t load_err = load_stations();
  if (load_err != ESP_OK) {
    ESP_LOGE(TAG, "Could not load station list: %s",
             esp_err_to_name(load_err));
    return load_err;
  }
  esp_audio_err_t err = esp_audio_dec_register_default();
  if (err != ESP_AUDIO_ERR_OK) {
    ESP_LOGE(TAG, "Could not register audio decoders: %d", (int)err);
    return ESP_FAIL;
  }
  err = esp_audio_simple_check_audio_type(ESP_AUDIO_SIMPLE_DEC_TYPE_MP3);
  if (err != ESP_AUDIO_ERR_OK) {
    ESP_LOGE(TAG, "MP3 decoder is unavailable: %d", (int)err);
    return ESP_ERR_NOT_SUPPORTED;
  }
  s_decoder_ready = true;
  return ESP_OK;
}

esp_err_t radio_set_stations(const radio_station_t *stations, size_t count) {
  if (!stations || count == 0 || count > RADIO_STATION_MAX ||
      !s_station_mutex) {
    return ESP_ERR_INVALID_ARG;
  }
  for (size_t i = 0; i < count; i++) {
    if (!station_valid(&stations[i])) {
      return ESP_ERR_INVALID_ARG;
    }
  }

  radio_stop();
  xSemaphoreTake(s_station_mutex, portMAX_DELAY);
  const esp_err_t err = save_stations(stations, count);
  if (err == ESP_OK) {
    memset(s_stations, 0, RADIO_STATION_MAX * sizeof(*s_stations));
    memcpy(s_stations, stations, count * sizeof(*s_stations));
    s_station_count = count;
  }
  xSemaphoreGive(s_station_mutex);
  return err;
}

esp_err_t radio_play(size_t index) {
  if (!s_control_mutex || !s_station_mutex || !s_output_transition) {
    return ESP_ERR_INVALID_STATE;
  }
  if (!s_decoder_ready) {
    return ESP_ERR_NOT_SUPPORTED;
  }
  xSemaphoreTake(s_control_mutex, portMAX_DELAY);
  radio_station_t station;
  xSemaphoreTake(s_station_mutex, portMAX_DELAY);
  if (index >= s_station_count) {
    xSemaphoreGive(s_station_mutex);
    xSemaphoreGive(s_control_mutex);
    return ESP_ERR_INVALID_ARG;
  }
  station = s_stations[index];
  xSemaphoreGive(s_station_mutex);

  const esp_err_t stop_err = radio_stop_locked();
  if (stop_err != ESP_OK) {
    xSemaphoreGive(s_control_mutex);
    return stop_err;
  }

  if (!s_pcm_ring) {
    s_pcm_ring =
        heap_caps_malloc(RADIO_PCM_RING_FRAMES * 2 * sizeof(*s_pcm_ring),
                         MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_pcm_ring) {
      xSemaphoreGive(s_control_mutex);
      return ESP_ERR_NO_MEM;
    }
  }

  esp_err_t err = s_output_transition(true);
  if (err != ESP_OK) {
    xSemaphoreGive(s_control_mutex);
    return err;
  }
  ring_reset();
  taskENTER_CRITICAL(&s_title_mux);
  snprintf(s_title, sizeof(s_title), "%s", station.name);
  taskEXIT_CRITICAL(&s_title_mux);
  s_current_station = index;
  s_stop_requested = false;
  __atomic_store_n(&s_active, true, __ATOMIC_RELEASE);

  audio_output_set_source(radio_read_pcm);
  playback_events_emit(PLAYBACK_SOURCE_RADIO, PLAYBACK_EVENT_CONNECTED, NULL);
  playback_event_data_t metadata = {0};
  snprintf(metadata.metadata.title, sizeof(metadata.metadata.title), "%s",
           station.name);
  snprintf(metadata.metadata.album, sizeof(metadata.metadata.album), "%s",
           station.name);
  playback_events_emit(PLAYBACK_SOURCE_RADIO, PLAYBACK_EVENT_METADATA,
                       &metadata);

  radio_station_t *task_station = malloc(sizeof(*task_station));
  if (!task_station) {
    err = ESP_ERR_NO_MEM;
  } else {
    *task_station = station;
    if (task_create_spiram(radio_stream_task, "radio_stream",
                           RADIO_TASK_STACK_SIZE, task_station, 5,
                           &s_stream_task, NULL) != pdPASS) {
      free(task_station);
      s_stream_task = NULL;
      err = ESP_ERR_NO_MEM;
    }
  }
  if (err != ESP_OK) {
    __atomic_store_n(&s_active, false, __ATOMIC_RELEASE);
    s_stop_requested = true;
    audio_output_set_source(NULL);
    playback_events_clear(PLAYBACK_SOURCE_RADIO);
    const esp_err_t release_err = s_output_transition(false);
    if (release_err != ESP_OK) {
      ESP_LOGE(TAG, "Could not release radio output: %s",
               esp_err_to_name(release_err));
    }
  }
  xSemaphoreGive(s_control_mutex);
  return err;
}

void radio_stop(void) {
  if (!s_control_mutex || xTaskGetCurrentTaskHandle() == s_stream_task) {
    s_stop_requested = true;
    return;
  }
  xSemaphoreTake(s_control_mutex, portMAX_DELAY);
  radio_stop_locked();
  xSemaphoreGive(s_control_mutex);
}

// Returns only once the stream task has gone, so that it cannot report
// playback or change the sample rate after the output has been handed on.
static esp_err_t radio_stop_locked(void) {
  const bool was_active = __atomic_load_n(&s_active, __ATOMIC_ACQUIRE);
  s_stop_requested = true;
  __atomic_store_n(&s_active, false, __ATOMIC_RELEASE);
  if (was_active) {
    audio_output_set_source(NULL);
  }
  for (int wait_ms = 0; s_stream_task && wait_ms < RADIO_STOP_WAIT_MS;
       wait_ms += 10) {
    vTaskDelay(pdMS_TO_TICKS(10));
  }
  if (was_active) {
    playback_events_clear(PLAYBACK_SOURCE_RADIO);
    if (s_output_transition) {
      const esp_err_t err = s_output_transition(false);
      if (err != ESP_OK) {
        ESP_LOGE(TAG, "Could not release radio output: %s",
                 esp_err_to_name(err));
      }
    }
  }
  if (s_stream_task) {
    ESP_LOGE(TAG, "Stream task did not stop in time");
    return ESP_ERR_TIMEOUT;
  }
  return ESP_OK;
}

bool radio_is_active(void) {
  return __atomic_load_n(&s_active, __ATOMIC_ACQUIRE);
}

bool radio_is_buffering(void) {
  return __atomic_load_n(&s_active, __ATOMIC_ACQUIRE) && s_buffering;
}

size_t radio_current_station(void) { return s_current_station; }
