// SPDX-FileCopyrightText: 2026 AuraLink contributors
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * TFT display task.
 *
 * Data comes from the existing shared state, not a pipeline of its own:
 *  - the cover from album_art_copy(), decoded only when its version changes,
 *  - track progress from a playback_events listener (the same rules the OLED
 *    uses for AirPlay's spurious position=0 updates),
 *  - the visualizer from audio_tap_latest(), the PCM the playback task is
 *    sending out, analysed here with a small FFT,
 *  - mute from playback_control_is_muted(),
 *  - soil moisture from soil_get_status(), the soil task's cached reading,
 *  - the flip clock's time from SNTP, started once Wi-Fi is up.
 *
 * While the OLED is in standby (display_is_standby()) the screen is taken over
 * by the flip clock, until AirPlay is heard again.
 *
 * The listener only records and wakes the task. The task owns the SPI bus
 * (panel and touch never run concurrently), renders into PSRAM canvases and
 * sends only what differs from what the panel already shows. While the
 * visualizer moves, only its rectangle is redrawn.
 */

#include "tft_display.h"

#include "album_art.h"
#include "audio_tap.h"
#include "display.h"
#include "playback_control.h"
#include "playback_events.h"
#include "sdkconfig.h"
#include "spiram_task.h"
#include "tft_art.h"
#include "tft_clock.h"
#include "tft_gfx.h"
#include "tft_panel.h"
#include "tft_spectrum.h"
#include "tft_touch.h"
#include "tft_ui.h"
#include "wifi.h"
#ifdef CONFIG_SOIL_SENSOR
#include "soil.h"
#endif

#include "driver/gpio.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_netif_sntp.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static const char *TAG = "tft";

#ifdef CONFIG_TFT_SPI_HOST_SPI2
#define TFT_SPI_HOST SPI2_HOST
#else
#define TFT_SPI_HOST SPI3_HOST
#endif

#define TASK_STACK 6144
#define TASK_PRIO 2          // below audio, network and the OLED task (3)
#define FRAME_MS 40          // animation frame and touch polling period
#define REFRESH_MS 250       // state re-check period while nothing happens
#define MUTE_DEBOUNCE_US (350 * 1000)
#define AUDIBLE_PEAK 32                 // about -60 dBFS
#define MUSIC_HOLD_US (5 * 1000 * 1000) // bridges gaps and quiet passages
#ifdef CONFIG_TFT_CLOCK_24_HOUR
#define CLOCK_24_HOUR true
#else
#define CLOCK_24_HOUR false
#endif

#define W TFT_UI_WIDTH
#define H TFT_UI_HEIGHT

// ---------------------------------------------------------------------------
// Event-side state, written by the playback listener under s_mux
// ---------------------------------------------------------------------------

typedef enum {
  PLAY_IDLE = 0,
  PLAY_CONNECTED,
  PLAY_PLAYING,
  PLAY_PAUSED,
} play_t;

static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static struct {
  play_t play;
  uint32_t position_secs;
  int64_t sync_us; // when position_secs was true; 0 = not advancing
  uint32_t duration_secs;
  char title[METADATA_STRING_MAX]; // last title, to detect track changes
} s_ev;

static TaskHandle_t s_task;

// Caller holds s_mux.
static uint32_t estimated_position_locked(void) {
  uint32_t pos = s_ev.position_secs;
  if (s_ev.play == PLAY_PLAYING && s_ev.sync_us > 0) {
    pos += (uint32_t)((esp_timer_get_time() - s_ev.sync_us) / 1000000);
    if (s_ev.duration_secs > 0 && pos > s_ev.duration_secs) {
      pos = s_ev.duration_secs;
    }
  }
  return pos;
}

static void on_playback_event(playback_source_t source, playback_event_t event,
                              const playback_event_data_t *data,
                              void *user_data) {
  (void)user_data;
  // Local mute reuses the AirPlay pause fallback, which reports PAUSED, but
  // the stream (and its position) keeps running underneath. Read before the
  // critical section: it is a plain flag.
  const bool local_mute = event == PLAYBACK_EVENT_PAUSED &&
                          source == PLAYBACK_SOURCE_AIRPLAY &&
                          playback_control_is_muted();
  const int64_t now = esp_timer_get_time();

  taskENTER_CRITICAL(&s_mux);
  switch (event) {
  case PLAYBACK_EVENT_CONNECTED:
    s_ev.play = PLAY_CONNECTED;
    s_ev.position_secs = 0;
    s_ev.duration_secs = 0;
    s_ev.sync_us = 0;
    s_ev.title[0] = '\0';
    break;
  case PLAYBACK_EVENT_PLAYING:
    s_ev.position_secs = estimated_position_locked();
    s_ev.play = PLAY_PLAYING;
    s_ev.sync_us = now;
    break;
  case PLAYBACK_EVENT_PAUSED:
    if (!local_mute) {
      s_ev.position_secs = estimated_position_locked();
      s_ev.sync_us = 0;
      s_ev.play = PLAY_PAUSED;
    }
    break;
  case PLAYBACK_EVENT_DISCONNECTED:
    s_ev.play = PLAY_IDLE;
    s_ev.position_secs = 0;
    s_ev.duration_secs = 0;
    s_ev.sync_us = 0;
    s_ev.title[0] = '\0';
    break;
  case PLAYBACK_EVENT_METADATA:
    if (data) {
      const playback_metadata_t *m = &data->metadata;
      const bool track_changed =
          m->title[0] && strncmp(s_ev.title, m->title, METADATA_STRING_MAX);
      if (m->title[0]) {
        memcpy(s_ev.title, m->title, METADATA_STRING_MAX);
        s_ev.title[METADATA_STRING_MAX - 1] = '\0';
      }
      if (track_changed) {
        s_ev.duration_secs = 0;
      }
      if (m->duration_secs) {
        s_ev.duration_secs = m->duration_secs;
      }
      // AirPlay sometimes reports position 0 mid-song; only a new track may
      // legitimately go back to 0 (same rule as the OLED).
      if (m->position_secs != 0 || track_changed) {
        s_ev.position_secs = m->position_secs;
        s_ev.sync_us = (s_ev.play == PLAY_PLAYING) ? now : 0;
      }
    }
    break;
  }
  taskEXIT_CRITICAL(&s_mux);

  TaskHandle_t task = s_task;
  if (task) {
    xTaskNotifyGive(task);
  }
}

// ---------------------------------------------------------------------------
// Pin checks: refuse to start rather than fight another driver for a pin.
// ---------------------------------------------------------------------------

typedef struct {
  int gpio;
  const char *what;
} pin_use_t;

static bool check_pins(void) {
  const pin_use_t tft[] = {
      {CONFIG_TFT_SPI_SCLK_GPIO, "TFT SCLK"},
      {CONFIG_TFT_SPI_MOSI_GPIO, "TFT MOSI"},
      {CONFIG_TFT_SPI_MISO_GPIO, "TFT MISO"},
      {CONFIG_TFT_CS_GPIO, "TFT CS"},
      {CONFIG_TFT_DC_GPIO, "TFT DC"},
      {CONFIG_TFT_RST_GPIO, "TFT RST"},
      {CONFIG_TFT_BL_GPIO, "TFT backlight"},
#ifdef CONFIG_TFT_TOUCH_ENABLED
      {CONFIG_TFT_TOUCH_CS_GPIO, "touch CS"},
      {CONFIG_TFT_TOUCH_IRQ_GPIO, "touch IRQ"},
#endif
  };
  const pin_use_t taken[] = {
#if defined(CONFIG_DISPLAY_ENABLED) && defined(CONFIG_DISPLAY_BUS_I2C)
      {CONFIG_DISPLAY_I2C_SDA, "OLED SDA"},
      {CONFIG_DISPLAY_I2C_SCL, "OLED SCL"},
#endif
      {CONFIG_I2S_BCK_IO, "I2S BCK"},
      {CONFIG_I2S_WS_IO, "I2S LRCK"},
      {CONFIG_I2S_DO_IO, "I2S DIN"},
      {CONFIG_I2S_GND_IO, "DAC GND"},
      {CONFIG_I2S_VCC_IO, "DAC VCC"},
      {CONFIG_LED_RGB_GPIO, "RGB LED"},
      {CONFIG_LED_STATUS_GPIO, "status LED"},
      {CONFIG_LED_ERROR_GPIO, "error LED"},
      {CONFIG_MUTE_GPIO, "amp mute"},
      {8, "I2S MCLK output"}, // CONFIG_I2S_SCK_IO, see CLAUDE.md
#ifdef CONFIG_SOIL_SENSOR
      {CONFIG_SOIL_ADC_GPIO, "soil sensor AO"},
      {CONFIG_SOIL_POWER_GPIO, "soil sensor VCC"},
#endif
      // On the N16R8 module GPIO 26-32 carry the flash and 33-37 the octal
      // PSRAM; 43/44 are the UART console.
      {26, "flash"}, {27, "flash"}, {28, "flash"}, {29, "flash"},
      {30, "flash"}, {31, "flash"}, {32, "flash"},
#ifdef CONFIG_SPIRAM_MODE_OCT
      {33, "octal PSRAM"}, {34, "octal PSRAM"}, {35, "octal PSRAM"},
      {36, "octal PSRAM"}, {37, "octal PSRAM"},
#endif
      {43, "UART0 TX"}, {44, "UART0 RX"},
  };

  bool ok = true;
  const int required[] = {CONFIG_TFT_SPI_SCLK_GPIO, CONFIG_TFT_SPI_MOSI_GPIO,
                          CONFIG_TFT_CS_GPIO, CONFIG_TFT_DC_GPIO};
  for (size_t i = 0; i < sizeof(required) / sizeof(required[0]); i++) {
    if (required[i] < 0) {
      ESP_LOGE(TAG, "SCLK, MOSI, CS and DC must all be assigned");
      ok = false;
      break;
    }
  }
#ifdef CONFIG_TFT_TOUCH_ENABLED
  if (CONFIG_TFT_SPI_MISO_GPIO < 0 || CONFIG_TFT_TOUCH_CS_GPIO < 0) {
    ESP_LOGE(TAG, "Touch needs MISO (T_DO) and touch CS assigned");
    ok = false;
  }
#endif

  for (size_t i = 0; i < sizeof(tft) / sizeof(tft[0]); i++) {
    const int g = tft[i].gpio;
    if (g < 0) {
      continue;
    }
    if (g > 48 || (g >= 22 && g <= 25)) { // ESP32-S3 has GPIO 0-21, 26-48
      ESP_LOGE(TAG, "%s: GPIO %d does not exist", tft[i].what, g);
      ok = false;
      continue;
    }
    for (size_t j = i + 1; j < sizeof(tft) / sizeof(tft[0]); j++) {
      if (tft[j].gpio == g) {
        ESP_LOGE(TAG, "%s and %s both on GPIO %d", tft[i].what, tft[j].what,
                 g);
        ok = false;
      }
    }
    for (size_t j = 0; j < sizeof(taken) / sizeof(taken[0]); j++) {
      if (taken[j].gpio == g) {
        ESP_LOGE(TAG, "%s on GPIO %d conflicts with %s", tft[i].what, g,
                 taken[j].what);
        ok = false;
      }
    }
    if (g == 0 || g == 3 || g == 45 || g == 46) {
      ESP_LOGW(TAG, "%s on strapping pin GPIO %d", tft[i].what, g);
    }
    if (g == 19 || g == 20) {
      ESP_LOGW(TAG, "%s on GPIO %d disables native USB", tft[i].what, g);
    }
  }
  return ok;
}

// ---------------------------------------------------------------------------
// Task
// ---------------------------------------------------------------------------

static tft_canvas_t s_base;  // static layer: everything that rarely changes
static tft_canvas_t s_frame; // base + dynamic layer
static uint16_t *s_fb565;    // what the panel shows, big-endian RGB565
static uint16_t *s_art;      // decoded cover, TFT_UI_ART_SIZE^2
static bool s_art_valid;
static uint32_t s_art_version;
static tft_spectrum_t *s_spectrum;
static int16_t *s_samples;

static void refresh_art(void) {
  bool available = false;
  uint32_t version = 0;
  album_art_get_info(&available, &version);
  if (version == s_art_version) {
    return;
  }
  s_art_version = version;
  s_art_valid = false;
  if (!available) {
    return;
  }

  uint8_t *data = NULL;
  size_t len = 0;
  const char *mime = NULL;
  if (album_art_copy(&data, &len, &mime, &version) != ESP_OK) {
    return;
  }
  s_art_version = version;
  const esp_err_t err = tft_art_decode(data, len, mime, s_art, TFT_UI_ART_SIZE);
  album_art_free(data);
  if (err == ESP_OK) {
    s_art_valid = true;
  } else {
    ESP_LOGI(TAG, "Artwork not shown (%s): %s", mime ? mime : "?",
             esp_err_to_name(err));
  }
}

// Everything but the audio bands, which animate() fills in.
static void gather(tft_ui_state_t *s) {
  const tft_ui_state_t last = *s;
  memset(s, 0, sizeof(*s));
  memcpy(s->bands, last.bands, sizeof(s->bands));
  s->pulse = last.pulse;

  // Album art and a track length only come from AirPlay.
  if (playback_events_active_source() == PLAYBACK_SOURCE_AIRPLAY) {
    refresh_art();
    if (s_art_valid) {
      s->art = s_art;
      s->art_version = s_art_version;
    }

    taskENTER_CRITICAL(&s_mux);
    const uint32_t position = estimated_position_locked();
    const uint32_t duration = s_ev.duration_secs;
    taskEXIT_CRITICAL(&s_mux);
    if (duration > 0) {
      s->progress_known = true;
      s->progress = position >= duration
                        ? 1000
                        : (uint16_t)((uint64_t)position * 1000 / duration);
    }
  }

  s->muted = playback_control_is_muted();
  s->mute_available =
      playback_control_get_source() == PLAYBACK_SOURCE_AIRPLAY &&
      playback_events_source_active(PLAYBACK_SOURCE_AIRPLAY);

#ifdef CONFIG_SOIL_SENSOR
  soil_status_t soil;
  soil_get_status(&soil);
  s->soil = tft_ui_soil_state(soil.calibrated, soil.valid, soil.needs_water,
                              soil.percent, soil.alert_percent);
  // Left at 0 without a valid reading, so it cannot trigger a redraw.
  s->soil_percent = soil.valid ? soil.percent : 0;
#endif
}

// One visualizer frame from whatever is playing now.
static void animate(tft_ui_state_t *s) {
  const bool heard = audio_tap_latest(s_samples, TFT_SPECTRUM_SAMPLES);
  tft_spectrum_update(s_spectrum, heard ? s_samples : NULL);
  for (int i = 0; i < TFT_SPECTRUM_BANDS; i++) {
    s->bands[i] = (uint8_t)(s_spectrum->level[i] * 255.0f);
  }
  s->pulse = (uint8_t)(s_spectrum->overall * 255.0f);
}

static bool static_differs(const tft_ui_state_t *a, const tft_ui_state_t *b) {
  return a->art != b->art || a->art_version != b->art_version ||
         a->soil != b->soil || a->soil_percent != b->soil_percent ||
         a->muted != b->muted || a->mute_available != b->mute_available;
}

static bool dynamic_differs(const tft_ui_state_t *a, const tft_ui_state_t *b) {
  return memcmp(a->bands, b->bands, sizeof(a->bands)) || a->pulse != b->pulse ||
         a->progress != b->progress || a->progress_known != b->progress_known;
}

// Redraw the whole frame from a state.
static void compose(const tft_ui_state_t *s) {
  memcpy(s_frame.px, s_base.px, W * H * 4);
  tft_ui_render_dynamic(&s_frame, s);
}

// Redraw only the visualizer.
static void compose_visualizer(const tft_ui_state_t *s) {
  for (int y = TFT_UI_VIZ_Y; y < TFT_UI_VIZ_Y + TFT_UI_VIZ_H; y++) {
    const size_t at = (size_t)y * W + TFT_UI_VIZ_X;
    memcpy(s_frame.px + at, s_base.px + at, TFT_UI_VIZ_W * 4);
  }
  tft_ui_render_dynamic(&s_frame, s);
}

// ---------------------------------------------------------------------------
// Flip clock
// ---------------------------------------------------------------------------

// Fetch wall-clock time once Wi-Fi (and so the TCP/IP stack) is up. SNTP keeps
// it in step from then on.
static void sync_time_poll(void) {
  static bool started;
  if (started || !wifi_is_connected()) {
    return;
  }
  started = true;
  esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
  const esp_err_t err = esp_netif_sntp_init(&config);
  if (err != ESP_OK) {
    ESP_LOGW(TAG, "Time sync not started: %s", esp_err_to_name(err));
  }
}

// Whether AirPlay is sending something audible. "Playing" alone is not enough:
// it is reported as soon as a session sets up. A local mute counts as music
// (the stream is still running, and its unmute button must stay reachable).
static bool airplay_music(int64_t now) {
  static int64_t heard_us;
  if (playback_events_active_source() != PLAYBACK_SOURCE_AIRPLAY) {
    heard_us = 0;
    return false;
  }
  if ((playback_events_any_playing() || playback_control_is_muted()) &&
      audio_tap_latest(s_samples, TFT_SPECTRUM_SAMPLES)) {
    for (int i = 0; i < TFT_SPECTRUM_SAMPLES; i++) {
      if (abs(s_samples[i]) > AUDIBLE_PEAK) {
        heard_us = now;
        break;
      }
    }
  }
  return heard_us != 0 && now - heard_us < MUSIC_HOLD_US;
}

static tft_clock_time_t clock_now(void) {
  return tft_clock_time((int64_t)time(NULL),
                        CONFIG_TFT_CLOCK_UTC_OFFSET_MINUTES, CLOCK_24_HOUR);
}

// Convert the frame and send whatever changed, a strip at a time.
static void flush(bool full) {
  int strips = 0;
  for (int y = 0; y < H; y += TFT_PANEL_STRIP_ROWS) {
    const int y1 = y + TFT_PANEL_STRIP_ROWS < H ? y + TFT_PANEL_STRIP_ROWS : H;
    int x0 = 0, x1 = W - 1;
    const bool dirty = tft_gfx_to_rgb565(&s_frame, s_fb565, y, y1, &x0, &x1);
    if (full) {
      x0 = 0;
      x1 = W - 1;
    } else if (!dirty) {
      continue;
    }
    if (tft_panel_push(s_fb565, x0, x1, y, y1) != ESP_OK) {
      ESP_LOGW(TAG, "Panel write failed");
      break;
    }
    strips++;
  }
  tft_panel_sync();
  ESP_LOGD(TAG, "Flushed %d strips", strips);
}

// Send what changed inside one rectangle.
static void flush_area(int left, int top, int width, int height) {
  const int end = top + height;
  for (int y = top; y < end; y += TFT_PANEL_STRIP_ROWS) {
    const int y1 =
        y + TFT_PANEL_STRIP_ROWS < end ? y + TFT_PANEL_STRIP_ROWS : end;
    int x0, x1;
    if (tft_gfx_to_rgb565_area(&s_frame, s_fb565, left, left + width, y, y1,
                               &x0, &x1) &&
        tft_panel_push(s_fb565, x0, x1, y, y1) != ESP_OK) {
      ESP_LOGW(TAG, "Panel write failed");
      break;
    }
  }
  tft_panel_sync();
}

static bool alloc_buffers(void) {
  const uint32_t caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
  s_base = (tft_canvas_t){heap_caps_malloc(W * H * 4, caps), W, H};
  s_frame = (tft_canvas_t){heap_caps_malloc(W * H * 4, caps), W, H};
  s_fb565 = heap_caps_calloc(W * H, 2, caps);
  s_art = heap_caps_malloc(TFT_UI_ART_SIZE * TFT_UI_ART_SIZE * 2, caps);
  s_spectrum = heap_caps_malloc(sizeof(*s_spectrum), caps);
  s_samples =
      heap_caps_malloc(TFT_SPECTRUM_SAMPLES * sizeof(*s_samples), caps);
  if (s_base.px && s_frame.px && s_fb565 && s_art && s_spectrum && s_samples) {
    tft_spectrum_init(s_spectrum);
    return true;
  }
  heap_caps_free(s_spectrum);
  heap_caps_free(s_samples);
  heap_caps_free(s_base.px);
  heap_caps_free(s_frame.px);
  heap_caps_free(s_fb565);
  heap_caps_free(s_art);
  return false;
}

static void tft_task(void *arg) {
  (void)arg;

  if (!alloc_buffers()) {
    ESP_LOGE(TAG, "Not enough PSRAM for the TFT frame buffers; TFT disabled");
    goto fail;
  }
  if (tft_panel_init(TFT_SPI_HOST) != ESP_OK) {
    ESP_LOGE(TAG, "TFT panel init failed; TFT disabled");
    goto fail;
  }
  bool touch_ok = false;
#ifdef CONFIG_TFT_TOUCH_ENABLED
  touch_ok = tft_touch_init(TFT_SPI_HOST) == ESP_OK;
  if (!touch_ok) {
    ESP_LOGW(TAG, "Touch unavailable; display only");
  }
#endif

  tft_ui_state_t cur = {0}, next;
  gather(&cur);
  tft_ui_render_static(&s_base, &cur);
  compose(&cur);
  flush(true);
  tft_panel_backlight(true);
  ESP_LOGI(TAG, "Screen up");

  int64_t last_refresh = 0;
  int64_t last_toggle = 0;
  tft_clock_t flip_clock;
  bool clock_on = false;
  while (true) {
    bool force = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(FRAME_MS)) > 0;
    const int64_t now = esp_timer_get_time();

    sync_time_poll();
    const bool want_clock = tft_clock_should_show(
        clock_on, display_is_standby(), airplay_music(now));

    // Polled even on the clock so a press is not carried over; the hidden mute
    // button only works while its screen is up.
    int tx, ty;
    const bool tapped = touch_ok && tft_touch_poll_press(&tx, &ty);

    if (want_clock) {
      const tft_clock_time_t t = clock_now();
      if (!clock_on) {
        clock_on = true;
        tft_clock_draw(&flip_clock, &s_frame, &t);
        flush(false);
        ESP_LOGI(TAG, "Clock up");
        continue;
      }
      const unsigned dirty = tft_clock_tick(&flip_clock, &s_frame, &t);
      if (dirty & TFT_CLOCK_DATE) {
        flush_area(0, TFT_CLOCK_DATE_Y, W, TFT_CLOCK_DATE_H);
      }
      if (dirty & TFT_CLOCK_LEFT) {
        flush_area(TFT_CLOCK_LEFT_X, TFT_CLOCK_CARD_Y, TFT_CLOCK_CARD_W,
                   TFT_CLOCK_CARD_H);
      }
      if (dirty & TFT_CLOCK_RIGHT) {
        flush_area(TFT_CLOCK_RIGHT_X, TFT_CLOCK_CARD_Y, TFT_CLOCK_CARD_W,
                   TFT_CLOCK_CARD_H);
      }
      continue;
    }

    if (clock_on) { // AirPlay is back: restore the Now Playing screen
      clock_on = false;
      tft_spectrum_init(s_spectrum);
      memset(cur.bands, 0, sizeof(cur.bands));
      cur.pulse = 0;
      gather(&cur);
      tft_ui_render_static(&s_base, &cur);
      compose(&cur);
      flush(false);
      last_refresh = now;
      ESP_LOGI(TAG, "Clock down");
      continue;
    }

    if (tapped && tft_ui_hit_mute(tx, ty)) {
      if (!cur.mute_available) {
        ESP_LOGI(TAG, "Mute tapped with no AirPlay session; ignored");
      } else if (now - last_toggle > MUTE_DEBOUNCE_US) {
        last_toggle = now;
        // Local only: zero output gain on this device. Nothing is sent to
        // the iPhone or Mac, and their volume is left as it was.
        playback_control_toggle_mute();
        ESP_LOGI(TAG, "Local mute %s",
                 playback_control_is_muted() ? "on" : "off");
        force = true;
      }
    }

    next = cur;
    if (force || now - last_refresh >= REFRESH_MS * 1000) {
      last_refresh = now;
      gather(&next);
    }
    animate(&next);

    if (static_differs(&cur, &next)) {
      tft_ui_render_static(&s_base, &next);
      compose(&next);
      flush(false);
    } else if (dynamic_differs(&cur, &next)) {
      compose_visualizer(&next);
      flush_area(TFT_UI_VIZ_X, TFT_UI_VIZ_Y, TFT_UI_VIZ_W, TFT_UI_VIZ_H);
    }
    cur = next;
  }

fail:
  playback_events_unregister(on_playback_event);
  s_task = NULL;
  vTaskDelete(NULL);
}

esp_err_t tft_display_init(void) {
  if (s_task) {
    return ESP_OK;
  }
  if (!check_pins()) {
    ESP_LOGE(TAG, "TFT pin configuration invalid; TFT disabled");
    return ESP_ERR_INVALID_ARG;
  }
  if (task_create_spiram(tft_task, "tft", TASK_STACK, NULL, TASK_PRIO,
                         &s_task, NULL) != pdPASS) {
    ESP_LOGE(TAG, "Could not create TFT task");
    s_task = NULL;
    return ESP_ERR_NO_MEM;
  }
  if (playback_events_register(on_playback_event, NULL) != 0) {
    // Without transitions the cover, visualizer, soil and mute still work (they
    // are polled); only the progress dot stays put.
    ESP_LOGW(TAG, "No playback listener slot; progress will not advance");
  }
  return ESP_OK;
}
